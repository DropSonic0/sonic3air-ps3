// Shared between the SPU program (Shader_SPU project) and the PPU code (SpuXbrz.cpp). Keep both copies identical.
#pragma once

#include <stdint.h>

#define XBRZ_SPU_MAX_THREADS    6
#define XBRZ_SPU_MAX_ROWS_PER_SRC 8		// Output rows produced by one game row (the vertical scale factor must be below 8)
#define XBRZ_SPU_MAX_OUT_W      1920
#define XBRZ_SPU_MAX_SRC_W      448		// Game image width (must be a multiple of 4)

#define SPU_SHADER_XBRZ  0
#define SPU_SHADER_SOFT  1

struct XbrzSpuJob
{
	uint64_t gameEA;			// Game image, ARGB8888 (big endian word 0xAARRGGBB), srcW x srcH
	uint64_t infoEA;			// Output of the xBRZ pass 0 shader (R = corner x, G = y, B = z, A = w), srcW x srcH
	uint64_t outEA;				// Result, ARGB8888, outW x outH
	uint64_t doneEA;			// One 128 byte slot per SPU thread: the first word is set to "frameId" when that thread is done

	uint32_t srcW, srcH;
	uint32_t outW, outH;
	uint32_t srcPitchBytes;
	uint32_t outPitchBytes;
	uint32_t numThreads;
	uint32_t frameId;

	float kTable[4];			// See KTable in the xBRZ pass 1 shader

	// Shader mode
	uint32_t shaderMode;		// SPU_SHADER_XBRZ (0) or SPU_SHADER_SOFT (1)
	float    pixelFactor;		// SOFT only: outW / srcW
	uint32_t _pad[2];			// Keep struct size a multiple of 16
} __attribute__((aligned(16)));

typedef char XbrzSpuJobSizeCheck[(sizeof(XbrzSpuJob) % 16 == 0) ? 1 : -1];