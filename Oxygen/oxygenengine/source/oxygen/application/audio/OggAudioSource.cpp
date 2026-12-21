/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#if defined(RMX_PLATFORM_PS3)

#include "oxygen/application/audio/OggAudioSource.h"
#include "oxygen/application/Configuration.h"
#include "oxygen/helper/FileHelper.h"

#if defined(RMX_PLATFORM_PS3) || defined(PLATFORM_VITA)
#include "oxygen/application/audio/AudioOutBase.h"
#include "oxygen/application/audio/AudioPlayer.h"
#include "oxygen/application/EngineMain.h"
#endif


namespace
{
#if defined(RMX_PLATFORM_PS3)
	inline bool shouldCacheOggSource(bool useCaching, bool isLooping, int loopStart)  { return useCaching && !(isLooping && loopStart >= 0); }
#else
	inline bool shouldCacheOggSource(bool useCaching, bool isLooping, int loopStart)  { return useCaching; }
#endif
}

OggAudioSource::OggAudioSource(bool useCaching, bool isLooping, int loopStart) :
AudioSourceBase(shouldCacheOggSource(useCaching, isLooping, loopStart) ? CachingType::STREAMING_STATIC : CachingType::STREAMING_DYNAMIC),
mIsLooping(isLooping),
mLoopStart(loopStart)
{
	mAudioBuffer.setPersistent(shouldCacheOggSource(useCaching, isLooping, loopStart));

	mMutex = SDL_CreateMutex();
}

OggAudioSource::~OggAudioSource()
{
	if (isJobRegistered())
	{
		FTX::JobManager->removeJob(*this);
	}
	while (isJobRunning())
	{
		SDL_Delay(1);
	}
	SDL_DestroyMutex(mMutex);

	SAFE_DELETE(mOggLoader);
	SAFE_DELETE(mInputStream);
}

bool OggAudioSource::load(const std::wstring& filename)
{
	mFilename = filename;

	if (Configuration::instance().mAudio.mUseAudioThreading)
	{
		if (!FTX::FileSystem->exists(filename))
		{
			RMX_ERROR("Failed to load audio file '" << *WString(filename).toString() << "': File not found", );
			mLoadFailed = true;
			return false;
		}
		mLazyOpen = true;
		return true;
	}

	mInputStream = FTX::FileSystem->createInputStream(filename);
	if (nullptr == mInputStream)
	{
		RMX_ERROR("Failed to load audio file '" << *WString(filename).toString() << "': File not found", );
		mLoadFailed = true;
		return false;
	}
	return true;
}

void OggAudioSource::onPlaybackStart(AudioReference& audioRef, float time)
{
	if (mOpenPending && !isDynamic() && mIsLooping && time > 0.0f)
	{
		for (int i = 0; i < 3000 && mOpenPending; ++i)
		{
			SDL_Delay(1);
		}
	}

	SDL_LockMutex(mMutex);

	if (!isDynamic())
	{
		if (mIsLooping)
		{
			audioRef.setLoop(true);
			audioRef.setLoopStartInSamples(mLoopStart);

			if (time > 0.0f)
			{
				audioRef.setPosition(time);
			}
		}
		else
		{
			audioRef.setLoop(false);
		}
	}
	else
	{
		audioRef.setLoop(false);

		if (mOpenPending)
		{
			mPendingStart = true;
			mPendingSeekTime = time;
		}
		else
		{
			mAudioBuffer.lock();
			mAudioBuffer.clear(mAudioBuffer.getFrequency());
			mAudioBuffer.unlock();
			mReadTime = 0.0f;

			if (time >= 0.0f && nullptr != mOggLoader)
			{
				mOggLoader->seek(time);
				mInitialSeekPos = roundToInt(time * mAudioBuffer.getFrequency());
			}
		}
	}

	SDL_UnlockMutex(mMutex);
}

bool OggAudioSource::checkForUnload(float timestamp)
{
	if (mOpenPending)
		return false;

	bool mayUnload = false;

#if defined(RMX_PLATFORM_PS3) || defined(PLATFORM_VITA)
	if (((float)EngineMain::instance().getAudioOut().getAudioPlayer().getMemoryUsage() / 1048576.0f) >= 12.0f)
	{
		mayUnload = (timestamp - mLastUsedTimestamp > 2.0f);
	}
	if (EngineMain::instance().getAudioOut().getAudioPlayer().getNumPlayingSounds() == 0)
	{
		mayUnload = (timestamp - mLastUsedTimestamp > 5.0f);
	}
#endif

	if (isDynamic())
	{
		if (mAudioBuffer.getLengthInSec() > 0.2f)
		{
#if defined(RMX_PLATFORM_PS3)
			mayUnload = (timestamp - mLastUsedTimestamp > 5.0f);
#else
			mayUnload = (timestamp - mLastUsedTimestamp > 10.0f);
#endif
		}
	}
	else
	{
		if (mAudioBuffer.getLengthInSec() > 5.0f)
		{
#if defined(RMX_PLATFORM_PS3)
			mayUnload = (timestamp - mLastUsedTimestamp > 5.0f);
#elif !defined(PLATFORM_VITA)
			mayUnload = (timestamp - mLastUsedTimestamp > 180.0f);
#else
			mayUnload = (timestamp - mLastUsedTimestamp > 60.0f);
#endif
		}
	}

	if (mayUnload)
	{
		if (isJobRegistered())
		{
			FTX::JobManager->removeJob(*this);
		}
		while (isJobRunning())
		{
			SDL_Delay(1);
		}
		SDL_LockMutex(mMutex);
		mAudioBuffer.lock();
		mAudioBuffer.clear();
		mAudioBuffer.unlock();
		mState = State::INACTIVE;
		mReadTime = 0.0f;

		SAFE_DELETE(mOggLoader);
		if (mLazyOpen)
		{
			SAFE_DELETE(mInputStream);
		}
		else if (nullptr != mInputStream)
		{
			mInputStream->rewind();
		}

		SDL_UnlockMutex(mMutex);
		return true;
	}
	return false;
}

float OggAudioSource::mapAudioRefPositionToTrackPosition(float audioRefPosition) const
{
	if (!isDynamic())
	{
		return audioRefPosition;
	}

	const float frequency = (float)mAudioBuffer.getFrequency();
	int trackPosition = mInitialSeekPos + roundToInt(audioRefPosition * frequency);

	const bool afterFirstLoop = (mTrackLength > 0 && trackPosition >= mTrackLength);
	if (afterFirstLoop)
	{
		const int loopingPartLength = mTrackLength - mLoopStart;
		if (loopingPartLength > 0)
		{
			trackPosition = mLoopStart + (trackPosition - mLoopStart) % loopingPartLength;
		}
	}
	return (float)trackPosition / frequency;
}

AudioSourceBase::State OggAudioSource::startupInternal()
{
	if (mLoadFailed)
	{
		return State::COMPLETED;
	}

	if (mLazyOpen)
	{
		SDL_LockMutex(mMutex);
		const bool needsOpen = (mOpenPending || nullptr == mInputStream || nullptr == mOggLoader);
		if (needsOpen && !mOpenPending)
		{
			mOpenPending = true;
			mPendingStart = false;
			mPendingSeekTime = -1.0f;
		}
		SDL_UnlockMutex(mMutex);

		if (needsOpen)
		{
			setJobPriority(1.0f);
			if (!isJobRegistered())
			{
				FTX::JobManager->insertJob(*this);
			}
			return State::STREAMING;
		}
	}

	if (nullptr == mInputStream)
	{
		return State::COMPLETED;
	}

	if (isJobRegistered())
	{
		FTX::JobManager->removeJob(*this);
	}

	SDL_LockMutex(mMutex);
	mInputStream->rewind();
	if (nullptr == mOggLoader)
	{
		mOggLoader = new OggLoader();
	}
	const bool success = mOggLoader->startVorbisStreaming(&mAudioBuffer, mInputStream);
	SDL_UnlockMutex(mMutex);

	return success ? State::STREAMING : State::COMPLETED;
}

void OggAudioSource::progressInternal(float precacheTime)
{
	const float maxTarget = mAudioBuffer.getLengthInSec() + 0.5f;
	mPrecacheTime = std::min(precacheTime, maxTarget);

	setJobPriority(std::min(mPrecacheTime - mAudioBuffer.getLengthInSec(), 0.5f));

	if (Configuration::instance().mAudio.mUseAudioThreading)
	{
		if (!isJobRegistered())
		{
			FTX::JobManager->insertJob(*this);
		}
	}
	else
	{
		while (getJobPriority() > 0.001f)
		{
			if (callJobFuncOnCallingThread())
				break;
		}
	}
}

void OggAudioSource::openInWorker()
{

	InputStream* stream = nullptr;
	SDL_LockMutex(mMutex);
	stream = mInputStream;
	SDL_UnlockMutex(mMutex);

	if (nullptr == stream)
	{
		stream = FTX::FileSystem->createInputStream(mFilename);
	}
	else
	{
		stream->rewind();
	}

	if (nullptr == stream)
	{
		RMX_ERROR("Failed to load audio file '" << *WString(mFilename).toString() << "': File not found", );
		SDL_LockMutex(mMutex);
		mLoadFailed = true;
		mState = State::COMPLETED;
		mOpenPending = false;
		SDL_UnlockMutex(mMutex);
		return;
	}

	OggLoader* loader = new OggLoader();
	const bool success = loader->startVorbisStreaming(&mAudioBuffer, stream);

	SDL_LockMutex(mMutex);
	mInputStream = stream;
	if (success)
	{
		mOggLoader = loader;

		if (mPendingStart)
		{
			mAudioBuffer.lock();
			mAudioBuffer.clear(mAudioBuffer.getFrequency());
			mAudioBuffer.unlock();
			mReadTime = 0.0f;

			if (mPendingSeekTime >= 0.0f)
			{
				mOggLoader->seek(mPendingSeekTime);
				mInitialSeekPos = roundToInt(mPendingSeekTime * mAudioBuffer.getFrequency());
			}
			mPendingStart = false;
		}
	}
	else
	{
		delete loader;
		mState = State::COMPLETED;
	}
	mOpenPending = false;
	SDL_UnlockMutex(mMutex);
}

bool OggAudioSource::jobFunc()
{

	if (mOpenPending)
	{
		openInWorker();
		if (mState == State::COMPLETED)
		{
			return true;
		}
		setJobPriority(0.5f);
		return false;
	}

	SDL_LockMutex(mMutex);

	if (nullptr == mOggLoader)
	{
		RMX_LOG_WARNING("No ogg loader instance found");
		SDL_UnlockMutex(mMutex);
		return true;
	}

	const float targetTime = std::min(mPrecacheTime, std::max(0.05f, mAudioBuffer.getLengthInSec() + 0.025f));
	updateStreaming(targetTime);

	if (!mOggLoader->isStreaming() && shouldJobBeRunning())
	{
		if (!isDynamic() || mLoopStart == -1)
		{
			mState = State::COMPLETED;
			SAFE_DELETE(mOggLoader);
			if (mLazyOpen)
			{
				SAFE_DELETE(mInputStream);
			}
			SDL_UnlockMutex(mMutex);

			return true;
		}
		else
		{
			if (mTrackLength < 0)
			{
				mTrackLength = mInitialSeekPos + mAudioBuffer.getLength();
			}

			mAudioBuffer.setCompleted(false);
			const float loopStartSeconds = (float)mLoopStart / (float)mAudioBuffer.getFrequency();
			mOggLoader->seek(loopStartSeconds);
			updateStreaming(targetTime);
		}
	}

	setJobPriority(mPrecacheTime - mAudioBuffer.getLengthInSec());
	SDL_UnlockMutex(mMutex);

	return false;
}

void OggAudioSource::updateStreaming(float targetTime)
{
	while (mAudioBuffer.getLengthInSec() < targetTime)
	{
		if (!mOggLoader->updateStreaming())
			break;
	}
}
#else

#include "oxygen/application/audio/OggAudioSource.h"
#include "oxygen/application/Configuration.h"
#include "oxygen/helper/FileHelper.h"

#if defined(PLATFORM_VITA) // For the emergency unloads
	#include "oxygen/application/audio/AudioOutBase.h"
	#include "oxygen/application/audio/AudioPlayer.h"
	#include "oxygen/application/EngineMain.h"
#endif


OggAudioSource::OggAudioSource(bool useCaching, bool isLooping, int loopStart) :
	AudioSourceBase(useCaching ? CachingType::STREAMING_STATIC : CachingType::STREAMING_DYNAMIC),
	mIsLooping(isLooping),
	mLoopStart(loopStart)
{
	// Without caching, audio buffer content can be deleted as soon as it was played
	mAudioBuffer.setPersistent(useCaching);

	mMutex = SDL_CreateMutex();
}

OggAudioSource::~OggAudioSource()
{
	if (isJobRegistered())
	{
		FTX::JobManager->removeJob(*this);
	}
	SDL_DestroyMutex(mMutex);

	SAFE_DELETE(mOggLoader);
	SAFE_DELETE(mInputStream);
}

bool OggAudioSource::load(const std::wstring& filename)
{
	mFilename = filename;
	mInputStream = FTX::FileSystem->createInputStream(filename);
	if (nullptr == mInputStream)
	{
		RMX_ERROR("Failed to load audio file '" << *WString(filename).toString() << "': File not found", );
		return false;
	}
	return true;
}

void OggAudioSource::onPlaybackStart(AudioReference& audioRef, float time)
{
	SDL_LockMutex(mMutex);

	// Configure looping behavior of audio playback
	if (!isDynamic())
	{
		// Using caching, but with or without looping?
		if (mIsLooping)
		{
			audioRef.setLoop(true);
			audioRef.setLoopStartInSamples(mLoopStart);

			// Perform seeking if needed
			//  -> This requires the audio buffer to be filled up to the requested time already
			if (time > 0.0f)
			{
				audioRef.setPosition(time);
			}
		}
		else
		{
			audioRef.setLoop(false);
		}
	}
	else
	{
		// Looping has to be done by seeking in the stream
		audioRef.setLoop(false);

		// Always start with an empty audio buffer, it will get filled now
		mAudioBuffer.lock();
		mAudioBuffer.clear(mAudioBuffer.getFrequency());
		mAudioBuffer.unlock();
		mReadTime = 0.0f;

		// Perform seeking if needed
		if (time >= 0.0f)
		{
			mOggLoader->seek(time);
			mInitialSeekPos = roundToInt(time * mAudioBuffer.getFrequency());
		}
	}

	SDL_UnlockMutex(mMutex);
}

bool OggAudioSource::checkForUnload(float timestamp)
{
	bool mayUnload = false;

#if defined(PLATFORM_VITA)
	// PSVITA has limited RAM, so...
	if (((float)EngineMain::instance().getAudioOut().getAudioPlayer().getMemoryUsage() / 1048576.0f) >= 80.0f) // 80 MB
	{
		// Let's make an emergency forced unload since the buffer is getting too big
		mayUnload = (timestamp - mLastUsedTimestamp > 10.0f); // Everything not used in the past 10 seconds
	}
	if (EngineMain::instance().getAudioOut().getAudioPlayer().getNumPlayingSounds() == 0) // No sound playing
	{
		// Since it's silenced, lets take the chance to unload stuff
		mayUnload = (timestamp - mLastUsedTimestamp > 30.0f); // Everything not used in the past 30 seconds
	}
#endif

	if (isDynamic())
	{
		// Ignore tracks not loaded
		if (mAudioBuffer.getLengthInSec() > 0.2f)
		{
			// Unload after a few seconds already
			mayUnload = (timestamp - mLastUsedTimestamp > 10.0f);
		}
	}
	else
	{
		// Ignore short sounds, and tracks not loaded
		if (mAudioBuffer.getLengthInSec() > 5.0f)
		{
			// Unload after 3 minutes
		#if !defined(PLATFORM_VITA)
			mayUnload = (timestamp - mLastUsedTimestamp > 180.0f);
		#else
			// PSVITA has limited RAM, so...
			mayUnload = (timestamp - mLastUsedTimestamp > 60.0f); // 60 seconds and unload
		#endif
		}
	}

	if (mayUnload)
	{
		if (isJobRegistered())
		{
			FTX::JobManager->removeJob(*this);
		}

		SDL_LockMutex(mMutex);
		mAudioBuffer.lock();
		mAudioBuffer.clear();
		mAudioBuffer.unlock();
		mState = State::INACTIVE;
		mReadTime = 0.0f;

		SAFE_DELETE(mOggLoader);
		if (nullptr != mInputStream)
		{
			mInputStream->rewind();
		}

		SDL_UnlockMutex(mMutex);
		return true;
	}
	return false;
}

float OggAudioSource::mapAudioRefPositionToTrackPosition(float audioRefPosition) const
{
	if (!isDynamic())
	{
		// For static caching, i.e. fully cached tracks, there's no difference between audio ref position and absolute position inside the track
		return audioRefPosition;
	}

	// Account for the difference in audio ref position (i.e. position inside the audio buffer) and absolute position inside the audio track
	const float frequency = (float)mAudioBuffer.getFrequency();
	int trackPosition = mInitialSeekPos + roundToInt(audioRefPosition * frequency);

	// If track length is not known, we certainly did not loop yet, and it's very unlikely to get an input value after the track length
	const bool afterFirstLoop = (mTrackLength > 0 && trackPosition >= mTrackLength);
	if (afterFirstLoop)
	{
		// Otherwise normalize track position into the looping range
		const int loopingPartLength = mTrackLength - mLoopStart;
		if (loopingPartLength > 0)
		{
			trackPosition = mLoopStart + (trackPosition - mLoopStart) % loopingPartLength;
		}
	}
	return (float)trackPosition / frequency;
}

AudioSourceBase::State OggAudioSource::startupInternal()
{
	if (nullptr == mInputStream)
	{
		// This can only mean that creating the input stream in "load" had failed
		return State::COMPLETED;
	}

	if (isJobRegistered())
	{
		FTX::JobManager->removeJob(*this);
	}

	// Setup the Ogg loader
	SDL_LockMutex(mMutex);
	mInputStream->rewind();
	if (nullptr == mOggLoader)
	{
		mOggLoader = new OggLoader();
	}
	mAudioBuffer.lock();
	const bool success = mOggLoader->startVorbisStreaming(&mAudioBuffer, mInputStream);
	mAudioBuffer.unlock();
	SDL_UnlockMutex(mMutex);

	return success ? State::STREAMING : State::COMPLETED;
}

void OggAudioSource::progressInternal(float precacheTime)
{
	mPrecacheTime = precacheTime;

	// Update job priority
	setJobPriority(mPrecacheTime - mAudioBuffer.getLengthInSec());

	if (Configuration::instance().mAudio.mUseAudioThreading)
	{
		// Add to job manager if not done yet
		if (!isJobRegistered())
		{
			FTX::JobManager->insertJob(*this);
		}
	}
	else
	{
		while (getJobPriority() > 0.001f)
		{
			if (callJobFuncOnCallingThread())
				break;
		}
	}
}

bool OggAudioSource::jobFunc()
{
	// This method is executed by a worker thread
	SDL_LockMutex(mMutex);
	RMX_CHECK(nullptr != mOggLoader, "No ogg loader instance found", return true);

	// Update in increments of around 2 ms per "jobFunc" call, but at least 25 ms for the first update
	//  -> The worker threads should update all audio sources in parallel (using relatively small increments), instead of updating one completely, then the next, etc.
	//  -> On the other hand, the very first update should at least cover one complete sample buffer size (usually 1024 samples, which is around 23 ms, at 44.1 kHz)
	const float targetTime = clamp(mPrecacheTime, 0.025f, mAudioBuffer.getLengthInSec() + 0.002f);
	updateStreaming(targetTime);

	// Reached the end of the input?
	if (!mOggLoader->isStreaming() && shouldJobBeRunning())
	{
		if (!isDynamic() || mLoopStart == -1)
		{
			// All audio data is now cached, we're done here
			mState = State::COMPLETED;
			SAFE_DELETE(mOggLoader);
			SDL_UnlockMutex(mMutex);

			// Job completed
			return true;
		}
		else
		{
			// We now know where the end of the track actually is
			if (mTrackLength < 0)
			{
				mTrackLength = mInitialSeekPos + mAudioBuffer.getLength();
			}

			// Seek back
			mAudioBuffer.setCompleted(false);
			const float loopStartSeconds = (float)mLoopStart / (float)mAudioBuffer.getFrequency();
			mOggLoader->seek(loopStartSeconds);
			updateStreaming(targetTime);
		}
	}

	// Update job priority
	setJobPriority(mPrecacheTime - mAudioBuffer.getLengthInSec());
	SDL_UnlockMutex(mMutex);

	// Keep going with this job, i.e. this method will get called again
	return false;
}

void OggAudioSource::updateStreaming(float targetTime)
{
	mAudioBuffer.lock();
	while (mAudioBuffer.getLengthInSec() < targetTime)
	{
		if (!mOggLoader->updateStreaming())
			break;
	}
	mAudioBuffer.unlock();
}

#endif
