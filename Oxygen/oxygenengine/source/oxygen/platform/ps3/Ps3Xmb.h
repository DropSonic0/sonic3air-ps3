#pragma once

namespace Ps3Xmb
{
	void onDrawingBegin();
	void onDrawingEnd();
	void onExitRequested();
	bool isOpen();
	bool consumeJustOpened();
	bool shouldSilenceAudio();
	void blockUntilClosed(void(*renderFrame)() = nullptr);
}