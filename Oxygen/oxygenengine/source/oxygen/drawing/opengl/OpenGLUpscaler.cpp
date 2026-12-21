/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef RMX_WITH_OPENGL_SUPPORT

#include "oxygen/drawing/opengl/OpenGLUpscaler.h"
#include "oxygen/drawing/opengl/OpenGLDrawerResources.h"
#include "oxygen/application/Configuration.h"
#include "oxygen/helper/FileHelper.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectTexturedShader.h"
#if defined(RMX_PLATFORM_PS3)
#include "SpuXbrz.h"
#include <sys/sys_time.h>
#endif

#if defined(RMX_PLATFORM_PS3)
#define PS3_XBRZ_SPU 1
#define PS3_XBRZ_SPU_THREADS 5
#define PS3_XBRZ_SPU_ELF_PATH "/dev_hdd0/game/SONIC3AIR/USRDIR/Shader_SPU.elf"
#endif


#if defined(RMX_PLATFORM_PS3)
namespace
{
	static float xbrzLineFactor(float a, float b, float scaleX, float scaleY)
	{
		return sqrtf(a * a * scaleX * scaleX + b * b * scaleY * scaleY) / (a * a + b * b);
	}
}
#endif

void OpenGLUpscaler::startup()
{
	mFilterLinear = false;

#if defined(RMX_PLATFORM_PS3)
	for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
	{
		mSpuPboInfo[i] = 0;
		mSpuPboGame[i] = 0;
		mSpuPboInfoPtr[i] = nullptr;
		mSpuPboGamePtr[i] = nullptr;
		mSpuOutRefBuffer[i] = 0;
		mSpuOutRefTexture[i] = 0;
		mSpuOutPtr[i] = nullptr;
	}
	mSpuPboIndex = 0;
	mSpuPboPrimedCount = 0;
	mSpuPboOk = false;
	mSpuPboSize = Vec2i();
	mSpuOutPitch = 0;
	mSpuOutSize = Vec2i();
	mSpuZeroCopyOut = false;
#endif

	switch (mType)
	{
		default:
		case Type::DEFAULT:
			break;

		case Type::SOFT:
		{
			mFilterLinear = true;

			mShaders.resize(2);
			FileHelper::loadShader(mShaders[0], L"data/shader/upscaler_soft.shader", "Standard");
			FileHelper::loadShader(mShaders[1], L"data/shader/upscaler_soft.shader", "Scanlines");
			break;
		}

	#if !defined(PLATFORM_VITA)
		case Type::XBRZ:
		{
			mShaders.resize(2);
			FileHelper::loadShader(mShaders[0], L"data/shader/upscaler_xbrz-freescale-pass0.shader", "Standard");
			FileHelper::loadShader(mShaders[1], L"data/shader/upscaler_xbrz-freescale-pass1.shader", "Standard");
			break;
		}

		case Type::HQX:
		{
#if defined(RMX_PLATFORM_PS3)
					  mShaders.resize(4);
#else
			mShaders.resize(3);
#endif
			FileHelper::loadShader(mShaders[0], L"data/shader/upscaler_hqx.shader", "Standard_2x");
			FileHelper::loadShader(mShaders[1], L"data/shader/upscaler_hqx.shader", "Standard_3x");
			FileHelper::loadShader(mShaders[2], L"data/shader/upscaler_hqx.shader", "Standard_4x");
#if defined(RMX_PLATFORM_PS3)
					  FileHelper::loadShader(mShaders[3], L"data/shader/upscaler_hqx_pass0.shader", "Standard");
#endif

			mLookupTextures.resize(3);
			mLookupTextures[0].mImagePath = L"data/shader/hq2x.png";
			mLookupTextures[1].mImagePath = L"data/shader/hq3x.png";
			mLookupTextures[2].mImagePath = L"data/shader/hq4x.png";
			break;
		}
	#endif
	}

#if defined(RMX_PLATFORM_PS3)
	if (mType != Type::XBRZ && mType != Type::HQX)
		return;
#endif

	mPass0Texture.setup(Configuration::instance().mGameScreen, rmx::OpenGLHelper::FORMAT_RGBA);

#if defined(RMX_PLATFORM_PS3)
	glBindTexture(GL_TEXTURE_2D, mPass0Texture.getHandle());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_ALLOCATION_HINT_SCE, GL_TEXTURE_LINEAR_GPU_SCE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_ARGB_SCE, Configuration::instance().mGameScreen.x, Configuration::instance().mGameScreen.y, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#endif

	mPass0Buffer.create();
	mPass0Buffer.attachTexture(GL_COLOR_ATTACHMENT0, mPass0Texture.getHandle(), GL_TEXTURE_2D);
	mPass0Buffer.finishCreation();
	mPass0Buffer.unbind();
}

void OpenGLUpscaler::shutdown()
{
#if defined(RMX_PLATFORM_PS3)
	if (nullptr != mSpuXbrz && mType == Type::DEFAULT)
	{
		delete mSpuXbrz;
		mSpuXbrz = nullptr;
}
	for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
	{
		if (mSpuOutRefTexture[i] != 0)
		{
			glDeleteTextures(1, &mSpuOutRefTexture[i]);
			mSpuOutRefTexture[i] = 0;
		}
		if (mSpuOutRefBuffer[i] != 0)
		{
			glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, mSpuOutRefBuffer[i]);
			glUnmapBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE);
			glDeleteBuffers(1, &mSpuOutRefBuffer[i]);
			mSpuOutRefBuffer[i] = 0;
			mSpuOutPtr[i] = nullptr;
		}
		if (mSpuPboInfo[i] != 0)
		{
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
			glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
			glDeleteBuffers(1, &mSpuPboInfo[i]);
			mSpuPboInfo[i] = 0;
			mSpuPboInfoPtr[i] = nullptr;
		}
		if (mSpuPboGame[i] != 0)
		{
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
			glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
			glDeleteBuffers(1, &mSpuPboGame[i]);
			mSpuPboGame[i] = 0;
			mSpuPboGamePtr[i] = nullptr;
		}
	}
	glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, 0);
	glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
	mSpuPboPrimedCount = 0;
	mSpuPboIndex = 0;
	mSpuZeroCopyOut = false;
#endif
}

#if defined(RMX_PLATFORM_PS3)
SpuXbrz* OpenGLUpscaler::mSpuXbrz = nullptr;
static OpenGLUpscaler* sLastActiveUpscaler = nullptr;

bool OpenGLUpscaler::renderXbrzSpu(const Recti& rect, GLuint textureHandle, Vec2i textureResolution)
{
	if (sLastActiveUpscaler != this)
	{
		sLastActiveUpscaler = this;
		mSpuPboPrimedCount = 0;
	}
	if (nullptr == mSpuXbrz)
	{
		mSpuXbrz = new SpuXbrz();
		if (!mSpuXbrz->initialize(PS3_XBRZ_SPU_ELF_PATH, PS3_XBRZ_SPU_THREADS))
		{
			mSpuFailed = true;
			return false;
		}
	}
	if (!mSpuXbrz->prepare(textureResolution.x, textureResolution.y, rect.width, rect.height))
	{
		mSpuFailed = true;
		return false;
	}

	const int srcW = textureResolution.x;
	const int srcH = textureResolution.y;
	const size_t srcBytes = (size_t)srcW * srcH * 4;


	if (mSpuOutSize.x != rect.width || mSpuOutSize.y != rect.height)
	{
		mSpuOutSize = Vec2i(rect.width, rect.height);
		mSpuZeroCopyOut = false;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			if (mSpuOutRefTexture[i] != 0)
			{
				glDeleteTextures(1, &mSpuOutRefTexture[i]);
				mSpuOutRefTexture[i] = 0;
			}
			if (mSpuOutRefBuffer[i] != 0)
			{
				glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, mSpuOutRefBuffer[i]);
				glUnmapBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE);
				glDeleteBuffers(1, &mSpuOutRefBuffer[i]);
				mSpuOutRefBuffer[i] = 0;
				mSpuOutPtr[i] = nullptr;
			}
		}

		mSpuOutPitch = (rect.width * 4 + 63) & ~63;
		bool allZeroCopyOk = true;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			glGenBuffers(1, &mSpuOutRefBuffer[i]);
			glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, mSpuOutRefBuffer[i]);
			glBufferData(GL_TEXTURE_REFERENCE_BUFFER_SCE, (GLsizeiptr)mSpuOutPitch * rect.height, NULL, GL_STATIC_DRAW);

			glGenTextures(1, &mSpuOutRefTexture[i]);
			glBindTexture(GL_TEXTURE_2D, mSpuOutRefTexture[i]);
			glTextureReferenceSCE(GL_TEXTURE_2D, 1, rect.width, rect.height, 1, GL_ARGB_SCE, mSpuOutPitch, 0);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			if (glGetError() == GL_NO_ERROR)
			{
				mSpuOutPtr[i] = glMapBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, GL_READ_WRITE);
			}
			else
			{
				mSpuOutPtr[i] = nullptr;
			}

			if (nullptr == mSpuOutPtr[i] || (((uintptr_t)mSpuOutPtr[i]) & 15) != 0 || glGetError() != GL_NO_ERROR)
			{
				allZeroCopyOk = false;
			}
		}
		glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, 0);

		mSpuZeroCopyOut = allZeroCopyOk;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			mSpuOutputTexture[i].setup(mSpuOutSize, rmx::OpenGLHelper::FORMAT_RGBA);
			glBindTexture(GL_TEXTURE_2D, mSpuOutputTexture[i].getHandle());
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
	}

	if (mSpuPboSize.x != srcW || mSpuPboSize.y != srcH)
	{
		mSpuPboSize = Vec2i(srcW, srcH);
		mSpuPboOk = false;
		mSpuPboPrimedCount = 0;
		mSpuPboIndex = 0;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			if (mSpuPboInfo[i] != 0)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
				glDeleteBuffers(1, &mSpuPboInfo[i]);
				mSpuPboInfo[i] = 0;
			}
			if (mSpuPboGame[i] != 0)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
				glDeleteBuffers(1, &mSpuPboGame[i]);
				mSpuPboGame[i] = 0;
			}
			glGenBuffers(1, &mSpuPboInfo[i]);
			glGenBuffers(1, &mSpuPboGame[i]);

			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
			glBufferData(GL_PIXEL_PACK_BUFFER_ARB, (GLsizeiptr)srcBytes, NULL, GL_SYSTEM_DRAW_SCE);
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
			glBufferData(GL_PIXEL_PACK_BUFFER_ARB, (GLsizeiptr)srcBytes, NULL, GL_SYSTEM_DRAW_SCE);
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);

		bool mappable = (glGetError() == GL_NO_ERROR);
		if (mappable)
		{
			for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
				mSpuPboInfoPtr[i] = glMapBuffer(GL_PIXEL_PACK_BUFFER_ARB, GL_READ_ONLY);
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
				mSpuPboGamePtr[i] = glMapBuffer(GL_PIXEL_PACK_BUFFER_ARB, GL_READ_ONLY);
				if (nullptr == mSpuPboInfoPtr[i] || nullptr == mSpuPboGamePtr[i])
					mappable = false;
			}
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
		}
		mSpuPboOk = mappable && (glGetError() == GL_NO_ERROR);
	}

	if (!mSpuCopyReady || mSpuCopyTexture.getSize() != textureResolution)
	{
		mSpuCopyTexture.setup(textureResolution, rmx::OpenGLHelper::FORMAT_RGBA);
		glBindTexture(GL_TEXTURE_2D, mSpuCopyTexture.getHandle());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_ALLOCATION_HINT_SCE, GL_TEXTURE_LINEAR_GPU_SCE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ARGB_SCE, textureResolution.x, textureResolution.y, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		if (!mSpuCopyReady)
			mSpuCopyBuffer.create();
		mSpuCopyBuffer.attachTexture(GL_COLOR_ATTACHMENT0, mSpuCopyTexture.getHandle(), GL_TEXTURE_2D);
		mSpuCopyBuffer.finishCreation();
		mSpuCopyBuffer.unbind();
		mSpuCopyReady = true;
	}

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, textureHandle);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	Shader& pass0Shader = mShaders[0];
	pass0Shader.bind();
	pass0Shader.setTexture("MainTexture", textureHandle, GL_TEXTURE_2D);
	pass0Shader.setParam("GameResolution", Vec2f(textureResolution));

	mResources.setBlendMode(BlendMode::OPAQUE);
	opengl::VertexArrayObject& vao = mResources.getSimpleQuadVAO();
	vao.bind();

	glBindFramebuffer(GL_FRAMEBUFFER, mPass0Buffer.getHandle());
	glViewport(0, 0, srcW, srcH);
	glDrawArrays(GL_TRIANGLES, 0, 6);

	const void* infoSource = nullptr;
	const void* gameSource = nullptr;
	const int writeSlot = mSpuPboIndex;
	const int readSlot = (mSpuPboPrimedCount >= 2) ? ((mSpuPboIndex + 1) % SPU_BUFFER_COUNT) : ((mSpuPboPrimedCount == 1) ? ((mSpuPboIndex + 2) % SPU_BUFFER_COUNT) : writeSlot);
	const int outSlot = mSpuPboIndex;

	if (mSpuPboOk)
	{
		glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[writeSlot]);
		glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (GLvoid*)0);
		glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
	}
	else
	{
		glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, mSpuXbrz->getInfoBuffer());
	}

	{
		glBindFramebuffer(GL_FRAMEBUFFER, mSpuCopyBuffer.getHandle());
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureHandle, 0);

		if (mSpuPboOk)
		{
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[writeSlot]);
			glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (GLvoid*)0);
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
		}
		else
		{
			glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, mSpuXbrz->getGameBuffer());
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	if (mSpuPboOk)
	{
		if (mSpuPboPrimedCount == 0)
		{
			glFinish();
			for (int s = 0; s < SPU_BUFFER_COUNT; ++s)
			{
				if (s != writeSlot)
				{
					if (mSpuPboInfoPtr[s] && mSpuPboInfoPtr[writeSlot])
						memcpy(mSpuPboInfoPtr[s], mSpuPboInfoPtr[writeSlot], srcBytes);
					if (mSpuPboGamePtr[s] && mSpuPboGamePtr[writeSlot])
						memcpy(mSpuPboGamePtr[s], mSpuPboGamePtr[writeSlot], srcBytes);
				}
			}
			mSpuPboPrimedCount = SPU_BUFFER_COUNT;
		}

		const void* infoPtr = mSpuPboInfoPtr[readSlot];
		const void* gamePtr = mSpuPboGamePtr[readSlot];

		if (nullptr != infoPtr && (((uintptr_t)infoPtr) & 15) == 0)
			infoSource = infoPtr;
		else if (nullptr != infoPtr)
			memcpy(mSpuXbrz->getInfoBuffer(), infoPtr, srcBytes);
		if (nullptr != gamePtr && (((uintptr_t)gamePtr) & 15) == 0)
			gameSource = gamePtr;
		else if (nullptr != gamePtr)
			memcpy(mSpuXbrz->getGameBuffer(), gamePtr, srcBytes);
	}

	const float scaleX = (float)rect.width / (float)srcW;
	const float scaleY = (float)rect.height / (float)srcH;
	const float kTable[4] =
	{
		xbrzLineFactor(1.0f, 1.0f, scaleX, scaleY), xbrzLineFactor(2.0f, 1.0f, scaleX, scaleY),
		xbrzLineFactor(1.0f, 2.0f, scaleX, scaleY), xbrzLineFactor(2.0f, 2.0f, scaleX, scaleY)
	};
	void* outDst = mSpuZeroCopyOut ? mSpuOutPtr[outSlot] : nullptr;
	int outPitch = mSpuZeroCopyOut ? mSpuOutPitch : 0;
	mSpuXbrz->start(kTable, gameSource, infoSource, outDst, outPitch);
	mSpuXbrz->wait();

	if (mSpuPboOk)
	{
		mSpuPboIndex = (mSpuPboIndex + 1) % SPU_BUFFER_COUNT;
		if (mSpuPboPrimedCount < SPU_BUFFER_COUNT)
			++mSpuPboPrimedCount;
	}

	GLuint resultTexture = 0;
	if (mSpuZeroCopyOut)
	{
		resultTexture = mSpuOutRefTexture[outSlot];
	}
	else
	{
		resultTexture = mSpuOutputTexture[outSlot].getHandle();
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, resultTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ARGB_SCE, rect.width, rect.height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, mSpuXbrz->getOutputBuffer());
	}

	OpenGLShader::resetLastUsedShader();
	SimpleRectTexturedShader& simpleRectTexturedShader = mResources.getSimpleRectTexturedShader(false, false);
	simpleRectTexturedShader.setup(resultTexture, Vec4f(-1.0f, 1.0f, 2.0f, -2.0f));

	mResources.setBlendMode(BlendMode::OPAQUE);
	vao.bind();

	glViewport_Recti(Recti(rect.x, FTX::screenHeight() - rect.height - rect.y, rect.width, rect.height));
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glViewport_Recti(FTX::screenRect());

	Shader::unbindShader();
	OpenGLShader::resetLastUsedShader();

	return true;
}

bool OpenGLUpscaler::renderSoftSpu(const Recti& rect, GLuint textureHandle, Vec2i textureResolution)
{
	if (sLastActiveUpscaler != this)
	{
		sLastActiveUpscaler = this;
		mSpuPboPrimedCount = 0;
	}
	if (nullptr == mSpuXbrz)
	{
		mSpuXbrz = new SpuXbrz();
		if (!mSpuXbrz->initialize(PS3_XBRZ_SPU_ELF_PATH, PS3_XBRZ_SPU_THREADS))
		{
			mSpuFailed = true;
			return false;
		}
	}
	if (!mSpuXbrz->prepare(textureResolution.x, textureResolution.y, rect.width, rect.height, SPU_SHADER_SOFT))
	{
		mSpuFailed = true;
		return false;
	}

	const int srcW = textureResolution.x;
	const int srcH = textureResolution.y;
	const size_t srcBytes = (size_t)srcW * srcH * 4;


	if (mSpuOutSize.x != rect.width || mSpuOutSize.y != rect.height)
	{
		mSpuOutSize = Vec2i(rect.width, rect.height);
		mSpuZeroCopyOut = false;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			if (mSpuOutRefTexture[i] != 0)
			{
				glDeleteTextures(1, &mSpuOutRefTexture[i]);
				mSpuOutRefTexture[i] = 0;
			}
			if (mSpuOutRefBuffer[i] != 0)
			{
				glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, mSpuOutRefBuffer[i]);
				glUnmapBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE);
				glDeleteBuffers(1, &mSpuOutRefBuffer[i]);
				mSpuOutRefBuffer[i] = 0;
				mSpuOutPtr[i] = nullptr;
			}
		}

		mSpuOutPitch = (rect.width * 4 + 63) & ~63;
		bool allZeroCopyOk = true;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			glGenBuffers(1, &mSpuOutRefBuffer[i]);
			glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, mSpuOutRefBuffer[i]);
			glBufferData(GL_TEXTURE_REFERENCE_BUFFER_SCE, (GLsizeiptr)mSpuOutPitch * rect.height, NULL, GL_STATIC_DRAW);

			glGenTextures(1, &mSpuOutRefTexture[i]);
			glBindTexture(GL_TEXTURE_2D, mSpuOutRefTexture[i]);
			glTextureReferenceSCE(GL_TEXTURE_2D, 1, rect.width, rect.height, 1, GL_ARGB_SCE, mSpuOutPitch, 0);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			if (glGetError() == GL_NO_ERROR)
			{
				mSpuOutPtr[i] = glMapBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, GL_READ_WRITE);
			}
			else
			{
				mSpuOutPtr[i] = nullptr;
			}

			if (nullptr == mSpuOutPtr[i] || (((uintptr_t)mSpuOutPtr[i]) & 15) != 0 || glGetError() != GL_NO_ERROR)
			{
				allZeroCopyOk = false;
			}
		}
		glBindBuffer(GL_TEXTURE_REFERENCE_BUFFER_SCE, 0);

		mSpuZeroCopyOut = allZeroCopyOk;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			mSpuOutputTexture[i].setup(mSpuOutSize, rmx::OpenGLHelper::FORMAT_RGBA);
			glBindTexture(GL_TEXTURE_2D, mSpuOutputTexture[i].getHandle());
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
	}

	if (mSpuPboSize.x != srcW || mSpuPboSize.y != srcH)
	{
		mSpuPboSize = Vec2i(srcW, srcH);
		mSpuPboOk = false;
		mSpuPboPrimedCount = 0;
		mSpuPboIndex = 0;

		for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
		{
			if (mSpuPboInfo[i] != 0)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
				glDeleteBuffers(1, &mSpuPboInfo[i]);
				mSpuPboInfo[i] = 0;
			}
			if (mSpuPboGame[i] != 0)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
				glDeleteBuffers(1, &mSpuPboGame[i]);
				mSpuPboGame[i] = 0;
			}
			glGenBuffers(1, &mSpuPboInfo[i]);
			glGenBuffers(1, &mSpuPboGame[i]);

			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
			glBufferData(GL_PIXEL_PACK_BUFFER_ARB, (GLsizeiptr)srcBytes, NULL, GL_SYSTEM_DRAW_SCE);
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
			glBufferData(GL_PIXEL_PACK_BUFFER_ARB, (GLsizeiptr)srcBytes, NULL, GL_SYSTEM_DRAW_SCE);
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);

		bool mappable = (glGetError() == GL_NO_ERROR);
		if (mappable)
		{
			for (int i = 0; i < SPU_BUFFER_COUNT; ++i)
			{
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboInfo[i]);
				mSpuPboInfoPtr[i] = glMapBuffer(GL_PIXEL_PACK_BUFFER_ARB, GL_READ_ONLY);
				glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[i]);
				mSpuPboGamePtr[i] = glMapBuffer(GL_PIXEL_PACK_BUFFER_ARB, GL_READ_ONLY);
				if (nullptr == mSpuPboInfoPtr[i] || nullptr == mSpuPboGamePtr[i])
					mappable = false;
			}
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
		}
		mSpuPboOk = mappable && (glGetError() == GL_NO_ERROR);
	}

	if (!mSpuCopyReady || mSpuCopyTexture.getSize() != textureResolution)
	{
		mSpuCopyTexture.setup(textureResolution, rmx::OpenGLHelper::FORMAT_RGBA);
		glBindTexture(GL_TEXTURE_2D, mSpuCopyTexture.getHandle());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_ALLOCATION_HINT_SCE, GL_TEXTURE_LINEAR_GPU_SCE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ARGB_SCE, textureResolution.x, textureResolution.y, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		if (!mSpuCopyReady)
			mSpuCopyBuffer.create();
		mSpuCopyBuffer.attachTexture(GL_COLOR_ATTACHMENT0, mSpuCopyTexture.getHandle(), GL_TEXTURE_2D);
		mSpuCopyBuffer.finishCreation();
		mSpuCopyBuffer.unbind();
		mSpuCopyReady = true;
	}

	const void* gameSource = nullptr;
	const int writeSlot = mSpuPboIndex;
	const int readSlot = (mSpuPboPrimedCount >= 2) ? ((mSpuPboIndex + 1) % SPU_BUFFER_COUNT) : ((mSpuPboPrimedCount == 1) ? ((mSpuPboIndex + 2) % SPU_BUFFER_COUNT) : writeSlot);
	const int outSlot = mSpuPboIndex;

	{
		glBindFramebuffer(GL_FRAMEBUFFER, mSpuCopyBuffer.getHandle());
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureHandle, 0);

		if (mSpuPboOk)
		{
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, mSpuPboGame[writeSlot]);
			glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (GLvoid*)0);
			glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
		}
		else
		{
			glReadPixels(0, 0, srcW, srcH, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, mSpuXbrz->getGameBuffer());
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	if (mSpuPboOk)
	{
		if (mSpuPboPrimedCount == 0)
		{
			glFinish();
			for (int s = 0; s < SPU_BUFFER_COUNT; ++s)
			{
				if (s != writeSlot && mSpuPboGamePtr[s] && mSpuPboGamePtr[writeSlot])
					memcpy(mSpuPboGamePtr[s], mSpuPboGamePtr[writeSlot], srcBytes);
			}
			mSpuPboPrimedCount = SPU_BUFFER_COUNT;
		}

		const void* gamePtr = mSpuPboGamePtr[readSlot];
		if (nullptr != gamePtr && (((uintptr_t)gamePtr) & 15) == 0)
			gameSource = gamePtr;
		else if (nullptr != gamePtr)
			memcpy(mSpuXbrz->getGameBuffer(), gamePtr, srcBytes);
	}

	const int filtering = Configuration::instance().mFiltering;
	float pixelFactor = (float)rect.height / (float)srcH;
	pixelFactor *= (filtering == 1) ? 2.0f : 1.0f;
	pixelFactor = clamp(pixelFactor, 1.0f, 1000.0f);
	void* outDst = mSpuZeroCopyOut ? mSpuOutPtr[outSlot] : nullptr;
	int outPitch = mSpuZeroCopyOut ? mSpuOutPitch : 0;
	mSpuXbrz->start(nullptr, gameSource, nullptr, outDst, outPitch, SPU_SHADER_SOFT, pixelFactor);
	mSpuXbrz->wait();

	if (mSpuPboOk)
	{
		mSpuPboIndex = (mSpuPboIndex + 1) % SPU_BUFFER_COUNT;
		if (mSpuPboPrimedCount < SPU_BUFFER_COUNT)
			++mSpuPboPrimedCount;
	}

	GLuint resultTexture = 0;
	if (mSpuZeroCopyOut)
	{
		resultTexture = mSpuOutRefTexture[outSlot];
	}
	else
	{
		resultTexture = mSpuOutputTexture[outSlot].getHandle();
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, resultTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ARGB_SCE, rect.width, rect.height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, mSpuXbrz->getOutputBuffer());
	}

	OpenGLShader::resetLastUsedShader();
	SimpleRectTexturedShader& simpleRectTexturedShader = mResources.getSimpleRectTexturedShader(false, false);
	simpleRectTexturedShader.setup(resultTexture, Vec4f(-1.0f, 1.0f, 2.0f, -2.0f));

	mResources.setBlendMode(BlendMode::OPAQUE);
	opengl::VertexArrayObject& vao = mResources.getSimpleQuadVAO();
	vao.bind();

	glViewport_Recti(Recti(rect.x, FTX::screenHeight() - rect.height - rect.y, rect.width, rect.height));
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glViewport_Recti(FTX::screenRect());

	Shader::unbindShader();
	OpenGLShader::resetLastUsedShader();

	return true;
}
#endif

void OpenGLUpscaler::renderImage(const Recti& rect, GLuint textureHandle, Vec2i textureResolution)
{
#if defined(RMX_PLATFORM_PS3) && PS3_XBRZ_SPU
	if (mType == Type::XBRZ && !mSpuFailed)
	{
		if (renderXbrzSpu(rect, textureHandle, textureResolution))
			return;
	}
	else if (mType == Type::SOFT && !mSpuFailed && Configuration::instance().mScanlines == 0)
	{
		if (renderSoftSpu(rect, textureHandle, textureResolution))
			return;
	}
#endif

	const int filtering = Configuration::instance().mFiltering;
	const int scanlines = Configuration::instance().mScanlines;

	// Select upscaler
	Shader* upscaleShader = nullptr;
	Shader* pass0Shader = nullptr;
	int lookupTextureIndex = -1;

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, textureHandle);
	switch (mType)
	{
		default:
		case Type::DEFAULT:
			break;

		case Type::SOFT:
		{
			upscaleShader = &mShaders[(scanlines > 0) ? 1 : 0];
			break;
		}

		case Type::XBRZ:
		{
			pass0Shader = &mShaders[0];
			upscaleShader = &mShaders[1];
			break;
		}

		case Type::HQX:
		{
			switch (filtering)
			{
				default:
				case 4:
					lookupTextureIndex = 0;
					break;
				case 5:
					lookupTextureIndex = 1;
					break;
				case 6:
					lookupTextureIndex = 2;
					break;
			}
			upscaleShader = &mShaders[lookupTextureIndex];
#if defined(RMX_PLATFORM_PS3)
					  pass0Shader = &mShaders[3];
#endif
			break;
		}
	}

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mFilterLinear ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mFilterLinear ? GL_LINEAR : GL_NEAREST);
#if defined(RMX_PLATFORM_PS3)
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#endif

	// Multipass rendering?
	const bool isMultiPass = (nullptr != pass0Shader);
	Shader* firstShader = isMultiPass ? pass0Shader : upscaleShader;
	Shader* secondShader = upscaleShader;

	// Need a lookup texture?
	LookupTexture* lut = nullptr;
	if (lookupTextureIndex >= 0 && lookupTextureIndex < (int)mLookupTextures.size())
	{
		lut = &mLookupTextures[lookupTextureIndex];
		if (!lut->mInitialized)
		{
			Bitmap bitmap;
			if (FileHelper::loadBitmap(bitmap, lut->mImagePath))
			{
				lut->mTexture.loadBitmap(bitmap);
			}
			else
			{
				RMX_ERROR("Failed to load upscaler texture " << WString(lut->mImagePath).toStdString(), );
			}
			lut->mInitialized = true;
		}
	}

	if (mType == Type::DEFAULT)
	{
		SimpleRectTexturedShader& simpleRectTexturedShader = mResources.getSimpleRectTexturedShader(false, false);
		simpleRectTexturedShader.setup(textureHandle, Vec4f(-1.0f, 1.0f, 2.0f, -2.0f));
	}
	else
	{
		firstShader->bind();
		firstShader->setTexture("MainTexture", textureHandle, GL_TEXTURE_2D);
		firstShader->setParam("GameResolution", Vec2f(textureResolution));

		// Configuration for soft shader
		if (mType == Type::SOFT)
		{
			// PixelFactor is at least 1.0f, which is basically bilinear sampling, infinity would be point sampling
			float pixelFactor = rect.height / (float)textureResolution.y;
			pixelFactor *= (filtering == 1) ? 2.0f : 1.0f;
			firstShader->setParam("PixelFactor", clamp(pixelFactor, 1.0f, 1000.0f));

			if (firstShader == &mShaders[1])
			{
				firstShader->setParam("ScanlinesIntensity", (float)scanlines * 0.25f);
			}
		}

		// Configuration for shaders that need lookup textures
#if defined(RMX_PLATFORM_PS3)
		if (nullptr != lut && !isMultiPass)
#else
		if (nullptr != lut)
#endif
		{
#if defined(RMX_PLATFORM_PS3)
			firstShader->setTexture("LutTexture", lut->mTexture.getHandle(), GL_TEXTURE_2D);
#else
			firstShader->setTexture("LUT", lut->mTexture.getHandle(), GL_TEXTURE_2D);
#endif
		}
	}

	// Disable blending (though it shouldn't be necessary, as upscaling shaders usually do this already)
	mResources.setBlendMode(BlendMode::OPAQUE);

	opengl::VertexArrayObject& vao = mResources.getSimpleQuadVAO();
	vao.bind();

	if (isMultiPass)
	{
		// Render first pass
		glBindFramebuffer(GL_FRAMEBUFFER, mPass0Buffer.getHandle());
		glViewport(0, 0, textureResolution.x, textureResolution.y);

		glDrawArrays(GL_TRIANGLES, 0, 6);

		// And then the second pass
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		if (mPass0Texture.getSize() != textureResolution)
		{
			mPass0Texture.setup(textureResolution, rmx::OpenGLHelper::FORMAT_RGBA);
		}

		secondShader->bind();
		secondShader->setParam("GameResolution", Vec2f(textureResolution));
		secondShader->setParam("OutputSize", Vec2f(rect.getSize()));
#if defined(RMX_PLATFORM_PS3)
		if (mType == Type::XBRZ)
		{
			const float scaleX = (float)rect.width / (float)textureResolution.x;
			const float scaleY = (float)rect.height / (float)textureResolution.y;
			secondShader->setParam("KTable", Vec4f(xbrzLineFactor(1.0f, 1.0f, scaleX, scaleY), xbrzLineFactor(2.0f, 1.0f, scaleX, scaleY),
				xbrzLineFactor(1.0f, 2.0f, scaleX, scaleY), xbrzLineFactor(2.0f, 2.0f, scaleX, scaleY)));
		}
#endif
		secondShader->setTexture("MainTexture", mPass0Texture.getHandle(), GL_TEXTURE_2D);
		secondShader->setTexture("OrigTexture", textureHandle, GL_TEXTURE_2D);

#if defined(RMX_PLATFORM_PS3)
		if (nullptr != lut)
		{
			secondShader->setTexture("LutTexture", lut->mTexture.getHandle(), GL_TEXTURE_2D);
		}

#endif
	}

	// Flip rect in y direction
	glViewport_Recti(Recti(rect.x, FTX::screenHeight() - rect.height - rect.y, rect.width, rect.height));
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glViewport_Recti(FTX::screenRect());

#if defined(RMX_PLATFORM_PS3)
	Shader::unbindShader();
#else
	secondShader->unbind();
#endif
	OpenGLShader::resetLastUsedShader();
}

#endif
