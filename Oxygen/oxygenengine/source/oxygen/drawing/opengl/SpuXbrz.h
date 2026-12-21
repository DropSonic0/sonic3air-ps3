#pragma once

#if defined(RMX_PLATFORM_PS3)

#include <stdint.h>
#include <sys/spu_image.h>
#include "SpuXbrzJob.h"


class SpuXbrz
{
public:
	SpuXbrz();
	~SpuXbrz();

	bool initialize(const char* spuElfPath, int numThreads);
	void shutdown();

	bool prepare(int srcW, int srcH, int outW, int outH, uint32_t shaderMode = SPU_SHADER_XBRZ);

	inline bool isReady() const			{ return mReady && mBuffersReady; }
	inline int getSrcWidth() const		{ return mSrcW; }
	inline int getSrcHeight() const		{ return mSrcH; }
	inline int getOutWidth() const		{ return mOutW; }
	inline int getOutHeight() const		{ return mOutH; }

	inline uint32_t* getGameBuffer()	{ return mGame; }
	inline uint32_t* getInfoBuffer()	{ return mInfo; }
	inline uint32_t* getOutputBuffer()	{ return mOut; }
	inline const uint32_t* getDoneBuffer() const { return mDone; }

	void start(const float kTable[4], const void* gameSource = nullptr, const void* infoSource = nullptr, void* outDestination = nullptr, int outPitchBytes = 0, uint32_t shaderMode = SPU_SHADER_XBRZ, float pixelFactor = 1.0f);
	void wait();

private:
	void freeBuffers();

private:
	bool mReady = false;
	bool mBuffersReady = false;
	bool mImageOpen = false;
	int mNumThreads = 0;
	uint32_t mGroup = 0;
	uint32_t mThreads[XBRZ_SPU_MAX_THREADS] = { 0 };
	sys_spu_image_t mImage;

	int mSrcW = 0, mSrcH = 0, mOutW = 0, mOutH = 0;
	uint32_t* mGame = nullptr;
	uint32_t* mInfo = nullptr;
	uint32_t* mOut = nullptr;
	XbrzSpuJob* mJob = nullptr;
	uint32_t* mDone = nullptr;

	void* mGameRaw = nullptr;
	void* mInfoRaw = nullptr;
	void* mOutRaw = nullptr;
	void* mJobRaw = nullptr;
	void* mDoneRaw = nullptr;
	uint32_t mFrameId = 0;
};

#endif