#pragma once
#include <string>

namespace Ps3SaveData
{
	void setSaveAllowed(bool allowed);
	const char* getWritableDataDir(const std::string& usrdirFallback);

	void restore(const std::string& appDataDir);
	void update();
	void shutdownFlush();
}