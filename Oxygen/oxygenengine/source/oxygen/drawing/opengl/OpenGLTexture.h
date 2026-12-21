/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#ifdef RMX_WITH_OPENGL_SUPPORT

#include <rmxmedia.h>


class OpenGLTexture final
{
public:
#if defined(RMX_PLATFORM_PS3)
	OpenGLTexture();
#endif
	~OpenGLTexture();

	inline bool isValid() const		{ return mTextureHandle != 0; }
	inline GLuint getHandle() const	{ return mTextureHandle; }
	inline Vec2i getSize() const	{ return mSize; }

	void loadBitmap(const Bitmap& bitmap);
#if defined(RMX_PLATFORM_PS3)
	void setup(Vec2i size, GLint format, bool cpuUpdated = false);
	static uint64_t getTotalAllocatedVRAMBytes();
#else
	void setup(Vec2i size, GLint format);
#endif

private:
	GLuint mTextureHandle = 0;
	Vec2i mSize;
#if defined(RMX_PLATFORM_PS3)
	size_t mAllocatedVRAMBytes = 0;
#endif
};

#endif
