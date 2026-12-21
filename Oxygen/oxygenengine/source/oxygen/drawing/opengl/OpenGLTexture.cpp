/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#ifdef RMX_WITH_OPENGL_SUPPORT

#if defined(RMX_PLATFORM_PS3)

#include "oxygen/drawing/opengl/OpenGLTexture.h"

namespace
{
	static uint64_t sTotalAllocatedVRAMBytes = 0;
}

uint64_t OpenGLTexture::getTotalAllocatedVRAMBytes()
{
	return sTotalAllocatedVRAMBytes;
}

OpenGLTexture::OpenGLTexture() :
mTextureHandle(0),
mSize(0, 0),
mAllocatedVRAMBytes(0)
{
}

OpenGLTexture::~OpenGLTexture()
{
	if (mTextureHandle != 0)
	{
		glDeleteTextures(1, &mTextureHandle);
	}
	if (mAllocatedVRAMBytes > 0)
	{
		sTotalAllocatedVRAMBytes = (sTotalAllocatedVRAMBytes > mAllocatedVRAMBytes) ? (sTotalAllocatedVRAMBytes - mAllocatedVRAMBytes) : 0;
		mAllocatedVRAMBytes = 0;
	}
}

#define S3AIR_TEXTURE_GPU_HINT 1

void OpenGLTexture::loadBitmap(const Bitmap& bitmap)
{
	const bool isNewTexture = (mTextureHandle == 0);
	if (isNewTexture)
		glGenTextures(1, &mTextureHandle);

	size_t newBytes = 0;
	if (!bitmap.isEmpty())
	{
		const int w = bitmap.getWidth();
		const int h = bitmap.getHeight();

		glBindTexture(GL_TEXTURE_2D, mTextureHandle);

#if defined(GL_TEXTURE_ALLOCATION_HINT_SCE) && S3AIR_TEXTURE_GPU_HINT
		if (isNewTexture)
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_ALLOCATION_HINT_SCE, GL_TEXTURE_LINEAR_GPU_SCE);
#endif

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glTexImage2D(GL_TEXTURE_2D, 0, rmx::OpenGLHelper::FORMAT_RGBA, w, h, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, bitmap.getData());

		mSize = bitmap.getSize();
		newBytes = (size_t)mSize.x * (size_t)mSize.y * 4;
	}
	else
	{
		mSize.set(0, 0);
	}

	if (newBytes >= mAllocatedVRAMBytes)
	{
		sTotalAllocatedVRAMBytes += (newBytes - mAllocatedVRAMBytes);
	}
	else
	{
		const size_t diff = mAllocatedVRAMBytes - newBytes;
		sTotalAllocatedVRAMBytes = (sTotalAllocatedVRAMBytes > diff) ? (sTotalAllocatedVRAMBytes - diff) : 0;
	}
	mAllocatedVRAMBytes = newBytes;
}

void OpenGLTexture::setup(Vec2i size, GLint format, bool cpuUpdated)
{
	if (mTextureHandle == 0)
	{
		glGenTextures(1, &mTextureHandle);
	}

	glBindTexture(GL_TEXTURE_2D, mTextureHandle);

#ifdef GL_TEXTURE_ALLOCATION_HINT_SCE
	if (cpuUpdated)
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_ALLOCATION_HINT_SCE, GL_TEXTURE_LINEAR_SYSTEM_SCE);
#endif


	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glTexImage2D(GL_TEXTURE_2D, 0, format, size.x, size.y, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);

	mSize = size;

	const size_t bytesPerPixel = (format == rmx::OpenGLHelper::FORMAT_RGB) ? 3 : 4;
	const size_t newBytes = (size_t)mSize.x * (size_t)mSize.y * bytesPerPixel;
	if (newBytes >= mAllocatedVRAMBytes)
	{
		sTotalAllocatedVRAMBytes += (newBytes - mAllocatedVRAMBytes);
	}
	else
	{
		const size_t diff = mAllocatedVRAMBytes - newBytes;
		sTotalAllocatedVRAMBytes = (sTotalAllocatedVRAMBytes > diff) ? (sTotalAllocatedVRAMBytes - diff) : 0;
	}
	mAllocatedVRAMBytes = newBytes;
}

#else

#include "oxygen/drawing/opengl/OpenGLTexture.h"


OpenGLTexture::~OpenGLTexture()
{
	if (mTextureHandle != 0)
	{
		glDeleteTextures(1, &mTextureHandle);
	}
}

void OpenGLTexture::loadBitmap(const Bitmap& bitmap)
{
	if (mTextureHandle == 0)
	{
		glGenTextures(1, &mTextureHandle);
	}

	if (!bitmap.isEmpty())
	{
		glBindTexture(GL_TEXTURE_2D, mTextureHandle);
		glTexImage2D(GL_TEXTURE_2D, 0, rmx::OpenGLHelper::FORMAT_RGBA, bitmap.getWidth(), bitmap.getHeight(), 0, GL_RGBA, GL_UNSIGNED_BYTE, bitmap.getData());

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}

	mSize = bitmap.getSize();
}

void OpenGLTexture::setup(Vec2i size, GLint format)
{
	if (mTextureHandle == 0)
	{
		glGenTextures(1, &mTextureHandle);
	}

	glBindTexture(GL_TEXTURE_2D, mTextureHandle);
	glTexImage2D(GL_TEXTURE_2D, 0, format, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	mSize = size;

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

#endif

#endif
