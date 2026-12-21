/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#if defined(RMX_PLATFORM_PS3)

#include <rmxmedia.h>
#include "oxygen/rendering/parts/palette/Palette.h"


class PaletteCollection : public SingleInstance<PaletteCollection>
{
public:
#if defined(RMX_PLATFORM_PS3)
	~PaletteCollection();
#endif

	void clear();
	void loadPalettes();

	void addSpritePalettes();

	const PaletteBase* getPalette(uint64 key, uint8 line) const;
	inline const std::unordered_map<uint64, PaletteBase>& getAllPalettes() const  { return mPalettes; }

	inline uint32 getGlobalChangeCounter() const  { return mGlobalChangeCounter; }

private:
	void loadPalettesInDirectory(const std::wstring& path, bool isModded);
	int loadPaletteFile(const std::wstring& fullPath, const std::wstring& filename, const BitFlagSet<PaletteBase::Properties>& properties);
	int addPalettesFromBitmap(Bitmap& bitmap, const std::wstring& filename, const BitFlagSet<PaletteBase::Properties>& properties);

#if defined(RMX_PLATFORM_PS3)
	struct LazyPaletteFile
	{
		uint32 mDirectoryIndex = 0;
		std::wstring mFilename;
		bool mLoaded = false;
		bool mFailed = false;
		uint32 mNumLines = 0;
		uint32 mLastUsedTick = 0;
	};
	const PaletteBase* getLazyPalette(uint64 key, uint8 line);

	struct PrefetchEntry
	{
		Bitmap* mBitmap = nullptr;
	};

	class PrefetchThread : public rmx::ThreadBase
	{
	public:
		PrefetchThread(PaletteCollection& owner) : mOwner(owner) {}
		void queueFile(uint64 key, const std::wstring& fullPath);
		void clearQueue();
	protected:
		void threadFunc() override;
	private:
		struct Job
		{
			uint64 mKey = 0;
			std::wstring mFullPath;
		};
		PaletteCollection& mOwner;
		std::vector<Job> mQueue;
		rmx::Mutex mQueueMutex;
	};

	void requestPrefetchAhead(const LazyPaletteFile& file);
	Bitmap* takePrefetchedBitmap(uint64 key);
	void processPrefetchJob(uint64 key, const std::wstring& fullPath);
	void purgePrefetchedBitmaps();
#endif

private:
	std::unordered_map<uint64, PaletteBase> mPalettes;
	std::unordered_map<uint64, PaletteBase*> mRedirections;
	uint32 mGlobalChangeCounter = 0;

#if defined(RMX_PLATFORM_PS3)
	std::unordered_map<uint64, LazyPaletteFile> mLazyPaletteFiles;
	std::vector<std::wstring> mLazyDirectories;
	std::vector<uint64> mLazyLoadedKeys;
	uint32 mLazyTick = 0;

	PrefetchThread* mPrefetchThread = nullptr;
	rmx::Mutex mPrefetchMutex;
	std::unordered_map<uint64, PrefetchEntry> mPrefetch;
#endif
};
#else

#include "oxygen/rendering/parts/palette/Palette.h"


class PaletteCollection : public SingleInstance<PaletteCollection>
{
public:
	void clear();
	void loadPalettes();

	const PaletteBase* getPalette(uint64 key, uint8 line) const;
	inline const std::unordered_map<uint64, PaletteBase>& getAllPalettes() const  { return mPalettes; }

	inline uint32 getGlobalChangeCounter() const  { return mGlobalChangeCounter; }

private:
	void loadPalettesInDirectory(const std::wstring& path, bool isModded);
	void addSpritePalettes();

private:
	std::unordered_map<uint64, PaletteBase> mPalettes;
	std::unordered_map<uint64, PaletteBase*> mRedirections;
	uint32 mGlobalChangeCounter = 0;
};

#endif
