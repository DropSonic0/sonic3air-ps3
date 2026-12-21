/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#if defined(RMX_PLATFORM_PS3)

#include "oxygen/resources/PaletteCollection.h"
#include "oxygen/resources/SpriteCollection.h"
#include "oxygen/application/modding/ModManager.h"

#if defined(RMX_PLATFORM_PS3)
#include <sys/ppu_thread.h>
#include <sys/timer.h>

namespace
{
	const size_t LAZY_PALETTE_MIN_FILES = 256;
	const size_t LAZY_PALETTE_MAX_LOADED = 64;
	const int PREFETCH_COUNT = 12;
	const size_t PREFETCH_MAX_ENTRIES = 32;

	bool makeNumberedFilename(const std::wstring& filename, int offset, std::wstring& outFilename)
	{
		const size_t dotPos = filename.rfind(L'.');
		if (dotPos == std::wstring::npos || dotPos == 0)
			return false;

		size_t numStart = dotPos;
		while (numStart > 0 && filename[numStart - 1] >= L'0' && filename[numStart - 1] <= L'9')
			--numStart;
		if (numStart == dotPos)
			return false;

		const size_t numLen = dotPos - numStart;
		long long number = 0;
		for (size_t i = numStart; i < dotPos; ++i)
			number = number * 10 + (filename[i] - L'0');
		number += offset;

		wchar_t numBuf[32];
		swprintf(numBuf, 32, L"%0*d", (int)numLen, (int)number);
		outFilename = filename.substr(0, numStart) + numBuf + filename.substr(dotPos);
		return true;
	}
}
#endif

#if defined(RMX_PLATFORM_PS3)
PaletteCollection::~PaletteCollection()
{
	if (nullptr != mPrefetchThread)
	{
		mPrefetchThread->signalStopThread(true);
		delete mPrefetchThread;
		mPrefetchThread = nullptr;
	}
	purgePrefetchedBitmaps();
}
#endif

void PaletteCollection::clear()
{
	std::unordered_map<uint64, PaletteBase>().swap(mPalettes);
	std::unordered_map<uint64, PaletteBase*>().swap(mRedirections);
#if defined(RMX_PLATFORM_PS3)
	if (nullptr != mPrefetchThread)
		mPrefetchThread->clearQueue();
	purgePrefetchedBitmaps();
	std::unordered_map<uint64, LazyPaletteFile>().swap(mLazyPaletteFiles);
	std::vector<std::wstring>().swap(mLazyDirectories);
	std::vector<uint64>().swap(mLazyLoadedKeys);
#endif
	++mGlobalChangeCounter;
}

void PaletteCollection::loadPalettes()
{
	clear();

	loadPalettesInDirectory(L"data/palettes", false);
	for (const Mod* mod : ModManager::instance().getActiveMods())
	{
		loadPalettesInDirectory(mod->mFullPath + L"palettes", true);
	}

	addSpritePalettes();
}

const PaletteBase* PaletteCollection::getPalette(uint64 key, uint8 line) const
{
#if defined(RMX_PLATFORM_PS3)
	if (!mLazyPaletteFiles.empty())
	{
		const PaletteBase* lazyPalette = const_cast<PaletteCollection*>(this)->getLazyPalette(key, line);
		if (nullptr != lazyPalette)
			return lazyPalette;
	}
#endif

	const PaletteBase* palette = mapFind(mPalettes, key + line);
	if (nullptr != palette)
		return palette;

	palette = mapFindOrDefault(mRedirections, key + line, nullptr);
	return palette;
}

void PaletteCollection::loadPalettesInDirectory(const std::wstring& path, bool isModded)
{
	BitFlagSet<PaletteBase::Properties> properties = makeBitFlagSet(PaletteBase::Properties::READ_ONLY);
	if (isModded)
		properties.set(PaletteBase::Properties::MODDED);

	std::vector<rmx::FileIO::FileEntry> fileEntries;
	fileEntries.reserve(8);
	FTX::FileSystem->listFilesByMask(path + L"/*.png", true, fileEntries);

#if defined(RMX_PLATFORM_PS3)
	if (isModded && fileEntries.size() >= LAZY_PALETTE_MIN_FILES)
	{
		for (const rmx::FileIO::FileEntry& fileEntry : fileEntries)
		{
			String name = WString(fileEntry.mFilename).toString();
			if (name.length() <= 4)
				continue;
			name.remove(name.length() - 4, 4);

			if (mLazyDirectories.empty() || mLazyDirectories.back() != fileEntry.mPath)
				mLazyDirectories.push_back(fileEntry.mPath);

			LazyPaletteFile& lazyFile = mLazyPaletteFiles[rmx::getMurmur2_64(name)];
			lazyFile = LazyPaletteFile();
			lazyFile.mDirectoryIndex = (uint32)(mLazyDirectories.size() - 1);
			lazyFile.mFilename = fileEntry.mFilename;
		}
		return;
	}
#endif

	for (const rmx::FileIO::FileEntry& fileEntry : fileEntries)
	{
		loadPaletteFile(fileEntry.mPath + fileEntry.mFilename, fileEntry.mFilename, properties);
	}
}

int PaletteCollection::loadPaletteFile(const std::wstring& fullPath, const std::wstring& filename, const BitFlagSet<PaletteBase::Properties>& properties)
{
	if (!FTX::FileSystem->exists(fullPath))
		return 0;

	Bitmap bitmap;
	if (!bitmap.load(fullPath))
	{
		RMX_ERROR("Failed to load PNG at '" << *WString(fullPath).toString() << "': Format not supported", );
		return 0;
	}
	return addPalettesFromBitmap(bitmap, filename, properties);
}

int PaletteCollection::addPalettesFromBitmap(Bitmap& bitmap, const std::wstring& filename, const BitFlagSet<PaletteBase::Properties>& properties)
{
	String name = WString(filename).toString();
	name.remove(name.length() - 4, 4);

	const uint64 paletteKey = rmx::getMurmur2_64(name);
	const int numLines = std::min(bitmap.getHeight(), 256);
	const int numColorsPerLine = std::min(bitmap.getWidth(), 256);

	for (int line = 0; line < numLines; ++line)
	{
		PaletteBase& palette = mPalettes[paletteKey + line];
		palette.initPalette(paletteKey + line, numColorsPerLine, properties, name);
		palette.writeRawColors(bitmap.getPixelPointer(0, line), numColorsPerLine);
	}
	return numLines;
}

#if defined(RMX_PLATFORM_PS3)
const PaletteBase* PaletteCollection::getLazyPalette(uint64 key, uint8 line)
{
	LazyPaletteFile* file = mapFind(mLazyPaletteFiles, key);
	if (nullptr == file || file->mFailed)
		return nullptr;

	file->mLastUsedTick = ++mLazyTick;

	if (!file->mLoaded)
	{
		while (mLazyLoadedKeys.size() >= LAZY_PALETTE_MAX_LOADED)
		{
			size_t oldestIndex = 0;
			for (size_t i = 1; i < mLazyLoadedKeys.size(); ++i)
			{
				if (mLazyPaletteFiles[mLazyLoadedKeys[i]].mLastUsedTick < mLazyPaletteFiles[mLazyLoadedKeys[oldestIndex]].mLastUsedTick)
					oldestIndex = i;
			}

			const uint64 oldKey = mLazyLoadedKeys[oldestIndex];
			LazyPaletteFile& oldFile = mLazyPaletteFiles[oldKey];
			for (uint32 l = 0; l < oldFile.mNumLines; ++l)
				mPalettes.erase(oldKey + l);
			oldFile.mLoaded = false;
			oldFile.mNumLines = 0;
			mLazyLoadedKeys.erase(mLazyLoadedKeys.begin() + oldestIndex);
		}

		const BitFlagSet<PaletteBase::Properties> properties = makeBitFlagSet(PaletteBase::Properties::READ_ONLY, PaletteBase::Properties::MODDED);

		int numLines = 0;
		Bitmap* prefetchedBitmap = takePrefetchedBitmap(key);
		if (nullptr != prefetchedBitmap)
		{
			numLines = addPalettesFromBitmap(*prefetchedBitmap, file->mFilename, properties);
			delete prefetchedBitmap;
		}
		else
		{
			numLines = loadPaletteFile(mLazyDirectories[file->mDirectoryIndex] + file->mFilename, file->mFilename, properties);
		}

		if (numLines <= 0)
		{
			file->mFailed = true;
			return nullptr;
		}

		file->mLoaded = true;
		file->mNumLines = (uint32)numLines;
		mLazyLoadedKeys.push_back(key);

		requestPrefetchAhead(*file);
	}

	return mapFind(mPalettes, key + line);
}
#endif

#if defined(RMX_PLATFORM_PS3)

void PaletteCollection::requestPrefetchAhead(const LazyPaletteFile& file)
{
	if (nullptr == mPrefetchThread)
	{
		mPrefetchThread = new PrefetchThread(*this);
		mPrefetchThread->startThread();
	}

	mPrefetchMutex.lock();
	const bool tooMany = (mPrefetch.size() >= PREFETCH_MAX_ENTRIES);
	mPrefetchMutex.unlock();
	if (tooMany)
		purgePrefetchedBitmaps();

	for (int offset = 1; offset <= PREFETCH_COUNT; ++offset)
	{
		std::wstring nextFilename;
		if (!makeNumberedFilename(file.mFilename, offset, nextFilename))
			break;

		String name = WString(nextFilename).toString();
		name.remove(name.length() - 4, 4);
		const uint64 nextKey = rmx::getMurmur2_64(name);

		const LazyPaletteFile* nextFile = mapFind(mLazyPaletteFiles, nextKey);
		if (nullptr == nextFile)
			break;
		if (nextFile->mLoaded || nextFile->mFailed)
			continue;

		mPrefetchMutex.lock();
		const bool isNew = (mPrefetch.find(nextKey) == mPrefetch.end());
		if (isNew)
			mPrefetch[nextKey] = PrefetchEntry();
		mPrefetchMutex.unlock();

		if (isNew)
			mPrefetchThread->queueFile(nextKey, mLazyDirectories[nextFile->mDirectoryIndex] + nextFile->mFilename);
	}
}

Bitmap* PaletteCollection::takePrefetchedBitmap(uint64 key)
{
	Bitmap* result = nullptr;
	mPrefetchMutex.lock();
	const auto it = mPrefetch.find(key);
	if (it != mPrefetch.end())
	{
		result = it->second.mBitmap;
		mPrefetch.erase(it);
	}
	mPrefetchMutex.unlock();
	return result;
}

void PaletteCollection::purgePrefetchedBitmaps()
{
	mPrefetchMutex.lock();
	for (auto& pair : mPrefetch)
		delete pair.second.mBitmap;
	mPrefetch.clear();
	mPrefetchMutex.unlock();
}

void PaletteCollection::processPrefetchJob(uint64 key, const std::wstring& fullPath)
{
	mPrefetchMutex.lock();
	const bool wanted = (mPrefetch.find(key) != mPrefetch.end());
	mPrefetchMutex.unlock();
	if (!wanted)
		return;

	Bitmap* bitmap = nullptr;
	if (FTX::FileSystem->exists(fullPath))
	{
		bitmap = new Bitmap();
		if (!bitmap->load(fullPath))
		{
			delete bitmap;
			bitmap = nullptr;
		}
	}

	mPrefetchMutex.lock();
	const auto it = mPrefetch.find(key);
	if (it != mPrefetch.end())
	{
		it->second.mBitmap = bitmap;
		bitmap = nullptr;
	}
	mPrefetchMutex.unlock();

	delete bitmap;
}

void PaletteCollection::PrefetchThread::queueFile(uint64 key, const std::wstring& fullPath)
{
	mQueueMutex.lock();
	Job job;
	job.mKey = key;
	job.mFullPath = fullPath;
	mQueue.push_back(job);
	mQueueMutex.unlock();
}

void PaletteCollection::PrefetchThread::clearQueue()
{
	mQueueMutex.lock();
	mQueue.clear();
	mQueueMutex.unlock();
}

void PaletteCollection::PrefetchThread::threadFunc()
{
	sys_ppu_thread_t myThreadId;
	sys_ppu_thread_get_id(&myThreadId);
	sys_ppu_thread_set_priority(myThreadId, 1500);

	while (mShouldBeRunning)
	{
		Job job;
		bool hasJob = false;
		mQueueMutex.lock();
		if (!mQueue.empty())
		{
			job = mQueue.front();
			mQueue.erase(mQueue.begin());
			hasJob = true;
		}
		mQueueMutex.unlock();

		if (hasJob)
		{
			mOwner.processPrefetchJob(job.mKey, job.mFullPath);
			sys_timer_usleep(1000);
		}
		else
		{
			SDL_Delay(5);
		}
	}
}

#endif

void PaletteCollection::addSpritePalettes()
{
	std::unordered_map<uint64, SpriteCollection::SpritePalette>& spritePalettes = SpriteCollection::instance().mSpritePalettes;
	std::unordered_map<uint64, uint64>& redirections = SpriteCollection::instance().mPaletteRedirections;

	const BitFlagSet<PaletteBase::Properties> properties = makeBitFlagSet(PaletteBase::Properties::READ_ONLY, PaletteBase::Properties::MODDED);

	for (const auto& pair : spritePalettes)
	{
		const SpriteCollection::SpritePalette& spritePalette = pair.second;
		const std::vector<uint32>& colors = spritePalette.mColors;
		if (colors.empty())
			continue;

		const uint64 paletteKey = pair.first;
		PaletteBase& palette = mPalettes[paletteKey];
		palette.initPalette(paletteKey, colors.size(), properties, (nullptr != spritePalette.mItem) ? spritePalette.mItem->mSourceInfo.mSourceIdentifier : "");
		palette.writeRawColors(&colors[0], colors.size());
	}

	for (const std::pair<uint64, uint64>& pair : redirections)
	{
		PaletteBase* target = mapFind(mPalettes, pair.second);
		RMX_ASSERT(nullptr != target, "Broken redirection");
		if (nullptr != target)
		{
			mRedirections[pair.first] = target;
		}
	}

	spritePalettes.clear();
	redirections.clear();
}

#else

#include "oxygen/resources/PaletteCollection.h"
#include "oxygen/resources/SpriteCollection.h"
#include "oxygen/application/modding/ModManager.h"


void PaletteCollection::clear()
{
	mPalettes.clear();
	mRedirections.clear();
	++mGlobalChangeCounter;
}

void PaletteCollection::loadPalettes()
{
	// Load or reload palettes
	clear();

	loadPalettesInDirectory(L"data/palettes", false);
	for (const Mod* mod : ModManager::instance().getActiveMods())
	{
		loadPalettesInDirectory(mod->mFullPath + L"palettes", true);
	}

	addSpritePalettes();
}

const PaletteBase* PaletteCollection::getPalette(uint64 key, uint8 line) const
{
	const PaletteBase* palette = mapFind(mPalettes, key + line);
	if (nullptr != palette)
		return palette;

	palette = mapFindOrDefault(mRedirections, key + line, nullptr);
	return palette;
}

void PaletteCollection::loadPalettesInDirectory(const std::wstring& path, bool isModded)
{
	BitFlagSet<PaletteBase::Properties> properties = makeBitFlagSet(PaletteBase::Properties::READ_ONLY);
	if (isModded)
		properties.set(PaletteBase::Properties::MODDED);

	// Load palettes from the given path
	std::vector<rmx::FileIO::FileEntry> fileEntries;
	fileEntries.reserve(8);
	FTX::FileSystem->listFilesByMask(path + L"/*.png", true, fileEntries);
	for (const rmx::FileIO::FileEntry& fileEntry : fileEntries)
	{
		if (!FTX::FileSystem->exists(fileEntry.mPath + fileEntry.mFilename))
			continue;

		std::vector<uint8> content;
		if (!FTX::FileSystem->readFile(fileEntry.mPath + fileEntry.mFilename, content))
		{
			RMX_ERROR("Failed to load PNG at '" << *WString(fileEntry.mPath + fileEntry.mFilename).toString() << "': File loading failed", );
			continue;
		}

		Bitmap bitmap;
		if (!bitmap.load(fileEntry.mPath + fileEntry.mFilename))
		{
			RMX_ERROR("Failed to load PNG at '" << *WString(fileEntry.mPath + fileEntry.mFilename).toString() << "': Format not supported", );
			continue;
		}

		String name = WString(fileEntry.mFilename).toString();
		name.remove(name.length() - 4, 4);

		const uint64 paletteKey = rmx::getMurmur2_64(name);		// Hash is the key of the first palette, the others are enumerated from there
		const int numLines = std::min(bitmap.getHeight(), 256);
		const int numColorsPerLine = std::min(bitmap.getWidth(), 256);

		for (int line = 0; line < numLines; ++line)
		{
			PaletteBase& palette = mPalettes[paletteKey + line];
			palette.initPalette(paletteKey + line, numColorsPerLine, properties, name);
			palette.writeRawColors(bitmap.getPixelPointer(0, line), numColorsPerLine);
		}
	}
}

void PaletteCollection::addSpritePalettes()
{
	std::unordered_map<uint64, SpriteCollection::SpritePalette>& spritePalettes = SpriteCollection::instance().mSpritePalettes;
	std::unordered_map<uint64, uint64>& redirections = SpriteCollection::instance().mPaletteRedirections;

	// TODO: The properties flags set here assume that all sprite palettes are modded, but this might not actually be the case
	const BitFlagSet<PaletteBase::Properties> properties = makeBitFlagSet(PaletteBase::Properties::READ_ONLY, PaletteBase::Properties::MODDED);

	// Copy palettes
	for (const auto& pair : spritePalettes)
	{
		const SpriteCollection::SpritePalette& spritePalette = pair.second;
		const std::vector<uint32>& colors = spritePalette.mColors;
		if (colors.empty())
			continue;

		const uint64 paletteKey = pair.first;
		PaletteBase& palette = mPalettes[paletteKey];
		palette.initPalette(paletteKey, colors.size(), properties, (nullptr != spritePalette.mItem) ? spritePalette.mItem->mSourceInfo.mSourceIdentifier : "");
		palette.writeRawColors(&colors[0], colors.size());
	}

	// Copy and resolve redirections
	for (const std::pair<uint64, uint64>& pair : redirections)
	{
		PaletteBase* target = mapFind(mPalettes, pair.second);
		RMX_ASSERT(nullptr != target, "Broken redirection");
		if (nullptr != target)
		{
			mRedirections[pair.first] = target;
		}
	}

	// Clear palettes in sprite cache now that we loaded them all
	spritePalettes.clear();
	redirections.clear();
}

#endif
