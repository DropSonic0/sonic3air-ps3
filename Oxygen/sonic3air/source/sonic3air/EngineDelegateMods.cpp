#include "sonic3air/pch.h"
#include "sonic3air/EngineDelegateFastCalls.h"

#include <lemon/program/Program.h>
#include <lemon/program/Variable.h>
#include <lemon/runtime/ControlFlow.h>
#include <lemon/runtime/Runtime.h>

#include "oxygen/simulation/EmulatorInterface.h"
#include "oxygen/rendering/parts/RenderParts.h"
#include "oxygen/rendering/parts/SpriteManager.h"

#include <algorithm>

#include <cmath>
#include <cstring>

namespace fastcall
{

	static bool s3air_isOpaqueTile(uint16 tile)
	{
		if ((tile & 0xf000) == 0)
			return false;

		tile &= 0x3ff;
		if (tile >= 0x01 && tile <= 0x80)
			return true;
		if (tile >= 0x87 && tile <= 0xcf)
			return true;
		if (tile >= 0xea && tile <= 0xed)
			return true;
		if (tile >= 0xf2 && tile <= 0xf3)
			return true;
		if (tile >= 0xf8 && tile <= 0xfe)
			return true;
		if (tile >= 0x101 && tile <= 0x10e)
			return true;

		return false;
	}

	void fast_isOpaqueTile(lemon::ControlFlow& flow)
	{
		const uint16 tile = flow.readValueStack<uint16>(-1);
		flow.writeValueStack<bool>(-1, s3air_isOpaqueTile(tile));
	}

	static uint16 s3air_getAtexOfTile(uint16 tile)
	{
		const uint16 tileType = tile & 0x3ff;
		if (tileType >= 0x87 && tileType <= 0x8c)
			return 0x20;
		return 0x30;
	}

	void fast_getAtexOfTile(lemon::ControlFlow& flow)
	{
		const uint16 tile = flow.readValueStack<uint16>(-1);
		flow.writeValueStack<uint16>(-1, s3air_getAtexOfTile(tile));
	}

	static const int16 TABLE_spriteWidth[152] = {
		3584, 512, 128, 278, 384, 499, 142, 478, 478, 34, 48, 42, 581, 184, 546, 237,
		120, 640, 108, 532, 84, 84, 96, 78, 96, 78, 72, 72, 56, 40, 40, 46,
		70, 70, 74, 68, 68, 640, 72, 64, 68, 68, 60, 48, 48, 54, 89, 89,
		76, 76, 60, 52, 52, 88, 88, 92, 76, 76, 80, 132, 124, 2438, 108, 108,
		76, 76, 599, 599, 599, 463, 640, 108, 145, 358, 364, 165, 160, 208, 44, 640,
		567, 640, 640, 382, 640, 1, 16, 640, 640, 91, 640, 1024, 48, 16, 640, 200,
		200, 200, 640, 640, 640, 64, 64, 64, 64, 64, 64, 32, 931, 424, 477, 256,
		128, 128, 254, 128, 256, 256, 128, 256, 256, 431, 1088, 64, 84, 84, 60, 60,
		640, 640, 640, 640, 320, 60, 640, 640, 72, 244, 4, 6, 640, 700, 162, 174,
		512, 440, 1022, 512, 640, 640, 640, 640,
	};
	static const int32 DEFAULT_spriteWidth = 0;

	static const int16 TABLE_spriteHeight[152] = {
		304, 214, 64, 64, 64, 67, 254, 170, 170, 52, 31, 28, 378, 226, 82, 110,
		200, 480, 192, 76, 72, 72, 64, 62, 64, 62, 62, 62, 76, 62, 62, 80,
		62, 64, 62, 78, 78, 480, 68, 88, 92, 74, 90, 80, 80, 84, 121, 121,
		78, 78, 60, 80, 80, 74, 74, 84, 70, 70, 60, 82, 25, 324, 106, 106,
		102, 102, 72, 72, 72, 85, 480, 108, 88, 32, 34, 32, 112, 338, 8, 480,
		307, 480, 480, 460, 480, 1, 512, 480, 480, 53, 480, 16, 80, 16, 480, 56,
		56, 56, 480, 480, 480, 64, 64, 64, 64, 64, 64, 32, 178, 111, 89, 64,
		48, 128, 32, 510, 16, 496, 512, 256, 256, 32, 150, 66, 80, 80, 78, 78,
		480, 480, 480, 480, 240, 160, 480, 480, 202, 173, 4, 5, 480, 525, 152, 152,
		288, 148, 498, 214, 480, 22, 38, 70,
	};
	static const int32 DEFAULT_spriteHeight = 0;

	static const int16 TABLE_spriteOriginX[152] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 118,
		0, 0, 0, 0, 55, 27, 32, 31, 59, 49, 51, 18, 29, 24, 18, 28,
		50, 50, 43, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 44, 44,
		28, 47, 30, 22, 26, 43, 35, 31, 27, 27, 45, 130, 0, 0, 54, 54,
		38, 38, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 47, 34, 35, 25,
		0, 320, 320, 320, 0, 0, 0, 320, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0,
	};
	static const int32 DEFAULT_spriteOriginX = 0;

	static const int16 TABLE_spriteOriginY[152] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 55,
		0, 0, 0, 0, 28, 28, 25, 24, 25, 24, 22, 22, 31, 25, 23, 42,
		22, 22, 21, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 41, 60, 60,
		29, 29, 30, 31, 31, 27, 26, 27, 27, 27, 31, 54, 0, 0, 62, 62,
		62, 62, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 33, 41, 41, 38, 38,
		0, 240, 240, 240, 0, 0, 0, 240, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0,
	};
	static const int32 DEFAULT_spriteOriginY = 0;

	static const int16 TABLE_spriteMarginLeft[152] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9,
		0, 0, 0, 0, 0, 0, 0, 31, 32, 4, 32, 0, 0, 0, 0, 19,
		19, 19, 18, 18, 18, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0,
	};
	static const int32 DEFAULT_spriteMarginLeft = 0;

	static const int16 TABLE_spriteMarginRight[152] = {
		3583, 511, 127, 277, 383, 498, 141, 477, 477, 33, 47, 41, 580, 183, 545, 236,
		119, 639, 107, 531, 83, 83, 95, 77, 95, 77, 71, 71, 55, 39, 38, 45,
		69, 69, 73, 67, 67, 639, 71, 63, 67, 67, 59, 47, 47, 53, 88, 88,
		75, 75, 59, 51, 51, 87, 87, 91, 75, 75, 79, 131, 123, 2437, 107, 107,
		75, 75, 598, 598, 598, 462, 639, 107, 144, 357, 363, 164, 159, 207, 43, 639,
		566, 639, 639, 381, 639, 0, 15, 160, 126, 87, 113, 1023, 47, 15, 639, 124,
		108, 110, 623, 623, 623, 63, 63, 63, 63, 63, 63, 31, 930, 423, 476, 255,
		127, 127, 253, 127, 255, 255, 127, 255, 255, 430, 1087, 63, 83, 83, 59, 59,
		639, 639, 639, 639, 319, 59, 639, 639, 71, 243, 3, 5, 639, 699, 161, 173,
		511, 439, 1021, 511, 639, 639, 639, 639,
	};
	static const int32 DEFAULT_spriteMarginRight = 0;

	static const int16 TABLE_spriteMarginTop[152] = {
		134, 0, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 365,
		0, 0, 0, 0, 0, 0, 0, 34, 34, 3, 34, 0, 0, 0, 0, 12,
		12, 12, 54, 54, 54, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0,
	};
	static const int32 DEFAULT_spriteMarginTop = 0;

	static const int16 TABLE_spriteMarginBottom[152] = {
		303, 213, 63, 63, 63, 66, 253, 169, 169, 51, 30, 27, 377, 225, 81, 109,
		199, 479, 191, 75, 71, 71, 63, 61, 63, 61, 61, 61, 75, 61, 61, 79,
		61, 63, 61, 77, 77, 479, 67, 87, 91, 73, 89, 79, 79, 83, 120, 120,
		77, 77, 59, 79, 79, 73, 73, 83, 69, 69, 59, 81, 24, 323, 105, 105,
		101, 101, 71, 71, 71, 84, 479, 107, 87, 31, 33, 31, 111, 337, 7, 471,
		306, 479, 479, 459, 479, 0, 511, 447, 447, 50, 119, 15, 79, 15, 479, 39,
		39, 39, 446, 446, 446, 63, 63, 63, 63, 63, 63, 31, 177, 110, 88, 63,
		47, 127, 31, 509, 15, 495, 511, 255, 255, 31, 149, 65, 79, 79, 77, 77,
		479, 479, 479, 479, 239, 159, 479, 479, 201, 172, 3, 4, 479, 524, 151, 151,
		287, 147, 302, 213, 479, 21, 37, 69,
	};
	static const int32 DEFAULT_spriteMarginBottom = 0;

	static const int16 TABLE_frames[152] = {
		1, 4, 4, 4, 4, 1, 1, 1, 1, 1, 1, 1, 1, 30, 1, 6,
		1, 25, 5, 1, 4, 4, 8, 2, 8, 2, 4, 4, 5, 2, 1, 4,
		1, 1, 1, 2, 2, 17, 4, 7, 1, 1, 1, 1, 1, 1, 6, 6,
		7, 7, 4, 1, 1, 8, 8, 2, 1, 1, 2, 4, 4, 1, 4, 4,
		1, 1, 4, 4, 4, 2, 1, 1, 1, 1, 1, 1, 3, 2, 1, 1,
		1, 1, 3, 1, 3, 1, 1, 3, 2, 1, 2, 1, 1, 1, 1, 1,
		1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 6, 8, 1, 1, 1,
		16, 16, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 8, 8, 1, 1,
		1, 1, 1, 1, 4, 1, 8, 1, 1, 1, 1, 1, 2, 1, 2, 6,
		1, 1, 1, 4, 1, 1, 1, 1,
	};
	static const int32 DEFAULT_frames = 1;

	static const int16 TABLE_fontAdvance0[128] = {
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
	};
	static const int32 DEFAULT_fontAdvance0 = 13;

	static const int16 TABLE_fontAdvance1[128] = {
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
		19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 0,
	};
	static const int32 DEFAULT_fontAdvance1 = 13;

	static bool table_hasEvent0(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 0:
		case 100:
		case 200:
		case 300:
		case 400:
		case 500:
		case 600:
		case 700:
		case 800:
		case 900:
		case 1000:
		case 1100:
		case 1800:
		case 1900:
		case 2000:
		case 2100:
		case 2200:
		case 2300:
		case 2400:
		case 2500:
		case 2600:
		case 2700:
		case 2800:
		case 2900:
		case 3000:
		case 3100:
		case 3200:
		case 3300:
		case 3400:
		case 3500:
		case 3600:
		case 3700:
		case 3800:
		case 3900:
		case 4000:
		case 4100:
		case 4300:
		case 4400:
		case 4500:
		case 4800:
		case 4900:
		case 5000:
		case 5100:
		case 5200:
		case 5300:
		case 5800:
		case 5900:
		case 6000:
		case 6100:
		case 7100:
		case 7200:
		case 7300:
		case 7400:
		case 7500:
		case 7600:
		case 7700:
		case 7800:
		case 7900:
		case 8000:
		case 8100:
		case 8200:
		case 8400:
		case 8500:
		case 8600:
		case 8700:
		case 8800:
		case 8900:
		case 9000:
		case 9200:
		case 9300:
		case 9400:
		case 9500:
		case 9600:
		case 9700:
		case 9800:
		case 10300:
		case 10600:
		case 10700:
		case 10800:
		case 10900:
		case 11100:
		case 11200:
		case 11300:
		case 11400:
		case 11800:
		case 12100:
		case 12200:
		case 12300:
		case 12400:
		case 12500:
		case 12600:
		case 12700:
		case 12800:
		case 12900:
		case 13000:
		case 13400:
		case 13500:
		case 14100:
		case 14200:
		case 14300:
		case 14400:
		case 14500:
		case 14600:
			return true;
		}
		return false;
	}

	static bool table_hasEvent1(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 800:
		case 5500:
		case 6500:
		case 7200:
		case 7900:
		case 9500:
		case 9600:
		case 9900:
		case 10000:
		case 10100:
		case 11500:
		case 11600:
		case 11800:
		case 13600:
		case 14100:
			return true;
		}
		return false;
	}

	static bool table_hasEvent2(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 1:
		case 800:
		case 1000:
		case 1001:
		case 1800:
		case 2200:
		case 2600:
		case 2700:
		case 2800:
		case 2900:
		case 3000:
		case 3100:
		case 3200:
		case 3300:
		case 3400:
		case 3500:
		case 3600:
		case 3700:
		case 3800:
		case 3900:
		case 4000:
		case 4100:
		case 4300:
		case 4400:
		case 4401:
		case 4800:
		case 4801:
		case 4900:
		case 5000:
		case 5300:
		case 5301:
		case 5400:
		case 7100:
		case 7101:
		case 7200:
		case 7201:
		case 7300:
		case 7400:
		case 7401:
		case 7700:
		case 7800:
		case 7900:
		case 8200:
		case 8400:
		case 8500:
		case 8501:
		case 8502:
		case 8503:
		case 8504:
		case 8505:
		case 8700:
		case 8701:
		case 8800:
		case 9000:
		case 9300:
		case 9700:
		case 10300:
		case 10301:
		case 10600:
		case 10601:
		case 10700:
		case 10800:
		case 10900:
		case 11100:
		case 11101:
		case 11300:
		case 11301:
		case 11302:
		case 11303:
		case 11304:
		case 11305:
		case 11700:
		case 11900:
		case 12000:
		case 12101:
		case 12102:
		case 13100:
		case 13400:
		case 13401:
		case 13700:
		case 14100:
		case 14500:
		case 14501:
		case 14600:
		case 14601:
		case 14602:
		case 14603:
		case 14604:
		case 14605:
		case 14606:
		case 14607:
		case 14608:
		case 14609:
			return true;
		}
		return false;
	}

	static bool table_hasEvent3(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 0:
		case 1:
		case 100:
		case 200:
		case 300:
		case 400:
		case 500:
		case 600:
		case 700:
		case 2100:
		case 4400:
		case 13200:
		case 13800:
		case 14200:
		case 14300:
		case 14400:
		case 14500:
			return true;
		}
		return false;
	}

	static bool table_hasEvent4(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 15:
		case 16:
		case 17:
		case 54:
		case 104:
		case 122:
		case 123:
		case 125:
		case 126:
		case 127:
		case 128:
		case 800:
		case 5400:
		case 5500:
		case 6500:
		case 6600:
		case 7900:
		case 8300:
		case 8600:
		case 9500:
		case 9600:
		case 9900:
		case 10000:
		case 10100:
		case 10200:
		case 11500:
		case 11600:
		case 11700:
		case 11800:
		case 11900:
		case 12000:
		case 13100:
		case 13600:
		case 13700:
		case 15200:
			return true;
		}
		return false;
	}

	static bool table_hasEvent5(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 37:
		case 39:
			return true;
		}
		return false;
	}

	static bool table_hasEvent6(int32 object, int32 subtype)
	{
		(void)object; (void)subtype;
		return false;
	}

	static bool table_hasEvent7(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 2105:
		case 2205:
		case 4407:
		case 7507:
		case 7607:
		case 7707:
		case 7807:
		case 8207:
		case 8907:
			return true;
		}
		return false;
	}

	static bool table_hasEvent8(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 100:
		case 200:
		case 500:
		case 964:
		case 1300:
		case 1400:
		case 1800:
		case 1900:
		case 2000:
		case 2100:
		case 2200:
		case 2300:
		case 2400:
		case 2500:
		case 5300:
		case 8100:
		case 8400:
		case 11100:
		case 11300:
		case 12200:
		case 12300:
		case 12400:
		case 12500:
		case 12600:
		case 12700:
		case 12800:
		case 12900:
		case 13000:
		case 13200:
		case 13800:
		case 14000:
		case 14100:
		case 14200:
		case 14300:
		case 14400:
		case 14500:
		case 14600:
		case 15000:
		case 15100:
			return true;
		}
		return false;
	}

	static bool table_hasEvent9(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 32:
		case 1013:
			return true;
		}
		return false;
	}

	static bool table_hasEvent10(int32 object, int32 subtype)
	{
		switch (object * 100 + subtype)
		{
		case 37:
		case 39:
			return true;
		}
		return false;
	}

	static const uint32 ACTOR_BASE = 0x820000;
	static const uint32 ACTOR_END = 0x880000;
	static const uint32 ACTOR_STRIDE = 512;

	static inline double readDouble(lemon::ControlFlow& flow, int offset)
	{
		const uint64 bits = flow.readValueStack<uint64>(offset);
		double value;
		memcpy(&value, &bits, sizeof(value));
		return value;
	}

	static inline void writeDouble(lemon::ControlFlow& flow, int offset, double value)
	{
		uint64 bits;
		memcpy(&bits, &value, sizeof(bits));
		flow.writeValueStack<uint64>(offset, bits);
	}

	static inline int64 actorRaw(EmulatorInterface& emu, uint32 actor, uint32 field)
	{
		return (int64)emu.readMemory64(actor + field * 8);
	}

	static inline double actorGet(EmulatorInterface& emu, uint32 actor, uint32 field)
	{
		return (double)actorRaw(emu, actor, field) * (1.0 / 65536.0);
	}

	static void fast_exeGet(lemon::ControlFlow& flow)
	{
		const uint32 field = (uint32)flow.readValueStack<int32>(-1);
		const uint32 self = flow.readValueStack<uint32>(-2);
		writeDouble(flow, -2, actorGet(EmulatorInterface::instance(), self, field));
		flow.moveValueStack(-1);
	}

	static void fast_exeSet(lemon::ControlFlow& flow)
	{
		const double value = readDouble(flow, -1);
		const uint32 field = (uint32)flow.readValueStack<int32>(-2);
		const uint32 self = flow.readValueStack<uint32>(-3);
		if (self >= ACTOR_BASE && self < ACTOR_END)
		{
			const int64 raw = (int64)std::floor(value * 65536.0 + 0.5);
			EmulatorInterface::instance().writeMemory64(self + field * 8, (uint64)raw);
		}
		flow.moveValueStack(-3);
	}

	static inline int32 lookup_spriteWidth(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteWidth) / sizeof(TABLE_spriteWidth[0]));
		return (index >= 0 && index < size) ? TABLE_spriteWidth[index] : DEFAULT_spriteWidth;
	}

	static void fast_spriteWidth(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteWidth(index));
	}

	static inline int32 lookup_spriteHeight(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteHeight) / sizeof(TABLE_spriteHeight[0]));
		return (index >= 0 && index < size) ? TABLE_spriteHeight[index] : DEFAULT_spriteHeight;
	}

	static void fast_spriteHeight(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteHeight(index));
	}

	static inline int32 lookup_spriteOriginX(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteOriginX) / sizeof(TABLE_spriteOriginX[0]));
		return (index >= 0 && index < size) ? TABLE_spriteOriginX[index] : DEFAULT_spriteOriginX;
	}

	static void fast_spriteOriginX(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteOriginX(index));
	}

	static inline int32 lookup_spriteOriginY(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteOriginY) / sizeof(TABLE_spriteOriginY[0]));
		return (index >= 0 && index < size) ? TABLE_spriteOriginY[index] : DEFAULT_spriteOriginY;
	}

	static void fast_spriteOriginY(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteOriginY(index));
	}

	static inline int32 lookup_spriteMarginLeft(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteMarginLeft) / sizeof(TABLE_spriteMarginLeft[0]));
		return (index >= 0 && index < size) ? TABLE_spriteMarginLeft[index] : DEFAULT_spriteMarginLeft;
	}

	static void fast_spriteMarginLeft(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteMarginLeft(index));
	}

	static inline int32 lookup_spriteMarginRight(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteMarginRight) / sizeof(TABLE_spriteMarginRight[0]));
		return (index >= 0 && index < size) ? TABLE_spriteMarginRight[index] : DEFAULT_spriteMarginRight;
	}

	static void fast_spriteMarginRight(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteMarginRight(index));
	}

	static inline int32 lookup_spriteMarginTop(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteMarginTop) / sizeof(TABLE_spriteMarginTop[0]));
		return (index >= 0 && index < size) ? TABLE_spriteMarginTop[index] : DEFAULT_spriteMarginTop;
	}

	static void fast_spriteMarginTop(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteMarginTop(index));
	}

	static inline int32 lookup_spriteMarginBottom(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_spriteMarginBottom) / sizeof(TABLE_spriteMarginBottom[0]));
		return (index >= 0 && index < size) ? TABLE_spriteMarginBottom[index] : DEFAULT_spriteMarginBottom;
	}

	static void fast_spriteMarginBottom(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_spriteMarginBottom(index));
	}

	static inline int32 lookup_frames(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_frames) / sizeof(TABLE_frames[0]));
		return (index >= 0 && index < size) ? TABLE_frames[index] : DEFAULT_frames;
	}

	static void fast_frames(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<int32>(-1);
		flow.writeValueStack<int32>(-1, lookup_frames(index));
	}

	static inline int32 lookup_fontAdvance0(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_fontAdvance0) / sizeof(TABLE_fontAdvance0[0]));
		return (index >= 0 && index < size) ? TABLE_fontAdvance0[index] : DEFAULT_fontAdvance0;
	}

	static void fast_fontAdvance0(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<uint8>(-1);
		flow.writeValueStack<int32>(-1, lookup_fontAdvance0(index));
	}

	static inline int32 lookup_fontAdvance1(int32 index)
	{
		const int32 size = (int32)(sizeof(TABLE_fontAdvance1) / sizeof(TABLE_fontAdvance1[0]));
		return (index >= 0 && index < size) ? TABLE_fontAdvance1[index] : DEFAULT_fontAdvance1;
	}

	static void fast_fontAdvance1(lemon::ControlFlow& flow)
	{
		const int32 index = (int32)flow.readValueStack<uint8>(-1);
		flow.writeValueStack<int32>(-1, lookup_fontAdvance1(index));
	}

	static void fast_hasEvent0(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent0(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent1(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent1(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent2(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent2(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent3(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent3(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent4(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent4(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent5(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent5(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent6(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent6(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent7(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent7(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent8(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent8(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent9(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent9(object, subtype));
		flow.moveValueStack(-1);
	}

	static void fast_hasEvent10(lemon::ControlFlow& flow)
	{
		const int32 subtype = flow.readValueStack<int32>(-1);
		const int32 object = flow.readValueStack<int32>(-2);
		flow.writeValueStack<bool>(-2, table_hasEvent10(object, subtype));
		flow.moveValueStack(-1);
	}

	struct ActorBox
	{
		double left, right, top, bottom;
	};

	static bool getActorBox(EmulatorInterface& emu, uint32 actor, ActorBox& box)
	{
		const int32 sprite = (int32)std::floor(actorGet(emu, actor, 4));
		if (sprite < 0)
			return false;
		const double scaleX = actorGet(emu, actor, 13);
		const double scaleY = actorGet(emu, actor, 14);
		const double x = actorGet(emu, actor, 2) - (double)lookup_spriteOriginX(sprite) * scaleX;
		const double y = actorGet(emu, actor, 3) - (double)lookup_spriteOriginY(sprite) * scaleY;
		box.left = x + (double)lookup_spriteMarginLeft(sprite) * scaleX;
		box.right = x + (double)(lookup_spriteMarginRight(sprite) + 1) * scaleX;
		box.top = y + (double)lookup_spriteMarginTop(sprite) * scaleY;
		box.bottom = y + (double)(lookup_spriteMarginBottom(sprite) + 1) * scaleY;
		return true;
	}

	static void fast_exeOverlap(lemon::ControlFlow& flow)
	{
		const uint32 second = flow.readValueStack<uint32>(-1);
		const uint32 first = flow.readValueStack<uint32>(-2);
		EmulatorInterface& emu = EmulatorInterface::instance();
		ActorBox a;
		ActorBox b;
		const bool result = getActorBox(emu, first, a) && getActorBox(emu, second, b)
			&& a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
		flow.writeValueStack<bool>(-2, result);
		flow.moveValueStack(-1);
	}

	static bool readExeLimit(lemon::ControlFlow& flow, uint32& outLimit)
	{
		using namespace lemon;
		static const uint64 nameHash = FlyweightString("exeLimit").getHash();
		Runtime& runtime = flow.getRuntime();
		Variable* variable = runtime.getProgram().getGlobalVariableByName(nameHash);
		if (nullptr == variable || !variable->isA<GlobalVariable>())
			return false;
		const int64* value = runtime.accessGlobalVariableValueTyped(variable->as<GlobalVariable>(), 4);
		if (nullptr == value)
			return false;
		outLimit = *reinterpret_cast<const uint32*>(value);
		return (outLimit >= ACTOR_BASE && outLimit <= ACTOR_END);
	}

	static void fast_exeFind(lemon::ControlFlow& flow)
	{
		const double object = readDouble(flow, -1);
		uint32 result = 0x81f000;
		uint32 limit = 0;
		if (readExeLimit(flow, limit))
		{
			EmulatorInterface& emu = EmulatorInterface::instance();
			for (uint32 actor = ACTOR_BASE; actor < limit; actor += ACTOR_STRIDE)
			{
				if (actorGet(emu, actor, 0) == 1.0 && actorGet(emu, actor, 1) == object)
				{
					result = actor;
					break;
				}
			}
		}
		flow.writeValueStack<uint32>(-1, result);
	}

	static const int32 COLLISION_OBJECTS[] = { 8, 54, 55, 65, 66, 79, 83, 86, 95, 96, 99, 100, 101, 102, 115, 116, 117, 118, 119, 120, 131, 136, 137, 152 };

	static bool isCollisionObject(double object)
	{
		for (size_t i = 0; i < sizeof(COLLISION_OBJECTS) / sizeof(COLLISION_OBJECTS[0]); ++i)
		{
			if (object == (double)COLLISION_OBJECTS[i])
				return true;
		}
		return false;
	}

	static bool hasAnyCollision(uint32 limit)
	{
		EmulatorInterface& emu = EmulatorInterface::instance();
		ActorBox players[8];
		uint32 numPlayers = 0;
		for (uint32 actor = ACTOR_BASE; actor < limit; actor += ACTOR_STRIDE)
		{
			if (actorGet(emu, actor, 0) != 1.0 || actorGet(emu, actor, 1) != 0.0)
				continue;
			if (numPlayers == 8)
				return true;
			if (getActorBox(emu, actor, players[numPlayers]))
				++numPlayers;
		}
		if (numPlayers == 0)
			return false;

		for (uint32 actor = ACTOR_BASE; actor < limit; actor += ACTOR_STRIDE)
		{
			if (actorGet(emu, actor, 0) != 1.0 || !isCollisionObject(actorGet(emu, actor, 1)))
				continue;
			ActorBox a;
			if (!getActorBox(emu, actor, a))
				continue;
			for (uint32 i = 0; i < numPlayers; ++i)
			{
				const ActorBox& b = players[i];
				if (a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top)
					return true;
			}
		}
		return false;
	}

	static void fast_exeCollisions(lemon::ControlFlow& flow)
	{
		uint32 limit = 0;
		const bool runScript = !readExeLimit(flow, limit) || hasAnyCollision(limit);
		flow.mFastCallStatus = runScript ? lemon::ControlFlow::FASTCALL_RUN_SCRIPT : lemon::ControlFlow::FASTCALL_HANDLED_NO_CACHE;
	}


	static bool programHasFunction(const lemon::Program& program, const char* name)
	{
		using namespace lemon;
		return !program.getFunctionsByName(FlyweightString(name).getHash()).empty();
	}

	static bool isTargetExeMod(const lemon::Program& program)
	{
		return programHasFunction(program, "Scene.timeline_tailsHill_0")
			&& programHasFunction(program, "Scene.timeline_tailsHill_1")
			&& programHasFunction(program, "EXE.spriteKey151")
			&& !programHasFunction(program, "EXE.spriteKey152");
	}

	static bool allowExeFastCall(lemon::ControlFlow& flow)
	{
		if (flow.mFastCallStatus != lemon::ControlFlow::FASTCALL_RESOLVING)
			return true;
		if (isTargetExeMod(flow.getRuntime().getProgram()))
			return true;
		flow.mFastCallStatus = lemon::ControlFlow::FASTCALL_USE_SCRIPT;
		return false;
	}

#define EXE_MOD_ONLY(func) \
	static void func##_mod(lemon::ControlFlow& flow) \
	{ \
	if (allowExeFastCall(flow)) \
	func(flow); \
	}

	EXE_MOD_ONLY(fast_exeGet)
		EXE_MOD_ONLY(fast_exeSet)
		EXE_MOD_ONLY(fast_exeOverlap)
		EXE_MOD_ONLY(fast_exeFind)
		EXE_MOD_ONLY(fast_exeCollisions)
		EXE_MOD_ONLY(fast_spriteWidth)
		EXE_MOD_ONLY(fast_spriteHeight)
		EXE_MOD_ONLY(fast_spriteOriginX)
		EXE_MOD_ONLY(fast_spriteOriginY)
		EXE_MOD_ONLY(fast_spriteMarginLeft)
		EXE_MOD_ONLY(fast_spriteMarginRight)
		EXE_MOD_ONLY(fast_spriteMarginTop)
		EXE_MOD_ONLY(fast_spriteMarginBottom)
		EXE_MOD_ONLY(fast_frames)
		EXE_MOD_ONLY(fast_fontAdvance0)
		EXE_MOD_ONLY(fast_fontAdvance1)
		EXE_MOD_ONLY(fast_hasEvent0)
		EXE_MOD_ONLY(fast_hasEvent1)
		EXE_MOD_ONLY(fast_hasEvent2)
		EXE_MOD_ONLY(fast_hasEvent3)
		EXE_MOD_ONLY(fast_hasEvent4)
		EXE_MOD_ONLY(fast_hasEvent5)
		EXE_MOD_ONLY(fast_hasEvent6)
		EXE_MOD_ONLY(fast_hasEvent7)
		EXE_MOD_ONLY(fast_hasEvent8)
		EXE_MOD_ONLY(fast_hasEvent9)
		EXE_MOD_ONLY(fast_hasEvent10)

#undef EXE_MOD_ONLY


		static bool isWindEffectsMod(const lemon::Program& program)
	{
			return programHasFunction(program, "Additional_Effect.Wind_Streak")
				&& programHasFunction(program, "Additional_Effect.Moon_Facility_Speed_Line")
				&& programHasFunction(program, "TAMESHI_SMOKE.BaseUpdate");
		}

	static bool readGlobalU16(lemon::Runtime& runtime, uint64 nameHash, uint16& outValue)
	{
		using namespace lemon;
		Variable* variable = runtime.getProgram().getGlobalVariableByName(nameHash);
		if (nullptr == variable || !variable->isA<GlobalVariable>())
			return false;
		const int64* value = runtime.accessGlobalVariableValueTyped(variable->as<GlobalVariable>(), 2);
		if (nullptr == value)
			return false;
		outValue = *reinterpret_cast<const uint16*>(value);
		return true;
	}

	static inline int32 roundToInt(double value)
	{
		return (int32)((value >= 0.0) ? std::floor(value + 0.5) : std::ceil(value - 0.5));
	}

	static inline int32 windWave(uint16 phase)
	{
		return roundToInt(16.0 * std::sin((double)phase * 0.01));
	}

	static void fast_windStreak(lemon::ControlFlow& flow)
	{
		using namespace lemon;

		const bool external = (flow.mFastCallStatus == ControlFlow::FASTCALL_EXTERNAL);
		flow.mFastCallStatus = ControlFlow::FASTCALL_RUN_SCRIPT;

		Runtime& runtime = flow.getRuntime();
		if (!external || !isWindEffectsMod(runtime.getProgram()))
			return;

		static const uint64 allowedHash = FlyweightString("wind_allowed_or_not").getHash();
		uint16 allowed = 0;
		if (!readGlobalU16(runtime, allowedHash, allowed) || allowed == 0)
			return;

		EmulatorInterface& emu = EmulatorInterface::instance();
		const uint32 obj = emu.getRegister(8);
		const uint8 subtype = emu.readMemory8(obj + 0x2c);
		if (subtype >= 4)
			return;

		const bool vertical = (subtype == 3);
		uint16 posX = emu.readMemory16(obj + 0x10);
		uint16 posY = emu.readMemory16(obj + 0x14);

		if (!vertical && posX < emu.readMemory16(0xffffee78))
			return;
		if (vertical && posY < emu.readMemory16(0xffffee7c))
			return;

		const uint16 timer = (uint16)(emu.readMemory16(obj + 0x32) + 1);
		const uint16 speed = emu.readMemory8(obj + 0x26);
		const uint16 base = emu.readMemory16(obj + 0x42);
		const uint16 height = emu.readMemory16(obj + 0x3e);
		emu.writeMemory16(obj + 0x32, timer);

		if (!vertical)
		{
			posY = (uint16)(base + windWave((uint16)(timer - posX)));
			emu.writeMemory16(obj + 0x14, posY);
			posX = (uint16)(posX - speed);
			emu.writeMemory16(obj + 0x10, posX);
		}
		else
		{
			posX = (uint16)(base + windWave((uint16)(timer - posY)));
			emu.writeMemory16(obj + 0x10, posX);
			posY = (uint16)(posY - speed);
			emu.writeMemory16(obj + 0x14, posY);
		}

		const uint32 rgb = (subtype == 1) ? 0x6868b000 : 0xfcfcfc00;
		const Color colorFrom = Color::fromRGBA32(rgb | 0xff);
		const Color colorTo = Color::fromRGBA32(rgb);
		const uint16 renderQueue = (subtype == 2) ? 0xffff : 0xdfff;
		const uint16 thickness = (uint16)(1 + height * 2);
		SpriteManager& spriteManager = RenderParts::instance().getSpriteManager();

		for (uint16 i = 0; i < 196; ++i)
		{
			const int32 distance = (i < 98) ? (98 - i) : (i - 98);
			const float factor = (float)std::min(std::max((double)distance * 0.005, 0.0), 1.0);
			const Color color = Color::fromRGBA32(Color::interpolateColor(colorFrom, colorTo, factor).getRGBA32());

			if (!vertical)
			{
				const uint16 x = (uint16)(posX - i);
				const int32 y = base + windWave((uint16)(timer - x)) - height;
				spriteManager.addRectangle(Recti(x, y, 1, thickness), color, renderQueue, SpacesManager::Space::WORLD, false);
			}
			else
			{
				const uint16 y = (uint16)(posY - i);
				const int32 x = base + windWave((uint16)(timer - y)) - height;
				spriteManager.addRectangle(Recti(x, y, thickness, 1), color, renderQueue, SpacesManager::Space::WORLD, false);
			}
		}

		runtime.returnFromFunction();
		runtime.callFunctionByName("DrawObject");
	}

	static void registerExternalFastCall(lemon::Program& program, const char* name, void(*func)(lemon::ControlFlow&))
	{
		using namespace lemon;
		program.registerFastCall(name, 0, func);
		std::vector<uint64>& names = ControlFlow::externalFastCalls();
		const uint64 hash = FlyweightString(name).getHash();
		if (std::find(names.begin(), names.end(), hash) == names.end())
			names.push_back(hash);
	}

	void registerModsFastCalls(lemon::Program& program)
	{
		program.registerFastCall("lelSPZ.isOpaqueTile", 1, &fast_isOpaqueTile);
		program.registerFastCall("lelSPZ.getAtexOfTile", 1, &fast_getAtexOfTile);

		program.registerFastCall("EXE.get", 2, &fast_exeGet_mod);
		program.registerFastCall("EXE.set", 3, &fast_exeSet_mod);
		program.registerFastCall("EXE.overlap", 2, &fast_exeOverlap_mod);
		program.registerFastCall("EXE.find", 1, &fast_exeFind_mod);
		program.registerFastCall("EXE.collisions", 0, &fast_exeCollisions_mod);

		registerExternalFastCall(program, "Additional_Effect.Wind_Streak", &fast_windStreak);

		program.registerFastCall("EXE.spriteWidth", 1, &fast_spriteWidth_mod);
		program.registerFastCall("EXE.spriteHeight", 1, &fast_spriteHeight_mod);
		program.registerFastCall("EXE.spriteOriginX", 1, &fast_spriteOriginX_mod);
		program.registerFastCall("EXE.spriteOriginY", 1, &fast_spriteOriginY_mod);
		program.registerFastCall("EXE.spriteMarginLeft", 1, &fast_spriteMarginLeft_mod);
		program.registerFastCall("EXE.spriteMarginRight", 1, &fast_spriteMarginRight_mod);
		program.registerFastCall("EXE.spriteMarginTop", 1, &fast_spriteMarginTop_mod);
		program.registerFastCall("EXE.spriteMarginBottom", 1, &fast_spriteMarginBottom_mod);
		program.registerFastCall("EXE.frames", 1, &fast_frames_mod);
		program.registerFastCall("EXE.fontAdvance0", 1, &fast_fontAdvance0_mod);
		program.registerFastCall("EXE.fontAdvance1", 1, &fast_fontAdvance1_mod);

		program.registerFastCall("EXE.hasEvent0", 2, &fast_hasEvent0_mod);
		program.registerFastCall("EXE.hasEvent1", 2, &fast_hasEvent1_mod);
		program.registerFastCall("EXE.hasEvent2", 2, &fast_hasEvent2_mod);
		program.registerFastCall("EXE.hasEvent3", 2, &fast_hasEvent3_mod);
		program.registerFastCall("EXE.hasEvent4", 2, &fast_hasEvent4_mod);
		program.registerFastCall("EXE.hasEvent5", 2, &fast_hasEvent5_mod);
		program.registerFastCall("EXE.hasEvent6", 2, &fast_hasEvent6_mod);
		program.registerFastCall("EXE.hasEvent7", 2, &fast_hasEvent7_mod);
		program.registerFastCall("EXE.hasEvent8", 2, &fast_hasEvent8_mod);
		program.registerFastCall("EXE.hasEvent9", 2, &fast_hasEvent9_mod);
		program.registerFastCall("EXE.hasEvent10", 2, &fast_hasEvent10_mod);
	}
}
