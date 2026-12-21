/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"

#if defined(RMX_PLATFORM_PS3)

#include "oxygen/file/ZipFileProvider.h"
#include "oxygen/file/FileStructureTree.h"
#include "oxygen/helper/Logging.h"


#if defined(PLATFORM_WINDOWS) && defined(_MSC_VER)
#pragma comment(lib, "minizip.lib")
#endif

#if defined(PLATFORM_VITA)
#include <zlib.h>
#include <mz_compat.h>
#endif

#include "unzip.h"

#if defined(RMX_PLATFORM_PS3)
#include <cell/cell_fs.h>
#endif

namespace detail
{
	class BufferedStream
	{
	public:
		BufferedStream(const wchar_t* filename) :
			mInputStream(nullptr),
			mFd(-1),
			mStreamPosition(0),
			mPosition(0),
			mSize(0),
			mLastUsageCounter(0)
		{
			for (int i = 0; i < 4; ++i)
			{
				mPages[i].mPageLocation = -1;
				mPages[i].mLoadedSize = 0;
				mPages[i].mLastUsage = 0;
			}

#if defined(RMX_PLATFORM_PS3)
			{
				const std::string path = rmx::convertToUTF8(filename);
				CellFsStat st;
				int fd = -1;
				const int statRes = cellFsStat(path.c_str(), &st);
				int openRes = -1;
				if (statRes == CELL_FS_SUCCEEDED)
					openRes = cellFsOpen(path.c_str(), CELL_FS_O_RDONLY, &fd, NULL, 0);

				if (statRes == CELL_FS_SUCCEEDED && openRes == CELL_FS_SUCCEEDED)
				{
					mFd = fd;
					mSize = (uint64)st.st_size;
					return;
				}

				char codes[64];
				snprintf(codes, sizeof(codes), "stat=0x%08X open=0x%08X", (unsigned)statRes, (unsigned)openRes);
				RMX_LOG_INFO("[ZIP] cellFs open failed: " << codes << " path='" << path << "'");
			}
#endif
			mInputStream = FTX::FileSystem->createInputStream(filename);
			if (nullptr != mInputStream)
			{
				mSize = mInputStream->getSize();
			}
		}

		~BufferedStream()
		{
#if defined(RMX_PLATFORM_PS3)
			if (mFd >= 0)
				cellFsClose(mFd);
#endif
			delete mInputStream;
		}

		inline bool isValid() const		   { return (mFd >= 0) || (nullptr != mInputStream); }
		inline uint64 getPosition() const  { return mPosition; }
		inline uint64 getSize() const  { return mSize; }

		void setPosition(int64 offset, int origin)
		{
			if (origin == SEEK_END)
			{
				offset = std::max<int64>(0, (int64)mSize - (int64)offset);
			}
			else if (origin == SEEK_CUR)
			{
				offset = std::min<int64>(mPosition + offset, mSize);
			}
			mPosition = offset;
		}

		size_t read(void* buf, size_t size)
		{
			RMX_ASSERT(size <= Page::SIZE, "Requested too much data at once");

			size = std::min<size_t>(size, (size_t)((int64)mSize - (int64)mPosition));
			if (size == 0)
				return 0;

			++mLastUsageCounter;
			const int startLocation = (int)(mPosition / Page::SIZE);
			const int endLocation = (int)((mPosition + size - 1) / Page::SIZE);
			const size_t startOffset = mPosition % Page::SIZE;
			Page& startPage = findOrLoadPage(startLocation);

			if (startLocation == endLocation)
			{
				memcpy(buf, &startPage.mData[startOffset], size);
			}
			else
			{
				Page& endPage = findOrLoadPage(endLocation);
				const size_t startBytes = Page::SIZE - startOffset;

				memcpy(buf, &startPage.mData[startOffset], startBytes);
				memcpy(&((uint8*)buf)[startBytes], endPage.mData, size - startBytes);
			}

			mPosition += size;
			return size;
		}

	private:
		struct Page
		{
			enum { SIZE = 0x10000 };
			int mPageLocation = -1;
			uint8 mData[SIZE];
			size_t mLoadedSize = 0;
			uint32 mLastUsage = 0;
		};

	private:
		size_t readRaw(size_t startPosition, uint8* dst, size_t count)
		{
#if defined(RMX_PLATFORM_PS3)
			if (mFd >= 0)
			{
				if (mStreamPosition != startPosition)
				{
					uint64_t pos = 0;
					const int seekRes = cellFsLseek(mFd, (int64_t)startPosition, CELL_FS_SEEK_SET, &pos);
					if (seekRes != CELL_FS_SUCCEEDED)
					{
						RMX_LOG_INFO("[ZIP] cellFsLseek failed: " << (int)seekRes);
						return 0;
					}
				}
				size_t total = 0;
				while (total < count)
				{
					uint64_t numRead = 0;
					const int readRes = cellFsRead(mFd, dst + total, count - total, &numRead);
					if (readRes != CELL_FS_SUCCEEDED || numRead == 0)
						break;
					total += (size_t)numRead;
				}
				return total;
			}
#endif
			if (mStreamPosition != startPosition)
			{
				mInputStream->setPosition(startPosition);
			}
			return mInputStream->read(dst, count);
		}

		Page& findOrLoadPage(int location)
		{
			for (Page& page : mPages)
			{
				if (page.mPageLocation == location)
				{
					page.mLastUsage = mLastUsageCounter;
					return page;
				}
			}

			Page* page = &mPages[0];
			for (int i = 1; i < 4; ++i)
			{
				if (mPages[i].mLastUsage < page->mLastUsage)
				{
					page = &mPages[i];
				}
			}

			page->mPageLocation = location;
			page->mLastUsage = mLastUsageCounter;

			const size_t startPosition = (size_t)location * Page::SIZE;
			const size_t expected = std::min<size_t>(Page::SIZE, (size_t)mSize - startPosition);
			const size_t bytesRead = readRaw(startPosition, page->mData, expected);
			page->mLoadedSize = bytesRead;

			if (bytesRead < expected)
			{
				page->mPageLocation = -1;
				mStreamPosition = (size_t)-1;
			}
			else
			{
				mStreamPosition = startPosition + bytesRead;
			}
			return *page;
		}

	private:
		InputStream* mInputStream = nullptr;
		int mFd = -1;
		size_t mStreamPosition = 0;
		uint64 mPosition = 0;
		uint64 mSize = 0;
		uint32 mLastUsageCounter = 0;
		Page mPages[4];
	};


	voidpf openFile(voidpf opaque, const void* filename, int mode)
	{
		BufferedStream* bufferedStream = new BufferedStream((const wchar_t*)filename);
		if (!bufferedStream->isValid())
		{
			RMX_LOG_INFO("[ZIP] openFile: could not open the file");
			delete bufferedStream;
			return nullptr;
		}
		return bufferedStream;
	}

	int closeFile(voidpf opaque, voidpf stream)
	{
		if (nullptr != stream)
		{
			BufferedStream* bufferedStream = (BufferedStream*)stream;
			delete bufferedStream;
		}
		return 0;
	}

	uLong readFile(voidpf opaque, voidpf stream, void* buf, uLong size)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		const size_t got = bufferedStream->read(buf, (size_t)size);
		if (got != (size_t)size)
		{
			RMX_LOG_INFO("[ZIP] short read: asked " << (uint32)size << ", got " << (uint32)got << ", pos=" << (uint32)bufferedStream->getPosition());
		}
		return (uLong)got;
	}

	ZPOS64_T tellFile(voidpf opaque, voidpf stream)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		return (ZPOS64_T)bufferedStream->getPosition();
	}

	long seekFile(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		bufferedStream->setPosition((int64)offset, origin);
		return 0;
	}

	int testFileError(voidpf opaque, voidpf stream)
	{
		return (nullptr == stream) ? 1 : 0;
	}
}

namespace detail
{
	static const size_t ZIP_CACHE_MAX_SIZE = 0x20000;

	static std::wstring collapseDotSegments(const std::wstring& path)
	{
		const size_t length = path.length();
		bool needsWork = false;
		for (size_t i = 0; i < length; ++i)
		{
			const wchar_t c = path[i];
			if (c == L'\\')
			{
				needsWork = true;
				break;
			}
			if (c == L'/' && i + 1 < length && path[i + 1] == L'/')
			{
				needsWork = true;
				break;
			}
			if (c == L'.' && (i == 0 || path[i - 1] == L'/')
				&& (i + 1 == length || path[i + 1] == L'/' || path[i + 1] == L'.'))
			{
				needsWork = true;
				break;
			}
		}
		if (!needsWork)
			return path;

		std::vector<std::wstring> parts;
		std::wstring current;
		for (size_t i = 0; i <= length; ++i)
		{
			const wchar_t c = (i < length) ? path[i] : L'/';
			if (c == L'/' || c == L'\\')
			{
				if (current == L"..")
				{
					if (!parts.empty() && parts.back() != L"..")
						parts.pop_back();
					else
						parts.push_back(current);
				}
				else if (!current.empty() && current != L".")
				{
					parts.push_back(current);
				}
				current.clear();
			}
			else
			{
				current += c;
			}
		}

		std::wstring result;
		if (!path.empty() && (path[0] == L'/' || path[0] == L'\\'))
			result += L'/';
		for (size_t i = 0; i < parts.size(); ++i)
		{
			if (i > 0)
				result += L'/';
			result += parts[i];
		}
		return result;
	}

	struct ZipBufferHolder
	{
		explicit ZipBufferHolder(std::vector<uint8>& data)  { mZipData.swap(data); }
		std::vector<uint8> mZipData;
	};

	class ZipOwnedMemInputStream : private ZipBufferHolder, public MemInputStream
	{
	public:
		explicit ZipOwnedMemInputStream(std::vector<uint8>& data) :
			ZipBufferHolder(data),
			MemInputStream(&mZipData[0], mZipData.size())
		{}
	};
}

struct ZipFileProvDetail
{
	static void buildFileEntries(std::vector<rmx::FileIO::FileEntry>& outFileEntries, const std::vector<const FileStructureTree::Entry*>& fileStructureEntries)
	{
		if (!fileStructureEntries.empty())
		{
			outFileEntries.reserve(outFileEntries.size() + fileStructureEntries.size());
			for (size_t k = 0; k < fileStructureEntries.size(); ++k)
			{
				void* customData = fileStructureEntries[k]->mCustomData;
				if (nullptr != customData)
				{
					ZipFileProvider::ContainedFile& containedFile = *(ZipFileProvider::ContainedFile*)customData;
					outFileEntries.push_back(containedFile.mFileEntry);
				}
			}
		}
	}
};


struct ZipFileProvider::Internal
{
	unzFile mZipFile = nullptr;
	unz_global_info64 mGlobalInfo;
	FileStructureTree mFileStructureTree;
	std::vector<const FileStructureTree::Entry*> mEntriesBuffer;

	std::unordered_map<const ZipFileProvider::ContainedFile*, unz64_file_pos> mFilePositions;

	SDL_mutex* mZipMutex = nullptr;

	Internal()  { mZipMutex = SDL_CreateMutex(); }
	~Internal() { SDL_DestroyMutex(mZipMutex); }

	struct ScopedLock
	{
		SDL_mutex* mMutex;
		explicit ScopedLock(SDL_mutex* mutex) : mMutex(mutex) { SDL_LockMutex(mMutex); }
		~ScopedLock() { SDL_UnlockMutex(mMutex); }
	};
};



ZipFileProvider::ZipFileProvider(const std::wstring& zipFilename) :
mInternal(*new Internal())
{
	zlib_filefunc64_def filefunc;
	memset(&filefunc, 0, sizeof(filefunc));
	filefunc.zopen64_file = &detail::openFile;
	filefunc.zread_file = &detail::readFile;
	filefunc.ztell64_file = &detail::tellFile;
	filefunc.zseek64_file = &detail::seekFile;
	filefunc.zclose_file = &detail::closeFile;
	filefunc.zerror_file = &detail::testFileError;

	mInternal.mZipFile = unzOpen2_64(zipFilename.c_str(), &filefunc);
	if (nullptr == mInternal.mZipFile)
	{
		RMX_LOG_INFO("[ZIP] unzOpen2_64 returned null");
	}
	else
	{
		const int result = unzGetGlobalInfo64(mInternal.mZipFile, &mInternal.mGlobalInfo);
		if (result == UNZ_OK)
		{
			mLoaded = scanZipFile(zipFilename);
			if (!mLoaded)
				RMX_LOG_INFO("[ZIP] scanZipFile failed");
		}
		else
		{
			RMX_LOG_INFO("[ZIP] unzGetGlobalInfo64 failed, result=" << result);
		}
	}

	if (mLoaded)
	{
		RMX_LOG_INFO("Loaded ZIP file '" << WString(zipFilename).toStdString() << "' with " << (uint32)mContainedFiles.size() << " entries");
	}
	else
	{
		if (nullptr != mInternal.mZipFile)
		{
			unzClose(mInternal.mZipFile);
			mInternal.mZipFile = nullptr;
		}
		RMX_LOG_INFO("Failed to load zip file '" << WString(zipFilename).toStdString() << "'");
	}
}

ZipFileProvider::~ZipFileProvider()
{
	if (nullptr != mInternal.mZipFile)
	{
		unzClose(mInternal.mZipFile);
		mInternal.mZipFile = nullptr;
	}
	delete &mInternal;
}

bool ZipFileProvider::exists(const std::wstring& path)
{
	if (nullptr != findContainedFile(path))
		return true;

	return mInternal.mFileStructureTree.pathExists(path);
}

bool ZipFileProvider::readFile(const std::wstring& filename, std::vector<uint8>& outData)
{
	ContainedFile* containedFile = findContainedFile(filename);
	if (nullptr == containedFile)
		return false;

	if (containedFile->mFileEntry.mSize > detail::ZIP_CACHE_MAX_SIZE)
	{
		return loadFromZip(*containedFile, outData);
	}

	const ContainedFile* cached = readFile(filename);
	if (nullptr == cached)
		return false;

	outData = cached->mContent;
	return true;
}

bool ZipFileProvider::listFiles(const std::wstring& path, bool recursive, std::vector<rmx::FileIO::FileEntry>& outFileEntries)
{
	if (mContainedFiles.empty())
		return false;

	mInternal.mEntriesBuffer.clear();
	if (!mInternal.mFileStructureTree.listFiles(mInternal.mEntriesBuffer, path))
		return false;

	ZipFileProvDetail::buildFileEntries(outFileEntries, mInternal.mEntriesBuffer);
	return true;
}

bool ZipFileProvider::listFilesByMask(const std::wstring& filemask, bool recursive, std::vector<rmx::FileIO::FileEntry>& outFileEntries)
{
	if (mContainedFiles.empty())
		return false;

	mInternal.mEntriesBuffer.clear();
	if (!mInternal.mFileStructureTree.listFilesByMask(mInternal.mEntriesBuffer, filemask, recursive))
		return false;

	ZipFileProvDetail::buildFileEntries(outFileEntries, mInternal.mEntriesBuffer);
	return true;
}

bool ZipFileProvider::listDirectories(const std::wstring& path, std::vector<std::wstring>& outDirectories)
{
	if (mContainedFiles.empty())
		return false;

	return mInternal.mFileStructureTree.listDirectories(outDirectories, path);
}

InputStream* ZipFileProvider::createInputStream(const std::wstring& filename)
{
	ContainedFile* containedFile = findContainedFile(filename);
	if (nullptr == containedFile)
		return nullptr;

	if (containedFile->mFileEntry.mSize > detail::ZIP_CACHE_MAX_SIZE)
	{
		std::vector<uint8> data;
		if (!loadFromZip(*containedFile, data))
			return nullptr;
		return new detail::ZipOwnedMemInputStream(data);
	}

	const ContainedFile* cached = readFile(filename);
	if (nullptr == cached)
		return nullptr;

	return new MemInputStream(&cached->mContent[0], cached->mContent.size());
}

bool ZipFileProvider::scanZipFile(const std::wstring& zipFilename)
{
	mContainedFiles.clear();
	mInternal.mFilePositions.clear();
	mInternal.mFileStructureTree.clear();

	int result = unzGoToFirstFile(mInternal.mZipFile);
	if (result != UNZ_OK)
		return false;

	for (ZPOS64_T i = 0; i < mInternal.mGlobalInfo.number_entry; ++i)
	{
		unz_file_info64 fileInfo;
		char localFilename[256];
		result = unzGetCurrentFileInfo64(mInternal.mZipFile, &fileInfo, localFilename, sizeof(localFilename), nullptr, 0, nullptr, 0);
		if (result != UNZ_OK)
			return false;

		const std::wstring localPath = String(localFilename).toStdWString();
		std::wstring localBasePath;
		std::wstring localName;
		{
			std::wstring name;
			std::wstring extension;
			rmx::FileIO::splitPath(localPath, &localBasePath, &name, &extension);
			rmx::FileIO::normalizePath(localBasePath, false);
			if (rmx::startsWith(localBasePath, L".."))
			{
				RMX_ERROR("Local path '" << WString(localPath).toStdString() << "' inside zip file '" << WString(zipFilename).toStdString() << "' contains a path pointing outside of the zip directory", );
				continue;
			}
			localName = extension.empty() ? name : (name + L'.' + extension);
		}

		if (!localName.empty())
		{
			ContainedFile& containedFile = mContainedFiles[FileStructureTree::getLowercaseStringHash(localPath)];
			containedFile.mFileEntry.mFilename = localName;
			containedFile.mFileEntry.mPath = localBasePath.empty() ? L"" : (localBasePath + L'/');
			containedFile.mFileEntry.mSize = (size_t)fileInfo.uncompressed_size;

			unz64_file_pos filePos;
			if (unzGetFilePos64(mInternal.mZipFile, &filePos) == UNZ_OK)
			{
				mInternal.mFilePositions[&containedFile] = filePos;
			}
		}
		else
		{
			mInternal.mFileStructureTree.insertPath(localPath, nullptr);
		}

		if ((i + 1) < mInternal.mGlobalInfo.number_entry)
		{
			result = unzGoToNextFile(mInternal.mZipFile);
			if (result != UNZ_OK)
				return false;
		}
	}

	for (const auto& pair : mContainedFiles)
	{
		const ContainedFile& containedFile = pair.second;
		mInternal.mFileStructureTree.insertPath(containedFile.mFileEntry.mPath + containedFile.mFileEntry.mFilename, (void*)&containedFile);
	}
	mInternal.mFileStructureTree.sortTreeNodes();
	return true;
}

#if defined(PLATFORM_VITA)
#define ZIP_CMP(x) ((unzFileNameComparer)(x))
#else
#define ZIP_CMP(x) (x)
#endif

bool ZipFileProvider::loadFromZip(ContainedFile& containedFile, std::vector<uint8>& outData)
{
	const rmx::FileIO::FileEntry& fileEntry = containedFile.mFileEntry;

	Internal::ScopedLock lock(mInternal.mZipMutex);

	int result = UNZ_ERRNO;
	const auto posIt = mInternal.mFilePositions.find(&containedFile);
	if (posIt != mInternal.mFilePositions.end())
	{
		result = unzGoToFilePos64(mInternal.mZipFile, &posIt->second);
	}
	if (result != UNZ_OK)
	{
		const std::wstring fullPath = fileEntry.mPath + fileEntry.mFilename;
		const auto fullPathStr = WString(fullPath).toString();
		result = unzLocateFile(mInternal.mZipFile, *fullPathStr, ZIP_CMP(1));
		if (result != UNZ_OK)
			return false;
	}

	outData.resize(fileEntry.mSize);

	result = unzOpenCurrentFile(mInternal.mZipFile);
	if (result != UNZ_OK)
	{
		std::vector<uint8>().swap(outData);
		return false;
	}

	const int expectedSize = (int)outData.size();
	const int readResult = unzReadCurrentFile(mInternal.mZipFile, &outData[0], expectedSize);
	const int closeResult = unzCloseCurrentFile(mInternal.mZipFile);
	if (readResult == expectedSize && closeResult == UNZ_OK)
		return true;

	std::vector<uint8>().swap(outData);
	return false;
}

#undef ZIP_CMP

const ZipFileProvider::ContainedFile* ZipFileProvider::readFile(const std::wstring& filename)
{
	ContainedFile* containedFile = findContainedFile(filename);
	if (nullptr == containedFile)
		return nullptr;

	{
		Internal::ScopedLock lock(mInternal.mZipMutex);
		if (!containedFile->mContent.empty() || containedFile->mFileEntry.mSize == 0)
		{
			return containedFile;
		}
	}

	std::vector<uint8> data;
	if (!loadFromZip(*containedFile, data))
		return nullptr;

	Internal::ScopedLock lock(mInternal.mZipMutex);
	if (containedFile->mContent.empty())
	{
		containedFile->mContent.swap(data);
	}
	return containedFile;
}

ZipFileProvider::ContainedFile* ZipFileProvider::findContainedFile(const std::wstring& filePath)
{
	const auto it = mContainedFiles.find(FileStructureTree::getLowercaseStringHash(detail::collapseDotSegments(filePath)));
	return (it == mContainedFiles.end()) ? nullptr : &it->second;
}

const ZipFileProvider::ContainedFile* ZipFileProvider::findContainedFile(const std::wstring& filePath) const
{
	const auto it = mContainedFiles.find(FileStructureTree::getLowercaseStringHash(detail::collapseDotSegments(filePath)));
	return (it == mContainedFiles.end()) ? nullptr : &it->second;
}
#else

#include "oxygen/file/ZipFileProvider.h"
#include "oxygen/file/FileStructureTree.h"
#include "oxygen/helper/Logging.h"


// Other platforms than Windows with Visual C++ need to the zlib library dependency into their build separately
#if defined(PLATFORM_WINDOWS) && defined(_MSC_VER)
	#pragma comment(lib, "minizip.lib")
#endif

#if defined(PLATFORM_VITA)
	#include <zlib.h>
	#include <mz_compat.h>
#endif

#include "unzip.h"


namespace detail
{
	class BufferedStream
	{
	public:
		BufferedStream(const wchar_t* filename)
		{
			mInputStream = FTX::FileSystem->createInputStream(filename);
			if (nullptr != mInputStream)
			{
				mSize = mInputStream->getSize();
			}
		}

		~BufferedStream()
		{
			delete mInputStream;
		}

		inline bool isValid() const		   { return (nullptr != mInputStream); }
		inline uint64 getPosition() const  { return mPosition; }

		void setPosition(int64 offset, int origin)
		{
			if (origin == SEEK_END)
			{
				offset = std::max<int64>(0, (int64)mSize - (int64)offset);
			}
			else if (origin == SEEK_CUR)
			{
				offset = std::min<int64>(mPosition + offset, mSize);
			}
			mPosition = offset;
		}

		size_t read(void* buf, size_t size)
		{
			// Read buffered: First check if the start position is already buffered
			RMX_ASSERT(size <= Page::SIZE, "Requested too much data at once");

			size = std::min<size_t>(size, (size_t)((int64)mSize - (int64)mPosition));
			if (size == 0)
				return 0;

			// Make sure all data is buffered in pages
			++mLastUsageCounter;
			const int startLocation = (int)(mPosition / Page::SIZE);
			const int endLocation = (int)((mPosition + size - 1) / Page::SIZE);
			const size_t startOffset = mPosition % Page::SIZE;
			Page& startPage = findOrLoadPage(startLocation);

			if (startLocation == endLocation)
			{
				memcpy(buf, &startPage.mData[startOffset], size);
			}
			else
			{
				Page& endPage = findOrLoadPage(endLocation);
				const size_t startBytes = Page::SIZE - startOffset;

				memcpy(buf, &startPage.mData[startOffset], startBytes);
				memcpy(&((uint8*)buf)[startBytes], endPage.mData, size - startBytes);
			}

			mPosition += size;
			return size;
		}

	private:
		struct Page
		{
			static const constexpr size_t SIZE = 0x10000;
			int mPageLocation = -1;
			uint8 mData[SIZE];
			size_t mLoadedSize = 0;
			uint32 mLastUsage = 0;
		};

	private:
		Page& findOrLoadPage(int location)
		{
			for (Page& page : mPages)
			{
				if (page.mPageLocation == location)
				{
					page.mLastUsage = mLastUsageCounter;
					return page;
				}
			}

			// Search page that is not used any more
			Page* page = &mPages[0];
			for (int i = 1; i < 4; ++i)
			{
				if (mPages[i].mLastUsage < page->mLastUsage)
				{
					page = &mPages[i];
				}
			}

			// Load that page's content from the stream
			page->mPageLocation = location;
			page->mLastUsage = mLastUsageCounter;

			const size_t startPosition = location * Page::SIZE;
			if (mStreamPosition != startPosition)
			{
				mInputStream->setPosition(startPosition);
			}
			const size_t bytesRead = mInputStream->read(page->mData, std::min<size_t>(Page::SIZE, (size_t)mSize - startPosition));
			page->mLoadedSize = bytesRead;
			mStreamPosition = startPosition + bytesRead;
			return *page;
		}

	private:
		InputStream* mInputStream = nullptr;
		size_t mStreamPosition = 0;
		uint64 mPosition = 0;
		uint64 mSize = 0;
		uint32 mLastUsageCounter = 0;
		Page mPages[4];
	};


	voidpf openFile(voidpf opaque, const void* filename, int mode)
	{
		BufferedStream* bufferedStream = new BufferedStream((const wchar_t*)filename);
		if (!bufferedStream->isValid())
		{
			delete bufferedStream;
			return nullptr;
		}
		return bufferedStream;
	}

	int closeFile(voidpf opaque, voidpf stream)
	{
		if (nullptr != stream)
		{
			BufferedStream* bufferedStream = (BufferedStream*)stream;
			delete bufferedStream;
		}
		return 0;
	}

	uLong readFile(voidpf opaque, voidpf stream, void* buf, uLong size)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		return (uLong)bufferedStream->read(buf, (size_t)size);
	}

	ZPOS64_T tellFile(voidpf opaque, voidpf stream)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		return (ZPOS64_T)bufferedStream->getPosition();
	}

	long seekFile(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin)
	{
		BufferedStream* bufferedStream = (BufferedStream*)stream;
		if (nullptr == bufferedStream)
			return 0;
		bufferedStream->setPosition((int64)offset, origin);
		return 0;
	}

	int testFileError(voidpf opaque, voidpf stream)
	{
		return (nullptr == stream) ? 1 : 0;
	}
}


struct ZipFileProvDetail
{
	static void buildFileEntries(std::vector<rmx::FileIO::FileEntry>& outFileEntries, const std::vector<const FileStructureTree::Entry*>& fileStructureEntries)
	{
		if (!fileStructureEntries.empty())
		{
			outFileEntries.reserve(outFileEntries.size() + fileStructureEntries.size());
			for (size_t k = 0; k < fileStructureEntries.size(); ++k)
			{
				void* customData = fileStructureEntries[k]->mCustomData;
				if (nullptr != customData)
				{
					ZipFileProvider::ContainedFile& containedFile = *(ZipFileProvider::ContainedFile*)customData;
					outFileEntries.emplace_back(containedFile.mFileEntry);
				}
			}
		}
	}
};


struct ZipFileProvider::Internal
{
	unzFile mZipFile = nullptr;
	unz_global_info64 mGlobalInfo;
	FileStructureTree mFileStructureTree;
	std::vector<const FileStructureTree::Entry*> mEntriesBuffer;
};



ZipFileProvider::ZipFileProvider(const std::wstring& zipFilename) :
	mInternal(*new Internal())
{
	zlib_filefunc64_def filefunc;
	filefunc.zopen64_file = &detail::openFile;
	filefunc.zread_file = &detail::readFile;
	filefunc.ztell64_file = &detail::tellFile;
	filefunc.zseek64_file = &detail::seekFile;
	filefunc.zclose_file = &detail::closeFile;
	filefunc.zerror_file = &detail::testFileError;
	// Ignoring	"filefunc.zwrite_file", it's not needed here

	mInternal.mZipFile = unzOpen2_64(zipFilename.c_str(), &filefunc);
	const int result = unzGetGlobalInfo64(mInternal.mZipFile, &mInternal.mGlobalInfo);
	if (result == UNZ_OK)
	{
		mLoaded = scanZipFile(zipFilename);
	}

	if (mLoaded)
	{
		RMX_LOG_INFO("Loaded ZIP file '" << WString(zipFilename).toStdString() << "' with " << (uint32)mContainedFiles.size() << " entries");
	}
	else
	{
		if (nullptr != mInternal.mZipFile)
		{
			unzClose(mInternal.mZipFile);
			mInternal.mZipFile = nullptr;
		}
		RMX_LOG_INFO("Failed to load zip file '" << WString(zipFilename).toStdString() << "'");
	}
}

ZipFileProvider::~ZipFileProvider()
{
	if (nullptr != mInternal.mZipFile)
	{
		unzClose(mInternal.mZipFile);
		mInternal.mZipFile = nullptr;
	}
	delete &mInternal;
}

bool ZipFileProvider::exists(const std::wstring& path)
{
	if (nullptr != findContainedFile(path))
		return true;

	// Fallback needed specifically if the path refers to a directory
	return mInternal.mFileStructureTree.pathExists(path);
}

bool ZipFileProvider::readFile(const std::wstring& filename, std::vector<uint8>& outData)
{
	const ContainedFile* containedFile = readFile(filename);
	if (nullptr == containedFile)
		return false;

	outData = containedFile->mContent;
	return true;
}

bool ZipFileProvider::listFiles(const std::wstring& path, bool recursive, std::vector<rmx::FileIO::FileEntry>& outFileEntries)
{
	if (mContainedFiles.empty())
		return false;

	mInternal.mEntriesBuffer.clear();
	if (!mInternal.mFileStructureTree.listFiles(mInternal.mEntriesBuffer, path))
		return false;

	ZipFileProvDetail::buildFileEntries(outFileEntries, mInternal.mEntriesBuffer);
	return true;
}

bool ZipFileProvider::listFilesByMask(const std::wstring& filemask, bool recursive, std::vector<rmx::FileIO::FileEntry>& outFileEntries)
{
	if (mContainedFiles.empty())
		return false;

	mInternal.mEntriesBuffer.clear();
	if (!mInternal.mFileStructureTree.listFilesByMask(mInternal.mEntriesBuffer, filemask, recursive))
		return false;

	ZipFileProvDetail::buildFileEntries(outFileEntries, mInternal.mEntriesBuffer);
	return true;
}

bool ZipFileProvider::listDirectories(const std::wstring& path, std::vector<std::wstring>& outDirectories)
{
	if (mContainedFiles.empty())
		return false;

	return mInternal.mFileStructureTree.listDirectories(outDirectories, path);
}

InputStream* ZipFileProvider::createInputStream(const std::wstring& filename)
{
	const ContainedFile* containedFile = readFile(filename);
	if (nullptr == containedFile)
		return nullptr;

	return new MemInputStream(&containedFile->mContent[0], containedFile->mContent.size());
}

bool ZipFileProvider::scanZipFile(const std::wstring& zipFilename)
{
	mContainedFiles.clear();
	mInternal.mFileStructureTree.clear();

	// Start with the first entry in the zip file in any case (this is actually unnecessary when called form the constructor)
	int result = unzGoToFirstFile(mInternal.mZipFile);
	if (result != UNZ_OK)
		return false;

	for (ZPOS64_T i = 0; i < mInternal.mGlobalInfo.number_entry; ++i)
	{
		// Get file info
		unz_file_info64 fileInfo;
		char localFilename[256];
		result = unzGetCurrentFileInfo64(mInternal.mZipFile, &fileInfo, localFilename, sizeof(localFilename), nullptr, 0, nullptr, 0);
		if (result != UNZ_OK)
			return false;

		// Get the local path inside the zip file
		const std::wstring localPath = String(localFilename).toStdWString();
		std::wstring localBasePath;
		std::wstring localName;
		{
			std::wstring name;
			std::wstring extension;
			rmx::FileIO::splitPath(localPath, &localBasePath, &name, &extension);
			rmx::FileIO::normalizePath(localBasePath, false);	// Using parameter isDirectory = false so that no slash gets added here
			if (rmx::startsWith(localBasePath, L".."))
			{
				RMX_ERROR("Local path '" << WString(localPath).toStdString() << "' inside zip file '" << WString(zipFilename).toStdString() << "' contains a path pointing outside of the zip directory", );
				continue;
			}
			localName = extension.empty() ? name : (name + L'.' + extension);
		}

		// Create a file entry, unless it's a directory
		if (!localName.empty())
		{
			ContainedFile& containedFile = mContainedFiles[FileStructureTree::getLowercaseStringHash(localPath)];
			containedFile.mFileEntry.mFilename = localName;
			containedFile.mFileEntry.mPath = localBasePath.empty() ? L"" : (localBasePath + L'/');
			containedFile.mFileEntry.mSize = (size_t)fileInfo.uncompressed_size;
			//containedFile.mFileEntry.mTime = ...;	// Meh, forget about the date/time, we don't need it anyways
		}
		else
		{
			// It's a directory, but just in case it's empty, add it to the file structure tree
			mInternal.mFileStructureTree.insertPath(localPath, nullptr);
		}

		// Next please
		if ((i + 1) < mInternal.mGlobalInfo.number_entry)
		{
			result = unzGoToNextFile(mInternal.mZipFile);
			if (result != UNZ_OK)
				return false;
		}
	}

	// Update file structure tree
	for (const auto& pair : mContainedFiles)
	{
		const ContainedFile& containedFile = pair.second;
		mInternal.mFileStructureTree.insertPath(containedFile.mFileEntry.mPath + containedFile.mFileEntry.mFilename, (void*)&containedFile);
	}
	mInternal.mFileStructureTree.sortTreeNodes();
	return true;
}

const ZipFileProvider::ContainedFile* ZipFileProvider::readFile(const std::wstring& filename)
{
	ContainedFile* containedFile = findContainedFile(filename);
	if (nullptr == containedFile)
		return nullptr;

	const rmx::FileIO::FileEntry& fileEntry = containedFile->mFileEntry;
	if (!containedFile->mContent.empty() || fileEntry.mSize == 0)
	{
		// Cached file is loaded already (or empty)
		return containedFile;
	}

#if defined(PLATFORM_VITA)
	int result = unzLocateFile(mInternal.mZipFile, *WString(fileEntry.mPath + fileEntry.mFilename).toString(), (unzFileNameComparer)1);
#else
	int result = unzLocateFile(mInternal.mZipFile, *WString(fileEntry.mPath + fileEntry.mFilename).toString(), 1);
#endif
	if (result != UNZ_OK)
		return nullptr;

	containedFile->mContent.resize(fileEntry.mSize);

	result = unzOpenCurrentFile(mInternal.mZipFile);
	if (result != UNZ_OK)
		return nullptr;

	const int readResult = unzReadCurrentFile(mInternal.mZipFile, &containedFile->mContent[0], (int)containedFile->mContent.capacity());
	if (readResult == (int)containedFile->mContent.capacity())
	{
		if (unzCloseCurrentFile(mInternal.mZipFile) == UNZ_OK)
		{
			// Success
			return containedFile;
		}
	}
	else
	{
		unzCloseCurrentFile(mInternal.mZipFile);
	}
	return nullptr;
}

ZipFileProvider::ContainedFile* ZipFileProvider::findContainedFile(const std::wstring& filePath)
{
	const auto it = mContainedFiles.find(FileStructureTree::getLowercaseStringHash(filePath));
	return (it == mContainedFiles.end()) ? nullptr : &it->second;
}

const ZipFileProvider::ContainedFile* ZipFileProvider::findContainedFile(const std::wstring& filePath) const
{
	const auto it = mContainedFiles.find(FileStructureTree::getLowercaseStringHash(filePath));
	return (it == mContainedFiles.end()) ? nullptr : &it->second;
}

#endif
