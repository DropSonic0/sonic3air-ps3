/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#define LEMON_PROFILE 0

#include "lemon/pch.h"
#include "lemon/runtime/RuntimeRealtime.h"

#if defined(RMX_PLATFORM_PS3)

#include "lemon/runtime/Runtime.h"
#include "lemon/runtime/RuntimeFunction.h"
#include "lemon/program/function/ScriptFunction.h"

#if LEMON_PROFILE
#include <sys/time_util.h>
#include <sys/sys_time.h>
#include <stdio.h>
#include <string.h>
#include <sstream>
#include <algorithm>
#include <vector>
#endif

namespace lemon
{
	bool gLemonProfile = (LEMON_PROFILE != 0);

#if LEMON_PROFILE

	struct NativeProfEntry
	{
		uint64 mTicks = 0;
		uint64 mMaxTicks = 0;
		uint32 mCalls = 0;
	};

	typedef std::pair<uint64, const Function*> NativeProfItem;

	struct NativeProfByTicksDesc
	{
		bool operator()(const NativeProfItem& a, const NativeProfItem& b) const { return a.first > b.first; }
	};

	struct NativeProfiler
	{
		std::unordered_map<const Function*, NativeProfEntry> mEntries;
		uint64 mWindowStart = 0;
		uint64 mFrequency = 0;
	};

	static NativeProfiler& nativeProfGet()
	{
		static NativeProfiler* instance = nullptr;
		if (nullptr == instance)
		{
			instance = new NativeProfiler();
			instance->mFrequency = (uint64)sys_time_get_timebase_frequency();
		}
		return *instance;
	}

	uint64 nativeProfNow()
	{
		uint64 tb = 0;
		SYS_TIMEBASE_GET(tb);
		return tb;
	}

	static std::string nativeProfName(const Function* function)
	{
		std::ostringstream name;
		name << function->getName();
		return name.str();
	}

	void nativeProfRecord(const Function& function, uint64 ticks)
	{
		NativeProfiler& p = nativeProfGet();
		if (p.mFrequency == 0)
			return;

		NativeProfEntry& e = p.mEntries[&function];
		e.mTicks += ticks;
		++e.mCalls;
		if (ticks > e.mMaxTicks)
			e.mMaxTicks = ticks;

		if (ticks * 1000 >= p.mFrequency * 50)
		{
			printf("[SLOW] %s: %.1f ms in a single call\n", nativeProfName(&function).c_str(), (double)ticks * 1000.0 / (double)p.mFrequency);
		}

		const uint64 now = nativeProfNow();
		if (p.mWindowStart == 0)
			p.mWindowStart = now;
		if (now - p.mWindowStart >= p.mFrequency)
		{
			std::vector<NativeProfItem> sorted;
			uint64 totalTicks = 0;
			for (std::unordered_map<const Function*, NativeProfEntry>::const_iterator it = p.mEntries.begin(); it != p.mEntries.end(); ++it)
			{
				sorted.push_back(NativeProfItem(it->second.mTicks, it->first));
				totalTicks += it->second.mTicks;
			}
			std::sort(sorted.begin(), sorted.end(), NativeProfByTicksDesc());

			printf("[NATIVE] 1s window: %.1f ms in native functions\n", (double)totalTicks * 1000.0 / (double)p.mFrequency);
			const size_t count = (sorted.size() < 8) ? sorted.size() : 8;
			for (size_t i = 0; i < count; ++i)
			{
				const NativeProfEntry& entry = p.mEntries[sorted[i].second];
				printf("[NATIVE] %d) %7.2f ms %6u calls %7.3f ms/call (max %.2f ms)  %s\n", (int)(i + 1),
					(double)entry.mTicks * 1000.0 / (double)p.mFrequency, (unsigned int)entry.mCalls,
					(double)entry.mTicks * 1000.0 / (double)p.mFrequency / (double)entry.mCalls,
					(double)entry.mMaxTicks * 1000.0 / (double)p.mFrequency,
					nativeProfName(sorted[i].second).c_str());
			}

			p.mEntries.clear();
			p.mWindowStart = nativeProfNow();
		}
	}

	struct ProfEntry
	{
		uint64 mTicks = 0;
		uint64 mSteps = 0;
		uint32 mEntries = 0;
	};

	typedef std::pair<uint64, const RuntimeFunction*> ProfItem;

	struct ProfByTicksDesc
	{
		bool operator()(const ProfItem& a, const ProfItem& b) const { return a.first > b.first; }
	};

	struct OpStats
	{
		uint32 mUni[64];
		uint32 mBi[64 * 64];
		uint32 mTri[64 * 64 * 64];
		uint32 mPrev1;
		uint32 mPrev2;
	};
	static OpStats* sOpStats = nullptr;

	struct ScriptProfiler
	{
		std::unordered_map<const RuntimeFunction*, ProfEntry> mEntries;
		const RuntimeFunction* mCurrent = nullptr;
		uint64 mLastTick = 0;
		size_t mLastSteps = 0;
		uint64 mWindowStart = 0;
		uint64 mFrequency = 0;
	};

	static ScriptProfiler& profGet()
	{
		static ScriptProfiler* instance = nullptr;
		if (nullptr == instance)
		{
			instance = new ScriptProfiler();
			instance->mFrequency = (uint64)sys_time_get_timebase_frequency();
			sOpStats = new OpStats();
			memset(sOpStats, 0, sizeof(OpStats));
		}
		return *instance;
	}

	static inline uint64 profNow()
	{
		uint64 tb = 0;
		SYS_TIMEBASE_GET(tb);
		return tb;
	}


	void profCountOp(uint32 type)
	{
		OpStats* s = sOpStats;
		type &= 63;
		++s->mUni[type];
		++s->mBi[(s->mPrev1 << 6) | type];
		++s->mTri[(s->mPrev2 << 12) | (s->mPrev1 << 6) | type];
		s->mPrev2 = s->mPrev1;
		s->mPrev1 = type;
	}

	static void profDumpTop(const uint32* counts, size_t size, int numTypes, int numTop, uint64 total)
	{
		uint32 lastCount = 0xffffffffu;
		int64 lastIndex = -1;
		for (int n = 0; n < numTop; ++n)
		{
			uint32 bestCount = 0;
			int64 bestIndex = -1;
			for (size_t i = 0; i < size; ++i)
			{
				const uint32 c = counts[i];
				if (c == 0)
					continue;
				if (!(c < lastCount || (c == lastCount && (int64)i > lastIndex)))
					continue;
				if (c > bestCount)
				{
					bestCount = c;
					bestIndex = (int64)i;
				}
			}
			if (bestIndex < 0)
				break;
			lastCount = bestCount;
			lastIndex = bestIndex;

			const double percent = (total > 0) ? (100.0 * (double)bestCount / (double)total) : 0.0;
			const uint32 idx = (uint32)bestIndex;
			if (numTypes == 1)
				printf("[OPS]   %2u            %9u  %5.1f%%\n", idx, (unsigned int)bestCount, percent);
			else if (numTypes == 2)
				printf("[OPS]   %2u>%2u         %9u  %5.1f%%\n", idx >> 6, idx & 63, (unsigned int)bestCount, percent);
			else
				printf("[OPS]   %2u>%2u>%2u      %9u  %5.1f%%\n", idx >> 12, (idx >> 6) & 63, idx & 63, (unsigned int)bestCount, percent);
		}
	}

	static void profDumpOps()
	{
		OpStats* s = sOpStats;
		uint64 total = 0;
		for (int i = 0; i < 64; ++i)
			total += s->mUni[i];
		if (total == 0)
			return;

		printf("[OPS] 1s window: %llu opcodes executed (type 0 = NOP or fused)\n", (unsigned long long)total);
		printf("[OPS] types:\n");
		profDumpTop(s->mUni, 64, 1, 8, total);
		printf("[OPS] pairs:\n");
		profDumpTop(s->mBi, 64 * 64, 2, 12, total);
		printf("[OPS] triplets:\n");
		profDumpTop(s->mTri, 64 * 64 * 64, 3, 12, total);

		memset(s, 0, sizeof(OpStats));
	}

	static void profDump(ScriptProfiler& p)
	{
		std::vector<ProfItem> sorted;
		uint64 totalTicks = 0;
		uint64 totalSteps = 0;
		for (std::unordered_map<const RuntimeFunction*, ProfEntry>::const_iterator it = p.mEntries.begin(); it != p.mEntries.end(); ++it)
		{
			sorted.push_back(ProfItem(it->second.mTicks, it->first));
			totalTicks += it->second.mTicks;
			totalSteps += it->second.mSteps;
		}
		if (totalTicks == 0 || p.mFrequency == 0)
			return;

		std::sort(sorted.begin(), sorted.end(), ProfByTicksDesc());

		printf("[PROF] 1s window: script total %.1f ms, %llu steps\n",
			(double)totalTicks * 1000.0 / (double)p.mFrequency, (unsigned long long)totalSteps);

		const size_t count = (sorted.size() < 8) ? sorted.size() : 8;
		for (size_t i = 0; i < count; ++i)
		{
			const ProfEntry& e = p.mEntries[sorted[i].second];
			std::ostringstream name;
			name << sorted[i].second->mFunction->getName();
			printf("[PROF] %d) %7.2f ms %9llu steps %7u entries  %s\n", (int)(i + 1),
				(double)e.mTicks * 1000.0 / (double)p.mFrequency,
				(unsigned long long)e.mSteps, (unsigned int)e.mEntries, name.str().c_str());
		}
	}

	void profSwitch(const RuntimeFunction* next, size_t steps)
	{
		ScriptProfiler& p = profGet();
		uint64 now = profNow();

		if (nullptr != p.mCurrent)
		{
			ProfEntry& e = p.mEntries[p.mCurrent];
			e.mTicks += now - p.mLastTick;
			e.mSteps += steps - p.mLastSteps;
		}

		if (p.mWindowStart == 0)
			p.mWindowStart = now;
		if (p.mFrequency != 0 && now - p.mWindowStart >= p.mFrequency)
		{
			profDump(p);
			profDumpOps();
			p.mEntries.clear();
			p.mWindowStart = profNow();
			now = p.mWindowStart;
		}

		p.mCurrent = next;
		p.mLastTick = now;
		p.mLastSteps = steps;
		if (nullptr != next)
			++p.mEntries[next].mEntries;
	}

	ProfGuard::ProfGuard(const size_t& steps) : mSteps(steps)
	{
		ScriptProfiler& p = profGet();
		p.mCurrent = nullptr;
		p.mLastTick = profNow();
		p.mLastSteps = 0;
	}

	ProfGuard::~ProfGuard()
	{
		profSwitch(nullptr, mSteps);
	}
#else

	uint64 nativeProfNow() { return 0; }
	void nativeProfRecord(const Function&, uint64) {}
	void profSwitch(const RuntimeFunction*, size_t) {}
	void profCountOp(uint32) {}
	ProfGuard::ProfGuard(const size_t& steps) : mSteps(steps) {}
	ProfGuard::~ProfGuard() {}

#endif
}

#endif