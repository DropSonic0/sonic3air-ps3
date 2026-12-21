#pragma once

namespace lemon
{
	class Program;
}

namespace fastcall
{
	void registerBaseFastCalls(lemon::Program& program);
	void registerModsFastCalls(lemon::Program& program);
}
