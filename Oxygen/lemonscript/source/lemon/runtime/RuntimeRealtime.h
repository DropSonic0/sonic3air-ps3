/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#if defined(RMX_PLATFORM_PS3)

namespace lemon
{
	class Function;
	class RuntimeFunction;

	extern bool gLemonProfile;

	uint64 nativeProfNow();
	void nativeProfRecord(const Function& function, uint64 ticks);

	void profSwitch(const RuntimeFunction* next, size_t steps);
	void profCountOp(uint32 type);

	struct ProfGuard
	{
		const size_t& mSteps;
		explicit ProfGuard(const size_t& steps);
		~ProfGuard();
	};
}

#define PROF_GUARD(steps)		lemon::ProfGuard profGuard(steps)
#define PROF_SWITCH(f, steps)	do { if (lemon::gLemonProfile) lemon::profSwitch(f, steps); } while (0)
#define PROF_OP(type)			do { if (lemon::gLemonProfile) lemon::profCountOp((uint32)(type)); } while (0)

#else

#define PROF_GUARD(steps)
#define PROF_SWITCH(f, steps)
#define PROF_OP(type)

#endif
