/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#if defined(RMX_PLATFORM_PS3)

#include "oxygen/resources/SpriteCollection.h"
#include "oxygen/application/Configuration.h"
#include "oxygen/application/EngineMain.h"
#include "oxygen/application/modding/ModManager.h"
#include "oxygen/helper/FileHelper.h"
#include "oxygen/helper/JsonHelper.h"
#include "oxygen/rendering/sprite/SpriteDump.h"
#include "oxygen/rendering/utils/Kosinski.h"
#include "oxygen/simulation/EmulatorInterface.h"
#include "oxygen/simulation/LemonScriptRuntime.h"
#include "oxygen/resources/PaletteCollection.h"

#if defined(RMX_PLATFORM_PS3)
#include <sys/sys_time.h>
#include <sys/memory.h>
#include <cstdio>
#include <sys/ppu_thread.h>
#include <sys/timer.h>
#endif

#define LAZY_PALETTE_SPRITES 1
#define LAZY_PALETTE_UNLOAD_DELAY_MS (3 * 60 * 1000)
#define LAZY_PALETTE_MEMORY_GUARD 1

#ifdef DEBUG
#endif


namespace
{

	bool isHexDigit(char ch)
	{
		return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
	}

	uint64 getSpriteKey(std::string_view identifier)
	{
		if (identifier.length() >= 3 && identifier[0] == '0' && identifier[1] == 'x')
		{
			bool isHex = true;
			for (int i = 2; i < (int)identifier.length(); ++i)
			{
				if (!isHexDigit(identifier[i]))
				{
					isHex = false;
					break;
				}
			}
			if (isHex)
			{
				return rmx::parseInteger(identifier);
			}
		}

		return rmx::getMurmur2_64(identifier);
	}

#if defined(RMX_PLATFORM_PS3)
	int getAvailableMemoryMB()
	{
		sys_memory_info_t memoryInfo;
		if (sys_memory_get_user_memory_size(&memoryInfo) != 0)
			return -1;
		uint64_t freeBytes = memoryInfo.available_user_memory;
		malloc_managed_size mms;
		if (malloc_stats_fast(&mms) == 0 && mms.current_system_size > mms.current_inuse_size)
			freeBytes += (mms.current_system_size - mms.current_inuse_size);
		return (int)(freeBytes / (1024 * 1024));
	}

	bool loadPNGRepeatedX(Bitmap& outTile, int& outRepeatCount, const std::wstring& filename, const Vec2i& expectedSize)
	{
		std::vector<uint8> content;
		if (!FTX::FileSystem->readFile(filename, content) || content.empty())
			return false;

		return rmx::BitmapCodecPNG::decodeRepeatedX(outTile, outRepeatCount, &content[0], content.size(), expectedSize, 64);
	}

	typedef SpriteCollection::PackedTile PackedTile;

#define TILED_SPRITE_TILE_SIZE		256
#define TILED_SPRITE_MIN_PIXELS		4000000
#define TILED_SPRITE_MIN_FILE_BYTES	(256 * 1024)
#define TILED_SPRITE_PROBE_FILE_BYTES	(16 * 1024)

	struct TileBuilder
	{
		uint32 mPalette[256];
		uint16 mHashTable[512];
		int mNumColors = 0;
		uint32 mLastColor = 0;
		int mLastIndex = -1;
		bool mOverflow = false;
		int mWidth = 0;
		int mHeight = 0;
		std::vector<uint8> mIndices;
		std::vector<uint32> mRaw;

		void reset(int width, int height)
		{
			mWidth = width;
			mHeight = height;
			mNumColors = 0;
			mLastColor = 0;
			mLastIndex = -1;
			mOverflow = false;
			memset(mHashTable, 0, sizeof(mHashTable));
			mIndices.resize((size_t)width * (size_t)height);
			std::vector<uint32>().swap(mRaw);
		}

		void switchToRaw(int rowInTile, int pixelsDoneInRow)
		{
			mRaw.resize((size_t)mWidth * (size_t)mHeight);
			const size_t done = (size_t)rowInTile * mWidth + pixelsDoneInRow;
			for (size_t i = 0; i < done; ++i)
				mRaw[i] = mPalette[mIndices[i]];
			mOverflow = true;
			std::vector<uint8>().swap(mIndices);
		}

		void addRow(const uint32* src, int rowInTile)
		{
			if (mOverflow)
			{
				memcpy(&mRaw[(size_t)rowInTile * mWidth], src, (size_t)mWidth * 4);
				return;
			}

			uint8* dst = &mIndices[(size_t)rowInTile * mWidth];
			for (int i = 0; i < mWidth; ++i)
			{
				const uint32 color = src[i];
				if (mLastIndex >= 0 && color == mLastColor)
				{
					dst[i] = (uint8)mLastIndex;
					continue;
				}

				uint32 slot = (color * 2654435761u) >> 23;
				int index = -1;
				while (true)
				{
					const uint16 entry = mHashTable[slot];
					if (entry == 0)
						break;
					if (mPalette[entry - 1] == color)
					{
						index = entry - 1;
						break;
					}
					slot = (slot + 1) & 511;
				}

				if (index < 0)
				{
					if (mNumColors >= 256)
					{
						switchToRaw(rowInTile, i);
						memcpy(&mRaw[(size_t)rowInTile * mWidth + i], &src[i], (size_t)(mWidth - i) * 4);
						return;
					}
					index = mNumColors++;
					mPalette[index] = color;
					mHashTable[slot] = (uint16)(index + 1);
				}
				mLastColor = color;
				mLastIndex = index;
				dst[i] = (uint8)index;
			}
		}

		void finish(PackedTile& out)
		{
			out.mWidth = mWidth;
			out.mHeight = mHeight;
			if (mOverflow)
			{
				out.mMode = 2;
				out.mRaw.swap(mRaw);
				return;
			}

			bool anyVisible = false;
			for (int i = 0; i < mNumColors; ++i)
			{
				if ((mPalette[i] >> 24) != 0)
				{
					anyVisible = true;
					break;
				}
			}
			if (!anyVisible)
			{
				out.mMode = 0;
				return;
			}
			out.mMode = 1;
			out.mPalette.assign(mPalette, mPalette + mNumColors);
			out.mIndices.assign(mIndices.begin(), mIndices.end());
		}
	};

	class TilePacker : public rmx::IPNGLineReceiver
	{
	public:
		TilePacker(int tileSize, int imageWidth, int imageHeight, std::vector<PackedTile>& outTiles) :
			mTileSize(tileSize), mWidth(imageWidth), mHeight(imageHeight), mTiles(outTiles)
		{
			mTilesX = (imageWidth + tileSize - 1) / tileSize;
			mTilesY = (imageHeight + tileSize - 1) / tileSize;
		}

		bool onImageStart(int width, int height) override
		{
			if (width != mWidth || height != mHeight)
				return false;
			mTiles.clear();
			mTiles.resize((size_t)mTilesX * (size_t)mTilesY);
			mBuilders.resize((size_t)mTilesX);
			return true;
		}

		bool onLine(int line, const uint32* pixels) override
		{
			const int ty = line / mTileSize;
			const int row = line - ty * mTileSize;
			if (row == 0)
			{
				const int bandHeight = std::min(mTileSize, mHeight - ty * mTileSize);
				for (int tx = 0; tx < mTilesX; ++tx)
					mBuilders[tx].reset(std::min(mTileSize, mWidth - tx * mTileSize), bandHeight);
			}

			for (int tx = 0; tx < mTilesX; ++tx)
				mBuilders[tx].addRow(pixels + tx * mTileSize, row);

			if (row == mBuilders[0].mHeight - 1)
			{
				for (int tx = 0; tx < mTilesX; ++tx)
					mBuilders[tx].finish(mTiles[(size_t)ty * mTilesX + tx]);
			}
			return true;
		}

	private:
		int mTileSize = 0;
		int mWidth = 0;
		int mHeight = 0;
		int mTilesX = 0;
		int mTilesY = 0;
		std::vector<PackedTile>& mTiles;
		std::vector<TileBuilder> mBuilders;
	};

	void unpackTile(const PackedTile& tile, uint32* dst)
	{
		if (tile.mMode == 1)
		{
			const size_t count = (size_t)tile.mWidth * (size_t)tile.mHeight;
			for (size_t i = 0; i < count; ++i)
				dst[i] = tile.mPalette[tile.mIndices[i]];
		}
		else if (tile.mMode == 2)
		{
			memcpy(dst, &tile.mRaw[0], tile.mRaw.size() * 4);
		}
	}
#endif

	void decodeROMSpriteData(EmulatorInterface& emulatorInterface, std::vector<RenderUtils::PatternPixelContent>& patternBuffer, uint32 patternsBaseAddress, uint32 patternAddress, SpriteCollection::ROMSpriteEncoding encoding)
	{
		switch (encoding)
		{
		case SpriteCollection::ROMSpriteEncoding::NONE:
		{
														  const uint16 numPatterns = patternAddress;
														  RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getMemoryPointer(patternsBaseAddress, false, numPatterns * 0x20), numPatterns);
														  break;
		}

		case SpriteCollection::ROMSpriteEncoding::CHARACTER:
		{
															   int numSprites = emulatorInterface.readMemory16(patternAddress);
															   uint32 address = patternAddress + 2;

															   for (int i = 0; i < numSprites; ++i)
															   {
																   const uint16 data = emulatorInterface.readMemory16(address);
																   address += 2;

																   uint32 src = patternsBaseAddress + (data & 0x0fff) * 0x20;
																   const uint16 numPatterns = ((data & 0xf000) >> 12) + 1;

																   RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getRom() + src, numPatterns);
															   }
															   break;
		}

		case SpriteCollection::ROMSpriteEncoding::OBJECT:
		{
															int numSprites = emulatorInterface.readMemory16(patternAddress) + 1;
															uint32 address = patternAddress + 2;

															for (int i = 0; i < numSprites; ++i)
															{
																const uint16 data = emulatorInterface.readMemory16(address);
																address += 2;

																uint32 src = patternsBaseAddress + (data & 0x7ff0) * 2;
																const uint16 numPatterns = (data & 0x000f) + 1;

																RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getRom() + src, numPatterns);
															}
															break;
		}

		case SpriteCollection::ROMSpriteEncoding::KOSINSKI:
		{
															  uint8 buffer[0x1000];

															  uint16 size = emulatorInterface.readMemory16(patternsBaseAddress);
															  if (size == 0xa000)
																  size = 0x8000;
															  uint32 inputAddress = patternsBaseAddress + 2;

															  while (size > 0)
															  {
																  uint8* pointer = buffer;
																  Kosinski::decompress(emulatorInterface, pointer, inputAddress);

																  const uint16 bytes = std::min<uint16>(size, 0x1000);
																  RMX_ASSERT((bytes & 0x1f) == 0, "Expected decompressed data size to be divisible by 0x20");
																  RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, buffer, bytes / 0x20);

																  if (size < 0x1000)
																	  break;

																  size -= bytes;
																  inputAddress += 8;
															  }
															  break;
		}
		}
	}

	void createPaletteSpriteFromROM(EmulatorInterface& emulatorInterface, PaletteSprite& paletteSprite, uint32 patternsBaseAddress, uint32 patternAddress, uint32 mappingAddress, SpriteCollection::ROMSpriteEncoding encoding, int16 indexOffset)
	{
		static std::vector<RenderUtils::PatternPixelContent> patternBuffer;
		patternBuffer.clear();
		decodeROMSpriteData(emulatorInterface, patternBuffer, patternsBaseAddress, patternAddress, encoding);

		static std::vector<RenderUtils::SinglePattern> patterns;
		patterns.clear();
		if (!patternBuffer.empty())
		{
			EmulatorInterface& emulatorInterface = EmulatorInterface::instance();
			const int count = emulatorInterface.readMemory16(mappingAddress);
			uint32 address = mappingAddress + 2;

			for (int i = 0; i < count; ++i)
			{
				RenderUtils::fillPatternsFromSpriteData(patterns, emulatorInterface.getRom() + address, patternBuffer, indexOffset);
				address += 6;
			}
		}

		paletteSprite.createFromSpritePatterns(patterns);
	}

	void createPaletteSpriteFromROM(EmulatorInterface& emulatorInterface, PaletteSprite& paletteSprite, uint32 patternsBaseAddress, uint32 tableAddress, uint32 mappingOffset, uint8 animationSprite, SpriteCollection::ROMSpriteEncoding encoding, int16 indexOffset)
	{
		const uint32 patternAddress = (encoding == SpriteCollection::ROMSpriteEncoding::NONE || encoding == SpriteCollection::ROMSpriteEncoding::KOSINSKI) ? tableAddress : (tableAddress + emulatorInterface.readMemory16(tableAddress + animationSprite * 2));
		const uint32 mappingAddress = mappingOffset + emulatorInterface.readMemory16(mappingOffset + animationSprite * 2);

		createPaletteSpriteFromROM(emulatorInterface, paletteSprite, patternsBaseAddress, patternAddress, mappingAddress, encoding, indexOffset);
	}

}



void SpriteCollection::ROMSpriteData::serialize(VectorBinarySerializer& serializer)
{
	serializer.serialize(mPatternsBaseAddress);
	serializer.serialize(mTableAddress);
	serializer.serialize(mMappingOffset);
	serializer.serialize(mAnimationSprite);
	serializer.serializeAs<uint8>(mEncoding);
	serializer.serialize(mIndexOffset);
}

uint64 SpriteCollection::ROMSpriteData::getKey() const
{
	return (((uint64)mPatternsBaseAddress) << 42) ^ (((uint64)mTableAddress) << 25) ^ (((uint64)mMappingOffset) << 8) ^ (uint64)mAnimationSprite;
}


SpriteCollection::SpriteCollection()
{
#if defined(RMX_PLATFORM_PS3)
	mLazyLoadThread = new LazyLoadThread(*this);
	mLazyLoadThread->startThread();
#endif
}

SpriteCollection::~SpriteCollection()
{
#if defined(RMX_PLATFORM_PS3)
	if (mLazyLoadThread)
	{
		mLazyLoadThread->signalStopThread(true);
		delete mLazyLoadThread;
		mLazyLoadThread = nullptr;
	}
#endif
	clear();
}

#if defined(RMX_PLATFORM_PS3)

void SpriteCollection::LazyLoadThread::queueGroup(uint64 groupKey)
{
	mQueueMutex.lock();
	if (mQueuedSet.find(groupKey) == mQueuedSet.end())
	{
		mQueuedSet.insert(groupKey);
		mQueue.push_back(groupKey);
	}
	mQueueMutex.unlock();
}

void SpriteCollection::LazyLoadThread::clearQueue()
{
	mQueueMutex.lock();
	mQueue.clear();
	mQueuedSet.clear();
	mQueueMutex.unlock();
}

void SpriteCollection::LazyLoadThread::threadFunc()
{
#if defined(RMX_PLATFORM_PS3)
	sys_ppu_thread_t myThreadId;
	sys_ppu_thread_get_id(&myThreadId);
	sys_ppu_thread_set_priority(myThreadId, 1500);
#endif

	while (mShouldBeRunning)
	{
		uint64 groupKey = 0;
		mQueueMutex.lock();
		if (!mQueue.empty())
		{
			groupKey = mQueue.front();
			mQueue.erase(mQueue.begin());
			mQueuedSet.erase(groupKey);
		}
		mQueueMutex.unlock();

		if (groupKey != 0)
		{
			mOwner.processLazyGroupInWorker(groupKey);
#if defined(RMX_PLATFORM_PS3)
			sys_timer_usleep(1000);
#endif
		}
		else
		{
			SDL_Delay(5);
		}
	}
}

void SpriteCollection::requestLazyGroupAsync(uint64 groupKey)
{
	if (mLazyLoadThread)
	{
		mLazyLoadThread->queueGroup(groupKey);
	}
	else
	{
		loadLazyGroup(groupKey);
	}
}

void SpriteCollection::processLazyGroupInWorker(uint64 groupKey)
{
	loadLazyGroup(groupKey);
}

void SpriteCollection::loadLazyPaletteGroup(LazyGroup& group, uint64 groupKey)
{
#if LAZY_PALETTE_MEMORY_GUARD
	const uint64 fileBytes = FTX::FileSystem->getFileSize(group.mFilePath);
	const int freeMB = getAvailableMemoryMB();
	if (freeMB >= 0 && (int)(fileBytes * 3 / (1024 * 1024)) + 8 >= freeMB)
	{
		group.mLoaded = false;
		return;
	}
#endif
	const uint64 startTime = (uint64)sys_time_get_system_time();

	PendingPaletteLoad pending;
	pending.mGroupKey = groupKey;
	pending.mFirstPaletteKey = group.mFirstPaletteKey;

	std::vector<Item*> items;
	for (const uint64 itemKey : group.mItemKeys)
	{
		Item* item = mapFind(mSpriteItems, itemKey);
		if (nullptr != item && item->mLazyGroupKey == groupKey && nullptr != item->mSprite && !item->mUsesComponentSprite)
			items.push_back(item);
	}

	PaletteBitmap sheet;
	const bool loaded = !items.empty() && FileHelper::loadPaletteBitmap(sheet, group.mFilePath, &pending.mPalette);
	pending.mFailed = !loaded;

	const bool stealSheet = (items.size() == 1 && items[0]->mLazyRect.width == 0);
	for (Item* item : items)
	{
		PaletteBitmap* bitmap = nullptr;
		if (loaded)
		{
			bitmap = new PaletteBitmap();
			if (stealSheet)
				bitmap->swap(sheet);
			else if (item->mLazyRect.width != 0)
				bitmap->copy(sheet, item->mLazyRect);
			else
				bitmap->copy(sheet);
		}
		pending.mItemKeys.push_back(item->mKey);
		pending.mBitmaps.push_back(bitmap);
	}

	mLazyDataMutex.lock();
	mPendingPaletteLoads.push_back(pending);
	mLazyDataMutex.unlock();

	const double elapsedMs = (double)((uint64)sys_time_get_system_time() - startTime) / 1000.0;
	group.mLoadMs = (uint32)elapsedMs;
}

void SpriteCollection::processPendingLazyPalettes()
{
	std::vector<PendingPaletteLoad> done;
	mLazyDataMutex.lock();
	done.swap(mPendingPaletteLoads);
	mLazyDataMutex.unlock();

	bool addedPalettes = false;

	for (PendingPaletteLoad& p : done)
	{
		if (!p.mFailed && !p.mPalette.empty() && p.mFirstPaletteKey != 0)
		{
			Item* firstItem = mapFind(mSpriteItems, p.mFirstPaletteKey);
			if (nullptr != firstItem)
			{
				addSpritePalette(p.mFirstPaletteKey, *firstItem, p.mPalette);
				addedPalettes = true;
			}
		}

		for (size_t i = 0; i < p.mItemKeys.size(); ++i)
		{
			PaletteBitmap* bitmap = p.mBitmaps[i];
			Item* item = mapFind(mSpriteItems, p.mItemKeys[i]);
			if (nullptr != item && item->mLazyGroupKey == p.mGroupKey && nullptr != item->mSprite && !item->mUsesComponentSprite)
			{
				if (nullptr != bitmap && bitmap->nonEmpty())
				{
					if (item->mKey != p.mFirstPaletteKey)
					{
						addSpritePalette(item->mKey, *item, p.mPalette);
						addedPalettes = true;
					}

					static_cast<PaletteSprite*>(item->mSprite)->createFromBitmap(std::move(*bitmap), -item->mLazyCenter);
					++item->mChangeCounter;
					item->mLastUsedMs = mNowMs;
				}
				item->mLazyGroupKey = 0;
			}
			delete bitmap;
		}
		{
			LazyGroup* grp = mapFind(mLazyGroups, p.mGroupKey);
			if (nullptr != grp)
			{
				const std::wstring& fp = grp->mFilePath;
				size_t dotPos = fp.rfind(L'.');
				if (dotPos != std::wstring::npos && dotPos > 0)
				{
					size_t numEnd = dotPos;
					size_t numStart = numEnd;
					while (numStart > 0 && fp[numStart - 1] >= L'0' && fp[numStart - 1] <= L'9')
						--numStart;
					if (numStart < numEnd)
					{
						const size_t numLen = numEnd - numStart;
						long long frameNum = 0;
						for (size_t i = numStart; i < numEnd; ++i)
							frameNum = frameNum * 10 + (fp[i] - L'0');
						++frameNum;
						wchar_t numBuf[32];
						swprintf(numBuf, 32, L"%0*d", (int)numLen, (int)frameNum);
						std::wstring nextPath = fp.substr(0, numStart) + numBuf + fp.substr(dotPos);
						const uint64 nextGroupKey = rmx::getMurmur2_64(nextPath);
						LazyGroup* nextGroup = mapFind(mLazyGroups, nextGroupKey);
						if (nullptr != nextGroup && !nextGroup->mLoaded)
							requestLazyGroupAsync(nextGroupKey);
					}
				}
			}
		}
	}

	if (addedPalettes)
	{
		mPaletteRedirections.clear();

		PaletteCollection::instance().addSpritePalettes();
	}
}
#endif

void SpriteCollection::advanceFrame()
{
	++mFrameCounter;
#if defined(RMX_PLATFORM_PS3)
	mNowMs = (uint32)((uint64)sys_time_get_system_time() / 1000);
	processPendingLazyPalettes();
#endif
}

void SpriteCollection::clear()
{
	for (auto& pair : mSpriteItems)
	{
		delete pair.second.mSprite;
	}
	std::unordered_map<uint64, Item>().swap(mSpriteItems);
	std::unordered_map<uint64, SpritePalette>().swap(mSpritePalettes);
	std::unordered_map<uint64, uint64>().swap(mPaletteRedirections);
	std::unordered_map<uint64, LazyGroup>().swap(mLazyGroups);
	mNumTiledSprites = 0;
#if defined(RMX_PLATFORM_PS3)
	std::unordered_map<uint64, TiledImage>().swap(mTiledImages);
#endif
	++mGlobalChangeCounter;
#if defined(RMX_PLATFORM_PS3)
	processPendingLazyPalettes();
#endif

}

void SpriteCollection::loadAllSpriteDefinitions()
{
	loadSpriteDefinitions(L"data/sprites", nullptr);

	for (const Mod* mod : ModManager::instance().getActiveMods())
	{
		loadSpriteDefinitions(mod->mFullPath + L"sprites", mod);
	}
}

bool SpriteCollection::hasSprite(uint64 key) const
{
	return (mSpriteItems.count(key) != 0);
}

const SpriteCollection::Item* SpriteCollection::getSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		while (nullptr != item->mRedirect)
		{
			item = item->mRedirect;
		}

#if defined(RMX_PLATFORM_PS3)
		if (item->mLazyGroupKey != 0)
		{
			if (item->mLazyFirstRequestFrame == 0)
				item->mLazyFirstRequestFrame = mFrameCounter;
			requestLazyGroupAsync(item->mLazyGroupKey);
		}
		else if (item->mLazySourceGroupKey != 0 && !item->mUsesComponentSprite && nullptr != item->mSprite
			&& static_cast<PaletteSprite*>(item->mSprite)->hasReleasedPixelData())
		{
			reloadReleasedSprite(item->mKey);
		}
#else
		if (item->mLazyGroupKey != 0)
		{
			loadLazyGroup(item->mLazyGroupKey);
		}
#endif
		item->mLastUsedFrame = mFrameCounter;
		item->mLastUsedMs = mNowMs;
		return item;
	}
	else
	{
		if (EngineMain::getDelegate().useDeveloperFeatures())
		{
			const std::string_view* str = LemonScriptRuntime::tryResolveStringHash(key);
			if (nullptr != str)
			{
				RMX_ERROR("Invalid sprite cache key with string '" << *str << "'", );
			}
			else
			{
				RMX_ERROR("Invalid sprite cache key with unknown hash " << rmx::hexString(key), );
			}
		}
		return nullptr;
	}
}

const SpriteCollection::Item* SpriteCollection::getTiledSprite(uint64 key)
{
	if (mNumTiledSprites == 0)
		return nullptr;

	Item* item = mapFind(mSpriteItems, key);
	while (nullptr != item && nullptr != item->mRedirect)
		item = item->mRedirect;

	if (nullptr == item || nullptr == item->mSprite || item->mTileKeys.empty())
		return nullptr;
	return item;
}

SpriteCollection::Item& SpriteCollection::getOrCreatePaletteSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		RMX_CHECK(!item->mUsesComponentSprite, "Sprite is not a palette sprite", );
	}
	else
	{
		item = &createItem(key);
		item->mSprite = new PaletteSprite();
		item->mUsesComponentSprite = false;
	}
	return *item;
}

SpriteCollection::Item& SpriteCollection::getOrCreateComponentSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		RMX_CHECK(item->mUsesComponentSprite, "Sprite is not a component sprite", );
	}
	else
	{
		item = &createItem(key);
		item->mSprite = new ComponentSprite();
		item->mUsesComponentSprite = true;
	}
	return *item;
}

SpriteCollection::Item& SpriteCollection::setupSpriteFromROM(EmulatorInterface& emulatorInterface, const ROMSpriteData& romSpriteData, uint8 atex)
{
	const uint64 key = romSpriteData.getKey();
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr == item)
	{
		item = &getOrCreatePaletteSprite(key);
		item->mSourceInfo.mType = SourceInfo::Type::ROM_DATA;
		item->mSourceInfo.mROMSpriteData = romSpriteData;

		PaletteSprite& paletteSprite = *static_cast<PaletteSprite*>(item->mSprite);
		createPaletteSpriteFromROM(emulatorInterface, paletteSprite, romSpriteData.mPatternsBaseAddress, romSpriteData.mTableAddress, romSpriteData.mMappingOffset, romSpriteData.mAnimationSprite, romSpriteData.mEncoding, romSpriteData.mIndexOffset);

#ifdef CREATE_SPRITEDUMP
		if (romSpriteData.mAnimationSprite != 0)
		{
			String categoryKey(0, "%06x_%06x_%06x", romSpriteData.mPatternsBaseAddress, romSpriteData.mTableAddress, romSpriteData.mMappingOffset);
			getSpriteDump().addSpriteWithTranslation(paletteSprite, *categoryKey, romSpriteData.mAnimationSprite, atex);
			item->mGotDumped = true;
		}
#endif
	}
	return *item;
}

void SpriteCollection::clearRedirect(uint64 sourceKey)
{
	Item* source = mapFind(mSpriteItems, sourceKey);
	if (nullptr != source)
	{
		source->mRedirect = nullptr;
	}
}

void SpriteCollection::setupRedirect(uint64 sourceKey, uint64 targetKey)
{
	Item* source = mapFind(mSpriteItems, sourceKey);
	if (nullptr == source)
	{
		source = &createItem(sourceKey);
	}

	Item* target = mapFind(mSpriteItems, targetKey);
	source->mRedirect = target;
}

SpriteDump& SpriteCollection::getSpriteDump()
{
	if (nullptr == mSpriteDump)
	{
		mSpriteDump = new SpriteDump();
		mSpriteDump->load();
	}
	return *mSpriteDump;
}

void SpriteCollection::dumpSprite(uint64 key, std::string_view categoryKey, uint8 spriteNumber, uint8 atex)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item && !item->mGotDumped)
	{
		if (!item->mUsesComponentSprite)
		{
			const PaletteSprite& paletteSprite = *static_cast<const PaletteSprite*>(item->mSprite);
			getSpriteDump().addSprite(paletteSprite, categoryKey, spriteNumber, atex);
		}
		else
		{
			RMX_ERROR("Can't dump component sprites (attempted to dump '" << categoryKey << "' sprite " << rmx::hexString(spriteNumber, 2) << ")", );
		}
		item->mGotDumped = true;
	}
}

SpriteCollection::Item& SpriteCollection::createItem(uint64 key)
{
	Item& item = mSpriteItems[key];
	item.mKey = key;
	item.mSprite = nullptr;
	item.mUsesComponentSprite = false;
	item.mChangeCounter = mGlobalChangeCounter;
	item.mLazyGroupKey = 0;
	item.mLazySourceGroupKey = 0;
	item.mLazyRect = Recti();
	item.mLastUsedFrame = mFrameCounter;
	item.mLastUsedMs = mNowMs;
	item.mLazyCenter = Vec2i();
	item.mTileKeys.clear();
	item.mTileGrid = Vec2i();
	item.mTileSize = 0;
	item.mTileParentKey = 0;
	return item;
}

void SpriteCollection::loadSpriteDefinitions(const std::wstring& path, const Mod* mod)
{
	struct PaletteSpriteSheet
	{
		PaletteBitmap mBitmap;
		uint64 mFirstSpritePaletteKey = 0;
	};
	struct SheetCache
	{
		std::map<uint64, PaletteSpriteSheet> mPaletteSpriteSheets;
		std::map<uint64, Bitmap> mComponentSpriteSheets;
	};
	SheetCache sheetCache;

	std::vector<rmx::FileIO::FileEntry> fileEntries;
	fileEntries.reserve(8);
	FTX::FileSystem->listFilesByMask(path + L"/*.json", true, fileEntries);
	if (fileEntries.empty())
		return;

	std::vector<uint32> palette;

	++mGlobalChangeCounter;
	for (const rmx::FileIO::FileEntry& fileEntry : fileEntries)
	{
		const Json::Value spritesJson = JsonHelper::loadFile(fileEntry.mPath + fileEntry.mFilename);
		for (auto iterator = spritesJson.begin(); iterator != spritesJson.end(); ++iterator)
		{
			const String identifier(iterator.key().asString());
			const uint64 spriteKey = getSpriteKey(identifier);

			std::wstring filename;
			Vec2i center;
			Recti rect;

			for (auto it = iterator->begin(); it != iterator->end(); ++it)
			{
				Json::String keyString = it.key().asString();
				if (keyString == "File")
				{
					JsonHelper::parseWString(filename, it);
				}
				else if (keyString == "Center")
				{
					JsonHelper::parseVec2i(center, it);
				}
				else if (keyString == "Rect")
				{
					JsonHelper::parseRecti(rect, it);
				}
			}

			if (!filename.empty())
			{
				{
					Item* existingItem = mapFind(mSpriteItems, spriteKey);
					if (nullptr != existingItem)
					{
						SAFE_DELETE(existingItem->mSprite);
					}
				}

				Item& item = createItem(spriteKey);
				item.mSourceInfo.mType = SourceInfo::Type::SPRITE_FILE;
				item.mSourceInfo.mSourceIdentifier = *identifier;
				item.mSourceInfo.mMod = mod;

				const std::wstring fullpath = fileEntry.mPath + filename;

				item.mUsesComponentSprite = WString(filename).endsWith(L".png");

				uint64 sheetKey = 0;
				if (rect.width != 0)
					sheetKey = rmx::getMurmur2_64(fullpath);

				bool success = false;
				if (!item.mUsesComponentSprite)
				{
					PaletteSprite* sprite = new PaletteSprite();
					item.mSprite = sprite;

					const uint64 paletteKey = spriteKey;

					bool registeredLazyPalette = false;
#if defined(RMX_PLATFORM_PS3) && LAZY_PALETTE_SPRITES
					if (nullptr != mod)
					{
						const uint64 groupKey = rmx::getMurmur2_64(fullpath);
						LazyGroup& group = mLazyGroups[groupKey];
						if (group.mLoaded)
						{
							group.mLoaded = false;
							group.mItemKeys.clear();
							group.mFirstPaletteKey = 0;
						}
						group.mFilePath = fullpath;
						group.mIsPalette = true;
						group.mItemKeys.push_back(spriteKey);

						if (rect.width != 0)
						{
							if (group.mFirstPaletteKey == 0)
								group.mFirstPaletteKey = spriteKey;
							else if (spriteKey != group.mFirstPaletteKey)
								mPaletteRedirections[spriteKey] = group.mFirstPaletteKey;
						}

						item.mLazyGroupKey = groupKey;
						item.mLazySourceGroupKey = groupKey;
						item.mLazyRect = rect;
						item.mLazyCenter = center;
						registeredLazyPalette = true;
						success = true;
					}
#endif

					if (registeredLazyPalette)
					{
					}
					else if (sheetKey != 0)
					{
#if defined(RMX_PLATFORM_PS3)
						for (auto sheetIt = sheetCache.mPaletteSpriteSheets.begin(); sheetIt != sheetCache.mPaletteSpriteSheets.end();)
						{
							if (sheetIt->first != sheetKey)
								sheetIt = sheetCache.mPaletteSpriteSheets.erase(sheetIt);
							else
								++sheetIt;
						}
#endif

						PaletteSpriteSheet& sheet = sheetCache.mPaletteSpriteSheets[sheetKey];
						if (sheet.mBitmap.empty())
						{
							success = FileHelper::loadPaletteBitmap(sheet.mBitmap, fullpath, &palette);
							if (success)
							{
								sheet.mFirstSpritePaletteKey = paletteKey;
								addSpritePalette(paletteKey, item, palette);
							}
						}
						else
						{
							success = true;
							mPaletteRedirections[paletteKey] = sheet.mFirstSpritePaletteKey;
						}

						if (success)
						{
							sprite->createFromBitmap(sheet.mBitmap, rect, -center);
						}
					}
					else
					{
						PaletteBitmap bitmap;
						success = FileHelper::loadPaletteBitmap(bitmap, fullpath, &palette);
						if (success)
						{
							sprite->createFromBitmap(std::move(bitmap), -center);
							addSpritePalette(paletteKey, item, palette);
						}
					}
				}
				else
				{
					ComponentSprite* sprite = new ComponentSprite();
					item.mSprite = sprite;

					bool registeredLazy = false;
#if defined(RMX_PLATFORM_PS3)
					if (nullptr != mod)
					{
						if (rect.width == 0 && setupTiledSprite(item, spriteKey, fullpath, center, mod))
						{
							registeredLazy = true;
							success = true;
						}
						else
						{
							const uint64 groupKey = rmx::getMurmur2_64(fullpath);
							LazyGroup& group = mLazyGroups[groupKey];
							if (group.mLoaded)
							{
								group.mLoaded = false;
								group.mItemKeys.clear();
							}
							group.mFilePath = fullpath;
							group.mItemKeys.push_back(spriteKey);

							item.mLazyGroupKey = groupKey;
							item.mLazySourceGroupKey = groupKey;
							item.mLazyRect = rect;
							registeredLazy = true;
							success = true;
						}
					}
#endif

					if (registeredLazy)
					{
					}
					else if (sheetKey != 0)
					{
						bool loadedAsRepeated = false;
#if defined(RMX_PLATFORM_PS3)
						if (rect.x == 0 && rect.y == 0 && rect.width * rect.height >= 1000000)
						{
							int repeatCount = 1;
							if (loadPNGRepeatedX(sprite->accessBitmap(), repeatCount, fullpath, Vec2i(rect.width, rect.height)))
							{
								sprite->setRepeatCountX(repeatCount);
								loadedAsRepeated = true;
								success = true;
							}
						}
#endif

						if (!loadedAsRepeated)
						{
#if defined(RMX_PLATFORM_PS3)
							for (auto sheetIt = sheetCache.mComponentSpriteSheets.begin(); sheetIt != sheetCache.mComponentSpriteSheets.end();)
							{
								if (sheetIt->first != sheetKey)
									sheetIt = sheetCache.mComponentSpriteSheets.erase(sheetIt);
								else
									++sheetIt;
							}
#endif

							Bitmap& bitmap = sheetCache.mComponentSpriteSheets[sheetKey];
							if (bitmap.empty())
							{
								success = FileHelper::loadBitmap(bitmap, fullpath);
							}
							else
							{
								success = true;
							}

							if (success)
							{
								sprite->accessBitmap().copy(bitmap, rect);
							}
						}
					}
					else
					{
						success = FileHelper::loadBitmap(static_cast<ComponentSprite*>(item.mSprite)->accessBitmap(), fullpath);
					}
					item.mSprite->mOffset = -center;
				}
			}
		}
	}

}

#if defined(RMX_PLATFORM_PS3)

bool SpriteCollection::setupTiledSprite(Item& parent, uint64 spriteKey, const std::wstring& fullpath, const Vec2i& center, const Mod* mod)
{
	const long long fileBytes = (long long)FTX::FileSystem->getFileSize(fullpath);
	if (fileBytes < TILED_SPRITE_PROBE_FILE_BYTES)
		return false;

	Vec2i imageSize;
	{
		std::vector<uint8> content;
		if (!FTX::FileSystem->readFile(fullpath, content) || content.size() < 24)
			return false;

		static const uint8 signature[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		if (memcmp(&content[0], signature, 8) != 0)
			return false;

		imageSize.x = (int)(((uint32)content[16] << 24) | ((uint32)content[17] << 16) | ((uint32)content[18] << 8) | (uint32)content[19]);
		imageSize.y = (int)(((uint32)content[20] << 24) | ((uint32)content[21] << 16) | ((uint32)content[22] << 8) | (uint32)content[23]);
	}
	if (imageSize.x <= 0 || imageSize.y <= 0)
		return false;
	const bool exceedsTextureLimit = (imageSize.x > 4096 || imageSize.y > 4096);
	if (!exceedsTextureLimit && (fileBytes < TILED_SPRITE_MIN_FILE_BYTES || (long long)imageSize.x * (long long)imageSize.y < TILED_SPRITE_MIN_PIXELS))
		return false;

	const int tileSize = TILED_SPRITE_TILE_SIZE;
	TiledImage& image = mTiledImages[spriteKey];
	image = TiledImage();
	image.mFilePath = fullpath;
	image.mSize = imageSize;
	image.mTileSize = tileSize;
	image.mTilesX = (imageSize.x + tileSize - 1) / tileSize;
	image.mTilesY = (imageSize.y + tileSize - 1) / tileSize;

	parent.mTileKeys.clear();
	parent.mTileKeys.reserve((size_t)image.mTilesX * (size_t)image.mTilesY);
	parent.mTileGrid = Vec2i(image.mTilesX, image.mTilesY);
	parent.mTileSize = tileSize;
	parent.mLazyGroupKey = 0;
	parent.mLazySourceGroupKey = 0;

	for (int ty = 0; ty < image.mTilesY; ++ty)
	{
		for (int tx = 0; tx < image.mTilesX; ++tx)
		{
			const int index = ty * image.mTilesX + tx;
			wchar_t suffix[64];
			swprintf(suffix, 64, L"#tile_%08x%08x_%d", (unsigned int)(spriteKey >> 32), (unsigned int)(spriteKey & 0xffffffff), index);
			const uint64 tileKey = rmx::getMurmur2_64(fullpath + suffix);
			const uint64 groupKey = rmx::getMurmur2_64(fullpath + suffix + L"#group");

			Item& tile = createItem(tileKey);
			tile.mSourceInfo.mType = SourceInfo::Type::SPRITE_FILE;
			tile.mSourceInfo.mSourceIdentifier = parent.mSourceInfo.mSourceIdentifier;
			tile.mSourceInfo.mMod = mod;
			tile.mUsesComponentSprite = true;

			ComponentSprite* sprite = new ComponentSprite();
			sprite->mOffset = -center + Vec2i(tx * tileSize, ty * tileSize);
			tile.mSprite = sprite;

			LazyGroup& group = mLazyGroups[groupKey];
			group = LazyGroup();
			group.mFilePath = fullpath;
			group.mItemKeys.push_back(tileKey);
			group.mTileImageKey = spriteKey;
			group.mTileIndex = index;

			tile.mLazyGroupKey = groupKey;
			tile.mLazySourceGroupKey = groupKey;
			tile.mTileParentKey = spriteKey;

			parent.mTileKeys.push_back(tileKey);
		}
	}

	++mNumTiledSprites;
	return true;
}

void SpriteCollection::packTiledImage(TiledImage& image)
{
	image.mPackFailed = true;

	bool ok = false;
	{
		std::vector<uint8> content;
		if (FTX::FileSystem->readFile(image.mFilePath, content) && !content.empty())
		{
			TilePacker packer(image.mTileSize, image.mSize.x, image.mSize.y, image.mTiles);
			ok = rmx::BitmapCodecPNG::decodeLines(&content[0], content.size(), packer);
		}
	}

	if (!ok)
	{
		std::vector<PackedTile>().swap(image.mTiles);
		return;
	}

	image.mPacked = true;
	image.mPackFailed = false;
}

void SpriteCollection::loadTileGroup(LazyGroup& group, uint64 groupKey)
{
	Item* item = group.mItemKeys.empty() ? nullptr : mapFind(mSpriteItems, group.mItemKeys[0]);
	TiledImage* image = mapFind(mTiledImages, group.mTileImageKey);
	if (nullptr == item || nullptr == image || nullptr == item->mSprite || item->mLazyGroupKey != groupKey)
		return;

	if (!image->mPacked && !image->mPackFailed)
		packTiledImage(*image);

	Bitmap bitmap;
	if (image->mPacked && group.mTileIndex >= 0 && group.mTileIndex < (int)image->mTiles.size())
	{
		const PackedTile& tile = image->mTiles[group.mTileIndex];
		if (tile.mMode != 0 && tile.mWidth > 0 && tile.mHeight > 0)
		{
			bitmap.create(tile.mWidth, tile.mHeight);
			if (!bitmap.empty())
				unpackTile(tile, bitmap.getData());
		}
	}

	static_cast<ComponentSprite*>(item->mSprite)->accessBitmap().swap(bitmap);
	item->mLazyGroupKey = 0;
	item->mLazyFirstRequestFrame = 0;
	++item->mChangeCounter;
}

void SpriteCollection::loadLazyGroup(uint64 groupKey)
{
	LazyGroup* group = mapFind(mLazyGroups, groupKey);
	if (nullptr == group || group->mLoaded)
		return;

	group->mLoaded = true;

	if (group->mIsPalette)
	{
		loadLazyPaletteGroup(*group, groupKey);
		return;
	}

	if (group->mTileImageKey != 0)
	{
		loadTileGroup(*group, groupKey);
		return;
	}

	const uint64 startTime = (uint64)sys_time_get_system_time();

	std::vector<Item*> pendingItems;
	Vec2i failedRepeatSize(-1, -1);

	for (const uint64 itemKey : group->mItemKeys)
	{
		Item* item = mapFind(mSpriteItems, itemKey);
		if (nullptr == item || item->mLazyGroupKey != groupKey || nullptr == item->mSprite || !item->mUsesComponentSprite)
			continue;

		ComponentSprite& sprite = *static_cast<ComponentSprite*>(item->mSprite);
		const Recti rect = item->mLazyRect;

		item->mLastUsedFrame = mFrameCounter;

		if (rect.x == 0 && rect.y == 0 && rect.width * rect.height >= 1000000 && (rect.width != failedRepeatSize.x || rect.height != failedRepeatSize.y))
		{
			int repeatCount = 1;
			Bitmap tempTile;
			if (loadPNGRepeatedX(tempTile, repeatCount, group->mFilePath, Vec2i(rect.width, rect.height)))
			{
				sprite.accessBitmap().swap(tempTile);
				sprite.setRepeatCountX(repeatCount);
				item->mLazyGroupKey = 0;
				item->mLazyFirstRequestFrame = 0;
				++item->mChangeCounter;
				continue;
			}
			failedRepeatSize = Vec2i(rect.width, rect.height);
		}

		pendingItems.push_back(item);
	}

	if (!pendingItems.empty())
	{
		std::vector<Recti> rects;
		rects.reserve(pendingItems.size());
		for (const Item* item : pendingItems)
		{
			rects.push_back(item->mLazyRect);
		}

		std::vector<Bitmap> bitmaps;
		bool decoded = false;
		{
			std::vector<uint8> content;
			if (FTX::FileSystem->readFile(group->mFilePath, content) && !content.empty())
			{
				decoded = rmx::BitmapCodecPNG::decodeRects(&content[0], content.size(), rects, bitmaps);
			}
		}

		if (decoded)
		{
			for (size_t i = 0; i < pendingItems.size(); ++i)
			{
				static_cast<ComponentSprite*>(pendingItems[i]->mSprite)->accessBitmap().swap(bitmaps[i]);
				pendingItems[i]->mLazyGroupKey = 0;
				pendingItems[i]->mLazyFirstRequestFrame = 0;
				++pendingItems[i]->mChangeCounter;
			}
		}
		else
		{
			bitmaps.clear();
			Bitmap sheet;
			if (FileHelper::loadBitmap(sheet, group->mFilePath))
			{
				for (Item* item : pendingItems)
				{
					Bitmap tempBitmap;
					if (item->mLazyRect.width != 0)
						tempBitmap.copy(sheet, item->mLazyRect);
					else
						tempBitmap = sheet;
					static_cast<ComponentSprite*>(item->mSprite)->accessBitmap().swap(tempBitmap);
					item->mLazyGroupKey = 0;
					item->mLazyFirstRequestFrame = 0;
					++item->mChangeCounter;
				}
			}
		}
	}

	for (const uint64 itemKey : group->mItemKeys)
	{
		Item* itm = mapFind(mSpriteItems, itemKey);
		if (nullptr != itm && itm->mLazyGroupKey == groupKey)
		{
			itm->mLazyGroupKey = 0;
		}
	}

	const double elapsedMs = (double)((uint64)sys_time_get_system_time() - startTime) / 1000.0;
	group->mLoadMs = (uint32)elapsedMs;
	{
		const std::wstring& fp = group->mFilePath;
		size_t dotPos = fp.rfind(L'.');
		if (dotPos != std::wstring::npos && dotPos > 0)
		{
			size_t numEnd = dotPos;
			size_t numStart = numEnd;
			while (numStart > 0 && fp[numStart - 1] >= L'0' && fp[numStart - 1] <= L'9')
				--numStart;

			if (numStart < numEnd)
			{
				const size_t numLen = numEnd - numStart;
				long long frameNum = 0;
				for (size_t i = numStart; i < numEnd; ++i)
					frameNum = frameNum * 10 + (fp[i] - L'0');
				++frameNum;

				wchar_t numBuf[32];
				swprintf(numBuf, 32, L"%0*d", (int)numLen, (int)frameNum);
				std::wstring nextPath = fp.substr(0, numStart) + numBuf + fp.substr(dotPos);

				const uint64 nextGroupKey = rmx::getMurmur2_64(nextPath);
				LazyGroup* nextGroup = mapFind(mLazyGroups, nextGroupKey);
				if (nullptr != nextGroup && !nextGroup->mLoaded)
				{
					requestLazyGroupAsync(nextGroupKey);
				}
			}
		}
	}
}

void SpriteCollection::reloadReleasedSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr == item || item->mLazySourceGroupKey == 0 || item->mLazyGroupKey != 0)
		return;

	const uint64 groupKey = item->mLazySourceGroupKey;
	LazyGroup* group = mapFind(mLazyGroups, groupKey);
	if (nullptr == group)
		return;

	for (const uint64 itemKey : group->mItemKeys)
	{
		Item* other = mapFind(mSpriteItems, itemKey);
		if (nullptr == other || other->mLazySourceGroupKey != groupKey || other->mLazyGroupKey != 0 || nullptr == other->mSprite)
			continue;

		const bool released = other->mUsesComponentSprite ?
			static_cast<ComponentSprite*>(other->mSprite)->hasReleasedPixelData() :
			static_cast<PaletteSprite*>(other->mSprite)->hasReleasedPixelData();
		if (released)
			other->mLazyGroupKey = groupKey;
	}
	item->mLazyGroupKey = groupKey;
	group->mLoaded = false;
#if defined(RMX_PLATFORM_PS3)
	requestLazyGroupAsync(groupKey);
#else
	loadLazyGroup(groupKey);
#endif
}

size_t SpriteCollection::unloadUnusedSprites(uint32 maxAgeFrames, uint32 maxReloadCostMs, std::vector<uint64>& outUnloadedKeys)
{
	size_t numReleasedBitmaps = 0;
	for (auto& pair : mSpriteItems)
	{
		Item& item = pair.second;
		if (item.mLazySourceGroupKey == 0 || item.mLazyGroupKey != 0 || nullptr == item.mSprite)
			continue;

		if (item.mUsesComponentSprite)
		{
			const uint32 ageLimit = (item.mTileParentKey != 0) ? std::min<uint32>(maxAgeFrames, 300) : maxAgeFrames;
			if (mFrameCounter - item.mLastUsedFrame < ageLimit)
				continue;

			const LazyGroup* group = mapFind(mLazyGroups, item.mLazySourceGroupKey);
			if (nullptr == group || group->mLoadMs > maxReloadCostMs)
				continue;

			ComponentSprite& sprite = *static_cast<ComponentSprite*>(item.mSprite);
			if (!sprite.getBitmap().isEmpty())
			{
				sprite.releasePixelData();
				++numReleasedBitmaps;
			}
			else if (!sprite.hasReleasedPixelData())
				continue;
		}
		else
		{
			if (mNowMs - item.mLastUsedMs < LAZY_PALETTE_UNLOAD_DELAY_MS)
				continue;

			PaletteSprite& sprite = *static_cast<PaletteSprite*>(item.mSprite);
			if (!sprite.getBitmap().isEmpty())
			{
				sprite.releasePixelData();
				++numReleasedBitmaps;
			}
			else if (!sprite.hasReleasedPixelData())
				continue;
		}
		outUnloadedKeys.push_back(item.mKey);
	}
	return numReleasedBitmaps;
}

#else

void SpriteCollection::loadLazyGroup(uint64 groupKey)
{
}

size_t SpriteCollection::unloadUnusedSprites(uint32 maxAgeFrames, uint32 maxReloadCostMs, std::vector<uint64>& outUnloadedKeys)
{
	return 0;
}

void SpriteCollection::reloadReleasedSprite(uint64 key)
{
}

#endif

void SpriteCollection::addSpritePalette(uint64 paletteKey, const Item& item, std::vector<uint32>& palette)
{
	palette[0] &= 0x00ffffff;
	SpritePalette& spritePalette = mSpritePalettes[paletteKey];
	spritePalette.mItem = &item;
	spritePalette.mColors = palette;
}
#else

#include "oxygen/resources/SpriteCollection.h"
#include "oxygen/application/Configuration.h"
#include "oxygen/application/EngineMain.h"
#include "oxygen/application/modding/ModManager.h"
#include "oxygen/helper/FileHelper.h"
#include "oxygen/helper/JsonHelper.h"
#include "oxygen/rendering/sprite/SpriteDump.h"
#include "oxygen/rendering/utils/Kosinski.h"
#include "oxygen/simulation/EmulatorInterface.h"
#include "oxygen/simulation/LemonScriptRuntime.h"

#ifdef DEBUG
	// Notes on sprite dumping:
	//  - Sprite dumping will not replace existing files in "___internal/analysis/spritedump", so make sure to first remove all files / folders that you want to dump again
	//  - In order to match the image sizes of an old sprite dump again, you might want to temporarily remove the rounding to next multiple of 4, inside "PaletteSprite::createFromSpritePatterns"
	//#define CREATE_SPRITEDUMP
#endif


namespace
{

	bool isHexDigit(char ch)
	{
		return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
	}

	uint64 getSpriteKey(std::string_view identifier)
	{
		// Check if it's an hex identifier or a string
		if (identifier.length() >= 3 && identifier[0] == '0' && identifier[1] == 'x')
		{
			bool isHex = true;
			for (int i = 2; i < (int)identifier.length(); ++i)
			{
				if (!isHexDigit(identifier[i]))
				{
					isHex = false;
					break;
				}
			}
			if (isHex)
			{
				return rmx::parseInteger(identifier);
			}
		}

		// Just use the string hash
		return rmx::getMurmur2_64(identifier);
	}

	void decodeROMSpriteData(EmulatorInterface& emulatorInterface, std::vector<RenderUtils::PatternPixelContent>& patternBuffer, uint32 patternsBaseAddress, uint32 patternAddress, SpriteCollection::ROMSpriteEncoding encoding)
	{
		switch (encoding)
		{
			case SpriteCollection::ROMSpriteEncoding::NONE:
			{
				// Uncompressed / unpacked data
				const uint16 numPatterns = patternAddress;
				RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getMemoryPointer(patternsBaseAddress, false, numPatterns * 0x20), numPatterns);
				break;
			}

			case SpriteCollection::ROMSpriteEncoding::CHARACTER:
			{
				// Variant for character sprites
				int numSprites = emulatorInterface.readMemory16(patternAddress);
				uint32 address = patternAddress + 2;

				for (int i = 0; i < numSprites; ++i)
				{
					const uint16 data = emulatorInterface.readMemory16(address);
					address += 2;

					uint32 src = patternsBaseAddress + (data & 0x0fff) * 0x20;
					const uint16 numPatterns = ((data & 0xf000) >> 12) + 1;

					RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getRom() + src, numPatterns);
				}
				break;
			}

			case SpriteCollection::ROMSpriteEncoding::OBJECT:
			{
				// Variant for other object sprites
				int numSprites = emulatorInterface.readMemory16(patternAddress) + 1;
				uint32 address = patternAddress + 2;

				for (int i = 0; i < numSprites; ++i)
				{
					const uint16 data = emulatorInterface.readMemory16(address);
					address += 2;

					uint32 src = patternsBaseAddress + (data & 0x7ff0) * 2;
					const uint16 numPatterns = (data & 0x000f) + 1;

					RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, emulatorInterface.getRom() + src, numPatterns);
				}
				break;
			}

			case SpriteCollection::ROMSpriteEncoding::KOSINSKI:
			{
				// Using Kosinski compressed data
				uint8 buffer[0x1000];

				// Get the decompressed size
				uint16 size = emulatorInterface.readMemory16(patternsBaseAddress);
				if (size == 0xa000)
					size = 0x8000;
				uint32 inputAddress = patternsBaseAddress + 2;

				while (size > 0)
				{
					uint8* pointer = buffer;
					Kosinski::decompress(emulatorInterface, pointer, inputAddress);

					const uint16 bytes = std::min<uint16>(size, 0x1000);
					RMX_ASSERT((bytes & 0x1f) == 0, "Expected decompressed data size to be divisible by 0x20");
					RenderUtils::expandMultiplePatternDataFromROM(patternBuffer, buffer, bytes / 0x20);

					if (size < 0x1000)
						break;

					size -= bytes;
					inputAddress += 8;	// This is needed, but why...?
				}
				break;
			}
		}
	}

	void createPaletteSpriteFromROM(EmulatorInterface& emulatorInterface, PaletteSprite& paletteSprite, uint32 patternsBaseAddress, uint32 patternAddress, uint32 mappingAddress, SpriteCollection::ROMSpriteEncoding encoding, int16 indexOffset)
	{
		// Fill sprite pattern buffer
		static std::vector<RenderUtils::PatternPixelContent> patternBuffer;
		patternBuffer.clear();
		decodeROMSpriteData(emulatorInterface, patternBuffer, patternsBaseAddress, patternAddress, encoding);

		// Fill sprite patterns
		static std::vector<RenderUtils::SinglePattern> patterns;
		patterns.clear();
		if (!patternBuffer.empty())
		{
			EmulatorInterface& emulatorInterface = EmulatorInterface::instance();
			const int count = emulatorInterface.readMemory16(mappingAddress);
			uint32 address = mappingAddress + 2;

			for (int i = 0; i < count; ++i)
			{
				RenderUtils::fillPatternsFromSpriteData(patterns, emulatorInterface.getRom() + address, patternBuffer, indexOffset);
				address += 6;
			}
		}

		// Create the palette sprite
		paletteSprite.createFromSpritePatterns(patterns);
	}

	void createPaletteSpriteFromROM(EmulatorInterface& emulatorInterface, PaletteSprite& paletteSprite, uint32 patternsBaseAddress, uint32 tableAddress, uint32 mappingOffset, uint8 animationSprite, SpriteCollection::ROMSpriteEncoding encoding, int16 indexOffset)
	{
		const uint32 patternAddress = (encoding == SpriteCollection::ROMSpriteEncoding::NONE || encoding == SpriteCollection::ROMSpriteEncoding::KOSINSKI) ? tableAddress : (tableAddress + emulatorInterface.readMemory16(tableAddress + animationSprite * 2));
		const uint32 mappingAddress = mappingOffset + emulatorInterface.readMemory16(mappingOffset + animationSprite * 2);

		createPaletteSpriteFromROM(emulatorInterface, paletteSprite, patternsBaseAddress, patternAddress, mappingAddress, encoding, indexOffset);
	}

}



void SpriteCollection::ROMSpriteData::serialize(VectorBinarySerializer& serializer)
{
	serializer.serialize(mPatternsBaseAddress);
	serializer.serialize(mTableAddress);
	serializer.serialize(mMappingOffset);
	serializer.serialize(mAnimationSprite);
	serializer.serializeAs<uint8>(mEncoding);
	serializer.serialize(mIndexOffset);
}

uint64 SpriteCollection::ROMSpriteData::getKey() const
{
	return (((uint64)mPatternsBaseAddress) << 42) ^ (((uint64)mTableAddress) << 25) ^ (((uint64)mMappingOffset) << 8) ^ (uint64)mAnimationSprite;
}


SpriteCollection::SpriteCollection()
{
}

SpriteCollection::~SpriteCollection()
{
	clear();

	if (nullptr != mSpriteDump)
	{
		mSpriteDump->save();
		SAFE_DELETE(mSpriteDump);
	}
}

void SpriteCollection::clear()
{
	// Delete the sprite instances
	for (auto& pair : mSpriteItems)
	{
		delete pair.second.mSprite;
	}
	mSpriteItems.clear();
	mSpritePalettes.clear();
	mPaletteRedirections.clear();
	++mGlobalChangeCounter;
}

void SpriteCollection::loadAllSpriteDefinitions()
{
	// Load or reload from all mods
	loadSpriteDefinitions(L"data/sprites", nullptr);
	for (const Mod* mod : ModManager::instance().getActiveMods())
	{
		loadSpriteDefinitions(mod->mFullPath + L"sprites", mod);
	}
}

bool SpriteCollection::hasSprite(uint64 key) const
{
	return (mSpriteItems.count(key) != 0);
}

const SpriteCollection::Item* SpriteCollection::getSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		// Resolve redirect
		while (nullptr != item->mRedirect)
		{
			item = item->mRedirect;
		}
		return item;
	}
	else
	{
		// Output an error
		if (EngineMain::getDelegate().useDeveloperFeatures())
		{
			const std::string_view* str = LemonScriptRuntime::tryResolveStringHash(key);
			if (nullptr != str)
			{
				RMX_ERROR("Invalid sprite cache key with string '" << *str << "'", );
			}
			else
			{
				RMX_ERROR("Invalid sprite cache key with unknown hash " << rmx::hexString(key), );
			}
		}
		return nullptr;
	}
}

SpriteCollection::Item& SpriteCollection::getOrCreatePaletteSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		RMX_CHECK(!item->mUsesComponentSprite, "Sprite is not a palette sprite", );
	}
	else
	{
		item = &createItem(key);
		item->mSprite = new PaletteSprite();
		item->mUsesComponentSprite = false;
	}
	return *item;
}

SpriteCollection::Item& SpriteCollection::getOrCreateComponentSprite(uint64 key)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item)
	{
		RMX_CHECK(item->mUsesComponentSprite, "Sprite is not a component sprite", );
	}
	else
	{
		item = &createItem(key);
		item->mSprite = new ComponentSprite();
		item->mUsesComponentSprite = true;
	}
	return *item;
}

SpriteCollection::Item& SpriteCollection::setupSpriteFromROM(EmulatorInterface& emulatorInterface, const ROMSpriteData& romSpriteData, uint8 atex)
{
	const uint64 key = romSpriteData.getKey();
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr == item)
	{
		item = &getOrCreatePaletteSprite(key);
		item->mSourceInfo.mType = SourceInfo::Type::ROM_DATA;
		item->mSourceInfo.mROMSpriteData = romSpriteData;

		PaletteSprite& paletteSprite = *static_cast<PaletteSprite*>(item->mSprite);
		createPaletteSpriteFromROM(emulatorInterface, paletteSprite, romSpriteData.mPatternsBaseAddress, romSpriteData.mTableAddress, romSpriteData.mMappingOffset, romSpriteData.mAnimationSprite, romSpriteData.mEncoding, romSpriteData.mIndexOffset);

	#ifdef CREATE_SPRITEDUMP
		if (romSpriteData.mAnimationSprite != 0)	// TODO: Do this only for characters
		{
			String categoryKey(0, "%06x_%06x_%06x", romSpriteData.mPatternsBaseAddress, romSpriteData.mTableAddress, romSpriteData.mMappingOffset);
			getSpriteDump().addSpriteWithTranslation(paletteSprite, *categoryKey, romSpriteData.mAnimationSprite, atex);
			item->mGotDumped = true;
		}
	#endif
	}
	return *item;
}

void SpriteCollection::clearRedirect(uint64 sourceKey)
{
	Item* source = mapFind(mSpriteItems, sourceKey);
	if (nullptr != source)
	{
		source->mRedirect = nullptr;
	}
}

void SpriteCollection::setupRedirect(uint64 sourceKey, uint64 targetKey)
{
	Item* source = mapFind(mSpriteItems, sourceKey);
	if (nullptr == source)
	{
		source = &createItem(sourceKey);
	}

	Item* target = mapFind(mSpriteItems, targetKey);
	source->mRedirect = target;
}

SpriteDump& SpriteCollection::getSpriteDump()
{
	if (nullptr == mSpriteDump)
	{
		mSpriteDump = new SpriteDump();
		mSpriteDump->load();
	}
	return *mSpriteDump;
}

void SpriteCollection::dumpSprite(uint64 key, std::string_view categoryKey, uint8 spriteNumber, uint8 atex)
{
	Item* item = mapFind(mSpriteItems, key);
	if (nullptr != item && !item->mGotDumped)
	{
		if (!item->mUsesComponentSprite)
		{
			const PaletteSprite& paletteSprite = *static_cast<const PaletteSprite*>(item->mSprite);
			getSpriteDump().addSprite(paletteSprite, categoryKey, spriteNumber, atex);
		}
		else
		{
			RMX_ERROR("Can't dump component sprites (attempted to dump '" << categoryKey << "' sprite " << rmx::hexString(spriteNumber, 2) << ")", );
		}
		item->mGotDumped = true;
	}
}

SpriteCollection::Item& SpriteCollection::createItem(uint64 key)
{
	Item& item = mSpriteItems[key];
	item.mKey = key;
	item.mSprite = nullptr;
	item.mUsesComponentSprite = false;
	item.mChangeCounter = mGlobalChangeCounter;
	return item;
}

void SpriteCollection::loadSpriteDefinitions(const std::wstring& path, const Mod* mod)
{
	struct PaletteSpriteSheet
	{
		PaletteBitmap mBitmap;
		uint64 mFirstSpritePaletteKey = 0;
	};
	struct SheetCache
	{
		std::map<uint64, PaletteSpriteSheet> mPaletteSpriteSheets;
		std::map<uint64, Bitmap> mComponentSpriteSheets;
	};
	SheetCache sheetCache;

	std::vector<rmx::FileIO::FileEntry> fileEntries;
	fileEntries.reserve(8);
	FTX::FileSystem->listFilesByMask(path + L"/*.json", true, fileEntries);
	if (fileEntries.empty())
		return;

	std::vector<uint32> palette;

	++mGlobalChangeCounter;
	for (const rmx::FileIO::FileEntry& fileEntry : fileEntries)
	{
		const Json::Value spritesJson = JsonHelper::loadFile(fileEntry.mPath + fileEntry.mFilename);
		for (auto iterator = spritesJson.begin(); iterator != spritesJson.end(); ++iterator)
		{
			const String identifier(iterator.key().asString());
			const uint64 spriteKey = getSpriteKey(identifier);

			std::wstring filename;
			Vec2i center;
			Recti rect;

			for (auto it = iterator->begin(); it != iterator->end(); ++it)
			{
				Json::String keyString = it.key().asString();
				if (keyString == "File")
				{
					JsonHelper::parseWString(filename, it);
				}
				else if (keyString == "Center")
				{
					JsonHelper::parseVec2i(center, it);
				}
				else if (keyString == "Rect")
				{
					JsonHelper::parseRecti(rect, it);
				}
			}

			if (!filename.empty())
			{
				// Check for overloading
				{
					Item* existingItem = mapFind(mSpriteItems, spriteKey);
					if (nullptr != existingItem)
					{
						// This sprite got overloaded e.g. by a mod -- remove the old version
						SAFE_DELETE(existingItem->mSprite);
					}
				}

				Item& item = createItem(spriteKey);
				item.mSourceInfo.mType = SourceInfo::Type::SPRITE_FILE;
				item.mSourceInfo.mSourceIdentifier = *identifier;
				item.mSourceInfo.mMod = mod;

				const std::wstring fullpath = fileEntry.mPath + filename;

				// Palette or RGBA?
				item.mUsesComponentSprite = WString(filename).endsWith(L".png");

				// If this is part of a sprite sheet, we set the sheet key
				uint64 sheetKey = 0;
				if (rect.width != 0)
					sheetKey = rmx::getMurmur2_64(fullpath);

				bool success = false;
				if (!item.mUsesComponentSprite)
				{
					// Load palette sprite (= 8-bit palette sprite)
					PaletteSprite* sprite = new PaletteSprite();
					item.mSprite = sprite;

					const uint64 paletteKey = spriteKey;

					if (sheetKey != 0)
					{
						// Part of a sprite sheet
						PaletteSpriteSheet& sheet = sheetCache.mPaletteSpriteSheets[sheetKey];
						if (sheet.mBitmap.empty())
						{
							success = FileHelper::loadPaletteBitmap(sheet.mBitmap, fullpath, &palette);
							if (success)
							{
								sheet.mFirstSpritePaletteKey = paletteKey;
								addSpritePalette(paletteKey, item, palette);
							}
						}
						else
						{
							success = true;
							mPaletteRedirections[paletteKey] = sheet.mFirstSpritePaletteKey;
						}

						if (success)
						{
							sprite->createFromBitmap(sheet.mBitmap, rect, -center);
						}
					}
					else
					{
						// The sprite is the whole bitmap
						PaletteBitmap bitmap;
						success = FileHelper::loadPaletteBitmap(bitmap, fullpath, &palette);
						if (success)
						{
							sprite->createFromBitmap(std::move(bitmap), -center);
							addSpritePalette(paletteKey, item, palette);
						}
					}
				}
				else
				{
					// Load component sprite (= 32-bit RGBA sprite)
					ComponentSprite* sprite = new ComponentSprite();
					item.mSprite = sprite;

					if (sheetKey != 0)
					{
						// Part of a sprite sheet
						Bitmap& bitmap = sheetCache.mComponentSpriteSheets[sheetKey];
						if (bitmap.empty())
						{
							success = FileHelper::loadBitmap(bitmap, fullpath);
						}
						else
						{
							success = true;
						}

						if (success)
						{
							sprite->accessBitmap().copy(bitmap, rect);
						}
					}
					else
					{
						// The sprite is the whole bitmap
						success = FileHelper::loadBitmap(static_cast<ComponentSprite*>(item.mSprite)->accessBitmap(), fullpath);
					}
					item.mSprite->mOffset = -center;
				}
			}
		}
	}
}

void SpriteCollection::addSpritePalette(uint64 paletteKey, const Item& item, std::vector<uint32>& palette)
{
	// After loading from a BMP, the palette is set to all opaque colors, but we usually need index 0 to be transparent
	palette[0] &= 0x00ffffff;
	SpritePalette& spritePalette = mSpritePalettes[paletteKey];
	spritePalette.mItem = &item;
	spritePalette.mColors = palette;
}

#endif
