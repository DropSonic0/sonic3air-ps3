/*
*	rmx Library
*	Copyright (C) 2008-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "rmxbase.h"
#if defined(RMX_PLATFORM_PS3)
#include <zlib.h>
#include <sys/ppu_thread.h>
#endif

// For data decompression, either use zlib (which is faster) or alternatively the RmxDeflate class
#define USE_ZLIB


namespace rmx
{
	namespace
	{
		uint32 readUint32LE(const uint8* pointer)
		{
			// Read as little endian
#if defined(RMX_PLATFORM_PS3)
			return ((uint32)pointer[0]) + ((uint32)pointer[1] << 8) + ((uint32)pointer[2] << 16) + ((uint32)pointer[3] << 24);
#else
			return rmx::readMemoryUnaligned<uint32>(pointer);
#endif
		}

		uint32 readUint32BE(const uint8* pointer)
		{
			// Read as big endian
			return ((uint32)pointer[0] << 24) + ((uint32)pointer[1] << 16) + ((uint32)pointer[2] << 8) + ((uint32)pointer[3]);
		}

#if defined(RMX_PLATFORM_PS3)
		inline uint64 addBytes64(uint64 x, uint64 y)
		{
			return ((x & 0x7f7f7f7f7f7f7f7fULL) + (y & 0x7f7f7f7f7f7f7f7fULL)) ^ ((x ^ y) & 0x8080808080808080ULL);
		}

		inline int paethPredictor(int left, int up, int upLeft)
		{
			const int paeth = left + up - upLeft;
			const int d1 = abs(paeth - left);
			const int d2 = abs(paeth - up);
			const int d3 = abs(paeth - upLeft);
			if ((d1 <= d2) && (d1 <= d3))
				return left;
			else if (d2 <= d3)
				return up;
			else
				return upLeft;
		}

		inline bool lineRepeats(const uint8* line, int totalBytes, int shiftBytes)
		{
			const int compareBytes = totalBytes - shiftBytes;
			const uint8* other = line + shiftBytes;
			if ((((size_t)line | (size_t)other | (size_t)compareBytes) & 7) == 0)
			{
				const uint64* a = (const uint64*)line;
				const uint64* b = (const uint64*)other;
				for (int i = 0, n = compareBytes / 8; i < n; ++i)
				{
					if (a[i] != b[i])
						return false;
				}
				return true;
			}
			return (memcmp(line, other, compareBytes) == 0);
		}

		void unfilterPNGLine(uint8 filter, uint8* buf, const uint8* buf0, int numBytes, int bpp)
		{
			if (bpp == 4 && (numBytes & 3) == 0)
			{
				switch (filter)
				{
				case 1:
				{
						  uint32 a = 0, b = 0, c = 0, d = 0;
						  for (int i = 0; i < numBytes; i += 4)
						  {
							  a = (uint8)(a + buf[i]);
							  b = (uint8)(b + buf[i + 1]);
							  c = (uint8)(c + buf[i + 2]);
							  d = (uint8)(d + buf[i + 3]);
							  buf[i] = (uint8)a;
							  buf[i + 1] = (uint8)b;
							  buf[i + 2] = (uint8)c;
							  buf[i + 3] = (uint8)d;
						  }
						  return;
				}

				case 2:
				{
						  if ((((size_t)buf | (size_t)buf0 | (size_t)numBytes) & 7) == 0)
						  {
							  uint64* dst = (uint64*)buf;
							  const uint64* src = (const uint64*)buf0;
							  for (int i = 0, n = numBytes / 8; i < n; ++i)
								  dst[i] = addBytes64(dst[i], src[i]);
						  }
						  else
						  {
							  for (int i = 0; i < numBytes; ++i)
								  buf[i] += buf0[i];
						  }
						  return;
				}

				case 3:
				{
						  uint32 a = 0, b = 0, c = 0, d = 0;
						  for (int i = 0; i < numBytes; i += 4)
						  {
							  a = (uint8)(buf[i] + ((a + buf0[i]) >> 1));
							  b = (uint8)(buf[i + 1] + ((b + buf0[i + 1]) >> 1));
							  c = (uint8)(buf[i + 2] + ((c + buf0[i + 2]) >> 1));
							  d = (uint8)(buf[i + 3] + ((d + buf0[i + 3]) >> 1));
							  buf[i] = (uint8)a;
							  buf[i + 1] = (uint8)b;
							  buf[i + 2] = (uint8)c;
							  buf[i + 3] = (uint8)d;
						  }
						  return;
				}

				case 4:
				{
						  uint32 a = 0, b = 0, c = 0, d = 0;
						  uint32 ua = 0, ub = 0, uc = 0, ud = 0;
						  for (int i = 0; i < numBytes; i += 4)
						  {
							  const uint32 u0 = buf0[i], u1 = buf0[i + 1], u2 = buf0[i + 2], u3 = buf0[i + 3];
							  a = (uint8)(buf[i] + paethPredictor(a, u0, ua));
							  b = (uint8)(buf[i + 1] + paethPredictor(b, u1, ub));
							  c = (uint8)(buf[i + 2] + paethPredictor(c, u2, uc));
							  d = (uint8)(buf[i + 3] + paethPredictor(d, u3, ud));
							  buf[i] = (uint8)a;
							  buf[i + 1] = (uint8)b;
							  buf[i + 2] = (uint8)c;
							  buf[i + 3] = (uint8)d;
							  ua = u0;  ub = u1;  uc = u2;  ud = u3;
						  }
						  return;
				}
				}
			}

			switch (filter)
			{
			case 1:
			{
					  for (int i = bpp; i < numBytes; ++i)
						  buf[i] += buf[i - bpp];
					  break;
			}

			case 2:
			{
					  for (int i = 0; i < numBytes; ++i)
						  buf[i] += buf0[i];
					  break;
			}

			case 3:
			{
					  for (int i = 0; i < bpp && i < numBytes; ++i)
						  buf[i] += buf0[i] / 2;
					  for (int i = bpp; i < numBytes; ++i)
						  buf[i] += (buf[i - bpp] + buf0[i]) / 2;
					  break;
			}

			case 4:
			{
					  for (int i = 0; i < bpp && i < numBytes; ++i)
						  buf[i] += buf0[i];
					  for (int i = bpp; i < numBytes; ++i)
						  buf[i] += (uint8)paethPredictor(buf[i - bpp], buf0[i], buf0[i - bpp]);
					  break;
			}
			}
		}

		void convertPNGLine(uint8 colortype, const uint8* src, uint32* dst, int width, const uint32* palette)
		{
			switch (colortype)
			{
			case 0:
#if defined(RMX_PLATFORM_PS3)
				for (int i = 0; i < width; ++i)
					dst[i] = 0xff000000 + ((uint32)src[i] << 16) + ((uint32)src[i] << 8) + (uint32)src[i];
#else
				for (int i = 0; i < width; ++i)
					dst[i] = 0xff000000 + (0x010101 * src[i]);
#endif
				break;

			case 2:
#if defined(RMX_PLATFORM_PS3)
				for (int i = 0; i < width; ++i)
					dst[i] = 0xff000000 + ((uint32)src[i * 3 + 0] << 16) + ((uint32)src[i * 3 + 1] << 8) + (uint32)src[i * 3 + 2];
#else
				for (int i = 0; i < width; ++i)
					dst[i] = 0xff000000 + (readUint32LE(&src[i * 3]) & 0x00ffffff);
#endif
				break;

			case 3:
				for (int i = 0; i < width; ++i)
					dst[i] = palette[src[i]];
				break;

			case 4:
#if defined(RMX_PLATFORM_PS3)
				for (int i = 0; i < width; ++i)
					dst[i] = ((uint32)src[i * 2 + 1] << 24) + ((uint32)src[i * 2] << 16) + ((uint32)src[i * 2] << 8) + (uint32)src[i * 2];
#else
				for (int i = 0; i < width; ++i)
					dst[i] = (0x010101 * src[i * 2]) + (src[i * 2 + 1] << 24);
#endif
				break;

			case 6:
#if defined(RMX_PLATFORM_PS3)
				for (int i = 0; i < width; ++i)
					dst[i] = ((uint32)src[i * 4 + 3] << 24) + ((uint32)src[i * 4 + 0] << 16) + ((uint32)src[i * 4 + 1] << 8) + (uint32)src[i * 4 + 2];
#else
				memcpy(dst, src, width * 4);
#endif
				break;
			}
		}

		class PNGLineReader
		{
		public:
			PNGLineReader() : mInitialized(false), mZeroData(nullptr), mCurrent(0), mFirstLine(true), mBytesPerLine(0), mBpp(0)
			{
				mLines[0] = mLines[1] = nullptr;
			}
			~PNGLineReader()
			{
				if (mInitialized)
					inflateEnd(&mZStream);
			}

			bool init(const uint8* data, size_t size, int bytesPerLine, int bpp)
			{
				memset(&mZStream, 0, sizeof(mZStream));
				if (inflateInit(&mZStream) != Z_OK)
					return false;

				mInitialized = true;
				mZStream.next_in = const_cast<uint8*>(data);
				mZStream.avail_in = (uInt)size;
				mBytesPerLine = bytesPerLine;
				mBpp = bpp;

				for (int i = 0; i < 2; ++i)
				{
					mBuffers[i].assign(bytesPerLine + 32, 0);
					const size_t alignedDataStart = ((size_t)&mBuffers[i][0] + 1 + 15) & ~(size_t)15;
					mLines[i] = (uint8*)(alignedDataStart - 1);
				}
				mZeroLine.assign(bytesPerLine + 32, 0);
				mZeroData = (const uint8*)(((size_t)&mZeroLine[0] + 15) & ~(size_t)15);

				mCurrent = 0;
				mFirstLine = true;
				return true;
			}

			bool readLine(int numBytes)
			{
				const int previousIndex = mCurrent;
				mCurrent ^= 1;
				uint8* current = mLines[mCurrent];

				mZStream.next_out = current;
				mZStream.avail_out = (uInt)(mBytesPerLine + 1);
				const int result = inflate(&mZStream, Z_NO_FLUSH);
				if ((result != Z_OK && result != Z_STREAM_END) || mZStream.avail_out != 0)
					return false;

				const uint8 filter = current[0];
				if (filter > 4)
					return false;

				const uint8* previousLine = mFirstLine ? mZeroData : (mLines[previousIndex] + 1);
				unfilterPNGLine(filter, current + 1, previousLine, numBytes, mBpp);
				mFirstLine = false;
				return true;
			}

			inline const uint8* getLine() const  { return mLines[mCurrent] + 1; }

		private:
			z_stream mZStream;
			bool mInitialized;
			std::vector<uint8> mBuffers[2];
			std::vector<uint8> mZeroLine;
			uint8* mLines[2];
			const uint8* mZeroData;
			int mCurrent;
			bool mFirstLine;
			int mBytesPerLine;
			int mBpp;
		};
#endif
	}


	#define PNG_IHDR 0x49484452
	#define PNG_IDAT 0x49444154
	#define PNG_IEND 0x49454e44
	#define PNG_PLTE 0x504c5445

#if defined(RMX_PLATFORM_PS3)
	const uint8 PNGSignature[8] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a };
#else
	const uint32 PNGSignature[2] = { 0x474e5089, 0x0a1a0a0d };
#endif

	// PNG header
	struct PNGHeader
	{
		uint32 width;
		uint32 height;
		uint8  bitdepth;
		uint8  colortype;
		uint8  compression;
		uint8  filter;
		uint8  interlace;
	};

	#define RETURN(errcode) \
	{ \
		outResult.mError = errcode; \
		return (errcode == Bitmap::LoadResult::Error::OK); \
	}



	bool BitmapCodecPNG::canDecode(const String& format) const
	{
		return (format == "png");
	}

	bool BitmapCodecPNG::canEncode(const String& format) const
	{
		return (format == "png");
	}

	bool BitmapCodecPNG::decode(Bitmap& bitmap, InputStream& stream, Bitmap::LoadResult& outResult)
	{
		// Load from PNG image data in memory
		MemInputStream mstream(stream);
		if (mstream.getRemaining() < 8)
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

		const uint8* mem = mstream.getCursor();
		const uint8* end = mstream.getCursor() + mstream.getRemaining();
		if (memcmp(mem, PNGSignature, 8) != 0)
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);
		mem += 8;

		// Read header
		PNGHeader header;
		int width = 0;
		int height = 0;
		uint32 palette[0x100];
		int palette_size = 0;

		// Temporary buffer for the image data
		std::vector<uint8> content;
		content.reserve(mstream.getRemaining());

		// Read chunks
		bool finished = false;
		while (!finished)
		{
			// Length & chunk type
			if ((size_t)(end - mem) < 8)
				RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

			const uint8* chunkStart = mem;
			const uint32 length = readUint32BE(mem);
			const uint32 type   = readUint32BE(mem + 4);
			mem += 8;
			if ((size_t)(end - mem) < length + 4)
				RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

			switch (type)
			{
				// IHDR
				case PNG_IHDR:
				{
					if (length != 13)
						RETURN(Bitmap::LoadResult::Error::FILE_ERROR);
					memcpy(&header, mem, length);
#if defined(RMX_PLATFORM_PS3)
					width = readUint32BE((const uint8*)&header.width);
					height = readUint32BE((const uint8*)&header.height);
#else
					width = swapBytes32(header.width);
					height = swapBytes32(header.height);
#endif
					break;
				}

				// IEND
				case PNG_IEND:
				{
					finished = true;
					break;
				}

				// IDAT
				case PNG_IDAT:
				{
					const size_t position = content.size();
					content.resize(position + length);
					memcpy(&content[position], &mem[0], length);
					break;
				}

				// PLTE
				case PNG_PLTE:
				{
					palette_size = length / 3;
#if defined(RMX_PLATFORM_PS3)
					for (int i = 0; i < palette_size; ++i)
						palette[i] = 0xff000000 + ((uint32)mem[i * 3 + 0] << 16) + ((uint32)mem[i * 3 + 1] << 8) + (uint32)mem[i * 3 + 2];
#else
					for (int i = 0; i < palette_size; ++i)
						palette[i] = 0xff000000 + (readUint32LE(mem + i * 3) & 0xffffff);
#endif
					for (int i = palette_size; i < 0x100; ++i)
						palette[i] = 0x00000000;
					break;
				}
			}

			// CRC
			const uint32 crc = rmx::getCRC32(chunkStart+4, length+4);
			mem += length;
			if (readUint32BE(mem) != crc)
				RETURN(Bitmap::LoadResult::Error::INVALID_FILE);
			mem += 4;
		}

		// Check for empty image data
		if (content.empty())
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

		// This function supports only 8-bit depth, nothing else
		if (header.bitdepth != 8)
			RETURN(Bitmap::LoadResult::Error::UNSUPPORTED);

		int bpp = 0;
		switch (header.colortype)
		{
			case 0:  bpp = 1;  break;
			case 2:  bpp = 3;  break;
			case 3:  bpp = 1;  break;
			case 4:  bpp = 2;  break;
			case 6:  bpp = 4;  break;
			default:
				RETURN(Bitmap::LoadResult::Error::INVALID_FILE);
		}
		const int bytesPerLine = width * bpp;

		// Decompress image data
	#if !defined(USE_ZLIB)

		int outsize = 0;
		if ((content[0] & 15) != 8)		// Check zlib header for deflate algorithm
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

		uint8* output = Deflate::decode(outsize, &content[2], (int)content.size() - 2);		// Skip the zlib header
		if (nullptr == output)
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

	#else

		std::vector<uint8> outputMemory;
		outputMemory.reserve(bytesPerLine * height + 0x4000);	// 0x4000 is the internal chunk size used by "ZlibDeflate::decode"
		if (!ZlibDeflate::decode(outputMemory, &content[0], content.size()))
			RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

		uint8* output = &outputMemory[0];
		const int outsize = (int)outputMemory.size();

	#endif

		// Create output bitmap
		bitmap.create(width, height);
		uint32* data = bitmap.getData();

		// Remove the filter
		int outpos = 0;
		uint8* currentLineBuffer = nullptr;		// Pointer to current line
		for (int line = 0; line < height; ++line)
		{
			uint8* previousLineBuffer = currentLineBuffer;
			if (line == 0)
			{
				// Misuse the last line (or parts of it) of the output as a temporary buffer storing zeroes
				previousLineBuffer = (uint8*)&data[width * (height - 1)];
				memset(previousLineBuffer, 0, width * bpp);
			}

			const uint8 filter = output[outpos];
			currentLineBuffer = &output[outpos+1];
			outpos += bytesPerLine + 1;
			if (outpos > outsize)
				RETURN(Bitmap::LoadResult::Error::INVALID_FILE);

			if (filter != 0)
			{
				uint8* buf = currentLineBuffer;
				uint8* buf0 = previousLineBuffer;
				const int leftPixelOffset = -bpp;
				switch (filter)
				{
					// "Sub" filter
					case 1:
					{
						buf += bpp;
						for (int i = bpp; i < bytesPerLine; ++i)
						{
							*buf += buf[leftPixelOffset];
							++buf;
						}
						break;
					}

					// "Up" filter
					case 2:
					{
						for (int i = 0; i < bytesPerLine; ++i)
						{
							*buf += *buf0;
							++buf;
							++buf0;
						}
						break;
					}

					// "Average" filter
					case 3:
					{
						for (int i = 0; i < bpp; ++i)
						{
							*buf += *buf0 / 2;
							++buf;
							++buf0;
						}
						for (int i = bpp; i < bytesPerLine; ++i)
						{
							const uint8 left = buf[leftPixelOffset];
							const uint8 up = *buf0;
							*buf += (left + up) / 2;
							++buf;
							++buf0;
						}
						break;
					}

					// "Paeth" filter
					case 4:
					{
						for (int i = 0; i < bpp; ++i)
						{
							*buf += *buf0;
							++buf;
							++buf0;
						}
						for (int i = bpp; i < bytesPerLine; ++i)
						{
							const uint8 left = buf[leftPixelOffset];
							const uint8 up = *buf0;
							const uint8 upLeft = buf0[leftPixelOffset];
							const int paeth = left + up - upLeft;
							const int d1 = abs(paeth - left);
							const int d2 = abs(paeth - up);
							const int d3 = abs(paeth - upLeft);
							if ((d1 <= d2) && (d1 <= d3))
								*buf += left;
							else if (d2 <= d3)
								*buf += up;
							else
								*buf += upLeft;
							++buf;
							++buf0;
						}
						break;
					}
				}
			}

			// Convert to 32-bit
			{
				const uint8* src = currentLineBuffer;
				uint32* dst = &data[line*width];
				switch (header.colortype)
				{
					// 8-bit grayscale
					case 0:
#if defined(RMX_PLATFORM_PS3)
						for (int i = 0; i < width; ++i)
							dst[i] = 0xff000000 + ((uint32)src[i] << 16) + ((uint32)src[i] << 8) + (uint32)src[i];
#else
						for (int i = 0; i < width; ++i)
							dst[i] = 0xff000000 + (0x010101 * src[i]);
#endif
						break;

					// 24-bit RGB
					case 2:
#if defined(RMX_PLATFORM_PS3)
						for (int i = 0; i < width; ++i)
							dst[i] = 0xff000000 + ((uint32)src[i * 3 + 0] << 16) + ((uint32)src[i * 3 + 1] << 8) + (uint32)src[i * 3 + 2];
#else
						for (int i = 0; i < width; ++i)
							dst[i] = 0xff000000 + (readUint32LE(&src[i*3]) & 0x00ffffff);
#endif
						break;

					// Palette image
					case 3:
						for (int i = 0; i < width; ++i)
							dst[i] = palette[src[i]];
						break;

					// 16-bit gray + alpha
					case 4:
#if defined(RMX_PLATFORM_PS3)
					for (int i = 0; i < width; ++i)
						dst[i] = ((uint32)src[i * 2 + 1] << 24) + ((uint32)src[i * 2] << 16) + ((uint32)src[i * 2] << 8) + (uint32)src[i * 2];
#else
						for (int i = 0; i < width; ++i)
							dst[i] = (0x010101 * src[i*2]) + (src[i*2+1] << 24);
#endif
						break;

					// 32-bit RGB + alpha
					case 6:
#if defined(RMX_PLATFORM_PS3)
					for (int i = 0; i < width; ++i)
						dst[i] = ((uint32)src[i * 4 + 3] << 24) + ((uint32)src[i * 4 + 0] << 16) + ((uint32)src[i * 4 + 1] << 8) + (uint32)src[i * 4 + 2];
#else
						memcpy(dst, src, width*4);
#endif
						break;
				}
			}
		}

	#if !defined(USE_ZLIB)
		delete[] output;
	#endif
		RETURN(Bitmap::LoadResult::Error::OK);
	}

#if defined(RMX_PLATFORM_PS3)
	bool BitmapCodecPNG::decodeRepeatedX(Bitmap& outTile, int& outRepeatCount, const uint8* data, size_t size, const Vec2i& expectedSize, int maxRepeats)
	{
		outRepeatCount = 1;
		if (size < 8 || memcmp(data, PNGSignature, 8) != 0)
			return false;

		const uint8* mem = data + 8;
		const uint8* end = data + size;

		PNGHeader header;
		memset(&header, 0, sizeof(header));
		int width = 0;
		int height = 0;
		bool hasHeader = false;
		uint32 palette[0x100];
		memset(palette, 0, sizeof(palette));
		std::vector<uint8> content;

		bool finished = false;
		while (!finished)
		{
			if ((size_t)(end - mem) < 8)
				return false;

			const uint32 length = readUint32BE(mem);
			const uint32 type = readUint32BE(mem + 4);
			mem += 8;
			if ((size_t)(end - mem) < (size_t)length + 4)
				return false;

			switch (type)
			{
			case PNG_IHDR:
			{
							 if (length != 13)
								 return false;
							 memcpy(&header, mem, length);
							 width = (int)readUint32BE((const uint8*)&header.width);
							 height = (int)readUint32BE((const uint8*)&header.height);
							 hasHeader = true;
							 break;
			}

			case PNG_IEND:
			{
							 finished = true;
							 break;
			}

			case PNG_IDAT:
			{
							 const size_t position = content.size();
							 content.resize(position + length);
							 memcpy(&content[position], mem, length);
							 break;
			}

			case PNG_PLTE:
			{
							 const int paletteSize = std::min<int>(length / 3, 0x100);
#if defined(RMX_PLATFORM_PS3)
							 for (int i = 0; i < paletteSize; ++i)
								 palette[i] = 0xff000000 + ((uint32)mem[i * 3 + 0] << 16) + ((uint32)mem[i * 3 + 1] << 8) + (uint32)mem[i * 3 + 2];
#else
							 for (int i = 0; i < paletteSize; ++i)
								 palette[i] = 0xff000000 + (readUint32LE(mem + i * 3) & 0xffffff);
#endif
							 for (int i = paletteSize; i < 0x100; ++i)
								 palette[i] = 0x00000000;
							 break;
			}
			}

			mem += length + 4;
		}

		if (!hasHeader || content.empty() || header.bitdepth != 8 || header.interlace != 0)
			return false;
		if (width != expectedSize.x || height != expectedSize.y || width <= 0 || height <= 0)
			return false;

		int bpp = 0;
		switch (header.colortype)
		{
		case 0:  bpp = 1;  break;
		case 2:  bpp = 3;  break;
		case 3:  bpp = 1;  break;
		case 4:  bpp = 2;  break;
		case 6:  bpp = 4;  break;
		default:
			return false;
		}
		const int bytesPerLine = width * bpp;

		std::vector<int> candidates;
		for (int count = maxRepeats; count >= 2; --count)
		{
			if (width % count == 0)
				candidates.push_back(count);
		}
		if (candidates.empty())
			return false;

		const int INITIAL_FULL_CHECK_LINES = 8;
		const int maxAttempts = (int)candidates.size() + 1;
		for (int attempt = 0; attempt < maxAttempts; ++attempt)
		{
			PNGLineReader reader;
			if (!reader.init(&content[0], content.size(), bytesPerLine, bpp))
				return false;

			int tileWidth = 0;
			bool restart = false;
			for (int line = 0; line < height && !restart; ++line)
			{
#if defined(RMX_PLATFORM_PS3)
				if ((line & 31) == 0)
					sys_ppu_thread_yield();
#endif

				if (!reader.readLine(bytesPerLine))
				{
					outTile.clear();
					return false;
				}

				const uint8* row = reader.getLine();
				if (line < INITIAL_FULL_CHECK_LINES)
				{
					for (size_t k = 0; k < candidates.size();)
					{
						if (lineRepeats(row, bytesPerLine, (width / candidates[k]) * bpp))
							++k;
						else
							candidates.erase(candidates.begin() + k);
					}

					if (candidates.empty())
					{
						outTile.clear();
						return false;
					}
				}
				else if (!lineRepeats(row, bytesPerLine, (width / candidates.front()) * bpp))
				{
					candidates.erase(candidates.begin());
					restart = true;
					continue;
				}

				const int period = width / candidates.front();
				if (tileWidth == 0)
				{
					tileWidth = period;
					outTile.clear();
					outTile.create(tileWidth, height);
				}
				else if (period != tileWidth)
				{
					restart = true;
					continue;
				}

				convertPNGLine(header.colortype, row, outTile.getPixelPointer(0, line), tileWidth, palette);
			}

			if (restart)
				continue;

			outRepeatCount = candidates.front();
			return true;
		}

		outTile.clear();
		return false;
	}

	static bool parsePNGChunks(const uint8* data, size_t size, PNGHeader& header, int& width, int& height, uint32* palette, std::vector<uint8>& content)
	{
		if (size < 8 || memcmp(data, PNGSignature, 8) != 0)
			return false;

		const uint8* mem = data + 8;
		const uint8* end = data + size;
		memset(&header, 0, sizeof(header));
		width = 0;
		height = 0;
		bool hasHeader = false;
		memset(palette, 0, 0x100 * sizeof(uint32));
		content.clear();

		bool finished = false;
		while (!finished)
		{
			if ((size_t)(end - mem) < 8)
				return false;

			const uint32 length = readUint32BE(mem);
			const uint32 type = readUint32BE(mem + 4);
			mem += 8;
			if ((size_t)(end - mem) < (size_t)length + 4)
				return false;

			switch (type)
			{
			case PNG_IHDR:
			{
							 if (length != 13)
								 return false;
							 memcpy(&header, mem, length);
							 width = (int)readUint32BE((const uint8*)&header.width);
							 height = (int)readUint32BE((const uint8*)&header.height);
							 hasHeader = true;
							 break;
			}

			case PNG_IEND:
			{
							 finished = true;
							 break;
			}

			case PNG_IDAT:
			{
							 const size_t position = content.size();
							 content.resize(position + length);
							 memcpy(&content[position], mem, length);
							 break;
			}

			case PNG_PLTE:
			{
							 const int paletteSize = std::min<int>(length / 3, 0x100);
#if defined(RMX_PLATFORM_PS3)
							 for (int i = 0; i < paletteSize; ++i)
								 palette[i] = 0xff000000 + ((uint32)mem[i * 3 + 0] << 16) + ((uint32)mem[i * 3 + 1] << 8) + (uint32)mem[i * 3 + 2];
#else
							 for (int i = 0; i < paletteSize; ++i)
								 palette[i] = 0xff000000 + (readUint32LE(mem + i * 3) & 0xffffff);
#endif
							 for (int i = paletteSize; i < 0x100; ++i)
								 palette[i] = 0x00000000;
							 break;
			}
			}

			mem += length + 4;
		}
		return hasHeader && !content.empty();
	}

	bool BitmapCodecPNG::decodeRects(const uint8* data, size_t size, const std::vector<Recti>& rects, std::vector<Bitmap>& outBitmaps)
	{
		outBitmaps.clear();
		outBitmaps.resize(rects.size());

		PNGHeader header;
		int width = 0;
		int height = 0;
		uint32 palette[0x100];
		std::vector<uint8> content;
		if (!parsePNGChunks(data, size, header, width, height, palette, content))
			return false;
		if (header.bitdepth != 8 || header.interlace != 0 || width <= 0 || height <= 0)
			return false;

		int bpp = 0;
		switch (header.colortype)
		{
		case 0:  bpp = 1;  break;
		case 2:  bpp = 3;  break;
		case 3:  bpp = 1;  break;
		case 4:  bpp = 2;  break;
		case 6:  bpp = 4;  break;
		default:
			return false;
		}

		std::vector<Recti> clipped(rects.size());
		int maxRight = 0;
		int maxBottom = 0;
		for (size_t i = 0; i < rects.size(); ++i)
		{
			int px = rects[i].x;
			int py = rects[i].y;
			int sx = rects[i].width;
			int sy = rects[i].height;
			if (sx == 0)
			{
				px = 0;
				py = 0;
				sx = width;
				sy = height;
			}
			if (px < 0)  { sx += px;  px = 0; }
			if (py < 0)  { sy += py;  py = 0; }
			if (px + sx > width)   sx = width - px;
			if (py + sy > height)  sy = height - py;
			if (sx <= 0 || sy <= 0)
				continue;

			clipped[i] = Recti(px, py, sx, sy);
			outBitmaps[i].create(sx, sy);
			if (outBitmaps[i].empty())
			{
				outBitmaps.clear();
				return false;
			}
			maxRight = std::max(maxRight, px + sx);
			maxBottom = std::max(maxBottom, py + sy);
		}
		if (maxBottom == 0)
			return true;

		PNGLineReader reader;
		if (!reader.init(&content[0], content.size(), width * bpp, bpp))
		{
			outBitmaps.clear();
			return false;
		}

		for (int line = 0; line < maxBottom; ++line)
		{
#if defined(RMX_PLATFORM_PS3)
			if ((line & 31) == 0)
				sys_ppu_thread_yield();
#endif

			if (!reader.readLine(maxRight * bpp))
			{
				outBitmaps.clear();
				return false;
			}

			const uint8* row = reader.getLine();
			for (size_t i = 0; i < clipped.size(); ++i)
			{
				const Recti& r = clipped[i];
				if (r.width > 0 && line >= r.y && line < r.y + r.height)
				{
					convertPNGLine(header.colortype, row + r.x * bpp, outBitmaps[i].getPixelPointer(0, line - r.y), r.width, palette);
				}
			}
		}
		return true;
	}

	bool BitmapCodecPNG::decodeLines(const uint8* data, size_t size, IPNGLineReceiver& receiver)
	{
		PNGHeader header;
		int width = 0;
		int height = 0;
		uint32 palette[0x100];
		std::vector<uint8> content;
		if (!parsePNGChunks(data, size, header, width, height, palette, content))
			return false;
		if (header.bitdepth != 8 || header.interlace != 0 || width <= 0 || height <= 0 || content.empty())
			return false;

		int bpp = 0;
		switch (header.colortype)
		{
		case 0:  bpp = 1;  break;
		case 2:  bpp = 3;  break;
		case 3:  bpp = 1;  break;
		case 4:  bpp = 2;  break;
		case 6:  bpp = 4;  break;
		default:
			return false;
		}

		PNGLineReader reader;
		if (!reader.init(&content[0], content.size(), width * bpp, bpp))
			return false;
		if (!receiver.onImageStart(width, height))
			return false;

		std::vector<uint32> lineBuffer((size_t)width);
		for (int line = 0; line < height; ++line)
		{
#if defined(RMX_PLATFORM_PS3)
			if ((line & 31) == 0)
				sys_ppu_thread_yield();
#endif
			if (!reader.readLine(width * bpp))
				return false;

			convertPNGLine(header.colortype, reader.getLine(), &lineBuffer[0], width, palette);
			if (!receiver.onLine(line, &lineBuffer[0]))
				return false;
		}
		return true;
	}
#endif

	bool BitmapCodecPNG::encode(const Bitmap& bitmap, OutputStream& stream)
	{
		// Save image data to memory in PNG format
		if (bitmap.empty())
			return false;

		int width = bitmap.getWidth();
		int height = bitmap.getHeight();

		// Setup PNG header
		PNGHeader header;
		header.width = swapBytes32(bitmap.getWidth());
		header.height = swapBytes32(bitmap.getHeight());
		header.bitdepth = 8;
		header.colortype = 6;
		header.compression = 0;
		header.filter = 0;
		header.interlace = 0;

		// Pack image data
		uint8* tmpdata = new uint8[(width*4+1)*height];
		for (int line = 0; line < height; ++line)
		{
			tmpdata[line*(width*4+1)] = 0;
			memcpy(&tmpdata[line*(width*4+1)+1], bitmap.getPixelPointer(0, line), width*4);
		}
		int outsize = 0;
		uint8* output = Deflate::encode(outsize, tmpdata, (width*4+1)*height);			// TODO: Optionally use ZlibDeflate here as well
		const uint32 adler = swapBytes32(rmx::getAdler32(tmpdata, (width*4+1)*height));
		delete[] tmpdata;

		// Write PNG data
		const int bufsize = 3*12 + 13 + outsize+6;
		uint8* buffer = new uint8[bufsize];
		uint8* mem = buffer;

		// Write chunks
		for (int chunknum = 0; chunknum < 3; ++chunknum)
		{
			uint8* chunkStart = mem;
			mem += 8;
			uint32 type = 0;
			uint32 length = 0;
			if (chunknum == 0)
			{
				type = PNG_IHDR;
				length = 13;
				memcpy(mem, &header, length);
			}
			else if (chunknum == 1)
			{
				type = PNG_IDAT;
				length = outsize + 6;
				mem[0] = 0x78;		// zlib header
				mem[1] = 0xda;		// zlib header
				memcpy(&mem[2], output, outsize);
				*(uint32*)&chunkStart[length+4] = adler;
			}
			else
			{
				type = PNG_IEND;
			}

			*(uint32*)&chunkStart[0] = swapBytes32(length);
			*(uint32*)&chunkStart[4] = swapBytes32(type);
			const uint32 crc = rmx::getCRC32(chunkStart+4, length+4);
			*(uint32*)&chunkStart[length+8] = swapBytes32(crc);
			mem += length + 4;
		}
		delete[] output;

		stream.write(PNGSignature, 8);
		stream.write(buffer, bufsize);
		delete[] buffer;

		return true;
	}
}
