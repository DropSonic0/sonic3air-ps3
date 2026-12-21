/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#ifdef RMX_WITH_OPENGL_SUPPORT

#include "oxygen/drawing/opengl/OpenGLTexture.h"

class OpenGLDrawerResources;
#if defined(RMX_PLATFORM_PS3)
class SpuXbrz;
#endif


class OpenGLUpscaler
{
public:
	enum class Type
	{
		DEFAULT,
		SOFT,
		XBRZ,
		HQX
	};

public:
	OpenGLUpscaler(Type type, OpenGLDrawerResources& resources) : mType(type), mResources(resources) {}

	void startup();
	void shutdown();

	void renderImage(const Recti& rect, GLuint textureHandle, Vec2i textureResolution);

#if defined(RMX_PLATFORM_PS3)
	inline bool usesOffscreenTarget() const  { return mType != Type::DEFAULT; }
#endif

#if defined(RMX_PLATFORM_PS3)
private:
	bool renderXbrzSpu(const Recti& rect, GLuint textureHandle, Vec2i textureResolution);
	bool renderSoftSpu(const Recti& rect, GLuint textureHandle, Vec2i textureResolution);
#endif

private:
	struct LookupTexture
	{
		bool mInitialized = false;
		std::wstring mImagePath;
		OpenGLTexture mTexture;
	};

private:
	const Type mType = Type::DEFAULT;
	OpenGLDrawerResources& mResources;

	std::vector<Shader> mShaders;
	Framebuffer mPass0Buffer;
	OpenGLTexture mPass0Texture;
	std::vector<LookupTexture> mLookupTextures;

	bool mFilterLinear = false;

#if defined(RMX_PLATFORM_PS3)
	static SpuXbrz* mSpuXbrz;
	bool mSpuFailed = false;
	OpenGLTexture mSpuCopyTexture;
	Framebuffer mSpuCopyBuffer;
	bool mSpuCopyReady = false;

	static const int SPU_BUFFER_COUNT = 3;

	GLuint mSpuPboInfo[SPU_BUFFER_COUNT] = { 0, 0, 0 };
	GLuint mSpuPboGame[SPU_BUFFER_COUNT] = { 0, 0, 0 };
	void* mSpuPboInfoPtr[SPU_BUFFER_COUNT] = { nullptr, nullptr, nullptr };
	void* mSpuPboGamePtr[SPU_BUFFER_COUNT] = { nullptr, nullptr, nullptr };

	int mSpuPboIndex = 0;
	int mSpuPboPrimedCount = 0;
	bool mSpuPboOk = false;
	Vec2i mSpuPboSize;

	GLuint mSpuOutRefBuffer[SPU_BUFFER_COUNT] = { 0, 0, 0 };
	GLuint mSpuOutRefTexture[SPU_BUFFER_COUNT] = { 0, 0, 0 };
	void* mSpuOutPtr[SPU_BUFFER_COUNT] = { nullptr, nullptr, nullptr };
	int mSpuOutPitch = 0;
	bool mSpuZeroCopyOut = false;

	OpenGLTexture mSpuOutputTexture[SPU_BUFFER_COUNT];
	Vec2i mSpuOutSize;
#endif
};

#endif
