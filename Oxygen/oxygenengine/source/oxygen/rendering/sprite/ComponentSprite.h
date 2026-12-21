/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#include "oxygen/rendering/sprite/SpriteBase.h"


class ComponentSprite : public SpriteBase
{
public:
	void clear();

	inline const Bitmap& getBitmap() const  { return mBitmap; }
	inline Bitmap& accessBitmap()  { return mBitmap; }

#if defined(RMX_PLATFORM_PS3)
	inline Vec2i getSize() const override  { return mBitmap.isEmpty() ? mReleasedSize : mBitmap.getSize(); }

	inline void releasePixelData()  { if (!mBitmap.isEmpty()) mReleasedSize = mBitmap.getSize(); Bitmap().swap(mBitmap); }
	inline bool hasReleasedPixelData() const  { return mBitmap.isEmpty() && mReleasedSize.x > 0; }

	inline int getRepeatCountX() const  { return mRepeatCountX; }
	inline void setRepeatCountX(int count)  { mRepeatCountX = count; }
#else
	inline Vec2i getSize() const override  { return mBitmap.getSize(); }
#endif

private:
	Bitmap mBitmap;
#if defined(RMX_PLATFORM_PS3)
	int mRepeatCountX = 1;
	Vec2i mReleasedSize;
#endif
};
