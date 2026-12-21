
#pragma once

#if defined(RMX_PLATFORM_PS3)

#include <string>
#include <stdint.h>

class Downloader;

class DownloaderPS3
{
public:
	static bool isSupported();
	static void start(Downloader* downloader);
	static void stop(Downloader* downloader);

private:
	static void downloadThreadEntry(uint64_t arg);
	static void performDownload(Downloader* downloader);

	static bool performSocketDownload(Downloader* downloader, const std::string& host, uint16_t port, const std::string& path);
	static bool performBearSslDownload(Downloader* downloader, const std::string& host, uint16_t port, const std::string& path);

	static bool initNetwork();
	static bool parseHttpUrl(const std::string& url, std::string& outHost, uint16_t& outPort, std::string& outPath);
};

#endif
