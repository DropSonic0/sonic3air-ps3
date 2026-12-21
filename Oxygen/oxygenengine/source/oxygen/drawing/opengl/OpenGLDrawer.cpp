/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#ifdef RMX_WITH_OPENGL_SUPPORT

#include "oxygen/drawing/opengl/OpenGLDrawer.h"
#include "oxygen/drawing/opengl/OpenGLDrawerResources.h"
#include "oxygen/drawing/opengl/OpenGLDrawerTexture.h"
#include "oxygen/drawing/opengl/OpenGLSpriteTextureManager.h"
#include "oxygen/drawing/opengl/OpenGLUpscaler.h"
#include "oxygen/drawing/DrawCollection.h"
#include "oxygen/drawing/DrawCommand.h"
#include "oxygen/application/EngineMain.h"
#include "oxygen/helper/Logging.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectColoredShader.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectIndexedShader.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectTexturedShader.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectTexturedUVShader.h"
#include "oxygen/rendering/opengl/shaders/SimpleRectVertexColorShader.h"
#include "oxygen/resources/PaletteCollection.h"
#include "oxygen/resources/SpriteCollection.h"
#if defined(RMX_PLATFORM_PS3)
#include "oxygen/application/Application.h"
#include "oxygen/application/gameview/GameView.h"
#include "oxygen/platform/PlatformFunctions.h"
#endif


#if defined(DEBUG) && defined(PLATFORM_WINDOWS)
	// Note that this requires OpenGL 4.3
#define USE_OPENGL_MESSAGE_CALLBACK
#endif

#if defined(RMX_PLATFORM_PS3)
void Shader_setCompileProgressCallback(void(*callback)());
void Shader_unbindCg();
#endif

namespace opengldrawer
{
	void performShaderSourcePostProcessing(String& source, Shader::ShaderType shaderType)
	{
		// Require glsl version 1.50 on Mac
	#ifdef PLATFORM_MAC
		String line;
		int pos = 0;
		while (pos < source.length())
		{
			const int lineStart = pos;
			pos = source.getLine(line, pos);

			// Only versions 130 and 140 are currently used in our shaders, and it's unlikely we'll use other versions before 150, so this should be fine
			line.trimWhitespace();
			int substringOffset = line.findString("#version 130");
			if (substringOffset == -1)
				substringOffset = line.findString("#version 140");

			if (substringOffset != -1)
			{
				// Replace only the one digit, to change the version to "#version 150"
				source[lineStart + substringOffset + 10] = '5';
				return;
			}
		}
	#endif
	}

	bool applyShaderBlendMode(Shader::BlendMode blendMode, OpenGLDrawerResources* resources)
	{
		switch (blendMode)
		{
			case Shader::BlendMode::OPAQUE:		resources->setBlendMode(BlendMode::OPAQUE);		return true;
			case Shader::BlendMode::ALPHA:		resources->setBlendMode(BlendMode::ALPHA);		return true;
			case Shader::BlendMode::ADD:		resources->setBlendMode(BlendMode::ADDITIVE);	return true;
			case Shader::BlendMode::UNDEFINED:	break;
		}
		return false;
	}

#if defined(RMX_PLATFORM_PS3)
	static OpenGLDrawerResources* ps3ShaderBlendResources = nullptr;
	static bool ps3ApplyShaderBlend(Shader::BlendMode blendMode)
	{
		return applyShaderBlendMode(blendMode, ps3ShaderBlendResources);
	}

	static bool ps3ShaderDialogActive = false;
	static const char* const PS3_SHADER_DIALOG_TEXT = "               Loading LIBRMX\n               Loading LEMONSCRIPT\n               Loading OXYGENENGINE\n               Loading OXYGEN-NETCORE\n               Loading SONIC3AIR\n               Loading DATA\n               Loading ROM\n                  ... Please wait ...";

	static GLuint ps3BgTexture = 0;
	static bool   ps3BgTried = false;

	static void ps3LoadingBgLoad()
	{
		ps3BgTried = true;

		Bitmap bitmap;
		Bitmap::LoadResult result;
		if (!bitmap.load(L"data/images/loading/loading.png", &result) || bitmap.empty())
			return;

		glGenTextures(1, &ps3BgTexture);
		glBindTexture(GL_TEXTURE_2D, ps3BgTexture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bitmap.getWidth(), bitmap.getHeight(), 0,
			GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, bitmap.getData());
	}

	static void ps3LoadingBgDraw()
	{
		static GLint vp[4] = { 0, 0, 0, 0 };
		if (vp[2] == 0)
		{
			glGetIntegerv(GL_VIEWPORT, vp);
			if (vp[2] <= 0 || vp[3] <= 0) { vp[0] = 0; vp[1] = 0; vp[2] = 1920; vp[3] = 1080; }
		}

		if (!ps3BgTried) ps3LoadingBgLoad();
		if (ps3BgTexture == 0) return;
		Shader_unbindCg();
		glEnable(GL_TEXTURE_2D);

		glViewport(vp[0], vp[1], vp[2], vp[3]);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_BLEND);
		glDisable(GL_DEPTH_TEST);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glBindTexture(GL_TEXTURE_2D, ps3BgTexture);

		static const float verts[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
		static const float uvs[] = { 0, 1, 1, 1, 0, 0, 1, 0 };
		glEnableClientState(GL_VERTEX_ARRAY);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glVertexPointer(2, GL_FLOAT, 0, verts);
		glTexCoordPointer(2, GL_FLOAT, 0, uvs);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		glDisableClientState(GL_VERTEX_ARRAY);
	}

	static void ps3LoadingBgFree()
	{
		if (ps3BgTexture) { glDeleteTextures(1, &ps3BgTexture); ps3BgTexture = 0; }
	}

	static void ps3ShaderCompileProgress()
	{
		ps3LoadingBgDraw();
		PlatformFunctions::progressDialogUpdate(PS3_SHADER_DIALOG_TEXT, 0);
	}
#endif

#ifdef USE_OPENGL_MESSAGE_CALLBACK
	void GLAPIENTRY openGLMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* userParam)
	{
		const constexpr bool showMessages = true;			// Only errors, or other messages as well?
		const constexpr bool showNotifications = false;		// If showing messages, include notifications as well?

		if (type != GL_DEBUG_TYPE_ERROR)
		{
			if (!showMessages)
				return;
			if (!showNotifications && severity == GL_DEBUG_SEVERITY_NOTIFICATION)
				return;
		}

		const char* titleString = (type == GL_DEBUG_TYPE_ERROR) ? "OpenGL Error" : "OpenGL Message";
		const char* severityString = (severity == GL_DEBUG_SEVERITY_HIGH)		  ? "High" :
									 (severity == GL_DEBUG_SEVERITY_MEDIUM)		  ? "Medium" :
									 (severity == GL_DEBUG_SEVERITY_LOW)		  ? "Low" :
									 (severity == GL_DEBUG_SEVERITY_NOTIFICATION) ? "Notification" : "<unknown>";
		const char* typeString = (type == GL_DEBUG_TYPE_ERROR)				 ? "Error" :
								 (type == GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR) ? "Deprecated Behavior" :
								 (type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR)	 ? "Undefined Behavior" :
								 (type == GL_DEBUG_TYPE_PORTABILITY)		 ? "Portability" :
								 (type == GL_DEBUG_TYPE_PERFORMANCE)		 ? "Performance" :
								 (type == GL_DEBUG_TYPE_MARKER)				 ? "Marker" :
								 (type == GL_DEBUG_TYPE_PUSH_GROUP)			 ? "Push Group" :
								 (type == GL_DEBUG_TYPE_POP_GROUP)			 ? "Pop Group" : "<other>";

		RMX_ERROR(titleString << " (severity = " << severityString << ", type = " << typeString << "):\n" << message, );
	}
#endif


	struct Internal
	{
	public:
		Internal()
		{
		#if defined(RMX_USE_GLEW)
			// GLEW initialization
			RMX_LOG_INFO("GLEW initialization...");
			const GLenum result = glewInit();
			if (result != GLEW_OK)
			{
				RMX_ERROR("Error in OpenGL initialization (glewInit):\n" << glewGetErrorString(result), );
				return;
			}
		#endif

		#if defined(RMX_USE_GLAD)
			// GLAD initialization
			RMX_LOG_INFO("GLAD initialization...");
			gladLoadGL();
		#endif

#if !defined(RMX_PLATFORM_PS3)
			// Register oxygen-specific callback for shader source code post-processing
			//  -> Must be done before loading first shaders in "OpenGLDrawerResources::startup" and "Upscaler::startup"
			Shader::mShaderSourcePostProcessCallback = std::bind(&opengldrawer::performShaderSourcePostProcessing, std::placeholders::_1, std::placeholders::_2);

			// Also register callback for blend mode changes by shaders
			Shader::mShaderApplyBlendModeCallback = std::bind(&opengldrawer::applyShaderBlendMode, std::placeholders::_1, &mResources);
#else
			ps3ShaderBlendResources = &mResources;
			Shader::mShaderSourcePostProcessCallback = &opengldrawer::performShaderSourcePostProcessing;
			Shader::mShaderApplyBlendModeCallback = &ps3ApplyShaderBlend;
#endif

		#ifdef USE_OPENGL_MESSAGE_CALLBACK
			// Register OpenGL message callback for debugging
			glEnable(GL_DEBUG_OUTPUT);
			glDebugMessageCallback(openGLMessageCallback, 0);
#endif

#if defined(RMX_PLATFORM_PS3)
			for (int i = 0; i < 3; ++i) { ps3LoadingBgDraw(); psglSwap(); }
			PlatformFunctions::progressDialogOpen(PS3_SHADER_DIALOG_TEXT, false, true);
			Shader_setCompileProgressCallback(&ps3ShaderCompileProgress);
			ps3ShaderDialogActive = true;
		#endif

			// Startup OpenGL drawer resources, including quad VAO and some basic shaders
			RMX_LOG_INFO("OpenGL drawer resources startup");
			mResources.startup();

			// Setup OpenGL defaults
			RMX_LOG_INFO("Setting OpenGL defaults...");
			mResources.setBlendMode(BlendMode::OPAQUE);

			mSetupSuccessful = true;
		}

		~Internal()
		{
			if (mSetupSuccessful)
			{
				mResources.shutdown();
			}
		}

		OpenGLDrawerTexture* createTexture(DrawerTexture& outTexture)
		{
			OpenGLDrawerTexture* texture = new OpenGLDrawerTexture(outTexture);
			return texture;
		}

		Vec4f getTransformOfRectInViewport(const Recti& inputRect)
		{
			// This transform is the right one to use if vertex positions are normalized inside the given input rectangle
			//  -> I.e. (0.0f, 0.0f) refers to the rect's upper left corner, and (1.0f, 1.0f) to the lower right corner
			Vec4f transform;
			transform.x = mPixelToViewSpaceTransform.x + (float)inputRect.x * mPixelToViewSpaceTransform.z;
			transform.y = mPixelToViewSpaceTransform.y + (float)inputRect.y * mPixelToViewSpaceTransform.w;
			transform.z = (float)inputRect.width * mPixelToViewSpaceTransform.z;
			transform.w = (float)inputRect.height * mPixelToViewSpaceTransform.w;
			return transform;
		}

		inline const Vec4f& getPixelToViewSpaceTransform() const  { return mPixelToViewSpaceTransform; }

		bool mayRenderAnything() const
		{
			return !mInvalidScissorRegion;
		}

		void applySamplingMode()
		{
			switch (mCurrentSamplingMode)
			{
				case SamplingMode::POINT:
				{
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
					break;
				}
				case SamplingMode::BILINEAR:
				{
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
					break;
				}
			}
		}

		void applyWrapMode()
		{
			switch (mCurrentWrapMode)
			{
				case TextureWrapMode::CLAMP:
				{
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
					break;
				}
				case TextureWrapMode::REPEAT:
				{
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
					break;
				}
			}
		}

		GLuint setupTexture(DrawerTexture& drawerTexture)
		{
			OpenGLDrawerTexture* openGLDrawerTexture = drawerTexture.getImplementation<OpenGLDrawerTexture>();
			RMX_CHECK(nullptr != openGLDrawerTexture, "Invalid OpenGL texture implementation", return 0);
			const GLuint textureHandle = openGLDrawerTexture->getTextureHandle();

			if (openGLDrawerTexture->mSamplingMode != mCurrentSamplingMode || openGLDrawerTexture->mWrapMode != mCurrentWrapMode)
			{
				glBindTexture(GL_TEXTURE_2D, textureHandle);
				applySamplingMode();
				applyWrapMode();
				openGLDrawerTexture->mSamplingMode = mCurrentSamplingMode;
				openGLDrawerTexture->mWrapMode = mCurrentWrapMode;
			}
			return textureHandle;
		}

		OpenGLFontOutput& getOpenGLFontOutput(Font& font)
		{
			// Get or create OpenGLFontOutput instance
#if !defined(RMX_PLATFORM_PS3)
			OpenGLFontOutput* fontOutput = mapFind(mFontOutputMap, &font);
			if (nullptr != fontOutput)
				return *fontOutput;

			const auto pair = mFontOutputMap.emplace(&font, font);
			return pair.first->second;
#else
			std::shared_ptr<OpenGLFontOutput>* fontOutputPtr = mapFind(mFontOutputMap, &font);
			if (nullptr != fontOutputPtr && *fontOutputPtr)
				return **fontOutputPtr;

			std::shared_ptr<OpenGLFontOutput> fontOutput(new OpenGLFontOutput(font));
			mFontOutputMap.insert(std::make_pair(&font, fontOutput));
			return *fontOutput;
#endif
		}

		void drawRect(Recti targetRect, GLuint textureHandle, const Color& color, Vec2f uv0 = Vec2f(0.0f, 0.0f), Vec2f uv1 = Vec2f(1.0f, 1.0f))
		{
			const Vec4f transform = getTransformOfRectInViewport(targetRect);
			if (textureHandle != 0)
			{
				const bool needsTintColor = (color != Color::WHITE);

				if (uv0.x == 0.0f && uv0.y == 0.0f && uv1.x == 1.0f && uv1.y == 1.0f)
				{
					SimpleRectTexturedShader& shader = mResources.getSimpleRectTexturedShader(needsTintColor, mResources.getBlendMode() == BlendMode::ALPHA);
					shader.setup(textureHandle, transform, color);
					mResources.getSimpleQuadVAO().draw(GL_TRIANGLES);
				}
				else
				{
					SimpleRectTexturedUVShader& shader = mResources.getSimpleRectTexturedUVShader(needsTintColor, mResources.getBlendMode() == BlendMode::ALPHA);
					shader.setup(textureHandle, transform, color);

					const float vertexData[] =
					{
						0.0f, 0.0f, uv0.x, uv0.y,		// Upper left
						0.0f, 1.0f, uv0.x, uv1.y,		// Lower left
						1.0f, 1.0f, uv1.x, uv1.y,		// Lower right
						1.0f, 1.0f, uv1.x, uv1.y,		// Lower right
						1.0f, 0.0f, uv1.x, uv0.y,		// Upper right
						0.0f, 0.0f, uv0.x, uv0.y		// Upper left
					};

					mMeshVAO.setup(opengl::VertexArrayObject::Format::P2_T2);
					mMeshVAO.updateVertexData(&vertexData[0], 6);
					mMeshVAO.draw(GL_TRIANGLES);
				}
			}
			else
			{
				SimpleRectColoredShader& shader = mResources.getSimpleRectColoredShader();
				shader.setup(color, transform);
				mResources.getSimpleQuadVAO().draw(GL_TRIANGLES);
			}
		}

		void drawIndexed(Recti targetRect, BufferTexture& texture, const OpenGLTexture& paletteTexture, const Color& color)
		{
			if (!texture.isValid())
				return;

			const Vec4f transform = getTransformOfRectInViewport(targetRect);
			const bool needsTintColor = (color != Color::WHITE);

			OpenGLShader::resetLastUsedShader();	// Needed as long as not all shaders are implemented using the OpenGLShader base class
			SimpleRectIndexedShader& shader = mResources.getSimpleRectIndexedShader(needsTintColor, mResources.getBlendMode() == BlendMode::ALPHA);
			shader.setup(texture, paletteTexture, transform, color);
			mResources.getSimpleQuadVAO().draw(GL_TRIANGLES);
		}

		void applyScissor(const Recti& scissorRect)
		{
#if defined(RMX_PLATFORM_PS3)
			if (!mOffscreenTarget)
			{
				const Vec2i screenSize = (FTX::Video.valid() && FTX::Video->isActive()) ? FTX::Video->getScreenSize() : Vec2i(1280, 720);
				const Recti displayRect = (mUpscaledRect.width > 0 && mUpscaledRect.height > 0) ? mUpscaledRect : Recti(0, 0, screenSize.x, screenSize.y);

				const int targetW = (mCurrentViewport.width > 0) ? mCurrentViewport.width : screenSize.x;
				const int targetH = (mCurrentViewport.height > 0) ? mCurrentViewport.height : screenSize.y;

				const float scaleX = (float)displayRect.width / (float)targetW;
				const float scaleY = (float)displayRect.height / (float)targetH;

				int glX = displayRect.x + roundToInt((float)scissorRect.x * scaleX);
				int glW = roundToInt((float)scissorRect.width * scaleX);
				int glH = roundToInt((float)scissorRect.height * scaleY);
				int glY = screenSize.y - (displayRect.y + roundToInt((float)(scissorRect.y + scissorRect.height) * scaleY));

				glX = std::max(glX, 0);
				glY = std::max(glY, 0);
				glW = std::max(glW, 0);
				glH = std::max(glH, 0);

				glScissor(glX, glY, glW, glH);
				return;
			}
			glScissor(std::max(scissorRect.x, 0), std::max(scissorRect.y, 0), std::max(scissorRect.width, 0), std::max(scissorRect.height, 0));
			return;
#endif
			glScissor(scissorRect.x, scissorRect.y, std::max(scissorRect.width, 0), std::max(scissorRect.height, 0));
		}

		void printText(Font& font, const StringReader& text, const Recti& rect, const DrawerPrintOptions& printOptions)
		{
			OpenGLFontOutput& fontOutput = getOpenGLFontOutput(font);
			const Vec2i pos = font.alignText(rect, text, printOptions.mAlignment);

			static std::vector<Font::TypeInfo> typeInfos;
			typeInfos.clear();
			font.getTypeInfos(typeInfos, pos, text, printOptions.mSpacing);
			if (typeInfos.empty())
				return;

			// Simple culling by checking the bounding box before rendering
			// TODO: This is not particularly precise, as it's not considering the real impact of effects (outlines, shadows, etc.) - instead, we're using a fixed tolerance value
			{
				const constexpr int TOLERANCE = 10;
				Vec2i boundingBoxMin(+0x7fffffff, +0x7fffffff);
				Vec2i boundingBoxMax(-0x7fffffff, -0x7fffffff);
				for (const Font::TypeInfo& typeInfo : typeInfos)
				{
					if (nullptr != typeInfo.mBitmap)
					{
						boundingBoxMin.x = std::min(boundingBoxMin.x, typeInfo.mPosition.x);
						boundingBoxMin.y = std::min(boundingBoxMin.y, typeInfo.mPosition.y);
						boundingBoxMax.x = std::max(boundingBoxMax.x, typeInfo.mPosition.x + typeInfo.mBitmap->getWidth());
						boundingBoxMax.y = std::max(boundingBoxMax.y, typeInfo.mPosition.y + typeInfo.mBitmap->getHeight());
					}
				}
				if (boundingBoxMin.x >= mCurrentViewport.x + mCurrentViewport.width + TOLERANCE || boundingBoxMax.x <= mCurrentViewport.x - TOLERANCE ||
					boundingBoxMin.y >= mCurrentViewport.y + mCurrentViewport.height + TOLERANCE || boundingBoxMax.y <= mCurrentViewport.y - TOLERANCE)
					return;
			}

			static OpenGLFontOutput::VertexGroups vertexGroups;
			fontOutput.buildVertexGroups(vertexGroups, typeInfos);

			SimpleRectTexturedUVShader& shader = mResources.getSimpleRectTexturedUVShader(true, true);
			for (const OpenGLFontOutput::VertexGroup& vertexGroup : vertexGroups.mVertexGroups)
			{
				shader.setup(vertexGroup.mTexture->getHandle(), getPixelToViewSpaceTransform(), printOptions.mTintColor);
#if defined(RMX_PLATFORM_PS3)
				glBindTexture(GL_TEXTURE_2D, vertexGroup.mTexture->getHandle());
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#endif
				static std::vector<float> vertexData;
				vertexData.resize(vertexGroup.mNumVertices * 4);
				for (size_t i = 0; i < vertexGroup.mNumVertices; ++i)
				{
					const OpenGLFontOutput::Vertex& src = vertexGroups.mVertices[vertexGroup.mStartIndex + i];
					float* dst = &vertexData[i * 4];
					dst[0] = src.mPosition.x;
					dst[1] = src.mPosition.y;
					dst[2] = src.mTexcoords.x;
					dst[3] = src.mTexcoords.y;
				}

				mMeshVAO.setup(opengl::VertexArrayObject::Format::P2_T2);
				mMeshVAO.updateVertexData(&vertexData[0], vertexGroup.mNumVertices);
				mMeshVAO.draw(GL_TRIANGLES);
			}
		}

	public:
		bool mSetupSuccessful = false;
		SDL_Window* mOutputWindow = nullptr;

		OpenGLDrawerResources mResources;
		OpenGLSpriteTextureManager mSpriteTextureManager;
#if defined(RMX_PLATFORM_PS3)
		uint32 mLastSpriteChangeCounter = 0xffffffff;
#endif

		Recti mCurrentViewport;
#if defined(RMX_PLATFORM_PS3)
		Recti mUpscaledRect;
		bool mOffscreenTarget = false;
#endif
		Vec4f mPixelToViewSpaceTransform;	// Transformation from pixel-based coordinates view space, in the form: (x, y) = offset; (z, w) = scale

		SamplingMode mCurrentSamplingMode = SamplingMode::POINT;
		TextureWrapMode mCurrentWrapMode = TextureWrapMode::CLAMP;

		std::vector<Recti> mScissorStack;
		bool mInvalidScissorRegion = false;

		opengl::VertexArrayObject mMeshVAO;			// Always using the same instances with different contents -- TODO: Some kind of caching could be useful

	private:
#if !defined(RMX_PLATFORM_PS3)
		std::unordered_map<Font*, OpenGLFontOutput> mFontOutputMap;
#else
		std::unordered_map<Font*, std::shared_ptr<OpenGLFontOutput>> mFontOutputMap;
#endif
	};
}



OpenGLDrawer::OpenGLDrawer() :
	mInternal(*new opengldrawer::Internal())
{
}

OpenGLDrawer::~OpenGLDrawer()
{
	delete &mInternal;
}

bool OpenGLDrawer::wasSetupSuccessful()
{
	return mInternal.mSetupSuccessful;
}

void OpenGLDrawer::updateDrawer(float deltaSeconds)
{
	mInternal.mResources.refresh(deltaSeconds);

#if defined(RMX_PLATFORM_PS3)
	const uint32 changeCounter = SpriteCollection::instance().getGlobalChangeCounter();
	if (changeCounter != mInternal.mLastSpriteChangeCounter)
	{
		mInternal.mLastSpriteChangeCounter = changeCounter;
		mInternal.mSpriteTextureManager.releaseOrphanedTextures();
	}
#endif
}

void OpenGLDrawer::createTexture(DrawerTexture& outTexture)
{
	outTexture.setImplementation(mInternal.createTexture(outTexture));
}

void OpenGLDrawer::refreshTexture(DrawerTexture& texture)
{
	createTexture(texture);
}

void OpenGLDrawer::setupRenderWindow(SDL_Window* window)
{
	mInternal.mOutputWindow = window;
}

void OpenGLDrawer::performRendering(const DrawCollection& drawCollection)
{
	for (DrawCommand* drawCommand : drawCollection.getDrawCommands())
	{
		switch (drawCommand->getType())
		{
			case DrawCommand::Type::UNDEFINED:
			{
				RMX_ERROR("Got invalid draw command", );
				continue;
			}

			case DrawCommand::Type::SET_WINDOW_RENDER_TARGET:
			{
				SetWindowRenderTargetDrawCommand& dc = drawCommand->as<SetWindowRenderTargetDrawCommand>();

				// Bind no frame buffer at all
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
#if defined(RMX_PLATFORM_PS3)
															mInternal.mOffscreenTarget = false;
#endif

				const Recti& viewport = dc.mViewport;
				mInternal.mCurrentViewport = viewport;
				glViewport_Recti(viewport);
#if defined(RMX_PLATFORM_PS3)
															const Vec2i screenSize = (FTX::Video.valid() && FTX::Video->isActive()) ? FTX::Video->getScreenSize() : Vec2i(1280, 720);
															mInternal.mUpscaledRect = Recti(0, 0, screenSize.x, screenSize.y);
#endif

				// Flip vertically
				mInternal.mPixelToViewSpaceTransform.x = -1.0f;
				mInternal.mPixelToViewSpaceTransform.y = 1.0f;
				mInternal.mPixelToViewSpaceTransform.z = 2.0f / (float)viewport.width;
				mInternal.mPixelToViewSpaceTransform.w = -2.0f / (float)viewport.height;
				break;
			}
			case DrawCommand::Type::SET_RENDER_TARGET:
			{
				SetRenderTargetDrawCommand& dc = drawCommand->as<SetRenderTargetDrawCommand>();

#if defined(RMX_PLATFORM_PS3)
													 if (!mInternal.mResources.getUpscaler().usesOffscreenTarget())
													 {
														 mInternal.mOffscreenTarget = false;

														 glBindFramebuffer(GL_FRAMEBUFFER, 0);
														 const Vec2i screenSize = FTX::Video->getScreenSize();

														 Recti targetDisplayRect = Application::instance().getGameView().getGameViewport();
														 if (targetDisplayRect.width <= 0 || targetDisplayRect.height <= 0)
														 {
															 targetDisplayRect = Recti(0, 0, screenSize.x, screenSize.y);
														 }

														 mInternal.mUpscaledRect = targetDisplayRect;
														 glViewport(targetDisplayRect.x, screenSize.y - (targetDisplayRect.y + targetDisplayRect.height), targetDisplayRect.width, targetDisplayRect.height);
														 mInternal.mCurrentViewport = dc.mViewport;

														 mInternal.mPixelToViewSpaceTransform.x = -1.0f;
														 mInternal.mPixelToViewSpaceTransform.y = 1.0f;
														 mInternal.mPixelToViewSpaceTransform.z = 2.0f / (float)dc.mViewport.width;
														 mInternal.mPixelToViewSpaceTransform.w = -2.0f / (float)dc.mViewport.height;
														 break;
													 }
													 mInternal.mOffscreenTarget = true;
#endif

				// Bind as frame buffer
				OpenGLDrawerTexture& drawerTexture = *dc.mTexture->getImplementation<OpenGLDrawerTexture>();
				glBindFramebuffer(GL_FRAMEBUFFER, drawerTexture.getFrameBufferHandle());

				const Recti& viewport = dc.mViewport;
				mInternal.mCurrentViewport = viewport;
				glViewport_Recti(viewport);

				mInternal.mPixelToViewSpaceTransform.x = -1.0f;
				mInternal.mPixelToViewSpaceTransform.y = -1.0f;
				mInternal.mPixelToViewSpaceTransform.z = 2.0f / (float)viewport.width;
				mInternal.mPixelToViewSpaceTransform.w = 2.0f / (float)viewport.height;
				break;
			}
			case DrawCommand::Type::RECT:
			{
				if (!mInternal.mayRenderAnything())
					break;

				RectDrawCommand& dc = drawCommand->as<RectDrawCommand>();
				GLuint textureHandle = 0;
				if (nullptr != dc.mTexture)
				{
					textureHandle = mInternal.setupTexture(*dc.mTexture);
				}

				mInternal.drawRect(dc.mRect, textureHandle, dc.mColor, dc.mUV0, dc.mUV1);
				break;
			}

			case DrawCommand::Type::UPSCALED_RECT:
			{
				if (!mInternal.mayRenderAnything())
					break;

#if defined(RMX_PLATFORM_PS3)
												 if (!mInternal.mResources.getUpscaler().usesOffscreenTarget())
													 break;
#endif
				UpscaledRectDrawCommand& dc = drawCommand->as<UpscaledRectDrawCommand>();
				mInternal.mResources.getUpscaler().renderImage(dc.mRect, dc.mTexture->getImplementation<OpenGLDrawerTexture>()->getTextureHandle(), dc.mTexture->getSize());
				break;
			}
			case DrawCommand::Type::SPRITE:
			{
				SpriteDrawCommand& sc = drawCommand->as<SpriteDrawCommand>();
				const SpriteCollection::Item* item = SpriteCollection::instance().getSprite(sc.mSpriteKey);
				if (nullptr == item)
					break;

				SpriteBase& sprite = *item->mSprite;
				Vec2i offset = sprite.mOffset;
				Vec2i size = sprite.getSize();
				if (sc.mScale.x != 1.0f || sc.mScale.y != 1.0f)
				{
					offset.x = roundToInt((float)offset.x * sc.mScale.x);
					offset.y = roundToInt((float)offset.y * sc.mScale.y);
					size.x = roundToInt((float)size.x * sc.mScale.x);
					size.y = roundToInt((float)size.y * sc.mScale.y);
				}
				const Recti targetRect(sc.mPosition + offset, size);

				if (item->mUsesComponentSprite)
				{
					const OpenGLTexture* texture = mInternal.mSpriteTextureManager.getComponentSpriteTexture(*item);
					if (nullptr == texture)
						break;

					// TODO: Cache sampling mode for the texture?
					//  -> That requires the sprite texture manager to store (more high level) OpenGLDrawerTexture instead of OpenGLTexture instances
					glBindTexture(GL_TEXTURE_2D, texture->getHandle());
					mInternal.applySamplingMode();

					mInternal.drawRect(targetRect, texture->getHandle(), sc.mTintColor);
				}
				else
				{
					BufferTexture* texture = mInternal.mSpriteTextureManager.getPaletteSpriteTexture(*item, false);
					if (nullptr == texture)
						break;

					const PaletteBase* palette = PaletteCollection::instance().getPalette(sc.mPaletteKey, 0);
					if (nullptr == palette)
						break;

					const OpenGLTexture& paletteTexture = mInternal.mResources.getCustomPaletteTexture(*palette, *palette);
					mInternal.drawIndexed(targetRect, *texture, paletteTexture, sc.mTintColor);
				}
				break;
			}

			case DrawCommand::Type::SPRITE_RECT:
			{
				SpriteRectDrawCommand& sc = drawCommand->as<SpriteRectDrawCommand>();
				const SpriteCollection::Item* item = SpriteCollection::instance().getSprite(sc.mSpriteKey);
				if (nullptr == item)
					break;
				if (!item->mUsesComponentSprite)
					break;

				OpenGLTexture* texture = mInternal.mSpriteTextureManager.getComponentSpriteTexture(*item);
				if (nullptr == texture)
					break;

				// TODO: Cache sampling mode for the texture?
				//  -> That requires the sprite texture manager to store (more high level) OpenGLDrawerTexture instead of OpenGLTexture instances
				glBindTexture(GL_TEXTURE_2D, texture->getHandle());
				mInternal.applySamplingMode();

				mInternal.drawRect(sc.mRect, texture->getHandle(), sc.mTintColor);
				break;
			}

			case DrawCommand::Type::MESH:
			{
				if (!mInternal.mayRenderAnything())
					break;

				MeshDrawCommand& dc = drawCommand->as<MeshDrawCommand>();
				if (dc.mTriangles.empty())
					break;
				if (nullptr == dc.mTexture)
					break;

				SimpleRectTexturedUVShader& shader = mInternal.mResources.getSimpleRectTexturedUVShader(false, true);
				shader.setup(mInternal.setupTexture(*dc.mTexture), mInternal.getPixelToViewSpaceTransform());

				static std::vector<float> vertexData;
				vertexData.resize(dc.mTriangles.size() * 4);
				for (size_t i = 0; i < dc.mTriangles.size(); ++i)
				{
					const DrawerMeshVertex& src = dc.mTriangles[i];
					float* dst = &vertexData[i * 4];
					dst[0] = src.mPosition.x;
					dst[1] = src.mPosition.y;
					dst[2] = src.mTexcoords.x;
					dst[3] = src.mTexcoords.y;
				}

				mInternal.mMeshVAO.setup(opengl::VertexArrayObject::Format::P2_T2);
				mInternal.mMeshVAO.updateVertexData(&vertexData[0], dc.mTriangles.size());
				mInternal.mMeshVAO.draw(GL_TRIANGLES);
				break;
			}

			case DrawCommand::Type::MESH_VERTEX_COLOR:
			{
				if (!mInternal.mayRenderAnything())
					break;

				MeshVertexColorDrawCommand& dc = drawCommand->as<MeshVertexColorDrawCommand>();
				if (dc.mTriangles.empty())
					break;

				SimpleRectVertexColorShader& shader = mInternal.mResources.getSimpleRectVertexColorShader();
				shader.setup(mInternal.getPixelToViewSpaceTransform());

				static std::vector<float> vertexData;
				vertexData.resize(dc.mTriangles.size() * 6);
				for (size_t i = 0; i < dc.mTriangles.size(); ++i)
				{
					const DrawerMeshVertex_P2_C4& src = dc.mTriangles[i];
					float* dst = &vertexData[i * 6];
					dst[0] = src.mPosition.x;
					dst[1] = src.mPosition.y;
					dst[2] = src.mColor.r;
					dst[3] = src.mColor.g;
					dst[4] = src.mColor.b;
					dst[5] = src.mColor.a;
				}

				mInternal.mMeshVAO.setup(opengl::VertexArrayObject::Format::P2_C4);
				mInternal.mMeshVAO.updateVertexData(&vertexData[0], dc.mTriangles.size());
				mInternal.mMeshVAO.draw(GL_TRIANGLES);
				break;
			}

			case DrawCommand::Type::SET_BLEND_MODE:
			{
				SetBlendModeDrawCommand& dc = drawCommand->as<SetBlendModeDrawCommand>();
				mInternal.mResources.setBlendMode(dc.mBlendMode);
				break;
			}

			case DrawCommand::Type::SET_SAMPLING_MODE:
			{
				SetSamplingModeDrawCommand& dc = drawCommand->as<SetSamplingModeDrawCommand>();
				mInternal.mCurrentSamplingMode = dc.mSamplingMode;
				break;
			}

			case DrawCommand::Type::SET_WRAP_MODE:
			{
				SetWrapModeDrawCommand& dc = drawCommand->as<SetWrapModeDrawCommand>();
				mInternal.mCurrentWrapMode = dc.mWrapMode;
				break;
			}

			case DrawCommand::Type::PRINT_TEXT:
			{
				if (!mInternal.mayRenderAnything())
					break;

				PrintTextDrawCommand& dc = drawCommand->as<PrintTextDrawCommand>();
				mInternal.printText(*dc.mFont, dc.mText, dc.mRect, dc.mPrintOptions);
				break;
			}

			case DrawCommand::Type::PRINT_TEXT_W:
			{
				if (!mInternal.mayRenderAnything())
					break;

				PrintTextWDrawCommand& dc = drawCommand->as<PrintTextWDrawCommand>();
				mInternal.printText(*dc.mFont, dc.mText, dc.mRect, dc.mPrintOptions);
				break;
			}

			case DrawCommand::Type::PUSH_SCISSOR:
			{
				PushScissorDrawCommand& dc = drawCommand->as<PushScissorDrawCommand>();

				Recti scissorRect = dc.mRect;
				if (mInternal.mScissorStack.empty())
				{
					glEnable(GL_SCISSOR_TEST);
				}
				else
				{
					scissorRect.intersect(mInternal.mScissorStack.back());
				}
#if !defined(RMX_PLATFORM_PS3)
				mInternal.mScissorStack.emplace_back(scissorRect);
				glScissor(scissorRect.x, scissorRect.y, std::max(scissorRect.width, 0), std::max(scissorRect.height, 0));
#else
												mInternal.mScissorStack.push_back(scissorRect);
												mInternal.applyScissor(scissorRect);
#endif
				mInternal.mInvalidScissorRegion = scissorRect.empty();
				break;
			}

			case DrawCommand::Type::POP_SCISSOR:
			{
				mInternal.mScissorStack.pop_back();
				if (mInternal.mScissorStack.empty())
				{
					glDisable(GL_SCISSOR_TEST);
					mInternal.mInvalidScissorRegion = false;
				}
				else
				{
					const Recti scissorRect = mInternal.mScissorStack.back();
#if !defined(RMX_PLATFORM_PS3)
					glScissor(scissorRect.x, scissorRect.y, std::max(scissorRect.width, 0), std::max(scissorRect.height, 0));
#else
												   mInternal.applyScissor(scissorRect);
#endif
					mInternal.mInvalidScissorRegion = scissorRect.empty();
				}
				break;
			}
		}
	}
}

void OpenGLDrawer::presentScreen()
{
#if defined(RMX_PLATFORM_PS3)
	if (opengldrawer::ps3ShaderDialogActive)
	{
		opengldrawer::ps3ShaderDialogActive = false;
		Shader_setCompileProgressCallback(nullptr);

		for (int i = 0; i < 3; ++i)
		{
			glDisable(GL_SCISSOR_TEST);
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);
			psglSwap();
		}

		PlatformFunctions::progressDialogClose();
		opengldrawer::ps3LoadingBgFree();
	}
	psglSwap();
#else
	SDL_GL_SwapWindow(mInternal.mOutputWindow);
#endif
}

OpenGLDrawerResources& OpenGLDrawer::getResources()
{
	return mInternal.mResources;
}

#endif
