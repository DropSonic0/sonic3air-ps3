#include "oxygen/pch.h"

#if defined(RMX_PLATFORM_PS3)

#include "SpuXbrz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ppu_intrinsics.h>
#include <sys/spu_initialize.h>
#include <sys/spu_thread.h>
#include <sys/spu_thread_group.h>
#include <sys/spu_image.h>

extern "C" {
	extern const char _binary_spu_Shader_SPU_elf_start[];
}

namespace
{
	static void* allocAligned128(size_t size, void*& outRaw)
	{
		outRaw = malloc(size + 128);
		if (nullptr == outRaw)
			return nullptr;
		return (void*)(((uintptr_t)outRaw + 127) & ~(uintptr_t)127);
	}
}

SpuXbrz::SpuXbrz()
{
}

SpuXbrz::~SpuXbrz()
{
	shutdown();
}

bool SpuXbrz::initialize(const char* spuElfPath, int numThreads)
{
	if (mReady)
		return true;

	if (numThreads < 1)
		numThreads = 1;
	if (numThreads > XBRZ_SPU_MAX_THREADS)
		numThreads = XBRZ_SPU_MAX_THREADS;

	sys_spu_initialize(6, 0);

	int ret = sys_spu_image_import(&mImage, _binary_spu_Shader_SPU_elf_start, SYS_SPU_IMAGE_PROTECT);
	if (ret != CELL_OK)
	{
		return false;
	}
	mImageOpen = true;

	sys_spu_thread_group_attribute_t groupAttr;
	sys_spu_thread_group_attribute_initialize(groupAttr);
	sys_spu_thread_group_attribute_name(groupAttr, "xbrz");
	ret = sys_spu_thread_group_create(&mGroup, (unsigned int)numThreads, 100, &groupAttr);
	if (ret != CELL_OK)
	{
		shutdown();
		return false;
	}

	for (int i = 0; i < numThreads; ++i)
	{
		sys_spu_thread_attribute_t threadAttr;
		sys_spu_thread_attribute_initialize(threadAttr);
		sys_spu_thread_attribute_name(threadAttr, "xbrz_spu");

		sys_spu_thread_argument_t arg;
		arg.arg1 = (uint64_t)i;
		arg.arg2 = (uint64_t)numThreads;
		arg.arg3 = 0;
		arg.arg4 = 0;

		ret = sys_spu_thread_initialize(&mThreads[i], mGroup, (unsigned int)i, &mImage, &threadAttr, &arg);
		if (ret != CELL_OK)
		{
			shutdown();
			return false;
		}
	}

	ret = sys_spu_thread_group_start(mGroup);
	if (ret != CELL_OK)
	{
		shutdown();
		return false;
	}

	mNumThreads = numThreads;
	mReady = true;
	return true;
}

void SpuXbrz::shutdown()
{
	if (mReady)
	{
		for (int i = 0; i < mNumThreads; ++i)
		{
			sys_spu_thread_write_spu_mb(mThreads[i], 0);
		}
		int cause = 0;
		int status = 0;
		sys_spu_thread_group_join(mGroup, &cause, &status);
	}
	if (mGroup != 0)
	{
		sys_spu_thread_group_destroy(mGroup);
		mGroup = 0;
	}
	if (mImageOpen)
	{
		sys_spu_image_close(&mImage);
		mImageOpen = false;
	}
	mReady = false;
	freeBuffers();
}

void SpuXbrz::freeBuffers()
{
	free(mGameRaw);		mGameRaw = nullptr;		mGame = nullptr;
	free(mInfoRaw);		mInfoRaw = nullptr;		mInfo = nullptr;
	free(mOutRaw);		mOutRaw = nullptr;		mOut = nullptr;
	free(mJobRaw);		mJobRaw = nullptr;		mJob = nullptr;
	free(mDoneRaw);		mDoneRaw = nullptr;		mDone = nullptr;
	mBuffersReady = false;
}

bool SpuXbrz::prepare(int srcW, int srcH, int outW, int outH, uint32_t shaderMode)
{
	if (mBuffersReady && srcW == mSrcW && srcH == mSrcH && outW == mOutW && outH == mOutH)
		return true;

	if (shaderMode == SPU_SHADER_SOFT)
	{
		if (srcW > XBRZ_SPU_MAX_SRC_W || outW > XBRZ_SPU_MAX_OUT_W || srcH <= 0 || outH <= 0)
		{
			return false;
		}
	}
	else
	{
		if ((srcW % 4) != 0 || srcW > XBRZ_SPU_MAX_SRC_W || outW > XBRZ_SPU_MAX_OUT_W ||
			outW < 4 * srcW || outW > 5 * srcW || outH < srcH || outH > XBRZ_SPU_MAX_ROWS_PER_SRC * srcH)
		{
			return false;
		}
	}

	freeBuffers();
	mSrcW = srcW;
	mSrcH = srcH;
	mOutW = outW;
	mOutH = outH;

	mGame = (uint32_t*)allocAligned128((size_t)srcW * srcH * 4, mGameRaw);
	mInfo = (uint32_t*)allocAligned128((size_t)srcW * srcH * 4, mInfoRaw);
	mOut = (uint32_t*)allocAligned128((size_t)outW * outH * 4, mOutRaw);
	mJob = (XbrzSpuJob*)allocAligned128(sizeof(XbrzSpuJob), mJobRaw);
	mDone = (uint32_t*)allocAligned128(XBRZ_SPU_MAX_THREADS * 128, mDoneRaw);
	if (nullptr == mGame || nullptr == mInfo || nullptr == mOut || nullptr == mJob || nullptr == mDone)
	{
		freeBuffers();
		return false;
	}

	memset(mGame, 0, (size_t)srcW * srcH * 4);
	memset(mInfo, 0, (size_t)srcW * srcH * 4);
	memset(mOut, 0, (size_t)outW * outH * 4);
	memset(mDone, 0, XBRZ_SPU_MAX_THREADS * 128);
	mFrameId = 0;
	mBuffersReady = true;
	return true;
}

void SpuXbrz::start(const float kTable[4], const void* gameSource, const void* infoSource, void* outDestination, int outPitchBytes, uint32_t shaderMode, float pixelFactor)
{
	if (!isReady())
		return;

	++mFrameId;

	memset(mJob, 0, sizeof(XbrzSpuJob));
	mJob->gameEA = (uint64_t)(uintptr_t)((nullptr != gameSource) ? gameSource : mGame);
	mJob->infoEA = (uint64_t)(uintptr_t)((nullptr != infoSource) ? infoSource : mInfo);
	mJob->outEA = (uint64_t)(uintptr_t)((nullptr != outDestination) ? outDestination : mOut);
	mJob->doneEA = (uint64_t)(uintptr_t)mDone;
	mJob->srcW = (uint32_t)mSrcW;
	mJob->srcH = (uint32_t)mSrcH;
	mJob->outW = (uint32_t)mOutW;
	mJob->outH = (uint32_t)mOutH;
	mJob->srcPitchBytes = (uint32_t)mSrcW * 4;
	mJob->outPitchBytes = (nullptr != outDestination && outPitchBytes > 0) ? (uint32_t)outPitchBytes : (uint32_t)mOutW * 4;
	mJob->numThreads = (uint32_t)mNumThreads;
	mJob->frameId = mFrameId;
	mJob->shaderMode = shaderMode;
	mJob->pixelFactor = pixelFactor;
	if (nullptr != kTable)
	{
		for (int i = 0; i < 4; ++i)
			mJob->kTable[i] = kTable[i];
	}

	__sync();

	for (int i = 0; i < mNumThreads; ++i)
	{
		sys_spu_thread_write_spu_mb(mThreads[i], (uint32_t)(uintptr_t)mJob);
	}
}

void SpuXbrz::wait()
{
	if (!isReady())
		return;

	for (int i = 0; i < mNumThreads; ++i)
	{
		volatile uint32_t* flag = mDone + i * (128 / 4);
		while (*flag != mFrameId)
		{
			__db16cyc();
		}
	}
	__sync();

}

#endif