
#include "oxygen/pch.h"
#include "oxygen/download/Downloader.h"
#include "oxygen/download/DownloaderPS3.h"

#if defined(RMX_PLATFORM_PS3)

#include <sys/ppu_thread.h>
#include <sys/timer.h>
#include <sys/sys_time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netex/net.h>
#include <netex/errno.h>
#include <netex/libnetctl.h>
#include <cell/sysmodule.h>
#include <bearssl.h>

#include "oxygen/application/Configuration.h"

#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "oxygen_netcore/network/Sockets.h"

bool DownloaderPS3::isSupported()
{
	return true;
}

bool DownloaderPS3::initNetwork()
{
	Sockets::startupSockets();
	return true;
}

void DownloaderPS3::start(Downloader* downloader)
{
	if (!initNetwork())
	{
		downloader->mState = Downloader::State::FAILED;
		return;
	}

	downloader->mThreadRunning = true;
	downloader->mBytesDownloaded = 0;

	sys_ppu_thread_t threadId;
	int ret = sys_ppu_thread_create(&threadId, downloadThreadEntry, (uint64_t)(uintptr_t)downloader,
		1001, 128 * 1024, SYS_PPU_THREAD_CREATE_JOINABLE, "DownloaderPS3");

	if (ret == CELL_OK)
	{
		downloader->mThread = (void*)(uintptr_t)threadId;
	}
	else
	{
		downloader->mThreadRunning = false;
		downloader->mState = Downloader::State::FAILED;
	}
}

void DownloaderPS3::stop(Downloader* downloader)
{
	if (downloader->mThread != nullptr)
	{
		downloader->mThreadRunning = false;
		sys_ppu_thread_t threadId = (sys_ppu_thread_t)(uintptr_t)downloader->mThread;
		uint64_t exitCode = 0;
		sys_ppu_thread_join(threadId, &exitCode);
		downloader->mThread = nullptr;
	}
}

void DownloaderPS3::downloadThreadEntry(uint64_t arg)
{
	Downloader* downloader = (Downloader*)(uintptr_t)arg;
	performDownload(downloader);
	sys_ppu_thread_exit(0);
}

bool DownloaderPS3::parseHttpUrl(const std::string& url, std::string& outHost, uint16_t& outPort, std::string& outPath)
{
	std::string u = url;
	bool isHttps = false;

	if (u.find("https://") == 0)
	{
		u = u.substr(8);
		isHttps = true;
	}
	else if (u.find("http://") == 0)
	{
		u = u.substr(7);
	}

	size_t slashPos = u.find('/');
	std::string hostPort = (slashPos != std::string::npos) ? u.substr(0, slashPos) : u;
	outPath = (slashPos != std::string::npos) ? u.substr(slashPos) : "/";

	size_t colonPos = hostPort.find(':');
	if (colonPos != std::string::npos)
	{
		outHost = hostPort.substr(0, colonPos);
		outPort = (uint16_t)atoi(hostPort.substr(colonPos + 1).c_str());
	}
	else
	{
		outHost = hostPort;
		outPort = isHttps ? 443 : 80;
	}

	return !outHost.empty();
}

void DownloaderPS3::performDownload(Downloader* downloader)
{
	std::wstring fullOutputPath = Configuration::instance().mAppDataPath + downloader->mOutputFilename;
	downloader->mOutputFile.open(fullOutputPath, FILE_ACCESS_WRITE);
	if (!downloader->mOutputFile.isOpen())
	{
		downloader->mThreadRunning = false;
		downloader->mState = Downloader::State::FAILED;
		return;
	}

	const std::string& targetUrl = downloader->mURL;

	bool success = false;
	std::string host, path;
	uint16_t port;
	if (parseHttpUrl(targetUrl, host, port, path))
	{
		if (targetUrl.find("https://") == 0)
			success = performBearSslDownload(downloader, host, port, path);
		else
			success = performSocketDownload(downloader, host, port, path);
	}

	downloader->mOutputFile.close();

	if (downloader->mThreadRunning)
	{
		downloader->mThreadRunning = false;
		downloader->mState = success ? Downloader::State::DONE : Downloader::State::FAILED;
	}
	else
	{
		downloader->mState = Downloader::State::FAILED;
	}
}

bool DownloaderPS3::performSocketDownload(Downloader* downloader, const std::string& host, uint16_t port, const std::string& path)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0)
		return false;

	int timeoutUs = 15 * 1000 * 1000;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeoutUs, sizeof(timeoutUs));
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&timeoutUs, sizeof(timeoutUs));

	int rcvBuf = 512 * 1024;
	setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char*)&rcvBuf, sizeof(rcvBuf));
	int sndBuf = 64 * 1024;
	setsockopt(s, SOL_SOCKET, SO_SNDBUF, (char*)&sndBuf, sizeof(sndBuf));
	int nodelay = 1;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&nodelay, sizeof(nodelay));

	struct sockaddr_in sin;
	memset(&sin, 0, sizeof(sin));
	sin.sin_family = AF_INET;
	sin.sin_port = htons(port);

	unsigned int ipAddr = inet_addr(host.c_str());
	if (ipAddr != (unsigned int)-1)
	{
		sin.sin_addr.s_addr = ipAddr;
	}
	else
	{
		struct hostent* hp = gethostbyname(host.c_str());
		if (hp == nullptr || hp->h_addrtype != AF_INET || hp->h_length != 4)
		{
			socketclose(s);
			return false;
		}
		memcpy(&sin.sin_addr, hp->h_addr, hp->h_length);
	}

	if (connect(s, (struct sockaddr*)&sin, sizeof(sin)) < 0)
	{
		socketclose(s);
		return false;
	}

	std::string request = "GET " + path + " HTTP/1.1\r\n"
	                    + "Host: " + host + "\r\n"
	                    + "User-Agent: Sonic3AIR-PS3/1.0\r\n"
	                    + "Accept: */*\r\n"
	                    + "Connection: close\r\n\r\n";

	if (send(s, request.c_str(), (int)request.length(), 0) < 0)
	{
		socketclose(s);
		return false;
	}

	std::string headerStr;
	char hbuf[1024];
	size_t headerEndPos = std::string::npos;
	while (downloader->mThreadRunning)
	{
		int bytes = recv(s, hbuf, sizeof(hbuf) - 1, 0);
		if (bytes <= 0)
			break;

		hbuf[bytes] = 0;
		headerStr.append(hbuf, bytes);
		headerEndPos = headerStr.find("\r\n\r\n");
		if (headerEndPos != std::string::npos)
			break;
	}

	if (headerEndPos == std::string::npos)
	{
		socketclose(s);
		return false;
	}

	size_t lineEnd = headerStr.find("\r\n");
	std::string statusLine = (lineEnd != std::string::npos) ? headerStr.substr(0, lineEnd) : "";
	int statusCode = 0;
	if (statusLine.find("HTTP/") == 0 && statusLine.length() >= 12)
	{
		statusCode = atoi(statusLine.substr(9, 3).c_str());
	}

	if (statusCode == 301 || statusCode == 302 || statusCode == 307 || statusCode == 308)
	{
		size_t locPos = headerStr.find("Location: ");
		if (locPos == std::string::npos)
			locPos = headerStr.find("location: ");

		if (locPos != std::string::npos)
		{
			size_t locEnd = headerStr.find("\r\n", locPos);
			std::string redirectUrl = headerStr.substr(locPos + 10, locEnd - (locPos + 10));
			socketclose(s);

			std::string newHost, newPath;
			uint16_t newPort;
			if (parseHttpUrl(redirectUrl, newHost, newPort, newPath))
			{
				if (redirectUrl.find("https://") == 0)
					return performBearSslDownload(downloader, newHost, newPort ? newPort : 443, newPath);
				else
					return performSocketDownload(downloader, newHost, newPort ? newPort : 80, newPath);
			}
		}
		socketclose(s);
		return false;
	}

	if (statusCode != 200)
	{
		socketclose(s);
		return false;
	}

	size_t bodyOffset = headerEndPos + 4;
	if (bodyOffset < headerStr.length())
	{
		size_t leftover = headerStr.length() - bodyOffset;
		downloader->writeData((void*)(headerStr.c_str() + bodyOffset), 1, leftover);
	}

	const size_t RECV_CHUNK_SIZE = 128 * 1024;
	char* recvBuffer = (char*)malloc(RECV_CHUNK_SIZE);
	if (recvBuffer == nullptr)
	{
		socketclose(s);
		return false;
	}

	while (downloader->mThreadRunning)
	{
		int bytes = recv(s, recvBuffer, (int)RECV_CHUNK_SIZE, 0);
		if (bytes > 0)
		{
			downloader->writeData(recvBuffer, 1, bytes);
		}
		else
		{
			break;
		}
	}

	free(recvBuffer);
	socketclose(s);
	return (downloader->mBytesDownloaded > 0);
}

static int bearssl_sock_read(void *ctx, unsigned char *buf, size_t len)
{
	int fd = *(int *)ctx;
	int r = recv(fd, (char *)buf, (int)len, 0);
	if (r <= 0)
		return -1;
	return r;
}

static int bearssl_sock_write(void *ctx, const unsigned char *buf, size_t len)
{
	int fd = *(int *)ctx;
	int w = send(fd, (const char *)buf, (int)len, 0);
	if (w <= 0)
		return -1;
	return w;
}

struct DummyX509Context
{
	const br_x509_class *vtable;
	br_x509_decoder_context dc;
	br_x509_pkey pkey;
	int firstCert;
};

static void dummy_x509_start_chain(const br_x509_class **ctx, const char *server_name)
{
	DummyX509Context *x = (DummyX509Context *)ctx;
	x->firstCert = 1;
}

static void dummy_x509_start_cert(const br_x509_class **ctx, uint32_t length)
{
	DummyX509Context *x = (DummyX509Context *)ctx;
	if (x->firstCert)
	{
		br_x509_decoder_init(&x->dc, 0, 0);
	}
}

static void dummy_x509_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
	DummyX509Context *x = (DummyX509Context *)ctx;
	if (x->firstCert)
	{
		br_x509_decoder_push(&x->dc, buf, len);
	}
}

static void dummy_x509_end_cert(const br_x509_class **ctx)
{
	DummyX509Context *x = (DummyX509Context *)ctx;
	if (x->firstCert)
	{
		br_x509_pkey *pk = br_x509_decoder_get_pkey(&x->dc);
		if (pk != NULL)
		{
			x->pkey = *pk;
		}
		x->firstCert = 0;
	}
}

static unsigned dummy_x509_end_chain(const br_x509_class **ctx)
{
	return 0;
}

static const br_x509_pkey *dummy_x509_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
	DummyX509Context *x = (DummyX509Context *)ctx;
	if (usages != NULL)
	{
		*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
	}
	return &x->pkey;
}

static const br_x509_class dummy_x509_vtable = {
	sizeof(DummyX509Context),
	dummy_x509_start_chain,
	dummy_x509_start_cert,
	dummy_x509_append,
	dummy_x509_end_cert,
	dummy_x509_end_chain,
	dummy_x509_get_pkey
};

bool DownloaderPS3::performBearSslDownload(Downloader* downloader, const std::string& host, uint16_t port, const std::string& path)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0)
		return false;

	int timeoutUs = 15 * 1000 * 1000;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeoutUs, sizeof(timeoutUs));
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&timeoutUs, sizeof(timeoutUs));

	int rcvBuf = 512 * 1024;
	setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char*)&rcvBuf, sizeof(rcvBuf));
	int sndBuf = 64 * 1024;
	setsockopt(s, SOL_SOCKET, SO_SNDBUF, (char*)&sndBuf, sizeof(sndBuf));
	int nodelay = 1;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&nodelay, sizeof(nodelay));

	struct sockaddr_in sin;
	memset(&sin, 0, sizeof(sin));
	sin.sin_family = AF_INET;
	sin.sin_port = htons(port);

	unsigned int ipAddr = inet_addr(host.c_str());
	if (ipAddr != (unsigned int)-1)
	{
		sin.sin_addr.s_addr = ipAddr;
	}
	else
	{
		struct hostent* hp = gethostbyname(host.c_str());
		if (hp == nullptr || hp->h_addrtype != AF_INET || hp->h_length != 4)
		{
			socketclose(s);
			return false;
		}
		memcpy(&sin.sin_addr, hp->h_addr, hp->h_length);
	}

	if (connect(s, (struct sockaddr*)&sin, sizeof(sin)) < 0)
	{
		socketclose(s);
		return false;
	}

	br_ssl_client_context sc;
	br_x509_minimal_context xc;
	br_ssl_client_init_full(&sc, &xc, NULL, 0);

	br_ssl_engine_set_aes_ctr(&sc.eng, &br_aes_big_ctr_vtable);
	br_ssl_engine_set_aes_cbc(&sc.eng, &br_aes_big_cbcenc_vtable, &br_aes_big_cbcdec_vtable);

	DummyX509Context dummyCtx;
	dummyCtx.vtable = &dummy_x509_vtable;
	dummyCtx.firstCert = 1;
	memset(&dummyCtx.pkey, 0, sizeof(dummyCtx.pkey));
	br_ssl_engine_set_x509(&sc.eng, &dummyCtx.vtable);

	const size_t SSL_BUF_SIZE = BR_SSL_BUFSIZE_BIDI;
	unsigned char* sslBuf = (unsigned char*)malloc(SSL_BUF_SIZE);
	if (sslBuf == nullptr)
	{
		socketclose(s);
		return false;
	}
	br_ssl_engine_set_buffer(&sc.eng, sslBuf, SSL_BUF_SIZE, 1);

	unsigned char entropy[64];
	system_time_t sysTime = sys_time_get_system_time();
	sys_time_sec_t sec = 0;
	sys_time_nsec_t nsec = 0;
	sys_time_get_current_time(&sec, &nsec);
	for (size_t i = 0; i < sizeof(entropy); ++i)
	{
		entropy[i] = (unsigned char)(rand() & 0xFF);
	}
	memcpy(entropy, &sysTime, sizeof(sysTime));
	memcpy(entropy + sizeof(sysTime), &sec, sizeof(sec));
	memcpy(entropy + sizeof(sysTime) + sizeof(sec), &nsec, sizeof(nsec));
	br_ssl_engine_inject_entropy(&sc.eng, entropy, sizeof(entropy));

	if (!br_ssl_client_reset(&sc, host.c_str(), 0))
	{
		free(sslBuf);
		socketclose(s);
		return false;
	}

	br_sslio_context ioc;
	br_sslio_init(&ioc, &sc.eng, bearssl_sock_read, &s, bearssl_sock_write, &s);

	std::string request = "GET " + path + " HTTP/1.1\r\n"
	                    + "Host: " + host + "\r\n"
	                    + "User-Agent: Sonic3AIR-PS3/1.0\r\n"
	                    + "Accept: */*\r\n"
	                    + "Connection: close\r\n\r\n";

	if (br_sslio_write_all(&ioc, request.c_str(), (int)request.length()) < 0 || br_sslio_flush(&ioc) < 0)
	{
		free(sslBuf);
		socketclose(s);
		return false;
	}

	std::string headerStr;
	char hbuf[1024];
	size_t headerEndPos = std::string::npos;
	while (downloader->mThreadRunning)
	{
		int bytes = br_sslio_read(&ioc, hbuf, sizeof(hbuf) - 1);
		if (bytes <= 0)
			break;

		hbuf[bytes] = 0;
		headerStr.append(hbuf, bytes);
		headerEndPos = headerStr.find("\r\n\r\n");
		if (headerEndPos != std::string::npos)
			break;
	}

	if (headerEndPos == std::string::npos)
	{
		free(sslBuf);
		br_sslio_close(&ioc);
		socketclose(s);
		return false;
	}

	size_t lineEnd = headerStr.find("\r\n");
	std::string statusLine = (lineEnd != std::string::npos) ? headerStr.substr(0, lineEnd) : "";
	int statusCode = 0;
	if (statusLine.find("HTTP/") == 0 && statusLine.length() >= 12)
	{
		statusCode = atoi(statusLine.substr(9, 3).c_str());
	}

	if (statusCode == 301 || statusCode == 302 || statusCode == 307 || statusCode == 308)
	{
		size_t locPos = headerStr.find("Location: ");
		if (locPos == std::string::npos)
			locPos = headerStr.find("location: ");

		if (locPos != std::string::npos)
		{
			size_t locEnd = headerStr.find("\r\n", locPos);
			std::string redirectUrl = headerStr.substr(locPos + 10, locEnd - (locPos + 10));
			free(sslBuf);
			br_sslio_close(&ioc);
			socketclose(s);

			std::string newHost, newPath;
			uint16_t newPort;
			if (parseHttpUrl(redirectUrl, newHost, newPort, newPath))
			{
				if (redirectUrl.find("https://") == 0)
					return performBearSslDownload(downloader, newHost, newPort ? newPort : 443, newPath);
				else
					return performSocketDownload(downloader, newHost, newPort ? newPort : 80, newPath);
			}
		}
		free(sslBuf);
		br_sslio_close(&ioc);
		socketclose(s);
		return false;
	}

	if (statusCode != 200)
	{
		free(sslBuf);
		br_sslio_close(&ioc);
		socketclose(s);
		return false;
	}

	size_t bodyOffset = headerEndPos + 4;
	if (bodyOffset < headerStr.length())
	{
		size_t leftover = headerStr.length() - bodyOffset;
		downloader->writeData((void*)(headerStr.c_str() + bodyOffset), 1, leftover);
	}

	const size_t RECV_CHUNK_SIZE = 128 * 1024;
	char* recvBuffer = (char*)malloc(RECV_CHUNK_SIZE);
	if (recvBuffer == nullptr)
	{
		free(sslBuf);
		br_sslio_close(&ioc);
		socketclose(s);
		return false;
	}

	while (downloader->mThreadRunning)
	{
		int bytes = br_sslio_read(&ioc, recvBuffer, RECV_CHUNK_SIZE);
		if (bytes > 0)
		{
			downloader->writeData(recvBuffer, 1, bytes);
		}
		else
		{
			break;
		}
	}

	free(recvBuffer);
	free(sslBuf);
	br_sslio_close(&ioc);
	socketclose(s);
	return (downloader->mBytesDownloaded > 0);
}

#endif
