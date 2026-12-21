#include "sonic3air/pch.h"
#include "sonic3air/EngineDelegateFastCalls.h"

#include <lemon/program/Program.h>
#include <lemon/runtime/ControlFlow.h>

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

	void registerModsFastCalls(lemon::Program& program)
	{
		program.registerFastCall("lelSPZ.isOpaqueTile", 1, &fast_isOpaqueTile);
		program.registerFastCall("lelSPZ.getAtexOfTile", 1, &fast_getAtexOfTile);
	}
}
