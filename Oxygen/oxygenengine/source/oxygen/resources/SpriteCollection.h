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
#include "oxygen/rendering/sprite/ComponentSprite.h"
#include "oxygen/rendering/sprite/PaletteSprite.h"

class EmulatorInterface;
class Mod;
class SpriteDump;


class SpriteCollection : public SingleInstance<SpriteCollection>
{
	friend class PaletteCollection;

public:
	enum class ROMSpriteEncoding : uint8
	{
		NONE = 0,
		CHARACTER = 1,
		OBJECT = 2,
		KOSINSKI = 3
	};

	struct ROMSpriteData
	{
		uint32 mPatternsBaseAddress = 0;
		uint32 mTableAddress = 0;
		uint32 mMappingOffset = 0;
		uint8  mAnimationSprite = 0;
		ROMSpriteEncoding mEncoding = ROMSpriteEncoding::NONE;
		int16  mIndexOffset = 0;

		void serialize(VectorBinarySerializer& serializer);
		uint64 getKey() const;
	};

	struct SourceInfo
	{
		enum class Type : uint8
		{
			UNKNOWN,
			SPRITE_FILE,
			ROM_DATA
		};

		Type mType = Type::UNKNOWN;
		ROMSpriteData mROMSpriteData;
		std::string mSourceIdentifier;
		const Mod* mMod = nullptr;
	};

	struct Item
	{
		uint64 mKey = 0;
		bool mUsesComponentSprite = false;
		SpriteBase* mSprite = nullptr;
		uint32 mChangeCounter = 0;
		Item* mRedirect = nullptr;
		SourceInfo mSourceInfo;
		bool mGotDumped = false;

		uint64 mLazyGroupKey = 0;
		uint64 mLazySourceGroupKey = 0;
		uint32 mLastUsedFrame = 0;
		uint32 mLastUsedMs = 0;
		Recti mLazyRect;
		Vec2i mLazyCenter;
		std::vector<uint64> mTileKeys;
		Vec2i mTileGrid;
		int   mTileSize = 0;
		uint64 mTileParentKey = 0;

#if defined(RMX_PLATFORM_PS3)
		uint32 mLazyFirstRequestFrame = 0;
#endif
	};

#if defined(RMX_PLATFORM_PS3)
	struct PackedTile
	{
		uint8 mMode = 0;
		int mWidth = 0;
		int mHeight = 0;
		std::vector<uint32> mPalette;
		std::vector<uint8> mIndices;
		std::vector<uint32> mRaw;
	};

	struct TiledImage
	{
		std::wstring mFilePath;
		Vec2i mSize;
		int mTileSize = 0;
		int mTilesX = 0;
		int mTilesY = 0;
		bool mPacked = false;
		bool mPackFailed = false;
		std::vector<PackedTile> mTiles;
	};
#endif

public:
	SpriteCollection();
	~SpriteCollection();

	void clear();
	void loadAllSpriteDefinitions();

	bool hasSprite(uint64 key) const;
	const Item* getSprite(uint64 key);
	const Item* getTiledSprite(uint64 key);
	void reloadReleasedSprite(uint64 key);

	void advanceFrame();
	inline uint32 getFrameCounter() const  { return mFrameCounter; }
	inline uint32 getNowMs() const  { return mNowMs; }
	size_t unloadUnusedSprites(uint32 maxAgeFrames, uint32 maxReloadCostMs, std::vector<uint64>& outUnloadedKeys);
	Item& getOrCreatePaletteSprite(uint64 key);
	Item& getOrCreateComponentSprite(uint64 key);

	inline const std::unordered_map<uint64, Item>& getAllSprites() const  { return mSpriteItems; }

	Item& setupSpriteFromROM(EmulatorInterface& emulatorInterface, const ROMSpriteData& romSpriteData, uint8 atex);

	void clearRedirect(uint64 sourceKey);
	void setupRedirect(uint64 sourceKey, uint64 targetKey);

	inline uint32 getGlobalChangeCounter() const  { return mGlobalChangeCounter; }

	SpriteDump& getSpriteDump();
	void dumpSprite(uint64 key, std::string_view categoryKey, uint8 spriteNumber, uint8 atex);

private:
	struct SpritePalette
	{
		const Item* mItem = nullptr;
		std::vector<uint32> mColors;
	};

	struct LazyGroup
	{
		std::wstring mFilePath;
		std::vector<uint64> mItemKeys;
		bool mLoaded = false;
		uint32 mLoadMs = 0;
		bool mIsPalette = false;
		uint64 mFirstPaletteKey = 0;
		bool mLowMemLogged = false;
		uint64 mTileImageKey = 0;
		int mTileIndex = 0;
	};

private:
	Item& createItem(uint64 key);
	void loadSpriteDefinitions(const std::wstring& path, const Mod* mod);
	void addSpritePalette(uint64 paletteKey, const Item& item, std::vector<uint32>& palette);
	void loadLazyGroup(uint64 groupKey);

private:
	std::unordered_map<uint64, Item> mSpriteItems;

	std::unordered_map<uint64, SpritePalette> mSpritePalettes;
	std::unordered_map<uint64, uint64> mPaletteRedirections;
	std::unordered_map<uint64, LazyGroup> mLazyGroups;

	SpriteDump* mSpriteDump = nullptr;
	uint32 mGlobalChangeCounter = 0;
	uint32 mFrameCounter = 0;
	uint32 mNowMs = 0;
	size_t mNumTiledSprites = 0;
#if defined(RMX_PLATFORM_PS3)
private:
	struct PendingPaletteLoad
	{
		uint64 mGroupKey = 0;
		uint64 mFirstPaletteKey = 0;
		bool mFailed = false;
		std::vector<uint32> mPalette;
		std::vector<uint64> mItemKeys;
		std::vector<PaletteBitmap*> mBitmaps;
	};
	std::vector<PendingPaletteLoad> mPendingPaletteLoads;
	void loadLazyPaletteGroup(LazyGroup& group, uint64 groupKey);
	void processPendingLazyPalettes();

	class LazyLoadThread : public rmx::ThreadBase
	{
	public:
		LazyLoadThread(SpriteCollection& owner) : mOwner(owner) {}
		void queueGroup(uint64 groupKey);
		void clearQueue();
	protected:
		void threadFunc() override;
	private:
		SpriteCollection& mOwner;
		std::vector<uint64> mQueue;
		std::unordered_set<uint64> mQueuedSet;
		rmx::Mutex mQueueMutex;
	};
	LazyLoadThread* mLazyLoadThread = nullptr;
	rmx::Mutex mLazyDataMutex;
	void requestLazyGroupAsync(uint64 groupKey);
	void processLazyGroupInWorker(uint64 groupKey);
	std::unordered_map<uint64, TiledImage> mTiledImages;
	bool setupTiledSprite(Item& parent, uint64 spriteKey, const std::wstring& fullpath, const Vec2i& center, const Mod* mod);
	void packTiledImage(TiledImage& image);
	void loadTileGroup(LazyGroup& group, uint64 groupKey);
#endif
};
#else

#include <rmxmedia.h>
#include "oxygen/rendering/sprite/ComponentSprite.h"
#include "oxygen/rendering/sprite/PaletteSprite.h"

class EmulatorInterface;
class Mod;
class SpriteDump;


class SpriteCollection : public SingleInstance<SpriteCollection>
{
friend class PaletteCollection;	// For direct access to mSpritePalettes

public:
	enum class ROMSpriteEncoding : uint8
	{
		NONE		= 0,
		CHARACTER	= 1,
		OBJECT		= 2,
		KOSINSKI	= 3
	};

	struct ROMSpriteData
	{
		uint32 mPatternsBaseAddress = 0;
		uint32 mTableAddress = 0;
		uint32 mMappingOffset = 0;
		uint8  mAnimationSprite = 0;
		ROMSpriteEncoding mEncoding = ROMSpriteEncoding::NONE;
		int16  mIndexOffset = 0;

		void serialize(VectorBinarySerializer& serializer);
		uint64 getKey() const;
	};

	struct SourceInfo
	{
		enum class Type : uint8
		{
			UNKNOWN,
			SPRITE_FILE,
			ROM_DATA
		};

		Type mType = Type::UNKNOWN;
		ROMSpriteData mROMSpriteData;	// Only for type ROM_DATA
		std::string mSourceIdentifier;	// Only for type SPRITE_FILE
		const Mod* mMod = nullptr;		// Only for type SPRITE_FILE
	};

	struct Item
	{
		uint64 mKey = 0;
		bool mUsesComponentSprite = false;
		SpriteBase* mSprite = nullptr;
		uint32 mChangeCounter = 0;
		Item* mRedirect = nullptr;
		SourceInfo mSourceInfo;
		bool mGotDumped = false;
	};

public:
	SpriteCollection();
	~SpriteCollection();

	void clear();
	void loadAllSpriteDefinitions();

	bool hasSprite(uint64 key) const;
	const Item* getSprite(uint64 key);
	Item& getOrCreatePaletteSprite(uint64 key);
	Item& getOrCreateComponentSprite(uint64 key);

	inline const std::unordered_map<uint64, Item>& getAllSprites() const  { return mSpriteItems; }

	Item& setupSpriteFromROM(EmulatorInterface& emulatorInterface, const ROMSpriteData& romSpriteData, uint8 atex);

	void clearRedirect(uint64 sourceKey);
	void setupRedirect(uint64 sourceKey, uint64 targetKey);

	inline uint32 getGlobalChangeCounter() const  { return mGlobalChangeCounter; }

	SpriteDump& getSpriteDump();
	void dumpSprite(uint64 key, std::string_view categoryKey, uint8 spriteNumber, uint8 atex);

private:
	struct SpritePalette
	{
		const Item* mItem = nullptr;
		std::vector<uint32> mColors;
	};

private:
	Item& createItem(uint64 key);
	void loadSpriteDefinitions(const std::wstring& path, const Mod* mod);
	void addSpritePalette(uint64 paletteKey, const Item& item, std::vector<uint32>& palette);

private:
	std::unordered_map<uint64, Item> mSpriteItems;

	std::unordered_map<uint64, SpritePalette> mSpritePalettes;
	std::unordered_map<uint64, uint64> mPaletteRedirections;

	SpriteDump* mSpriteDump = nullptr;
	uint32 mGlobalChangeCounter = 0;
};

#endif
