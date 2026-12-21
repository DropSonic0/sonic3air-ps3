/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#ifdef RMX_WITH_OPENGL_SUPPORT

#include "oxygen/drawing/opengl/OpenGLSpriteTextureManager.h"




BufferTexture* OpenGLSpriteTextureManager::getPaletteSpriteTexture(const SpriteCollection::Item& cacheItem, bool useUpscaledSprite)
{
	RMX_CHECK(!cacheItem.mUsesComponentSprite, "Sprite is not a palette sprite", RMX_REACT_THROW);
	if (nullptr == cacheItem.mSprite)
		return nullptr;

	PaletteSprite& sprite = *static_cast<PaletteSprite*>(cacheItem.mSprite);
#if defined(RMX_PLATFORM_PS3)
	SpriteCollection::Item& mutableItem = const_cast<SpriteCollection::Item&>(cacheItem);
	mutableItem.mLastUsedFrame = SpriteCollection::instance().getFrameCounter();
	mutableItem.mLastUsedMs = SpriteCollection::instance().getNowMs();
#endif
	ChangeCounted<BufferTexture>& texture = mPaletteSpriteTextures[useUpscaledSprite ? (cacheItem.mKey + 0x123456) : cacheItem.mKey];

#if defined(RMX_PLATFORM_PS3)
	if (cacheItem.mLazySourceGroupKey != 0 && !useUpscaledSprite && sprite.hasReleasedPixelData() && texture.mChangeCounter == cacheItem.mChangeCounter)
	{
		texture.mChangeCounter = 0xffffffff;
	}
#endif

	// Check for change
	if (texture.mChangeCounter != cacheItem.mChangeCounter)
	{
#if defined(RMX_PLATFORM_PS3)
		if (cacheItem.mLazySourceGroupKey != 0)
		{
			if (sprite.hasReleasedPixelData())
				SpriteCollection::instance().reloadReleasedSprite(cacheItem.mKey);
			if (cacheItem.mLazyGroupKey != 0 || sprite.getBitmap().isEmpty())
			{
				if (texture.mTexture.isValid())
					return &texture.mTexture;
				return nullptr;
			}
		}
#endif

		const PaletteBitmap& bitmap = useUpscaledSprite ? sprite.getUpscaledBitmap() : sprite.getBitmap();
		const Vec2i size = bitmap.getSize();

#if defined(RMX_PLATFORM_PS3)
		if (size.x > 4096 || size.y > 4096)
		{
			RMX_LOG_INFO("[PS3 RSX Warning] Texture size " << size.x << "x" << size.y << " exceeds RSX max limit (4096). Clamping size and resampling bitmap.");
			const Vec2i newSize(std::min(size.x, 4096), std::min(size.y, 4096));

			PaletteBitmap scaledBitmap;
			scaledBitmap.rescale(bitmap, newSize.x, newSize.y);
			texture.mTexture.create(BufferTexture::PixelFormat::UINT_8, newSize, scaledBitmap.getData(), false);
		}
		else
		{
			texture.mTexture.create(BufferTexture::PixelFormat::UINT_8, size, bitmap.getData(), false);
		}
#else
		texture.mTexture.create(BufferTexture::PixelFormat::UINT_8, size, bitmap.getData());
#endif
		texture.mChangeCounter = cacheItem.mChangeCounter;
	}
	return &texture.mTexture;
}

OpenGLTexture* OpenGLSpriteTextureManager::getComponentSpriteTexture(const SpriteCollection::Item& cacheItem)
{
	RMX_CHECK(cacheItem.mUsesComponentSprite, "Sprite is not a component sprite", RMX_REACT_THROW);
	if (nullptr == cacheItem.mSprite)
		return nullptr;

#if defined(RMX_PLATFORM_PS3)
	const_cast<SpriteCollection::Item&>(cacheItem).mLastUsedFrame = SpriteCollection::instance().getFrameCounter();
#endif

	ChangeCounted<OpenGLTexture>& texture = mComponentSpriteTextures[cacheItem.mKey];

	// Check for change
	if (texture.mChangeCounter != cacheItem.mChangeCounter)
	{
		ComponentSprite& sprite = *static_cast<ComponentSprite*>(cacheItem.mSprite);
#if defined(RMX_PLATFORM_PS3)
		if (sprite.hasReleasedPixelData())
		{
			SpriteCollection::instance().reloadReleasedSprite(cacheItem.mKey);
		}
#endif

		const Bitmap& bitmap = sprite.getBitmap();
		const Vec2i size = bitmap.getSize();

#if defined(RMX_PLATFORM_PS3)
		if (bitmap.isEmpty() || cacheItem.mLazyGroupKey != 0)
		{
			if (texture.mTexture.getHandle() != 0)
				return &texture.mTexture;

			const uint32 firstFrame = cacheItem.mLazyFirstRequestFrame;
			const uint32 nowFrame   = SpriteCollection::instance().getFrameCounter();
			if (firstFrame == 0 || (nowFrame - firstFrame) < 3u)
				return nullptr;
			if (cacheItem.mLazyGroupKey != 0)
				return nullptr;
		}
#endif

#if defined(RMX_PLATFORM_PS3)
		if (size.x > 4096 || size.y > 4096)
		{
			RMX_LOG_INFO("[PS3 RSX Warning] Component texture size " << size.x << "x" << size.y << " exceeds RSX max limit (4096). Clamping size and resampling bitmap.");
			const Vec2i newSize(std::min(size.x, 4096), std::min(size.y, 4096));

			Bitmap scaledBitmap;
			scaledBitmap.rescale(bitmap, newSize.x, newSize.y);
			texture.mTexture.loadBitmap(scaledBitmap);
		}
		else
		{
		texture.mTexture.loadBitmap(bitmap);
		}
#else
		texture.mTexture.loadBitmap(bitmap);
#endif
		texture.mChangeCounter = cacheItem.mChangeCounter;

#if defined(RMX_PLATFORM_PS3)
		if (cacheItem.mLazySourceGroupKey != 0)
		{
			sprite.releasePixelData();
		}
#endif
	}
	return &texture.mTexture;
}

#if defined(RMX_PLATFORM_PS3)
size_t OpenGLSpriteTextureManager::releaseComponentSpriteTextures(const std::vector<uint64>& keys)
{
	size_t numDeleted = 0;
	for (const uint64 key : keys)
	{
		numDeleted += mComponentSpriteTextures.erase(key);
#if defined(RMX_PLATFORM_PS3)
		numDeleted += mPaletteSpriteTextures.erase(key);
		numDeleted += mPaletteSpriteTextures.erase(key + 0x123456);
#endif
	}
	return numDeleted;
}

size_t OpenGLSpriteTextureManager::releaseOrphanedTextures()
{
	const std::unordered_map<uint64, SpriteCollection::Item>& items = SpriteCollection::instance().getAllSprites();
	size_t numDeleted = 0;

	for (auto it = mComponentSpriteTextures.begin(); it != mComponentSpriteTextures.end();)
	{
		if (items.find(it->first) == items.end())
		{
			it = mComponentSpriteTextures.erase(it);
			++numDeleted;
		}
		else
		{
			++it;
		}
	}

	for (auto it = mPaletteSpriteTextures.begin(); it != mPaletteSpriteTextures.end();)
	{
		const uint64 key = it->first;
		const bool alive = (items.find(key) != items.end()) || (key >= 0x123456 && items.find(key - 0x123456) != items.end());
		if (!alive)
		{
			it = mPaletteSpriteTextures.erase(it);
			++numDeleted;
		}
		else
		{
			++it;
		}
	}

	return numDeleted;
}

void OpenGLSpriteTextureManager::clear()
{
	mPaletteSpriteTextures.clear();
	mComponentSpriteTextures.clear();
}
#endif

#endif