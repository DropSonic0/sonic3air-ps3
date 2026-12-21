#include "oxygen/pch.h"
#include "oxygen/platform/ps3/Ps3SaveData.h"
#include "oxygen/platform/ps3/Ps3SaveIcon.h"

#include <pthread.h>
#include <ppu_intrinsics.h>
#include <sys/timer.h>
#include <sys/sys_time.h>
#include <string>
#include <vector>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <sys/memory.h>
#include <cell/cell_fs.h>
#include <sysutil/sysutil_savedata.h>
#include <sysutil/sysutil_gamecontent.h>
#include <sys/ppu_thread.h>

namespace
{

	const char* kSaveDir = "SONIC3AIR-SAVE";
	const char* kDataFile = "DATA.BIN";

	struct SaveCtx
	{
		std::vector<uint8_t> blob;
		const void* icon;
		unsigned    iconSize;
		int         step;
		bool        noData;
		unsigned    statFileNum;
		time_t      saveMtime;
		SaveCtx() : icon(NULL), iconSize(0), step(0), noData(false), statFileNum(0), saveMtime(0) {}
	};

	const unsigned kBufSize = sizeof(CellSaveDataDirList)* 1 + sizeof(CellSaveDataFileStat)* 8;
	uint8_t g_sysBuf[kBufSize + 256];

	void fillSetBuf(CellSaveDataSetBuf& b)
	{
		memset(&b, 0, sizeof(b));
		b.dirListMax = 1;
		b.fileListMax = 8;
		b.bufSize = sizeof(g_sysBuf);
		b.buf = g_sysBuf;
	}

	const uint32_t kMagic = 0x53334153;
	const uint32_t kVer = 1;
	const size_t   kMaxTotal = 4 * 1024 * 1024;

	const char* kRoots[] = { "storage", "timeattack", "settings.json", "settings_input.json" };
	const size_t kRootCount = sizeof(kRoots) / sizeof(kRoots[0]);

	void put32(std::vector<uint8_t>& o, uint32_t v)
	{
		const uint8_t* p = (const uint8_t*)&v;
		o.insert(o.end(), p, p + 4);
	}

	void put16(std::vector<uint8_t>& o, uint16_t v)
	{
		const uint8_t* p = (const uint8_t*)&v;
		o.insert(o.end(), p, p + 2);
	}

	bool readFile(const std::string& path, std::vector<uint8_t>& out)
	{
		CellFsStat st;
		if (cellFsStat(path.c_str(), &st) != CELL_FS_SUCCEEDED)
			return false;

		int fd;
		if (cellFsOpen(path.c_str(), CELL_FS_O_RDONLY, &fd, NULL, 0) != CELL_FS_SUCCEEDED)
			return false;

		out.resize((size_t)st.st_size);
		uint64_t n = 0;
		int r = CELL_FS_SUCCEEDED;
		if (!out.empty())
			r = cellFsRead(fd, &out[0], out.size(), &n);
		cellFsClose(fd);
		return (r == CELL_FS_SUCCEEDED) && (n == out.size());
	}

	void addEntry(std::vector<uint8_t>& o, uint32_t& count, const std::string& root, const std::string& rel)
	{
		const std::string full = root + "/" + rel;
		CellFsStat st;
		if (cellFsStat(full.c_str(), &st) != CELL_FS_SUCCEEDED)
			return;

		if (st.st_mode & CELL_FS_S_IFDIR)
		{
			int fd;
			if (cellFsOpendir(full.c_str(), &fd) != CELL_FS_SUCCEEDED)
				return;

			CellFsDirent ent;
			uint64_t nread = 0;
			while (cellFsReaddir(fd, &ent, &nread) == CELL_FS_SUCCEEDED && nread > 0)
			{
				if (!strcmp(ent.d_name, ".") || !strcmp(ent.d_name, ".."))
					continue;
				addEntry(o, count, root, rel + "/" + ent.d_name);
			}
			cellFsClosedir(fd);
		}
		else
		{
			std::vector<uint8_t> data;
			if (!readFile(full, data))
				return;
			if (o.size() + data.size() > kMaxTotal)
			{
				return;
			}

			put16(o, (uint16_t)rel.size());
			o.insert(o.end(), rel.begin(), rel.end());
			put32(o, (uint32_t)data.size());
			if (!data.empty())
				o.insert(o.end(), data.begin(), data.end());
			++count;
		}
	}

	std::vector<uint8_t> packTree(const std::string& appDataPath)
	{
		std::vector<uint8_t> o;
		put32(o, kMagic);
		put32(o, kVer);
		const size_t countPos = o.size();
		put32(o, 0);

		uint32_t count = 0;
		for (size_t i = 0; i < kRootCount; ++i)
			addEntry(o, count, appDataPath, kRoots[i]);

		memcpy(&o[countPos], &count, 4);
		return o;
	}

	void mkdirs(const std::string& base, const std::string& rel)
	{
		for (size_t i = 0; i < rel.size(); ++i)
		{
			if (rel[i] == '/')
				cellFsMkdir((base + "/" + rel.substr(0, i)).c_str(), CELL_FS_DEFAULT_CREATE_MODE_1);
		}
	}

	bool unpackTree(const std::string& appDataPath, const std::vector<uint8_t>& b, time_t saveMtime, bool& outAnyLooseFileNewer)
	{
		outAnyLooseFileNewer = false;
		if (b.size() < 12)
			return false;

		uint32_t magic, ver, count;
		memcpy(&magic, &b[0], 4);
		memcpy(&ver, &b[4], 4);
		memcpy(&count, &b[8], 4);
		if (magic != kMagic || ver != kVer)
			return false;

		size_t p = 12;
		for (uint32_t i = 0; i < count; ++i)
		{
			if (p + 2 > b.size()) return false;
			uint16_t pl;
			memcpy(&pl, &b[p], 2);
			p += 2;

			if (p + pl + 4 > b.size()) return false;
			std::string rel((const char*)&b[p], pl);
			p += pl;

			uint32_t sz;
			memcpy(&sz, &b[p], 4);
			p += 4;
			if (p + sz > b.size()) return false;

			bool ok = false;
			if (!rel.empty() && rel[0] != '/' && rel.find("..") == std::string::npos)
			{
				for (size_t k = 0; k < kRootCount; ++k)
				{
					const size_t n = strlen(kRoots[k]);
					if (rel.compare(0, n, kRoots[k]) == 0 && (rel.size() == n || rel[n] == '/'))
						ok = true;
				}
			}
			if (!ok)
			{
				p += sz;
				continue;
			}

			mkdirs(appDataPath, rel);
			const std::string full = appDataPath + "/" + rel;
			CellFsStat st;
			if (saveMtime > 0 && cellFsStat(full.c_str(), &st) == CELL_FS_SUCCEEDED)
			{
				if (st.st_mtime > saveMtime)
				{
					outAnyLooseFileNewer = true;
					p += sz;
					continue;
				}
			}

			int fd;
			if (cellFsOpen(full.c_str(),
				CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &fd, NULL, 0) == CELL_FS_SUCCEEDED)
			{
				uint64_t w = 0;
				if (sz > 0)
					cellFsWrite(fd, &b[p], sz, &w);
				cellFsClose(fd);
			}
			p += sz;
		}
		return true;
	}

	void statSaveCb(CellSaveDataCBResult* res, CellSaveDataStatGet* get, CellSaveDataStatSet* set)
	{
		SaveCtx* ctx = (SaveCtx*)res->userdata;
		ctx->step = 0;

		const int dataKB = (int)((ctx->blob.size() + ctx->iconSize + 1023) / 1024);
		const int needKB = dataKB + get->sysSizeKB - get->sizeKB;
		if (get->hddFreeSizeKB < needKB)
		{
			res->errNeedSizeKB = needKB - get->hddFreeSizeKB;
			res->result = CELL_SAVEDATA_CBRESULT_ERR_NOSPACE;
			return;
		}

		static CellSaveDataSystemFileParam p;
		memset(&p, 0, sizeof(p));
		strncpy(p.title, "Sonic The Hedgehog 3: Angel Island Revisited", sizeof(p.title) - 1);
		strncpy(p.subTitle, "SAVEDATA", sizeof(p.subTitle) - 1);
		strncpy(p.detail, "Settings, input and Time Attack", sizeof(p.detail) - 1);
		strncpy(p.listParam, "S3AIR", sizeof(p.listParam) - 1);
		p.attribute = CELL_SAVEDATA_ATTR_NORMAL;

		set->setParam = &p;
		set->reCreateMode = CELL_SAVEDATA_RECREATE_NO_NOBROKEN;
		set->indicator = NULL;
		res->result = CELL_SAVEDATA_CBRESULT_OK_NEXT;
	}

	void fileSaveCb(CellSaveDataCBResult* res, CellSaveDataFileGet* get, CellSaveDataFileSet* set)
	{
		(void)get;
		SaveCtx* ctx = (SaveCtx*)res->userdata;
		memset(set, 0, sizeof(*set));

		if (ctx->step == 0)
		{
			set->fileOperation = CELL_SAVEDATA_FILEOP_WRITE;
			set->fileType = CELL_SAVEDATA_FILETYPE_NORMALFILE;
			set->fileName = (char*)kDataFile;
			set->fileOffset = 0;
			set->fileSize = (unsigned int)ctx->blob.size();
			set->fileBufSize = (unsigned int)ctx->blob.size();
			set->fileBuf = &ctx->blob[0];
			ctx->step = 1;
			res->result = CELL_SAVEDATA_CBRESULT_OK_NEXT;
		}
		else if (ctx->step == 1 && ctx->icon != NULL)
		{
			set->fileOperation = CELL_SAVEDATA_FILEOP_WRITE;
			set->fileType = CELL_SAVEDATA_FILETYPE_CONTENT_ICON0;
			set->fileSize = ctx->iconSize;
			set->fileBufSize = ctx->iconSize;
			set->fileBuf = (void*)ctx->icon;
			ctx->step = 2;
			res->result = CELL_SAVEDATA_CBRESULT_OK_NEXT;
		}
		else
		{
			res->result = CELL_SAVEDATA_CBRESULT_OK_LAST_NOCONFIRM;
		}
	}

	bool doSave(SaveCtx& ctx)
	{
		CellSaveDataSetBuf sb;
		fillSetBuf(sb);
		const int r = cellSaveDataAutoSave2(CELL_SAVEDATA_VERSION_420, kSaveDir,
			CELL_SAVEDATA_ERRDIALOG_ALWAYS, &sb, statSaveCb, fileSaveCb,
			SYS_MEMORY_CONTAINER_ID_INVALID, &ctx);
		return r == CELL_SAVEDATA_RET_OK;
	}

	void statLoadCb(CellSaveDataCBResult* res, CellSaveDataStatGet* get, CellSaveDataStatSet* set)
	{
		(void)set;
		SaveCtx* ctx = (SaveCtx*)res->userdata;
		ctx->step = 0;
		ctx->blob.clear();
		ctx->noData = false;
		ctx->statFileNum = get->fileListNum;

		if (get->isNewData)
		{
			ctx->noData = true;
			res->result = CELL_SAVEDATA_CBRESULT_ERR_NODATA;
			return;
		}

		ctx->saveMtime = get->dir.st_mtime;
		for (unsigned i = 0; i < get->fileListNum; ++i)
		{
			if (strcmp(get->fileList[i].fileName, kDataFile) == 0)
			{
				ctx->blob.resize((size_t)get->fileList[i].st_size);
				ctx->saveMtime = get->fileList[i].st_mtime;
				break;
			}
		}

		if (ctx->blob.empty())
		{
			ctx->noData = true;
			res->result = CELL_SAVEDATA_CBRESULT_ERR_NODATA;
		}
		else
		{
			res->result = CELL_SAVEDATA_CBRESULT_OK_NEXT;
		}
	}

	void fileLoadCb(CellSaveDataCBResult* res, CellSaveDataFileGet* get, CellSaveDataFileSet* set)
	{
		(void)get;
		SaveCtx* ctx = (SaveCtx*)res->userdata;
		memset(set, 0, sizeof(*set));

		if (ctx->step == 0)
		{
			set->fileOperation = CELL_SAVEDATA_FILEOP_READ;
			set->fileType = CELL_SAVEDATA_FILETYPE_NORMALFILE;
			set->fileName = (char*)kDataFile;
			set->fileOffset = 0;
			set->fileSize = (unsigned int)ctx->blob.size();
			set->fileBufSize = (unsigned int)ctx->blob.size();
			set->fileBuf = &ctx->blob[0];
			ctx->step = 1;
			res->result = CELL_SAVEDATA_CBRESULT_OK_NEXT;
		}
		else
		{
			res->result = CELL_SAVEDATA_CBRESULT_OK_LAST_NOCONFIRM;
		}
	}

	bool doLoad(SaveCtx& ctx)
	{
		CellSaveDataSetBuf sb;
		fillSetBuf(sb);
		const int r = cellSaveDataAutoLoad2(CELL_SAVEDATA_VERSION_420, kSaveDir,
			CELL_SAVEDATA_ERRDIALOG_NONE, &sb, statLoadCb, fileLoadCb,
			SYS_MEMORY_CONTAINER_ID_INVALID, &ctx);

		if (r == CELL_SAVEDATA_RET_OK)
			return !ctx.blob.empty();

		return false;
	}

	std::string sDir;

	void sigEntry(uint64_t& h, const std::string& root, const std::string& rel)
	{
		const std::string full = root + "/" + rel;
		CellFsStat st;
		if (cellFsStat(full.c_str(), &st) != CELL_FS_SUCCEEDED)
			return;

		if (st.st_mode & CELL_FS_S_IFDIR)
		{
			int fd;
			if (cellFsOpendir(full.c_str(), &fd) != CELL_FS_SUCCEEDED)
				return;
			CellFsDirent ent;
			uint64_t nread = 0;
			while (cellFsReaddir(fd, &ent, &nread) == CELL_FS_SUCCEEDED && nread > 0)
			{
				if (!strcmp(ent.d_name, ".") || !strcmp(ent.d_name, ".."))
					continue;
				sigEntry(h, root, rel + "/" + ent.d_name);
			}
			cellFsClosedir(fd);
		}
		else
		{
			uint64_t f = 1469598103934665603ULL;
			for (size_t i = 0; i < rel.size(); ++i) { f ^= (uint8_t)rel[i]; f *= 1099511628211ULL; }
			f ^= (uint64_t)st.st_size + 0x9e3779b97f4a7c15ULL + (f << 6) + (f >> 2);
			f ^= (uint64_t)st.st_mtime + 0x9e3779b97f4a7c15ULL + (f << 6) + (f >> 2);
			h += f;
		}
	}

	uint64_t computeSignature()
	{
		uint64_t h = 0;
		for (size_t i = 0; i < kRootCount; ++i)
			sigEntry(h, sDir, kRoots[i]);
		return h;
	}

	uint64_t nowUs() { return (uint64_t)sys_time_get_system_time(); }

	uint64_t sSavedSig = 0;
	uint64_t sLastSeenSig = 0;
	uint64_t sLastChange = 0;
	uint64_t sLastPoll = 0;
	uint64_t sRetryAt = 0;
	volatile int sSaveAllowed = 1;

	const int kUseThread = 1;

	sys_ppu_thread_t  sThread;
	volatile int      sState = 0;
	volatile int      sResultOk = 0;
	volatile unsigned sResultBytes = 0;
	volatile unsigned sResultMs = 0;
	uint64_t          sPendingSig = 0;

	void saveWorker(uint64_t)
	{
		const uint64_t t0 = nowUs();
		SaveCtx ctx;
		ctx.icon = kSaveIconData;
		ctx.iconSize = kSaveIconSize;
		ctx.blob = packTree(sDir);
		const bool ok = doSave(ctx);
		sResultBytes = (unsigned)ctx.blob.size();
		sResultMs = (unsigned)((nowUs() - t0) / 1000);
		sResultOk = ok ? 1 : 0;
		__lwsync();
		sState = 2;
		sys_ppu_thread_exit(0);
	}

	void reapWorker()
	{
		if (sState != 2)
			return;
		uint64_t exitStatus = 0;
		sys_ppu_thread_join(sThread, &exitStatus);
		sState = 0;
		if (sResultOk)
		{
			sSavedSig = sPendingSig;
		}
		else
		{
			sRetryAt = nowUs() + 10000000ULL;
		}
	}

	void waitWorker()
	{
		while (sState == 1)
			sys_timer_usleep(10000);
		reapWorker();
	}

	bool flushNow()
	{
		const uint64_t t0 = nowUs();
		SaveCtx ctx;
		ctx.icon = kSaveIconData;
		ctx.iconSize = kSaveIconSize;
		ctx.blob = packTree(sDir);
		if (!doSave(ctx))
		{
			sRetryAt = nowUs() + 10000000ULL;
			return false;
		}
		sSavedSig = sLastSeenSig;
		return true;
	}

	void startWorker()
	{
		int mainPrio = 1001;
		sys_ppu_thread_t me;
		if (sys_ppu_thread_get_id(&me) == 0)
			sys_ppu_thread_get_priority(me, &mainPrio);
		int prio = mainPrio + 800;
		if (prio > 3000) prio = 3000;

		sPendingSig = sLastSeenSig;
		sState = 1;
		__lwsync();
		if (sys_ppu_thread_create(&sThread, saveWorker, 0, prio, 256 * 1024,
			SYS_PPU_THREAD_CREATE_JOINABLE, "s3air_save") != 0)
		{
			sState = 0;
			flushNow();
		}
	}

	void setBaseline()
	{
		sLastSeenSig = computeSignature();
		sSavedSig = sLastSeenSig;
		sLastChange = nowUs();
		sLastPoll = sLastChange;
	}

	std::string sDataDir;

	bool ensureDir(const std::string& p)
	{
		CellFsStat st;
		if (cellFsStat(p.c_str(), &st) == CELL_FS_SUCCEEDED)
			return true;
		return cellFsMkdir(p.c_str(), CELL_FS_DEFAULT_CREATE_MODE_1) == CELL_FS_SUCCEEDED;
	}

	bool writeBlob(const std::string& path, const void* data, unsigned size)
	{
		int fd;
		if (cellFsOpen(path.c_str(), CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &fd, NULL, 0) != CELL_FS_SUCCEEDED)
			return false;
		uint64_t w = 0;
		const int r = cellFsWrite(fd, data, size, &w);
		cellFsClose(fd);
		return (r == CELL_FS_SUCCEEDED) && (w == size);
	}

	bool isWritable(const std::string& dir)
	{
		const std::string probe = dir + "/.wtest";
		int fd;
		if (cellFsOpen(probe.c_str(), CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &fd, NULL, 0) != CELL_FS_SUCCEEDED)
			return false;
		cellFsClose(fd);
		cellFsUnlink(probe.c_str());
		return true;
	}

	bool openGameData(std::string& outDir)
	{
		CellGameContentSize size;
		memset(&size, 0, sizeof(size));

		int r = cellGameDataCheck(CELL_GAME_GAMETYPE_GAMEDATA, "SONIC3AIR-DATA", &size);
		if (r == CELL_GAME_RET_NONE)
		{
			const int needKB = size.sysSizeKB + 4096;
			if (size.hddFreeSizeKB < needKB)
			{
				return false;
			}

			CellGameSetInitParams init;
			memset(&init, 0, sizeof(init));
			strncpy(init.title, "Sonic The Hedgehog 3: Angel Island Revisited (Data)", sizeof(init.title) - 1);
			strncpy(init.titleId, "SONIC3AIR", sizeof(init.titleId) - 1);
			strncpy(init.version, "01.00", sizeof(init.version) - 1);

			char tmpContent[256], tmpUsrdir[256];
			memset(tmpContent, 0, sizeof(tmpContent));
			memset(tmpUsrdir, 0, sizeof(tmpUsrdir));
			r = cellGameCreateGameData(&init, tmpContent, tmpUsrdir);
			if (r != CELL_GAME_RET_OK)
			{
				return false;
			}
			ensureDir(std::string(tmpUsrdir) + "/data");
			ensureDir(std::string(tmpUsrdir) + "/mods");
			writeBlob(std::string(tmpContent) + "/ICON0.PNG", kSaveIconData, kSaveIconSize);
		}
		else if (r != CELL_GAME_RET_OK)
		{
			return false;
		}

		char contentInfo[256], usrdir[256];
		memset(contentInfo, 0, sizeof(contentInfo));
		memset(usrdir, 0, sizeof(usrdir));
		r = cellGameContentPermit(contentInfo, usrdir);
		if (r != CELL_GAME_RET_OK)
		{
			return false;
		}

		outDir = usrdir;
		return true;
	}
}


namespace Ps3SaveData
{

void setSaveAllowed(bool allowed)
{
	sSaveAllowed = allowed ? 1 : 0;
}

	const char* getWritableDataDir(const std::string& usrdirFallback)
	{
		std::string dir;
		if (openGameData(dir))
		{
			sDataDir = dir;
		}
		else if (isWritable(usrdirFallback))
		{
			sDataDir = usrdirFallback;
		}
		else
		{
			sDataDir = "/dev_hdd0/tmp/SONIC3AIR";
			ensureDir(sDataDir);
		}
		return sDataDir.c_str();
	}

	void restore(const std::string& appDataDir)
	{
		sDir = appDataDir;

		SaveCtx ctx;
		ctx.icon = kSaveIconData;
		ctx.iconSize = kSaveIconSize;
		bool looseNewer = false;
		if (doLoad(ctx))
		{
			unpackTree(sDir, ctx.blob, ctx.saveMtime, looseNewer);
		}
		else
		{
			ctx.blob = packTree(sDir);
			if (ctx.blob.size() > 12)
			{
				doSave(ctx);
			}
		}

		if (looseNewer)
		{
			ctx.blob = packTree(sDir);
			if (ctx.blob.size() > 12)
			{
				doSave(ctx);
			}
		}

		setBaseline();
	}
	void update()
	{
		if (sDir.empty())
			return;

		reapWorker();

		if (!sSaveAllowed)
			return;

		if (sState != 0)
			return;

		const uint64_t now = nowUs();
		if (now - sLastPoll < 2000000ULL)
			return;
		sLastPoll = now;

		const uint64_t sig = computeSignature();
		if (sig != sLastSeenSig)
		{
			sLastSeenSig = sig;
			sLastChange = now;
			return;
		}

		if (sig != sSavedSig && now - sLastChange >= 2000000ULL && now >= sRetryAt)
		{
			if (kUseThread)
				startWorker();
			else
				flushNow();
		}
	}

	void shutdownFlush()
	{
		if (sDir.empty())
			return;

		waitWorker();

		uint64_t last = computeSignature();
		int stable = 0;
		for (int i = 0; i < 15 && stable < 3; ++i)
		{
			sys_timer_usleep(100000);
			const uint64_t s = computeSignature();
			if (s == last) ++stable; else { stable = 0; last = s; }
		}
		sLastSeenSig = last;
		if (sLastSeenSig != sSavedSig)
			flushNow();
	}
}
