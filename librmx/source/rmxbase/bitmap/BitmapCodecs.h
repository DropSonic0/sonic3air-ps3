/*
*	rmx Library
*	Copyright (C) 2008-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#pragma once

#include "Bitmap.h"


namespace rmx
{
	class API_EXPORT BitmapCodecBMP : public IBitmapCodec
	{
	public:
		bool canDecode(const String& format) const override;
		bool canEncode(const String& format) const override;
		bool decode(Bitmap& bitmap, InputStream& stream, Bitmap::LoadResult& outResult) override;
		bool encode(const Bitmap& bitmap, OutputStream& stream) override;
	};

#if defined(RMX_PLATFORM_PS3)
	class IPNGLineReceiver
	{
	public:
		virtual ~IPNGLineReceiver() {}
		virtual bool onImageStart(int width, int height) = 0;
		virtual bool onLine(int line, const uint32* pixels) = 0;
	};
#endif

	class API_EXPORT BitmapCodecPNG : public IBitmapCodec
	{
	public:
		bool canDecode(const String& format) const override;
		bool canEncode(const String& format) const override;
		bool decode(Bitmap& bitmap, InputStream& stream, Bitmap::LoadResult& outResult) override;
		bool encode(const Bitmap& bitmap, OutputStream& stream) override;

#if defined(RMX_PLATFORM_PS3)
		static bool decodeRepeatedX(Bitmap& outTile, int& outRepeatCount, const uint8* data, size_t size, const Vec2i& expectedSize, int maxRepeats);

		static bool decodeRects(const uint8* data, size_t size, const std::vector<Recti>& rects, std::vector<Bitmap>& outBitmaps);

		static bool decodeLines(const uint8* data, size_t size, IPNGLineReceiver& receiver);
#endif

	};

	class API_EXPORT BitmapCodecJPG : public IBitmapCodec
	{
	public:
		bool canDecode(const String& format) const override;
		bool canEncode(const String& format) const override;
		bool decode(Bitmap& bitmap, InputStream& stream, Bitmap::LoadResult& outResult) override;
		bool encode(const Bitmap& bitmap, OutputStream& stream) override;
	};

	class API_EXPORT BitmapCodecICO : public IBitmapCodec
	{
	public:
		bool canDecode(const String& format) const override;
		bool canEncode(const String& format) const override;
		bool decode(Bitmap& bitmap, InputStream& stream, Bitmap::LoadResult& outResult) override;
		bool encode(const Bitmap& bitmap, OutputStream& stream) override;
	};
}
