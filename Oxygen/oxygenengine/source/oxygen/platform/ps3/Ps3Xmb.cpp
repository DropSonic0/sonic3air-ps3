#include "oxygen/pch.h"
#include "oxygen/platform/ps3/Ps3Xmb.h"

#if defined(RMX_PLATFORM_PS3)
#include <sys/timer.h>
#include <sysutil/sysutil_common.h>
#include <PSGL/psgl.h>

namespace
{
	volatile int sOpen = 0;
	volatile int sJustOpened = 0;
	volatile int sSilenceAudio = 0;
	volatile int sExit = 0;
}

namespace Ps3Xmb
{
	void onDrawingBegin()   { sOpen = 1; sJustOpened = 1; }
	void onDrawingEnd()     { sOpen = 0; }
	void onExitRequested()  { sExit = 1; }
	bool isOpen()           { return sOpen != 0; }
	bool shouldSilenceAudio() { return sSilenceAudio != 0; }

	bool consumeJustOpened()
	{
		const bool v = (sJustOpened != 0);
		sJustOpened = 0;
		return v;
	}

	void blockUntilClosed(void(*renderFrame)())
	{
		sSilenceAudio = 1;
		sJustOpened = 0;
		while (sOpen && !sExit)
		{
			cellSysutilCheckCallback();
			if (nullptr != renderFrame)
			{
				renderFrame();
			}
			else
			{
				psglSwap();
				sys_timer_usleep(16000);
			}
		}
		sSilenceAudio = 0;
	}
}
#endif