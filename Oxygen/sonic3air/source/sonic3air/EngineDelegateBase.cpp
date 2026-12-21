#include "sonic3air/pch.h"
#include "sonic3air/EngineDelegateFastCalls.h"
#include "sonic3air/Game.h"
#include "sonic3air/data/SharedDatabase.h"

#include "oxygen/rendering/parts/RenderParts.h"
#include "oxygen/rendering/parts/palette/PaletteManager.h"
#include "oxygen/simulation/EmulatorInterface.h"
#include "oxygen/rendering/parts/SpriteManager.h"

#include <lemon/program/Program.h>
#include <lemon/runtime/ControlFlow.h>

#include <algorithm>

void oxygen_vdpWriteData32(uint32 value);
void oxygen_enableSecondaryPalette(uint16 line);
uint16 oxygen_getScreenExtend();

namespace fastcall
{

	static inline uint8 s3air_rd8(uint32 address)
	{
		return EmulatorInterface::instance().readMemory8(address);
	}

	static inline uint16 s3air_rd16(uint32 address)
	{
		return EmulatorInterface::instance().readMemory16(address);
	}

	static inline void s3air_setVRAM(uint16 address, uint16 value)
	{
		EmulatorInterface::instance().writeVRam16(address, value);
	}

	static void s3air_fillPlane_DefaultUncropped(uint16 planeBase, uint32 startX, uint32 startY, uint32 width, uint32 height)
	{
		const uint32 minTileX = startX / 16;
		const uint32 maxTileX = (std::min<uint32>)((startX + width + 15) / 16, minTileX + 31);
		const uint32 minTileY = startY / 16;
		const uint32 maxTileY = (std::min<uint32>)((startY + height + 15) / 16, minTileY + 15);

		for (uint32 y = minTileY; y <= maxTileY; ++y)
		{
			const uint32 tileInPlaneY = y & 0x0f;
			const uint32 chunkRow = (y / 8) & 0x1f;
			const uint32 tileRow = y % 8;
			const uint32 chunkRowBase = 0xffff0000 + s3air_rd16(0xffff8008 + chunkRow * 4);

			for (uint32 x = minTileX; x <= maxTileX; ++x)
			{
				const uint32 tileInPlaneX = x & 0x1f;
				const uint16 lineBase0 = (uint16)(planeBase + tileInPlaneX * 4 + (tileInPlaneY * 2) * 0x80);
				const uint16 lineBase1 = (uint16)(planeBase + tileInPlaneX * 4 + (tileInPlaneY * 2 + 1) * 0x80);

				const uint8  chunkType = s3air_rd8(chunkRowBase + (x / 8));
				const uint32 tileColumn = x % 8;

				const uint32 tileAddress = 0xffff0000 + s3air_rd16(0x00f02a + chunkType * 2) + tileRow * 16 + tileColumn * 2;
				const uint16 tile = s3air_rd16(tileAddress);

				const uint32 pat = 0xffff9000 + (tile & 0x03ff) * 8;
				const uint32 mx = (tile & 0x0400) ? 2 : 0;
				const uint32 my = (tile & 0x0800) ? 4 : 0;
				const uint16 xorMask = (uint16)((tile & 0x0c00) << 1);

				s3air_setVRAM((uint16)(lineBase0 + 0), s3air_rd16(pat + mx + my) ^ xorMask);
				s3air_setVRAM((uint16)(lineBase0 + 2), s3air_rd16(pat + 2 - mx + my) ^ xorMask);
				s3air_setVRAM((uint16)(lineBase1 + 0), s3air_rd16(pat + 4 + mx - my) ^ xorMask);
				s3air_setVRAM((uint16)(lineBase1 + 2), s3air_rd16(pat + 6 - mx - my) ^ xorMask);
			}
		}
	}

	void fast_fillPlane_DefaultUncropped(lemon::ControlFlow& flow)
	{
		const uint32 height = flow.readValueStack<uint32>(-1);
		const uint32 width = flow.readValueStack<uint32>(-2);
		const uint32 startY = flow.readValueStack<uint32>(-3);
		const uint32 startX = flow.readValueStack<uint32>(-4);
		const uint16 planeBase = flow.readValueStack<uint16>(-5);
		s3air_fillPlane_DefaultUncropped(planeBase, startX, startY, width, height);
		flow.moveValueStack(-5);
	}

	static inline uint32 s3air_unpackColor(uint16 color)
	{
		if (color & 0x8000)
		{
			const uint32 r = (std::min<uint32>)(((color)       & 0x1f) * 0x09, 0xff);
			const uint32 g = (std::min<uint32>)(((color >> 5)  & 0x1f) * 0x09, 0xff);
			const uint32 b = (std::min<uint32>)(((color >> 10) & 0x1f) * 0x09, 0xff);
			return r | (g << 8) | (b << 16);
		}
		else
		{
			const uint32 r = ((color >> 1) & 0x07) * 0x24;
			const uint32 g = ((color >> 5) & 0x07) * 0x24;
			const uint32 b = ((color >> 9) & 0x07) * 0x24;
			return r | (g << 8) | (b << 16);
		}
	}

	static inline uint16 s3air_packColor(uint32 color)
	{
		const uint16 r = (uint16)((((color)       & 0xff) + 0x12) / 0x24);
		const uint16 g = (uint16)((((color >> 8)  & 0xff) + 0x12) / 0x24);
		const uint16 b = (uint16)((((color >> 16) & 0xff) + 0x12) / 0x24);
		return (r << 1) | (g << 5) | (b << 9);
	}

	static inline uint16 s3air_packColorExt(uint32 color)
	{
		const uint16 r = (uint16)((((color)       & 0xff) + 0x04) / 0x09);
		const uint16 g = (uint16)((((color >> 8)  & 0xff) + 0x04) / 0x09);
		const uint16 b = (uint16)((((color >> 16) & 0xff) + 0x04) / 0x09);
		return r | (g << 5) | (b << 10) | 0x8000;
	}

	static inline uint32 s3air_blendColors_BGR32(uint32 colorA, uint32 colorB, uint16 blendFactor)
	{
		const uint32 invFactor = 0x100 - blendFactor;
		const uint32 r = ( (colorA        & 0xff) * invFactor + ( colorB        & 0xff) * blendFactor + 0x80) >> 8;
		const uint32 g = (((colorA >> 8)  & 0xff) * invFactor + ((colorB >> 8)  & 0xff) * blendFactor + 0x80) >> 8;
		const uint32 b = (((colorA >> 16) & 0xff) * invFactor + ((colorB >> 16) & 0xff) * blendFactor + 0x80) >> 8;
		return r | (g << 8) | (b << 16);
	}

	static inline uint16 s3air_blendColorsPacked(uint16 colorA, uint16 colorB, uint16 blendFactor)
	{
		const uint32 unpackedA = s3air_unpackColor(colorA);
		const uint32 unpackedB = s3air_unpackColor(colorB);
		const uint32 unpackedResult = s3air_blendColors_BGR32(unpackedA, unpackedB, blendFactor);
		return s3air_packColorExt(unpackedResult);
	}

	static inline uint32 s3air_blendColors_RGBA32(uint32 colorA, uint32 colorB, uint16 blendFactor)
	{
		const uint32 invFactor = 0x100 - blendFactor;
		const uint32 r = (((colorA >> 24) & 0xff) * invFactor + ((colorB >> 24) & 0xff) * blendFactor + 0x80) >> 8;
		const uint32 g = (((colorA >> 16) & 0xff) * invFactor + ((colorB >> 16) & 0xff) * blendFactor + 0x80) >> 8;
		const uint32 b = (((colorA >> 8)  & 0xff) * invFactor + ((colorB >> 8)  & 0xff) * blendFactor + 0x80) >> 8;
		const uint32 a = ( (colorA        & 0xff) * invFactor + ( colorB        & 0xff) * blendFactor + 0x80) >> 8;
		return (r << 24) | (g << 16) | (b << 8) | a;
	}

	void fast_blendColorsPacked(lemon::ControlFlow& flow)
	{
		const uint16 blendFactor = flow.readValueStack<uint16>(-1);
		const uint16 colorB      = flow.readValueStack<uint16>(-2);
		const uint16 colorA      = flow.readValueStack<uint16>(-3);
		flow.writeValueStack<uint16>(-3, s3air_blendColorsPacked(colorA, colorB, blendFactor));
		flow.moveValueStack(-2);
	}

	void fast_unpackColor(lemon::ControlFlow& flow)
	{
		const uint16 color = flow.readValueStack<uint16>(-1);
		flow.writeValueStack<uint32>(-1, s3air_unpackColor(color));
	}

	void fast_packColor(lemon::ControlFlow& flow)
	{
		const uint32 color = flow.readValueStack<uint32>(-1);
		flow.writeValueStack<uint16>(-1, s3air_packColor(color));
	}

	void fast_packColorExt(lemon::ControlFlow& flow)
	{
		const uint32 color = flow.readValueStack<uint32>(-1);
		flow.writeValueStack<uint16>(-1, s3air_packColorExt(color));
	}

	void fast_blendColors_BGR32(lemon::ControlFlow& flow)
	{
		const uint16 blendFactor = flow.readValueStack<uint16>(-1);
		const uint32 colorB      = flow.readValueStack<uint32>(-2);
		const uint32 colorA      = flow.readValueStack<uint32>(-3);
		flow.writeValueStack<uint32>(-3, s3air_blendColors_BGR32(colorA, colorB, blendFactor));
		flow.moveValueStack(-2);
	}

	void fast_blendColors(lemon::ControlFlow& flow)
	{
		fast_blendColors_BGR32(flow);
	}

	void fast_blendColors_RGBA32(lemon::ControlFlow& flow)
	{
		const uint16 blendFactor = flow.readValueStack<uint16>(-1);
		const uint32 colorB      = flow.readValueStack<uint32>(-2);
		const uint32 colorA      = flow.readValueStack<uint32>(-3);
		flow.writeValueStack<uint32>(-3, s3air_blendColors_RGBA32(colorA, colorB, blendFactor));
		flow.moveValueStack(-2);
	}

	void fast_setSecondaryPaletteEntryPacked(lemon::ControlFlow& flow)
	{
		const uint16 color = flow.readValueStack<uint16>(-1);
		const uint8 index  = flow.readValueStack<uint8>(-2);
		RenderParts::instance().getPaletteManager().writePaletteEntryPacked(1, index, color);
		flow.moveValueStack(-2);
	}

	void fast_setPaletteEntryPacked(lemon::ControlFlow& flow)
	{
		const uint16 color = flow.readValueStack<uint16>(-1);
		const uint8 index  = flow.readValueStack<uint8>(-2);
		RenderParts::instance().getPaletteManager().writePaletteEntryPacked(0, index, color);
		flow.moveValueStack(-2);
	}


	void fast_checkBoxOverlap(lemon::ControlFlow& flow)
	{
		const int16 size2y = flow.readValueStack<int16>(-1);
		const int16 size2x = flow.readValueStack<int16>(-2);
		const uint32 pos2y = flow.readValueStack<uint32>(-3);
		const uint32 pos2x = flow.readValueStack<uint32>(-4);
		const int16 size1y = flow.readValueStack<int16>(-5);
		const int16 size1x = flow.readValueStack<int16>(-6);
		const uint32 pos1y = flow.readValueStack<uint32>(-7);
		const uint32 pos1x = flow.readValueStack<uint32>(-8);

		const int32 dx = (int32)pos2x - (int32)pos1x;
		const int32 dy = (int32)pos2y - (int32)pos1y;

		const bool result = (dx >= -(int32)size2x && dx <= (int32)size1x && dy >= -(int32)size2y && dy <= (int32)size1y);
		flow.writeValueStack<bool>(-8, result);
		flow.moveValueStack(-7);
	}


	static inline uint32& s3air_regD(int i) { return EmulatorInterface::instance().getRegister((size_t)i); }
	static inline uint32& s3air_regA(int i) { return EmulatorInterface::instance().getRegister((size_t)(8 + i)); }
	static inline void s3air_write32(uint32 address, uint32 value) { EmulatorInterface::instance().writeMemory32(address, value); }
	static inline void s3air_vdpWriteData32(uint32 value) { oxygen_vdpWriteData32(value); }

	static inline void s3air_setLow16(uint32& reg, uint32 value) { reg = (reg & 0xffff0000u) | (value & 0xffffu); }
	static inline uint32 s3air_shr(uint32 value, uint32 shift)    { return (shift >= 32) ? 0 : (value >> shift); }

	struct NemesisState { uint32 D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A3, A4, A5; };

	static inline void s3air_nemesisRefill(NemesisState& s)
	{
		if ((s.D6 & 0xffff) < 9)
		{
			s3air_setLow16(s.D6, (s.D6 & 0xffff) + 8);
			s3air_setLow16(s.D5, ((s.D5 & 0xffff) << 8) + s3air_rd8(s.A0));
			++s.A0;
		}
	}

	static inline void s3air_nemesisGatherData(NemesisState& s)
	{
		s3air_setLow16(s.D7, (s.D6 & 0xffff) - 8);
		s3air_setLow16(s.D1, s3air_shr(s.D5 & 0xffff, s.D7));

		if ((s.D1 & 0xff) >= 0xfc)
		{
			s3air_setLow16(s.D6, (s.D6 & 0xffff) - 6);
			s3air_nemesisRefill(s);

			s3air_setLow16(s.D6, (s.D6 & 0xffff) - 7);
			const uint32 value = s3air_shr(s.D5 & 0xffff, s.D6) & 0xffff;
			s3air_setLow16(s.D0, (value & 0x70) >> 4);
			s3air_setLow16(s.D1, value & 0x0f);

			s3air_nemesisRefill(s);
		}
		else
		{
			const uint32 offset = ((s.D1 & 0xff) * 2) & 0xffff;
			s3air_setLow16(s.D6, (s.D6 & 0xffff) - (uint32)(int32)(int8)s3air_rd8(s.A1 + offset));
			s3air_nemesisRefill(s);

			const uint32 value = s3air_rd8(s.A1 + offset + 1);
			s3air_setLow16(s.D0, (value & 0xf0) >> 4);
			s3air_setLow16(s.D1, value & 0x0f);
		}
	}

	void fast_fn00163c(lemon::ControlFlow& flow)
	{
		NemesisState s;
		s.D0 = s3air_regD(0); s.D1 = s3air_regD(1); s.D2 = s3air_regD(2); s.D3 = s3air_regD(3);
		s.D4 = s3air_regD(4); s.D5 = s3air_regD(5); s.D6 = s3air_regD(6); s.D7 = s3air_regD(7);
		s.A0 = s3air_regA(0); s.A1 = s3air_regA(1); s.A3 = s3air_regA(3); s.A4 = s3air_regA(4); s.A5 = s3air_regA(5);

		int variant;
		if (s.A3 == 0x00167c)
			variant = 0;
		else if (s.A3 == 0x001686 || (s.A3 == 0x00169c && s.A4 == 0xc00004))
			variant = 1;
		else if (s.A3 == 0x00169c)
			variant = 2;
		else
			return;

		if ((int16)(s.D0 & 0xffff) < 0)
			s3air_nemesisGatherData(s);

		while (true)
		{
			const uint16 d3 = (uint16)(s.D3 & 0xffff);
			const uint16 count = (std::min)(d3, (uint16)((s.D0 & 0xffff) + 1));

			for (uint16 i = 0; i < count; ++i)
				s.D4 = (s.D4 << 4) | (s.D1 & 0xff);

			if (count < d3)
			{
				s3air_setLow16(s.D3, d3 - count);
				s3air_setLow16(s.D0, 0xffff);
				s3air_nemesisGatherData(s);
			}
			else
			{
				if (variant == 0)
				{
					s3air_vdpWriteData32(s.D4);
				}
				else if (variant == 1)
				{
					s.D2 ^= s.D4;
					s3air_vdpWriteData32(s.D2);
				}
				else
				{
					s.D2 ^= s.D4;
					s3air_write32(s.A4, s.D2);
					s.A4 += 4;
				}

				s.D4 = 0;
				--s.A5;
				if ((s.A5 & 0xffff) == 0)
				{
					s3air_setLow16(s.D0, (s.D0 & 0xffff) - (d3 - 1));
					s3air_setLow16(s.D3, 0);
					break;
				}

				s3air_setLow16(s.D0, (s.D0 & 0xffff) - d3);
				s.D3 = 8;
			}
		}

		s3air_regD(0) = s.D0; s3air_regD(1) = s.D1; s3air_regD(2) = s.D2; s3air_regD(3) = s.D3;
		s3air_regD(4) = s.D4; s3air_regD(5) = s.D5; s3air_regD(6) = s.D6; s3air_regD(7) = s.D7;
		s3air_regA(0) = s.A0; s3air_regA(4) = s.A4; s3air_regA(5) = s.A5;
	}


	static inline uint32 s3air_rd32(uint32 address)               { return EmulatorInterface::instance().readMemory32(address); }
	static inline void   s3air_write16(uint32 address, uint16 v)  { EmulatorInterface::instance().writeMemory16(address, v); }
	static inline int16  s3air_s16(uint32 reg)                    { return (int16)(reg & 0xffff); }

	void fast_fn239e9c(lemon::ControlFlow& flow)
	{
		uint32 D0 = s3air_regD(0), D1 = s3air_regD(1), D2 = s3air_regD(2), D3 = s3air_regD(3);
		uint32 A1 = s3air_regA(1), A4 = s3air_regA(4), A5 = s3air_regA(5);

		bool flag = false;
		while (true)
		{
			s3air_setLow16(D2, s3air_rd16(A4));
			A4 += 2;

			flag = (s3air_s16(D2) < 0);
			s3air_setLow16(D2, D2 & 0x7fff);

			s3air_setLow16(D0, (D0 & 0xffff) - (D2 & 0xffff));
			if (s3air_s16(D0) < 0)
				break;

			if (flag)
				s3air_setLow16(A5, (A5 & 0xffff) + (D2 & 0xffff) * 2);
			else
				A5 += 2;
		}

		if (flag)
			s3air_setLow16(A5, (A5 & 0xffff) + ((D2 & 0xffff) + (D0 & 0xffff)) * 2);

		s3air_setLow16(D2, (D1 & 0xffff) + (D0 & 0xffff));
		if (s3air_s16(D2) < 0)
			s3air_setLow16(D0, (D1 & 0xffff) + 1);
		else
			s3air_setLow16(D0, (uint32)(-(int32)s3air_s16(D0)));

		s3air_setLow16(D3, (uint32)(-(int32)s3air_s16(D3)));
		D3 = (D3 << 16) + (D3 >> 16);

		s3air_setLow16(D0, (D0 & 0xffff) - 1);
		while (true)
		{
			if (flag)
			{
				while (s3air_s16(D0) >= 0)
				{
					s3air_setLow16(D3, (uint32)(-(int32)(int16)s3air_rd16(A5)));
					A5 += 2;
					s3air_write32(A1, D3);
					A1 += 4;
					s3air_setLow16(D0, (D0 & 0xffff) - 1);
				}
			}
			else
			{
				s3air_setLow16(D3, (uint32)(-(int32)(int16)s3air_rd16(A5)));
				A5 += 2;
				while (s3air_s16(D0) >= 0)
				{
					s3air_write32(A1, D3);
					A1 += 4;
					s3air_setLow16(D0, (D0 & 0xffff) - 1);
				}
			}

			if (s3air_s16(D2) < 0)
				break;

			s3air_setLow16(D0, s3air_rd16(A4));
			A4 += 2;

			flag = (s3air_s16(D0) < 0);
			s3air_setLow16(D0, D0 & 0x7fff);

			s3air_setLow16(D3, D2);
			s3air_setLow16(D2, (D2 & 0xffff) - (D0 & 0xffff));
			if (s3air_s16(D2) >= 0)
				s3air_setLow16(D0, (D0 & 0xffff) - 1);
			else
				s3air_setLow16(D0, D3);
		}

		s3air_regD(0) = D0; s3air_regD(2) = D2; s3air_regD(3) = D3;
		s3air_regA(1) = A1; s3air_regA(4) = A4; s3air_regA(5) = A5;
	}

	void fast_FillPlanePatternsY_partial(lemon::ControlFlow& flow)
	{
		const uint32 D0 = s3air_regD(0);
		uint32 D1 = s3air_regD(1), D2 = s3air_regD(2);
		const uint32 D6 = s3air_regD(6);
		uint32 A0 = s3air_regA(0), A1 = s3air_regA(1), A5 = s3air_regA(5);
		const uint32 A2 = s3air_regA(2), A4 = s3air_regA(4);

		const uint16 rows = (uint16)((D6 & 0xffff) + 1);
		for (uint16 row = 0; row < rows; ++row)
		{
			const uint16 tile = s3air_rd16(A5 + (D2 & 0xffff));
			const uint32 base = A2 + (tile & 0x03ff) * 8;

			uint32 pattern1 = s3air_rd32(base);
			uint32 pattern2 = s3air_rd32(base + 4);

			if (tile & 0x0400)
			{
				pattern1 = ((pattern1 << 16) + (pattern1 >> 16)) ^ 0x08000800;
				pattern2 = ((pattern2 << 16) + (pattern2 >> 16)) ^ 0x08000800;
			}

			if (tile & 0x0800)
			{
				s3air_write32(A0, pattern1 ^ 0x10001000);
				s3air_write32(A1, pattern2 ^ 0x10001000);
			}
			else
			{
				s3air_write32(A0, pattern2);
				s3air_write32(A1, pattern1);
			}

			A0 += 4;
			A1 += 4;

			s3air_setLow16(D2, ((D2 & 0xffff) + 0x02) & 0x0e);
			if ((D2 & 0xffff) == 0)
			{
				s3air_setLow16(D1, (D1 & 0xffff) + 1);

				const uint32 tileInsideChunkY = D0 & 0x70;
				const uint32 chunkAddress = (A4 & 0xffff0000) + (uint16)((A4 & 0xffff) + (D1 & 0xffff));
				const uint8 chunkType = s3air_rd8(chunkAddress);
				A5 = 0xffff0000 + chunkType * 0x80 + tileInsideChunkY;
			}
		}

		s3air_write16(A0, 0);

		s3air_regD(1) = D1; s3air_regD(2) = D2;
		s3air_regA(0) = A0; s3air_regA(1) = A1; s3air_regA(5) = A5;
	}


	static inline uint32 s3air_levelChunkSizeBitmask()
	{
		return s3air_rd16(0xffffeeae);
	}

	static inline uint32 s3air_rotate16(uint32 v) { return (v << 16) | (v >> 16); }

	void fast_fn23ab96(lemon::ControlFlow& flow)
	{
		const uint32 D0 = s3air_regD(0);
		uint32 D1 = s3air_regD(1), D2 = s3air_regD(2), D3 = s3air_regD(3), D4 = s3air_regD(4), D6 = s3air_regD(6);
		uint32 A0 = s3air_regA(0), A1, A4 = s3air_regA(4), A5 = s3air_regA(5), A6 = s3air_regA(6);
		const uint32 A2 = s3air_regA(2), A3 = s3air_regA(3);

		s3air_setLow16(D2, ((uint32)(int32)(s3air_s16(D1) >> 3)) & 0x0e);
		s3air_setLow16(D1, (uint32)(int32)(s3air_s16(D1) >> 7));
		A0 += 4;
		A1 = A0;
		A0 += 0x40;

		s3air_setLow16(D3, (uint32)(int32)(s3air_s16(D0) >> 5) & s3air_levelChunkSizeBitmask());
		A4 = (uint32)(int32)(int16)s3air_rd16(A3 + (uint32)(int32)s3air_s16(D3));

		A5 = 0xffff0000 + ((uint32)s3air_rd8(A4 + (uint32)(int32)s3air_s16(D1)) << 7) + (D0 & 0x70);

		while (s3air_s16(D6) >= 0)
		{
			const uint16 tile = s3air_rd16(A5 + (uint32)(int32)s3air_s16(D2));
			s3air_setLow16(D4, tile);
			s3air_setLow16(D3, (uint32)(tile & 0x03ff) * 8);

			uint32 pattern1 = s3air_rd32(A2 + (uint32)(int32)s3air_s16(D3));
			uint32 pattern2 = s3air_rd32(A2 + (uint32)(int32)s3air_s16(D3) + 4);

			if (tile & 0x0800)
			{
				pattern1 ^= 0x10001000;
				pattern2 ^= 0x10001000;
				const uint32 tmp = pattern2;
				pattern2 = pattern1;
				pattern1 = tmp;
			}

			if (tile & 0x0400)
			{
				pattern1 = s3air_rotate16(pattern1) ^ 0x08000800;
				pattern2 = s3air_rotate16(pattern2) ^ 0x08000800;
			}

			if (s3air_rd8(A6) != 0)
				s3air_write32(A1, pattern1);
			if (s3air_rd8(A6 + 0x10) != 0)
				s3air_write32(A0, pattern2);

			A0 += 4;
			A1 += 4;
			++A6;

			s3air_setLow16(D2, ((D2 & 0xffff) + 2) & 0x0e);
			if ((D2 & 0xffff) == 0)
			{
				s3air_setLow16(D1, (D1 & 0xffff) + 1);

				A5 = 0xffff0000 + ((uint32)s3air_rd8(A4 + (uint32)(int32)s3air_s16(D1)) << 7) + (D0 & 0x70);
			}

			s3air_setLow16(D6, (D6 & 0xffff) - 1);
		}
		s3air_write16(A0, 0);

		s3air_regD(1) = D1; s3air_regD(2) = D2; s3air_regD(3) = D3; s3air_regD(4) = D4; s3air_regD(6) = D6;
		s3air_regA(0) = A0; s3air_regA(1) = A1; s3air_regA(4) = A4; s3air_regA(5) = A5; s3air_regA(6) = A6;
	}


	static inline void s3air_setLow8(uint32& reg, uint32 value) { reg = (reg & 0xffffff00u) | (value & 0xffu); }

	void fast_fn239e74(lemon::ControlFlow& flow)
	{
		const uint32 count = (s3air_regD(1) & 0xffff) + 1;
		const uint32 D6low = s3air_regD(6) & 0xffff;
		uint32 A1 = s3air_regA(1), A6 = s3air_regA(6);

		for (uint32 i = 0; i < count; ++i)
		{
			s3air_write16(A1, (uint16)(s3air_rd16(A6) + D6low));
			A1 += 2;
			A6 += 2;
		}

		s3air_regA(1) = A1; s3air_regA(6) = A6;
	}

	void fast_fn239f18(lemon::ControlFlow& flow)
	{
		uint32 D0 = s3air_regD(0);
		const uint32 D1 = s3air_regD(1);
		uint32 D3 = s3air_regD(3), D4 = s3air_regD(4), D5 = s3air_regD(5), D6 = s3air_regD(6), D7 = s3air_regD(7);
		uint32 A1 = s3air_regA(1), A2 = s3air_regA(2), A4 = s3air_regA(4), A5 = s3air_regA(5), A6 = s3air_regA(6);

		D7 = s3air_rotate16(D7);
		D3 = s3air_rotate16(D3);

		while (true)
		{
			s3air_setLow16(D3, s3air_rd16(A4));
			A4 += 2;
			s3air_setLow8(D7, (s3air_s16(D3) < 0) ? 0xff : 0x00);
			s3air_setLow16(D3, D3 & 0x7fff);
			s3air_setLow16(D0, (D0 & 0xffff) - (D3 & 0xffff));
			if (s3air_s16(D0) < 0)
				break;

			if ((D7 & 0xff) == 0)
				A5 += 2;
			else
				s3air_setLow16(A5, (A5 & 0xffff) + (D3 & 0xffff) * 2);
		}

		if ((D7 & 0xff) != 0)
		{
			s3air_setLow16(D3, ((D3 & 0xffff) + (D0 & 0xffff)) * 2);
			s3air_setLow16(A5, (A5 & 0xffff) + (D3 & 0xffff));
		}

		D3 = s3air_rotate16(D3);
		s3air_setLow16(D0, (uint32)(-(int32)s3air_s16(D0)));
		s3air_setLow16(D4, (D1 & 0xffff) - (D0 & 0xffff));
		if (s3air_s16(D4) < 0)
			s3air_setLow16(D0, D1 & 0xffff);
		else
			s3air_setLow16(D0, (D0 & 0xffff) - 1);

		while (true)
		{
			if ((D7 & 0xff) != 0)
			{
				while (s3air_s16(D0) >= 0)
				{
					D6 = (uint32)s3air_rd16(A2) << 16;
					A2 += 2;
					const uint32 lo = (uint32)s3air_rd16(A6) - (uint32)(int32)(int16)s3air_rd16(A5);
					A6 += 2;
					A5 += 2;
					s3air_setLow16(D6, lo);
					s3air_write32(A1, D6);
					A1 += 4;
					s3air_setLow16(D0, (D0 & 0xffff) - 1);
				}
			}
			else
			{
				s3air_setLow16(D5, (uint32)(-(int32)(int16)s3air_rd16(A5)));
				A5 += 2;
				while (s3air_s16(D0) >= 0)
				{
					D6 = (uint32)s3air_rd16(A2) << 16;
					A2 += 2;
					const uint32 lo = (uint32)s3air_rd16(A6) + (D5 & 0xffff);
					A6 += 2;
					s3air_setLow16(D6, lo);
					s3air_write32(A1, D6);
					A1 += 4;
					s3air_setLow16(D0, (D0 & 0xffff) - 1);
				}
			}

			if (s3air_s16(D4) < 0)
				break;

			s3air_setLow16(D0, s3air_rd16(A4));
			A4 += 2;
			s3air_setLow8(D7, (s3air_s16(D0) < 0) ? 0xff : 0x00);
			s3air_setLow16(D0, D0 & 0x7fff);

			s3air_setLow16(D5, D4);
			s3air_setLow16(D4, (D4 & 0xffff) - (D0 & 0xffff));
			if (s3air_s16(D4) < 0)
				s3air_setLow16(D0, D5);
			else
				s3air_setLow16(D0, (D0 & 0xffff) - 1);
		}

		D7 = s3air_rotate16(D7);

		s3air_regD(0) = D0; s3air_regD(3) = D3; s3air_regD(4) = D4; s3air_regD(5) = D5; s3air_regD(6) = D6; s3air_regD(7) = D7;
		s3air_regA(1) = A1; s3air_regA(2) = A2; s3air_regA(4) = A4; s3air_regA(5) = A5; s3air_regA(6) = A6;
	}


	static inline uint32 s3air_getAntiFlickerSetting()
	{
		return Game::instance().getSetting(SharedDatabase::Setting::SETTING_GFX_ANTIFLICKER, false);
	}

	static inline uint16 s3air_getBlendFactorForScreenFlash(uint8 whiteflashTimeout)
	{
		const uint32 t = (uint32)(uint16)(whiteflashTimeout + 1);
		if (s3air_getAntiFlickerSetting() <= 1)
			return (uint16)(std::min<uint32>)(t * 0x60, 0xa0);
		else
			return (uint16)(std::min<uint32>)(t * 0x18, 0x28);
	}

	static inline void s3air_updateExtendedSecondaryPalettes(uint16 blendFactor)
	{
		auto& palette = RenderParts::instance().getPaletteManager();
		for (uint32 i = 0; i < 0xc0; ++i)
		{
			const uint16 color = s3air_rd16(0x802300 + i * 2);
			palette.writePaletteEntryPacked(1, (uint8)(i + 0x40), s3air_blendColorsPacked(color, 0x0eee, blendFactor));
		}
	}

	void fast_HInt_000dd8(lemon::ControlFlow& flow)
	{
		if (s3air_rd16(0xfffff644) == 0)
			return;
		s3air_write16(0xfffff644, 0);

		oxygen_enableSecondaryPalette((uint16)(s3air_rd8(0xfffff625) + 2));

		const uint8  whiteflash = s3air_rd8(0xfffff666);
		const bool   applyFlash = (whiteflash > 0);
		const uint16 blendFactor = applyFlash ? s3air_getBlendFactorForScreenFlash(whiteflash) : 0;

		auto& palette = RenderParts::instance().getPaletteManager();

		uint32 address = s3air_rd32(0xfffff62e);
		int16 count = (int16)s3air_rd16(address);
		address += 2;

		while (count >= 0)
		{
			const uint16 offset = s3air_rd16(address);
			address += 2;

			const uint32 colorAddress = 0xfffff080 + offset;
			uint16 color0 = s3air_rd16(colorAddress);
			uint16 color1 = s3air_rd16(colorAddress + 2);
			uint16 color2 = s3air_rd16(colorAddress + 4);

			if (applyFlash)
			{
				color0 = s3air_blendColorsPacked(color0, 0x0eee, blendFactor);
				color1 = s3air_blendColorsPacked(color1, 0x0eee, blendFactor);
				color2 = s3air_blendColorsPacked(color2, 0x0eee, blendFactor);
			}

			const uint8 index = (uint8)(offset / 2);
			palette.writePaletteEntryPacked(1, index, color0);
			palette.writePaletteEntryPacked(1, (uint8)(index + 1), color1);
			palette.writePaletteEntryPacked(1, (uint8)(index + 2), color2);

			--count;
		}

		s3air_updateExtendedSecondaryPalettes(blendFactor);
	}

	void fast_HInt_001024(lemon::ControlFlow& flow)
	{
		if (s3air_rd16(0xfffff644) == 0)
			return;
		s3air_write16(0xfffff644, 0);

		oxygen_enableSecondaryPalette((uint16)(s3air_rd8(0xfffff625) + 2));

		const uint8  whiteflash = s3air_rd8(0xfffff666);
		const uint16 blendFactor = (whiteflash > 0) ? s3air_getBlendFactorForScreenFlash(whiteflash) : 0;

		auto& palette = RenderParts::instance().getPaletteManager();
		for (uint32 index = 0; index < 0x40; ++index)
		{
			uint16 color = s3air_rd16(0xfffff080 + index * 2);
			if (blendFactor > 0)
				color = s3air_blendColorsPacked(color, 0x0eee, blendFactor);
			palette.writePaletteEntryPacked(1, (uint8)index, color);
		}

		s3air_updateExtendedSecondaryPalettes(blendFactor);
	}


	static inline uint32 s3air_convertColors32(uint32 color)
	{
		return ((color & 0x000000ffu) << 24) + ((color & 0x0000ff00u) << 8) + ((color & 0x00ff0000u) >> 8) + ((color & 0xff000000u) >> 24);
	}

	void fast_convertColors32(lemon::ControlFlow& flow)
	{
		const uint32 color = flow.readValueStack<uint32>(-1);
		flow.writeValueStack<uint32>(-1, s3air_convertColors32(color));
	}


	void fast_tableLookupAddress(lemon::ControlFlow& flow)
	{
		const int16  offset = flow.readValueStack<int16>(-1);
		const uint32 baseAddress = flow.readValueStack<uint32>(-2);
		const int16  entry = (int16)s3air_rd16(baseAddress + (uint32)(int32)offset);
		flow.writeValueStack<uint32>(-2, baseAddress + (uint32)(int32)entry);
		flow.moveValueStack(-1);
	}


	static inline uint16 s3air_makeNormalPackedColor(uint16 color)
	{
		if (color & 0x8000)
			return (uint16)(((color & 0x001c) >> 1) + ((color & 0x0380) >> 2) + ((color & 0x7000) >> 3));
		return color;
	}

	void fast_FadeColorTowardsTarget(lemon::ControlFlow& flow)
	{
		uint32& A0 = s3air_regA(0);
		uint32& A1 = s3air_regA(1);

		uint16 color = s3air_makeNormalPackedColor(s3air_rd16(A0));
		const uint16 target = s3air_makeNormalPackedColor(s3air_rd16(A1));

		if ((color & 0x0eee) > (target & 0x0eee))
		{
			if ((color & 0x0e00) > (target & 0x0e00)) color = (uint16)(color - 0x0200);
			if ((color & 0x00e0) > (target & 0x00e0)) color = (uint16)(color - 0x0020);
			if ((color & 0x000e) > (target & 0x000e)) color = (uint16)(color - 0x0002);
			s3air_write16(A0, color);
		}

		A0 += 2;
		A1 += 2;
	}


	static inline uint8 s3air_sphereForm(uint16 size)
	{
		static const uint16 THRESHOLDS[15] =
		{
			0x1740, 0x18a0, 0x1a10, 0x1b90, 0x1d30, 0x1f00, 0x2100, 0x2330,
			0x25a0, 0x2960, 0x2c80, 0x3180, 0x35c0, 0x3c80, 0x4500
		};
		for (int i = 0; i < 15; ++i)
		{
			if (size < THRESHOLDS[i])
				return (uint8)(0x0f - i);
		}
		return 0;
	}

	void fast_BlueSpheres_renderCustomSpheres(lemon::ControlFlow& flow)
	{
		Game& game = Game::instance();

		uint32 ptr = 0x800000;
		game.writeBlueSpheresData(ptr, 0xfffff100, s3air_rd16(0xffffe422), s3air_rd16(0xffffe424), s3air_rd8(0xffffe426));

		const uint16 count = s3air_rd16(ptr);
		ptr += 2;
		if (count == 0)
			return;

		const uint16 screenExtend = oxygen_getScreenExtend();
		const uint16 liftedHeight = s3air_rd16(0xffffe44a);
		const bool useTint = (game.getSetting(SharedDatabase::Setting::SETTING_BS_VISUAL_STYLE, false) & 0x02) != 0;
		SpriteManager& spriteManager = RenderParts::instance().getSpriteManager();

		uint16 lastD0 = 0, lastD6 = 0;
		uint32 lastA3 = 0;

		for (uint16 i = 0; i < count; ++i)
		{
			const uint16 px = (uint16)(s3air_rd16(ptr) + screenExtend - 40);
			uint16 py = s3air_rd16(ptr + 2);
			const uint16 size = s3air_rd16(ptr + 4);
			const uint8 sphereType = s3air_rd8(ptr + 6);
			ptr += 7;

			const uint8 form = s3air_sphereForm(size);
			py = (uint16)(py - ((16 - form) * 2 / 3 + 1));
			py = (uint16)(py - liftedHeight);

			const uint16 renderQueue = (uint16)(((size < 0x1b00) ? 0x2000 : 0x9000) + size / 0x100);

			int32 fogValue = (size != 0) ? (0x100000 / (int32)size) : 0;
			fogValue -= 0x68;
			fogValue = (std::max)(0, (std::min)(fogValue, 0x80));
			const uint32 fog = (uint32)fogValue * 0x010101u;
			const uint32 alpha = (sphereType == 0x0a) ? 0xa0 : 0xff;

			Color tintColor = Color::WHITE;
			Color addedColor = Color::TRANSPARENT;
			if (useTint)
			{
				tintColor = Color::fromRGBA32(s3air_convertColors32((0xffffffu - fog) + (alpha << 24)));
				addedColor = Color::fromRGBA32(s3air_convertColors32(fog));
			}

			const uint32 tableOffset = (uint32)sphereType * 8;
			uint32 A3 = s3air_rd32(0xffffe480 + tableOffset);
			const uint16 patternBase = s3air_rd16(0xffffe480 + tableOffset + 4);
			const uint16 d0 = s3air_rd16(0xffffe480 + tableOffset + 6);
			const uint16 d1 = (uint16)(((d0 & 0x8000) ? 0 : (form * 2)) + d0 * 2);

			A3 = A3 + (uint32)(int32)(int16)s3air_rd16(A3 + (uint32)(int32)(int16)d1);

			int16 spriteCount = (int16)(s3air_rd16(A3) - 1);
			A3 += 2;
			while (spriteCount >= 0)
			{
				const int16  sx = (int16)(px + s3air_rd16(A3 + 4));
				const int16  sy = (int16)(py + (int8)s3air_rd8(A3));
				const uint8  encodedSize = s3air_rd8(A3 + 1);
				const uint16 pattern = (uint16)(s3air_rd16(A3 + 2) + patternBase);

				if (useTint)
					spriteManager.drawVdpSprite(Vec2i(sx, sy), encodedSize, pattern, renderQueue, tintColor, addedColor);
				else
					spriteManager.drawVdpSprite(Vec2i(sx, sy), encodedSize, pattern, renderQueue);

				A3 += 6;
				--spriteCount;
			}

			lastD0 = d0;
			lastD6 = patternBase;
			lastA3 = A3;
		}

		s3air_setLow16(s3air_regD(0), lastD0);
		s3air_setLow16(s3air_regD(6), lastD6);
		s3air_regD(1) = 0x0000ffff;
		s3air_regA(3) = lastA3;
	}

	void fast_findDynamicObjectCollision(lemon::ControlFlow& flow)
	{
		static const uint32 OBJ_POSITION_X = 0x10;
		static const uint32 OBJ_POSITION_Y = 0x14;
		static const uint32 OBJ_COLLISION = 0x28;

		static const uint32 DYNAMIC_OBJECTS_SIZE_ADDRESS = 0xffffe380;
		static const uint32 HITBOX_TABLE_ROM_ADDRESS = 0x00ff62;
		static const uint8  COLLISION_SIZE_MASK = 0x3f;

		EmulatorInterface& emu = EmulatorInterface::instance();

		const int32 box1x = (int32)(s3air_regD(2) & 0xffff);
		const int32 box1y = (int32)(s3air_regD(3) & 0xffff);
		const int32 size1x = (int32)(int16)(s3air_regD(4) & 0xffff);
		const int32 size1y = (int32)(int16)(s3air_regD(5) & 0xffff);

		uint32 A1 = s3air_regA(1);
		uint32 A2 = s3air_regA(2);
		uint32 A4 = DYNAMIC_OBJECTS_SIZE_ADDRESS + 2;
		uint16 numObjects = emu.readMemory16(DYNAMIC_OBJECTS_SIZE_ADDRESS);

		bool found = false;
		while (numObjects != 0)
		{
			A1 = 0xffff0000 + emu.readMemory16(A4);
			A4 += 2;

			const uint8 collisionAttributes = emu.readMemory8(A1 + OBJ_COLLISION);
			if (collisionAttributes != 0)
			{
				A2 = HITBOX_TABLE_ROM_ADDRESS + (uint32)(collisionAttributes & COLLISION_SIZE_MASK) * 2;
				const uint16 hitboxX = emu.readMemory8(A2);
				const uint16 hitboxY = emu.readMemory8(A2 + 1);

				const uint16 px = (uint16)(emu.readMemory16(A1 + OBJ_POSITION_X) - hitboxX);
				const uint16 py = (uint16)(emu.readMemory16(A1 + OBJ_POSITION_Y) - hitboxY);
				const int32 sx = (int32)(int16)(uint16)(hitboxX * 2);
				const int32 sy = (int32)(int16)(uint16)(hitboxY * 2);

				const int32 dx = (int32)px - box1x;
				const int32 dy = (int32)py - box1y;
				if (dx >= -sx && dx <= size1x && dy >= -sy && dy <= size1y)
				{
					found = true;
					break;
				}
			}

			numObjects -= 2;
		}

		s3air_regA(1) = A1;
		s3air_regA(2) = A2;
		s3air_regA(4) = A4;

		flow.writeValueStack<bool>(0, found);
		flow.moveValueStack(1);
	}


	static bool s3air_isSpecialRenderObject(uint32 updateAddress, uint32 mappingOffset)
	{
		static const uint32 sUpdateAddresses[] =
		{
			0x00903e, 0x00927a, 0x009488, 0x00bf3e, 0x00d30c, 0x00d42c, 0x010a94, 0x01365c,
			0x0160d2, 0x016444, 0x01952a, 0x019602, 0x019732, 0x019922, 0x01a51a, 0x01a64a,
			0x01a662, 0x01a88c, 0x01d7ba, 0x02b962, 0x02dd98, 0x02ea50, 0x02ea5a, 0x02ea64,
			0x02ebe8, 0x02ec1e, 0x031754, 0x04dfee, 0x04dffe, 0x04e000, 0x04e202, 0x04e222,
			0x04e23a, 0x04e29c, 0x04e2f0, 0x05c55c, 0x05c588, 0x05c660, 0x05c74a, 0x05c790,
			0x05c88c, 0x05c8ac, 0x05c8c8, 0x05ca5c, 0x05ca9e, 0x05e0d6, 0x05e18a, 0x05e6c0,
			0x05ea52, 0x05ebb4, 0x05ed18, 0x05f376, 0x05f39e, 0x05f3da, 0x05f400, 0x05f46a,
			0x05f4e4, 0x061682, 0x061d92, 0x061f98, 0x062124, 0x0622b2, 0x0624f2, 0x062640,
			0x0628aa, 0x062b3a, 0x062fa2, 0x062fca, 0x0630fc, 0x063308, 0x063466, 0x063a6a,
			0x063de0, 0x0656da, 0x067472, 0x0677ce, 0x067800, 0x067b96, 0x0820d0, 0x08215c,
			0x0837b2, 0x086e5c, 0x087bca, 0x087da4, 0x087dc0, 0x087e3e, 0x087f5c, 0x088282
		};
		static const uint32 sMappingOffsets[] =
		{
			0x00ce0e, 0x146620, 0x146816, 0x148eb8, 0x14a8d6, 0x344bb8, 0x347e30, 0x3a1aee
		};

		const size_t numUpdateAddresses = sizeof(sUpdateAddresses) / sizeof(sUpdateAddresses[0]);
		if (std::binary_search(sUpdateAddresses, sUpdateAddresses + numUpdateAddresses, updateAddress))
			return true;

		const size_t numMappingOffsets = sizeof(sMappingOffsets) / sizeof(sMappingOffsets[0]);
		for (size_t i = 0; i < numMappingOffsets; ++i)
		{
			if (sMappingOffsets[i] == mappingOffset)
				return true;
		}

		return (updateAddress >= 0x01d566 && updateAddress <= 0x01d61e)
			|| (updateAddress >= 0x0396e4 && updateAddress <= 0x0398a6);
	}

	void fast_isSpecialRenderObject(lemon::ControlFlow& flow)
	{
		const uint32 mappingOffset = flow.readValueStack<uint32>(-1);
		const uint32 updateAddress = flow.readValueStack<uint32>(-2);
		flow.writeValueStack<bool>(-2, s3air_isSpecialRenderObject(updateAddress, mappingOffset));
		flow.moveValueStack(-1);
	}

	void registerBaseFastCalls(lemon::Program& program)
	{
		program.registerFastCall("fillPlane_DefaultUncropped", 5, &fast_fillPlane_DefaultUncropped);

		program.registerFastCall("blendColorsPacked", 3, &fast_blendColorsPacked);
		program.registerFastCall("unpackColor", 1, &fast_unpackColor);
		program.registerFastCall("packColor", 1, &fast_packColor);
		program.registerFastCall("packColorExt", 1, &fast_packColorExt);
		program.registerFastCall("blendColors_BGR32", 3, &fast_blendColors_BGR32);
		program.registerFastCall("blendColors", 3, &fast_blendColors);
		program.registerFastCall("blendColors_RGBA32", 3, &fast_blendColors_RGBA32);
		program.registerFastCall("Renderer.setSecondaryPaletteEntryPacked", 2, &fast_setSecondaryPaletteEntryPacked);
		program.registerFastCall("Renderer.setPaletteEntryPacked", 2, &fast_setPaletteEntryPacked);

		program.registerFastCall("checkBoxOverlap", 8, &fast_checkBoxOverlap);
		program.registerFastCall("Character.findDynamicObjectCollision", 0, &fast_findDynamicObjectCollision);

		program.registerFastCall("fn00163c", 0, &fast_fn00163c);

		program.registerFastCall("fn239e9c", 0, &fast_fn239e9c);
		program.registerFastCall("FillPlanePatternsY_partial", 0, &fast_FillPlanePatternsY_partial);
		program.registerFastCall("fn23ab96", 0, &fast_fn23ab96);
		program.registerFastCall("fn239e74", 0, &fast_fn239e74);
		program.registerFastCall("fn239f18", 0, &fast_fn239f18);
		program.registerFastCall("HInt_000dd8", 0, &fast_HInt_000dd8);
		program.registerFastCall("HInt_001024", 0, &fast_HInt_001024);

		program.registerFastCall("convertColors32", 1, &fast_convertColors32);
		program.registerFastCall("tableLookupAddress", 2, &fast_tableLookupAddress);
		program.registerFastCall("FadeColorTowardsTarget", 0, &fast_FadeColorTowardsTarget);
		program.registerFastCall("BlueSpheres.renderCustomSpheres", 0, &fast_BlueSpheres_renderCustomSpheres);
		program.registerFastCall("Standalone.isSpecialRenderObject", 2, &fast_isSpecialRenderObject);
	}
}
