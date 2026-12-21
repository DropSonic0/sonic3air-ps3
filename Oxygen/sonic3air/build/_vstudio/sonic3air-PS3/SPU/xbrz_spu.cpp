// xBRZ "pass 1" on the SPU.
//
// The RSX runs pass 0 (for every game pixel it computes how its four corners get blended); the result and the game image
// are handed over in main memory. This program produces the final, upscaled image with the same math as the
// "upscaler_xbrz-freescale-pass1" Cg shader.
//
// How it is organized (work is split by game rows, thread i takes rows i, i + numThreads, ...):
//  1. For a game row, a "base row" is built: the whole output row with every game pixel just filled with its color
//     (that is already the correct result for all pixels where nothing is blended).
//  2. Every output row that belongs to the game row starts as a copy of the base row (16 bytes at a time) ...
//  3. ... and only the game pixels that do have a blend get recomputed, with vector instructions.
//
// Every game pixel covers 4 or 5 output columns, so the horizontal scale factor has to be between 4 and 5
// (e.g. 400 -> 1920); the host checks this before using this program (see SpuXbrz::prepare).
//
// Local store: ~123 KB output double buffer, ~57 KB for the list of blended pixels, ~30 KB for everything else.

#include <stdint.h>
#include <spu_intrinsics.h>
#include <spu_mfcio.h>

#include "SpuXbrzJob.h"

#define TAG_OUT0   0		// Output buffers use the tags 0 and 1
#define TAG_IN     2
#define TAG_MISC   3

// One game pixel that has at least one blended corner
struct ActivePx
{
	float A[4];				// Per corner (order z, w, y, x): t = posX * A + (C0 + posY * Cy), see processActive
	float C0[4];
	float Cy[4];
	float cr[4], cg[4], cb[4];		// Color each corner blends with
	float er, eg, eb;				// Color of the pixel itself
	uint32_t px;
	uint32_t mask;					// Bit i set = corner i is blended
} __attribute__((aligned(16)));

static XbrzSpuJob gJob __attribute__((aligned(128)));
static uint32_t gGame[3][XBRZ_SPU_MAX_SRC_W] __attribute__((aligned(128)));		// Game rows py - 1, py, py + 1
static uint32_t gInfo[XBRZ_SPU_MAX_SRC_W] __attribute__((aligned(128)));			// Pass 0 result of row py
static uint32_t gBase[XBRZ_SPU_MAX_OUT_W] __attribute__((aligned(128)));
static uint32_t gOut[2][XBRZ_SPU_MAX_ROWS_PER_SRC][XBRZ_SPU_MAX_OUT_W] __attribute__((aligned(128)));
static uint16_t gRunStart[XBRZ_SPU_MAX_SRC_W + 1];
static ActivePx gActive[XBRZ_SPU_MAX_SRC_W];
static uint32_t gDone[4] __attribute__((aligned(16)));

// Horizontal coordinates, computed once per job for every game pixel
static vec_float4 gPosX03[XBRZ_SPU_MAX_SRC_W] __attribute__((aligned(16)));
static vec_float4 gPosX4[XBRZ_SPU_MAX_SRC_W] __attribute__((aligned(16)));
static uint16_t gXs[XBRZ_SPU_MAX_SRC_W];
static uint8_t gHas5[XBRZ_SPU_MAX_SRC_W];

static inline void waitTags(uint32_t mask)
{
	mfc_write_tag_mask(mask);
	mfc_read_tag_status_all();
}

static inline void putRow(const void* ls, uint64_t ea, uint32_t outW, uint32_t tag)
{
	const uint32_t bytes = outW * 4;
	const uint32_t main = bytes & ~15u;
	const uint32_t rem = bytes - main;
	if (main)
		mfc_put((void*)ls, ea, main, tag, 0, 0);
	uint32_t off = main;
	if (rem & 8) {
		mfc_put((char*)ls + off, ea + off, 8, tag, 0, 0);
		off += 8;
	}
	if (rem & 4)
		mfc_put((char*)ls + off, ea + off, 4, tag, 0, 0);
}

static inline int clampi(int v, int lo, int hi)
{
	return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float clampf(float v, float lo, float hi)
{
	return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float spuFloor(float v)
{
	const int i = (int)v;
	return (v < (float)i) ? (float)(i - 1) : (float)i;
}

static inline float colR(uint32_t w)  { return (float)((w >> 16) & 0xff); }
static inline float colG(uint32_t w)  { return (float)((w >> 8) & 0xff); }
static inline float colB(uint32_t w)  { return (float)(w & 0xff); }

// Smallest integer >= v (v is never very negative here)
static inline int ceilToInt(float v)
{
	const int i = (int)v;
	return (v > (float)i) ? (i + 1) : i;
}

// First output row that belongs to game row "py"
static inline int rowStart(int py, int srcH, int outH, float scaleY)
{
	if (py <= 0)
		return 0;
	if (py >= srcH)
		return outH;
	return clampi(ceilToInt((float)py * scaleY - 0.5f), 0, outH);
}

// type: 0 = z (lower right), 1 = w (lower left), 2 = y (upper right), 3 = x (upper left)
template<int type>
static inline void setupCorner(ActivePx& a, int idx, uint32_t v, uint32_t first, uint32_t second)
{
	if ((v & 3) == 0)
		return;
	a.mask |= (1u << idx);

	const int doLine = (v >> 2) & 1;
	const int useFirst = (v >> 3) & 1;
	const int sh = (v >> 4) & 1;		// Shallow line
	const int st = (v >> 6) & 1;		// Steep line
	const float m = doLine ? (sh ? 0.25f : 0.5f) : 0.70710678f;
	const float fst = (float)st;
	const float fsh = (float)sh;

	float ox, oy, ax, ay;
	int kIndex;
	if (type == 0)
	{
		ox = 0.0f;  oy = m;     ax = 1.0f + fst;     ay = 1.0f + fsh;      kIndex = st + 2 * sh;
	}
	else if (type == 1)
	{
		ox = -m;    oy = 0.0f;  ax = -(1.0f + fsh);  ay = 1.0f + fst;      kIndex = sh + 2 * st;
	}
	else if (type == 2)
	{
		ox = m;     oy = 0.0f;  ax = 1.0f + fsh;     ay = -(1.0f + fst);   kIndex = sh + 2 * st;
	}
	else
	{
		ox = 0.0f;  oy = -m;    ax = -(1.0f + fst);  ay = -(1.0f + fsh);   kIndex = st + 2 * sh;
	}
	const float k = gJob.kTable[kIndex];

	// v = ((posX - ox) * ax + (posY - oy) * ay) * k;  t = v * 0.7071 + 0.5;  =>  t = posX * A + (C0 + posY * Cy)
	const float s = 0.70710678f * k;
	a.A[idx] = ax * s;
	a.Cy[idx] = ay * s;
	a.C0[idx] = (-ox * ax - oy * ay) * s + 0.5f;

	const uint32_t pix = useFirst ? first : second;
	a.cr[idx] = colR(pix);
	a.cg[idx] = colG(pix);
	a.cb[idx] = colB(pix);
}

// Recomputes the output pixels of one game pixel in one output row
static inline void processActive(uint32_t* out, const ActivePx& a, float posY)
{
	const uint32_t px = a.px;
	const int xs = (int)gXs[px];
	const vec_float4 posX03 = gPosX03[px];
	const vec_float4 posX4 = gPosX4[px];

	const vec_float4 zero = spu_splats(0.0f);
	const vec_float4 one = spu_splats(1.0f);
	const vec_float4 two = spu_splats(2.0f);
	const vec_float4 three = spu_splats(3.0f);
	const vec_float4 half = spu_splats(0.5f);
	const vec_uint4 alpha = spu_splats(0xff000000u);

	const vec_float4 vEr = spu_splats(a.er);
	const vec_float4 vEg = spu_splats(a.eg);
	const vec_float4 vEb = spu_splats(a.eb);

	// Precomputar constantes de esquina para esta fila
	vec_float4 vA[4], vC[4], vCr[4], vCg[4], vCb[4];
	for (int c = 0; c < 4; ++c)
	{
		if (a.mask & (1u << c))
		{
			vA[c] = spu_splats(a.A[c]);
			vC[c] = spu_splats(a.C0[c] + a.Cy[c] * posY);
			vCr[c] = spu_splats(a.cr[c]);
			vCg[c] = spu_splats(a.cg[c]);
			vCb[c] = spu_splats(a.cb[c]);
		}
	}

	vec_float4 r0 = vEr, r1 = vEr;
	vec_float4 g0 = vEg, g1 = vEg;
	vec_float4 b0 = vEb, b1 = vEb;

	for (int c = 0; c < 4; ++c)
	{
		if ((a.mask & (1u << c)) == 0)
			continue;

		// Intercalar pixeles 0..3 y pixel 4 en paralelo para ocultar latencias del pipeline SPU (6 ciclos)
		vec_float4 t0 = spu_madd(posX03, vA[c], vC[c]);
		vec_float4 t1 = spu_madd(posX4, vA[c], vC[c]);
		t0 = spu_sel(t0, zero, spu_cmpgt(zero, t0));
		t1 = spu_sel(t1, zero, spu_cmpgt(zero, t1));
		t0 = spu_sel(t0, one, spu_cmpgt(t0, one));
		t1 = spu_sel(t1, one, spu_cmpgt(t1, one));
		const vec_float4 ratio0 = spu_mul(spu_mul(t0, t0), spu_nmsub(two, t0, three));
		const vec_float4 ratio1 = spu_mul(spu_mul(t1, t1), spu_nmsub(two, t1, three));

		r0 = spu_madd(spu_sub(vCr[c], r0), ratio0, r0);
		r1 = spu_madd(spu_sub(vCr[c], r1), ratio1, r1);
		g0 = spu_madd(spu_sub(vCg[c], g0), ratio0, g0);
		g1 = spu_madd(spu_sub(vCg[c], g1), ratio1, g1);
		b0 = spu_madd(spu_sub(vCb[c], b0), ratio0, b0);
		b1 = spu_madd(spu_sub(vCb[c], b1), ratio1, b1);
	}

	const vec_uint4 ri0 = spu_convtu(spu_add(r0, half), 0);
	const vec_uint4 gi0 = spu_convtu(spu_add(g0, half), 0);
	const vec_uint4 bi0 = spu_convtu(spu_add(b0, half), 0);
	const vec_uint4 word0 = spu_or(spu_or(spu_sl(ri0, 16), spu_sl(gi0, 8)), spu_or(bi0, alpha));

	out[xs] = spu_extract(word0, 0);
	out[xs + 1] = spu_extract(word0, 1);
	out[xs + 2] = spu_extract(word0, 2);
	out[xs + 3] = spu_extract(word0, 3);

	if (gHas5[px])
	{
		const vec_uint4 ri1 = spu_convtu(spu_add(r1, half), 0);
		const vec_uint4 gi1 = spu_convtu(spu_add(g1, half), 0);
		const vec_uint4 bi1 = spu_convtu(spu_add(b1, half), 0);
		const vec_uint4 word1 = spu_or(spu_or(spu_sl(ri1, 16), spu_sl(gi1, 8)), spu_or(bi1, alpha));

		out[xs + 4] = spu_extract(word1, 0);
	}
}

static void processSourceRow(int py, int bufferIndex)
{
	const int srcW = (int)gJob.srcW;
	const int srcH = (int)gJob.srcH;
	const int outW = (int)gJob.outW;
	const int outH = (int)gJob.outH;
	const float scaleY = (float)outH / (float)srcH;
	const float invScaleY = (float)srcH / (float)outH;

	const int oyStart = rowStart(py, srcH, outH, scaleY);
	const int oyEnd = rowStart(py + 1, srcH, outH, scaleY);
	int nRows = oyEnd - oyStart;
	if (nRows <= 0)
		return;
	if (nRows > XBRZ_SPU_MAX_ROWS_PER_SRC)
		nRows = XBRZ_SPU_MAX_ROWS_PER_SRC;

	// Game rows py - 1, py, py + 1 and the pass 0 result of row py
	mfc_get(gGame[0], gJob.gameEA + (uint64_t)clampi(py - 1, 0, srcH - 1) * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
	mfc_get(gGame[1], gJob.gameEA + (uint64_t)py * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
	mfc_get(gGame[2], gJob.gameEA + (uint64_t)clampi(py + 1, 0, srcH - 1) * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
	mfc_get(gInfo, gJob.infoEA + (uint64_t)py * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);

	// The output buffer must not be in use by the previous use of this buffer any more
	waitTags(1u << (TAG_OUT0 + bufferIndex));
	waitTags(1u << TAG_IN);

	// Base row + list of pixels that need real work
	int numActive = 0;
	for (int px = 0; px < srcW; ++px)
	{
		const uint32_t eWord = gGame[1][px];
		const uint32_t flat = 0xff000000u | (eWord & 0x00ffffffu);
		// Escritura directa sin bucle escalar
		const int xs = (int)gXs[px];
		gBase[xs] = flat;
		gBase[xs + 1] = flat;
		gBase[xs + 2] = flat;
		gBase[xs + 3] = flat;
		if (gHas5[px])
			gBase[xs + 4] = flat;

		const uint32_t iw = gInfo[px];
		if ((iw & 0x03030303u) != 0)
		{
			ActivePx& a = gActive[numActive++];
			a.px = (uint32_t)px;
			a.mask = 0;
			a.er = colR(eWord);
			a.eg = colG(eWord);
			a.eb = colB(eWord);

			const uint32_t B = gGame[0][px];
			const uint32_t D = gGame[1][clampi(px - 1, 0, srcW - 1)];
			const uint32_t F = gGame[1][clampi(px + 1, 0, srcW - 1)];
			const uint32_t H = gGame[2][px];

			// Channels of the pass 0 result: A = corner w, R = corner x, G = corner y, B = corner z
			setupCorner<0>(a, 0, iw & 0xff, F, H);
			setupCorner<1>(a, 1, (iw >> 24) & 0xff, D, H);
			setupCorner<2>(a, 2, (iw >> 8) & 0xff, B, F);
			setupCorner<3>(a, 3, (iw >> 16) & 0xff, B, D);
		}
	}

	for (int r = 0; r < nRows; ++r)
	{
		const int oy = oyStart + r;
		const float posY = ((float)oy + 0.5f) * invScaleY - (float)py - 0.5f;
		uint32_t* out = gOut[bufferIndex][r];

		// Start with the base row
		{
			vec_uint4* dst = (vec_uint4*)out;
			const vec_uint4* src = (const vec_uint4*)gBase;
			const int numVectors = outW / 4;
			for (int i = 0; i < numVectors; ++i)
				dst[i] = src[i];
			for (int i = numVectors * 4; i < outW; ++i)
				out[i] = gBase[i];
		}

		for (int i = 0; i < numActive; ++i)
			processActive(out, gActive[i], posY);

		putRow(out, gJob.outEA + (uint64_t)oy * gJob.outPitchBytes, (uint32_t)outW, TAG_OUT0 + bufferIndex);
	}
}


// ============================================================
// SOFT (Sharp Bilinear) kernel
// Equivalent to the Cg "upscaler_soft" fragment shader.
// Works per output row; thread i takes output rows i, i+numThreads, ...
// No pass-0 info needed: only gJob.gameEA is used.
// ============================================================

// Precomputed horizontal tables for Soft mode (1920 entries max)
struct SoftBlendEntry
{
    uint16_t ox;
    uint16_t sx0;
    uint16_t sx1;
    uint16_t w;
    uint16_t invW;
    uint16_t pad;
};

#define SOFT_MAX_BLENDS 640

static SoftBlendEntry gSoftBlends[SOFT_MAX_BLENDS] __attribute__((aligned(16)));
static int            gSoftNumBlends = 0;

static uint16_t gSoftMapSx[XBRZ_SPU_MAX_OUT_W] __attribute__((aligned(16)));

// Reuse gGame rows from xBRZ to save 3.5 KB of SPU Local Store:
static uint32_t* const gSoftRow0 = gGame[0];
static uint32_t* const gSoftRow1 = gGame[1];

// Pre-separated channels for vertical row interpolation:
static uint32_t gSoftInterpRB[XBRZ_SPU_MAX_SRC_W]  __attribute__((aligned(128)));
static uint32_t gSoftInterpG[XBRZ_SPU_MAX_SRC_W]   __attribute__((aligned(128)));
static uint32_t gSoftInterpRow[XBRZ_SPU_MAX_SRC_W] __attribute__((aligned(128)));

static uint32_t gSoftLastSrcW = 0;
static uint32_t gSoftLastOutW = 0;
static float    gSoftLastPixFactor = 0.0f;

// Ultra-fast horizontal blend using pre-separated channels (0 shifts/masks on inputs!)
static inline uint32_t __attribute__((always_inline)) lerpPixelSeparated(
    uint32_t rb0, uint32_t rb1, uint32_t g0, uint32_t g1, uint32_t t, uint32_t invT)
{
    const uint32_t rb = ((rb0 * invT + rb1 * t + 0x00800080u) >> 8) & 0x00ff00ffu;
    const uint32_t g  = ((g0  * invT + g1  * t + 128u) & 0xff00u);
    return 0xff000000u | rb | g;
}

static void precomputeSoftX()
{
    const int   srcW      = (int)gJob.srcW;
    const int   outW      = (int)gJob.outW;
    const float pixFactor = gJob.pixelFactor;

    if ((uint32_t)srcW == gSoftLastSrcW && (uint32_t)outW == gSoftLastOutW && pixFactor == gSoftLastPixFactor)
        return;

    gSoftLastSrcW = (uint32_t)srcW;
    gSoftLastOutW = (uint32_t)outW;
    gSoftLastPixFactor = pixFactor;

    const float invScaleX = (float)srcW / (float)outW;

    gSoftNumBlends = 0;

    for (int ox = 0; ox < outW; ++ox)
    {
        const float x     = ((float)ox + 0.5f) * invScaleX;
        const float ix    = spuFloor(x + 0.5f);
        const float fx    = clampf((x - ix) * pixFactor, -0.5f, 0.5f);
        const float uvX   = ix + fx - 0.5f;
        const int   sx0   = clampi((int)spuFloor(uvX), 0, srcW - 1);
        const int   sx1   = clampi(sx0 + 1,            0, srcW - 1);
        const float fracX = uvX - spuFloor(uvX);
        const int   w     = clampi((int)(fracX * 256.0f + 0.5f), 0, 256);

        gSoftMapSx[ox] = (uint16_t)((w == 256) ? sx1 : sx0);

        if (w > 0 && w < 256 && sx0 != sx1 && gSoftNumBlends < SOFT_MAX_BLENDS)
        {
            SoftBlendEntry& b = gSoftBlends[gSoftNumBlends++];
            b.ox   = (uint16_t)ox;
            b.sx0  = (uint16_t)sx0;
            b.sx1  = (uint16_t)sx1;
            b.w    = (uint16_t)w;
            b.invW = (uint16_t)(256 - w);
            b.pad  = 0;
        }
    }
}

static void runSoftMode(uint32_t threadIndex)
{
    const int   srcW      = (int)gJob.srcW;
    const int   srcH      = (int)gJob.srcH;
    const int   outW      = (int)gJob.outW;
    const int   outH      = (int)gJob.outH;
    const float pixFactor = gJob.pixelFactor;
    const float invScaleY = (float)srcH / (float)outH;

    precomputeSoftX();

    const int totalRows = outH;
    const int rowsPerThread = (totalRows + (int)gJob.numThreads - 1) / (int)gJob.numThreads;
    const int startY = (int)threadIndex * rowsPerThread;
    const int endY   = clampi(startY + rowsPerThread, 0, totalRows);

    uint32_t* curRow0 = gSoftRow0;
    uint32_t* curRow1 = gSoftRow1;
    int lastY0 = -999;
    int lastY1 = -999;
    int lastInterpY  = -999;
    int lastWeightY  = -999;
    int bufIdx = 0;

    for (int oy = startY; oy < endY; ++oy)
    {
        const float y    = ((float)oy + 0.5f) * invScaleY;
        const float iy   = spuFloor(y + 0.5f);
        const float fy   = clampf((y - iy) * pixFactor, -0.5f, 0.5f);
        const float uvY  = iy + fy - 0.5f;
        const int   sy0  = clampi((int)spuFloor(uvY), 0, srcH - 1);
        const int   sy1  = clampi(sy0 + 1,            0, srcH - 1);
        const float fracY = uvY - spuFloor(uvY);
        const uint32_t weightY = (uint32_t)clampi((int)(fracY * 256.0f + 0.5f), 0, 256);

        // Smart DMA row reuse: if row sy0 is already in curRow1, swap pointers and only fetch sy1
        if (sy0 != lastY0 || sy1 != lastY1)
        {
            if (sy0 == lastY1)
            {
                uint32_t* tmp = curRow0;
                curRow0 = curRow1;
                curRow1 = tmp;
                mfc_get(curRow1, gJob.gameEA + (uint64_t)sy1 * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
                waitTags(1u << TAG_IN);
            }
            else
            {
                mfc_get(curRow0, gJob.gameEA + (uint64_t)sy0 * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
                mfc_get(curRow1, gJob.gameEA + (uint64_t)sy1 * gJob.srcPitchBytes, (uint32_t)srcW * 4, TAG_IN, 0, 0);
                waitTags(1u << TAG_IN);
            }
            lastY0 = sy0;
            lastY1 = sy1;
            lastInterpY = -999; // Force re-interpolating source row
        }

        // Only compute vertical and horizontal blending when vertical state actually changes!
        // Across ~65% of rows, (sy0 == lastInterpY && weightY == lastWeightY), so gBase is ALREADY 100% computed!
        if (sy0 != lastInterpY || (int)weightY != lastWeightY)
        {
            const uint32_t invWy = 256u - weightY;
            for (int sx = 0; sx < srcW; ++sx)
            {
                const uint32_t p0 = curRow0[sx];
                const uint32_t p1 = curRow1[sx];
                const uint32_t rb0 = p0 & 0x00ff00ffu;
                const uint32_t rb1 = p1 & 0x00ff00ffu;
                const uint32_t g0  = (p0 >> 8) & 0xffu;
                const uint32_t g1  = (p1 >> 8) & 0xffu;

                const uint32_t rb = ((rb0 * invWy + rb1 * weightY + 0x00800080u) >> 8) & 0x00ff00ffu;
                const uint32_t g  = (g0 * invWy + g1 * weightY + 128u) >> 8;
                gSoftInterpRB[sx]  = rb;
                gSoftInterpG[sx]   = g;
                gSoftInterpRow[sx] = 0xff000000u | rb | (g << 8);
            }

            // Fill entire base row directly using precomputed source pixel mapping (guarantees 0 gaps!)
            const int numOut4 = (outW & ~3);
            for (int ox = 0; ox < numOut4; ox += 4)
            {
                gBase[ox + 0] = gSoftInterpRow[gSoftMapSx[ox + 0]];
                gBase[ox + 1] = gSoftInterpRow[gSoftMapSx[ox + 1]];
                gBase[ox + 2] = gSoftInterpRow[gSoftMapSx[ox + 2]];
                gBase[ox + 3] = gSoftInterpRow[gSoftMapSx[ox + 3]];
            }
            for (int ox = numOut4; ox < outW; ++ox)
            {
                gBase[ox] = gSoftInterpRow[gSoftMapSx[ox]];
            }

            // Patch only the few boundary pixels where fractional blend is active
            const int numBlends = gSoftNumBlends;
            for (int i = 0; i < numBlends; ++i)
            {
                const SoftBlendEntry& b = gSoftBlends[i];
                gBase[b.ox] = lerpPixelSeparated(
                    gSoftInterpRB[b.sx0], gSoftInterpRB[b.sx1],
                    gSoftInterpG[b.sx0],  gSoftInterpG[b.sx1],
                    (uint32_t)b.w, (uint32_t)b.invW);
            }

            lastInterpY = sy0;
            lastWeightY = (int)weightY;
        }

        uint32_t* outRow = gOut[bufIdx][0];
        const uint32_t outTag = TAG_OUT0 + bufIdx;

        // Wait for previous DMA put on this double-buffer slot
        waitTags(1u << outTag);

        // Blazing-fast 128-bit vector copy (4 pixels per cycle) from gBase to outRow
        vec_uint4* __restrict__ vDst = (vec_uint4*)outRow;
        const vec_uint4* __restrict__ vSrc = (const vec_uint4*)gBase;
        const int numVecs = outW / 4;
        for (int v = 0; v < numVecs; v += 4)
        {
            vDst[v + 0] = vSrc[v + 0];
            vDst[v + 1] = vSrc[v + 1];
            vDst[v + 2] = vSrc[v + 2];
            vDst[v + 3] = vSrc[v + 3];
        }
        for (int ox = numVecs * 4; ox < outW; ++ox)
        {
            outRow[ox] = gBase[ox];
        }

		putRow(outRow, gJob.outEA + (uint64_t)oy * gJob.outPitchBytes, (uint32_t)outW, outTag);
        bufIdx ^= 1;
    }

    waitTags((1u << TAG_OUT0) | (1u << (TAG_OUT0 + 1)));
}
int main(uint64_t arg1, uint64_t arg2, uint64_t arg3, uint64_t arg4)
{
	const uint32_t threadIndex = (uint32_t)arg1;
	(void)arg2; (void)arg3; (void)arg4;

	for (;;)
	{
		// Wait for the address of a job (0 = quit)
		const uint32_t jobEA = spu_readch(SPU_RdInMbox);
		if (jobEA == 0)
			break;

		mfc_get(&gJob, (uint64_t)jobEA, sizeof(gJob), TAG_MISC, 0, 0);
		waitTags(1u << TAG_MISC);

		if (gJob.shaderMode == SPU_SHADER_SOFT)
		{
			runSoftMode(threadIndex);
		}
		else
		{
			// Which output columns belong to which game pixel, and their horizontal coordinates
			const int srcW = (int)gJob.srcW;
			const int outW = (int)gJob.outW;
			const float scaleX = (float)outW / (float)srcW;
			const float invScaleX = (float)srcW / (float)outW;
			const vec_float4 lane = (vec_float4){ 0.0f, 1.0f, 2.0f, 3.0f };
			const vec_float4 vInvScaleX = spu_splats(invScaleX);

			gRunStart[0] = 0;
			for (int px = 1; px < srcW; ++px)
			{
				int v = clampi(ceilToInt((float)px * scaleX - 0.5f), 0, outW);
				if (v < (int)gRunStart[px - 1])
					v = (int)gRunStart[px - 1];
				gRunStart[px] = (uint16_t)v;
			}
			gRunStart[srcW] = (uint16_t)outW;

			for (int px = 0; px < srcW; ++px)
			{
				const int xs = (int)gRunStart[px];
				const int xe = (int)gRunStart[px + 1];
				const float base = ((float)xs + 0.5f) * invScaleX - (float)px - 0.5f;
				gPosX03[px] = spu_madd(lane, vInvScaleX, spu_splats(base));
				gPosX4[px] = spu_splats(base + 4.0f * invScaleX);
				gXs[px] = (uint16_t)xs;
				gHas5[px] = (uint8_t)(xe > xs + 4);
			}

			int counter = 0;
			for (uint32_t py = threadIndex; py < gJob.srcH; py += gJob.numThreads)
			{
				processSourceRow((int)py, counter & 1);
				++counter;
			}
		}

		// Everything written? Then tell the PPU
		waitTags((1u << TAG_OUT0) | (1u << (TAG_OUT0 + 1)));
		gDone[0] = gJob.frameId;
		mfc_put(gDone, gJob.doneEA + (uint64_t)threadIndex * 128, 16, TAG_MISC, 0, 0);
		waitTags(1u << TAG_MISC);
	}
	return 0;
}