/*
*	rmx Library
*	Copyright (C) 2008-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "rmxbase.h"

#if defined(RMX_PLATFORM_PS3)
#include <pthread.h>

namespace
{
	pthread_mutex_t sFileSystemMutex;
	bool sFileSystemMutexReady = false;

	void initFileSystemMutex()
	{
		if (sFileSystemMutexReady)
			return;
		pthread_mutexattr_t attr;
		pthread_mutexattr_init(&attr);
		pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
		pthread_mutex_init(&sFileSystemMutex, &attr);
		pthread_mutexattr_destroy(&attr);
		sFileSystemMutexReady = true;
	}

	struct FileSystemScopedLock
	{
		FileSystemScopedLock()  { pthread_mutex_lock(&sFileSystemMutex); }
		~FileSystemScopedLock() { pthread_mutex_unlock(&sFileSystemMutex); }
	};
}
#define FS_LOCK()  FileSystemScopedLock fsScopedLock
#else
#define FS_LOCK()  ((void)0)
#endif

#if defined(PLATFORM_VITA)
	#include <locale>
	#include <codecvt>

	std::string wstr_to_str(std::wstring string_to_convert)
	{
		using convert_type = std::codecvt_utf8<wchar_t>;
		std::wstring_convert<convert_type, wchar_t> converter;
		std::string converted_str = converter.to_bytes( string_to_convert );
		return converted_str;
	}
#endif


namespace rmx
{

	FileSystem::FileSystem()
	{
#if defined(RMX_PLATFORM_PS3)
		initFileSystemMutex();
#endif
		// By default, add a real file provider mounted at root
	#if defined(PLATFORM_VITA)
		addMountPoint(mDefaultRealFileProvider, L"ux0:data/sonic3air/", L"ux0:data/sonic3air/", 0);
	#elif defined(RMX_PLATFORM_PS3)
		std::wstring ps3Path = rmx::convertFromUTF8(ps3_get_usrdir());
		if (!ps3Path.empty() && ps3Path[ps3Path.length() - 1] != L'/') ps3Path += L'/';
		addMountPoint(mDefaultRealFileProvider, ps3Path, ps3Path, 0);
	#else
		addMountPoint(mDefaultRealFileProvider, L"", L"", 0);
	#endif
	}

	FileSystem::~FileSystem()
	{
		// Unregister from the file providers
		for (size_t k = 0; k < mMountPoints.size(); ++k)
		{
			mMountPoints[k].mFileProvider->mRegisteredMountPointFileSystems.erase(this);
		}

		// Clear the mount points before destroying the managed file provider, so that the calls to "addManagedFileProvider" made by the file provider descructors won't need to do anything
		mMountPoints.clear();

		// Destroy the managed file provider
		for (FileProvider* fileProvider : mManagedFileProviders)
		{
			delete fileProvider;
		}
		mManagedFileProviders.clear();
	}

	bool FileSystem::exists(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(path, mTempPath2, FileIO::isDirectoryPath(path));
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				if (mountPoint.mFileProvider->exists(*localPath))
					return true;
			}
		}
		return false;
	}

	bool FileSystem::isFile(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(path, mTempPath2, FileIO::isDirectoryPath(path));
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				if (mountPoint.mFileProvider->isFile(*localPath))
					return true;
			}
		}
		return false;
	}

	bool FileSystem::isDirectory(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(path, mTempPath2, FileIO::isDirectoryPath(path));
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				if (mountPoint.mFileProvider->isDirectory(*localPath))
					return true;
			}
		}
		return false;
	}

	uint64 FileSystem::getFileSize(std::wstring_view filename)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(filename, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				uint64 fileSize = 0;
				if (mountPoint.mFileProvider->getFileSize(*localPath, fileSize))
					return fileSize;
			}
		}
		return 0;
	}

	time_t FileSystem::getFileTime(std::wstring_view filename)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		time_t time = 0;
		mTempPath2 = normalizePath(filename, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				if (mountPoint.mFileProvider->getFileTime(*localPath, time))
					return time;
			}
		}
		return time;
	}

	bool FileSystem::readFile(std::wstring_view filename, std::vector<uint8>& outData)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(filename, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				if (mountPoint.mFileProvider->readFile(*localPath, outData))
					return true;
			}
		}
		return false;
	}

	bool FileSystem::saveFile(std::wstring_view filename, const void* data, size_t size)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// TODO: Use file providers here as well
		mTempPath2 = normalizePath(filename, mTempPath2, false);
		return FileIO::saveFile(mTempPath2, data, size);
	}

	InputStream* FileSystem::createInputStream(std::wstring_view filename)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(filename, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				InputStream* stream = mountPoint.mFileProvider->createInputStream(*localPath);
				if (nullptr != stream)
					return stream;
			}
		}
		return nullptr;
	}

	bool FileSystem::createDirectory(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// TODO: Use file providers here as well
		mTempPath2 = normalizePath(path, mTempPath2, true);
		return FileIO::createDirectory(mTempPath2);
	}

	void FileSystem::listFiles(std::wstring_view path, bool recursive, std::vector<rmx::FileIO::FileEntry>& outEntries)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(path, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				mountPoint.mFileProvider->listFiles(*localPath, recursive, outEntries);

				if (mountPoint.mNeedsPrefixConversion || !mountPoint.mPrefixReplacement.empty())
				{
					for (FileIO::FileEntry& fileEntry : outEntries)
					{
						removeMountPointPath(mountPoint, fileEntry.mPath);
					}
				}
			}
		}
	}

	void FileSystem::listFilesByMask(std::wstring_view filemask, bool recursive, std::vector<rmx::FileIO::FileEntry>& outEntries)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(filemask, mTempPath2, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				mountPoint.mFileProvider->listFilesByMask(*localPath, recursive, outEntries);

				if (mountPoint.mNeedsPrefixConversion || !mountPoint.mPrefixReplacement.empty())
				{
					for (FileIO::FileEntry& fileEntry : outEntries)
					{
						removeMountPointPath(mountPoint, fileEntry.mPath);
					}
				}
			}
		}
	}

	void FileSystem::listDirectories(std::wstring_view path, std::vector<std::wstring>& outEntries)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(path, mTempPath2, true);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* localPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != localPath)
			{
				mountPoint.mFileProvider->listDirectories(*localPath, outEntries);
			}
			else
			{
				// Handle the special case that the mount point includes the given path
				//  -> In this case, we want the mount point itself to act as a virtual directory
				if (!mTempPath2.empty() && startsWith(mountPoint.mMountPoint, mTempPath2))
				{
					const size_t startPos = mTempPath2.size();
					size_t endPos = startPos;
					while (endPos < mountPoint.mMountPoint.size() && mountPoint.mMountPoint[endPos] != '/')
					{
						++endPos;
					}
					if (endPos < mountPoint.mMountPoint.size())
					{
#if defined(RMX_PLATFORM_PS3)
						outEntries.push_back(std::wstring(mountPoint.mMountPoint, startPos, endPos - startPos));
#else
						outEntries.emplace_back(mountPoint.mMountPoint, startPos, endPos - startPos);
#endif
					}
				}
			}
		}

		// Sort and also remove duplicates (because the special case mentioned above can easily add the same directory multiple times)
		if (outEntries.size() >= 2)
		{
			std::sort(outEntries.begin(), outEntries.end(), [](const std::wstring& a, const std::wstring& b) { return a < b; } );
			outEntries.erase(std::unique(outEntries.begin(), outEntries.end()), outEntries.end());
		}
	}

	bool FileSystem::renameFile(std::wstring_view oldFilename, std::wstring_view newFilename)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(oldFilename, mTempPath2, false);
		std::wstring newTempPath(newFilename);
		normalizePath(newTempPath, false);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* oldLocalPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != oldLocalPath)
			{
				std::wstring tempPathForMounting;
				const std::wstring* newLocalPath = applyMountPoint(mountPoint, newTempPath, tempPathForMounting);
				if (nullptr != newLocalPath)
				{
					if (mountPoint.mFileProvider->renameFile(*oldLocalPath, *newLocalPath))
						return true;
				}
			}
		}
		return false;
	}

	bool FileSystem::renameDirectory(std::wstring_view oldPath, std::wstring_view newPath)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mTempPath2 = normalizePath(oldPath, mTempPath2, true);
		std::wstring newTempPath(newPath);
		normalizePath(newTempPath, true);
		for (MountPoint& mountPoint : mMountPoints)
		{
			const std::wstring* oldLocalPath = applyMountPoint(mountPoint, mTempPath2, mTempPath);
			if (nullptr != oldLocalPath)
			{
				std::wstring tempPathForMounting;
				const std::wstring* newLocalPath = applyMountPoint(mountPoint, newTempPath, tempPathForMounting);
				if (nullptr != newLocalPath)
				{
					if (mountPoint.mFileProvider->renameDirectory(*oldLocalPath, *newLocalPath))
						return true;
				}
			}
		}
		return false;
	}

	bool FileSystem::removeFile(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// TODO: Use file providers here as well
		const bool result = FileIO::removeFile(path);
		mLastErrorCode = FileIO::mLastErrorCode;
		return result;
	}

	bool FileSystem::removeDirectory(std::wstring_view path)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// TODO: Use file providers here as well
		const bool result = FileIO::removeDirectory(path);
		mLastErrorCode = FileIO::mLastErrorCode;
		return result;
	}

	bool FileSystem::exists(std::string_view path)
	{
		return exists(String(path).toStdWString());
	}

	uint64 FileSystem::getFileSize(std::string_view filename)
	{
		return getFileSize(String(filename).toStdWString());
	}

	bool FileSystem::readFile(std::string_view filename, std::vector<uint8>& outData)
	{
		return readFile(String(filename).toStdWString(), outData);
	}

	bool FileSystem::saveFile(std::wstring_view filename, const std::vector<uint8>& data)
	{
		return saveFile(filename, data.empty() ? nullptr : &data[0], data.size());
	}

	bool FileSystem::saveFile(std::string_view filename, const std::vector<uint8>& data)
	{
		return saveFile(String(filename).toStdWString(), data);
	}

	bool FileSystem::saveFile(std::string_view filename, const void* data, size_t size)
	{
		return saveFile(String(filename).toStdWString(), data, size);
	}

	InputStream* FileSystem::createInputStream(std::string_view filename)
	{
		return createInputStream(String(filename).toStdWString());
	}

	void FileSystem::addManagedFileProvider(FileProvider& fileProvider)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mManagedFileProviders.insert(&fileProvider);
	}

	void FileSystem::destroyManagedFileProvider(FileProvider& fileProvider)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		mManagedFileProviders.erase(&fileProvider);
		delete &fileProvider;
	}

	void FileSystem::clearMountPoints()
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// This also removes the default real file provider -- this way you can get rid of it
		mMountPoints.clear();
	}

	void FileSystem::addMountPoint(FileProvider& fileProvider, std::wstring_view mountPoint, std::wstring_view prefixReplacement, int priority)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		MountPoint& newMountPoint = vectorAdd(mMountPoints);
		newMountPoint.mFileProvider = &fileProvider;
		newMountPoint.mPriority = priority;
		if (!mountPoint.empty() || !prefixReplacement.empty())
		{
			newMountPoint.mMountPoint = FileIO::normalizePath(mountPoint, newMountPoint.mMountPoint, true);
			newMountPoint.mPrefixReplacement = FileIO::normalizePath(prefixReplacement, newMountPoint.mPrefixReplacement, true);
			newMountPoint.mNeedsPrefixConversion = (newMountPoint.mMountPoint != newMountPoint.mPrefixReplacement);
		}

		fileProvider.mRegisteredMountPointFileSystems.insert(this);
		std::sort(mMountPoints.begin(), mMountPoints.end(), [](const MountPoint& a, const MountPoint& b) { return a.mPriority > b.mPriority; } );
	}

	void FileSystem::removeMountPoints(FileProvider& fileProvider)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		// Remove all mount points of this file provider
		for (size_t k = 0; k < mMountPoints.size(); ++k)
		{
			if (&fileProvider == mMountPoints[k].mFileProvider)
			{
				mMountPoints.erase(mMountPoints.begin() + k);
				--k;
			}
		}
	}

	void FileSystem::normalizePath(std::wstring& path, bool isDirectory)
	{
		FileIO::normalizePath(path, isDirectory);
	}

	std::wstring_view FileSystem::normalizePath(std::wstring_view path, std::wstring& tempBuffer, bool isDirectory)
	{
		return FileIO::normalizePath(path, tempBuffer, isDirectory);
	}

	std::wstring FileSystem::getCurrentDirectory()
	{
		return FileIO::getCurrentDirectory();
	}

	void FileSystem::setCurrentDirectory(std::wstring_view path)
	{
		FileIO::setCurrentDirectory(path);
	}

	void FileSystem::splitPath(std::string_view path, std::string* directory, std::string* name, std::string* extension)
	{
		FileIO::splitPath(path, directory, name, extension);
	}

	void FileSystem::splitPath(std::wstring_view path, std::wstring* directory, std::wstring* name, std::wstring* extension)
	{
		FileIO::splitPath(path, directory, name, extension);
	}

	void FileSystem::onFileProviderDestroyed(FileProvider& fileProvider)
	{
#if defined(RMX_PLATFORM_PS3)
		FS_LOCK();
#endif
		removeMountPoints(fileProvider);
	}

	const std::wstring* FileSystem::applyMountPoint(const MountPoint& mountPoint, const std::wstring& inPath, std::wstring& tempPath) const
	{
		// Check if path starts with the mount point
		if (!mountPoint.mMountPoint.empty() && !startsWith(inPath, mountPoint.mMountPoint))
		{
		#if defined(PLATFORM_VITA)
			if (wstr_to_str(mountPoint.mMountPoint) == "ux0:data/sonic3air/")
			{
				tempPath = mountPoint.mMountPoint;
				tempPath.append(inPath);
				return &tempPath;
			}
			return nullptr;
#elif defined(RMX_PLATFORM_PS3)
			if (mountPoint.mFileProvider == &mDefaultRealFileProvider)
			{
				if (!inPath.empty() && inPath[0] == L'/')
					return &inPath;

				std::wstring ps3Mount = rmx::convertFromUTF8(ps3_get_usrdir());
				if (!ps3Mount.empty() && ps3Mount[ps3Mount.length() - 1] != L'/') ps3Mount += L'/';
				if (mountPoint.mMountPoint == ps3Mount || mountPoint.mMountPoint == L"/dev_hdd0/game/SONIC3AIR/USRDIR/")
				{
					tempPath = mountPoint.mMountPoint;
					tempPath.append(inPath);
					return &tempPath;
				}
			}
			return nullptr;
		#else
			return nullptr;
		#endif
		}

		if (mountPoint.mNeedsPrefixConversion)
		{
			tempPath = mountPoint.mPrefixReplacement;
			tempPath.append(inPath.substr(mountPoint.mMountPoint.length()));
			return &tempPath;
		}
		else
		{
			// No change
			return &inPath;
		}
	}

	void FileSystem::removeMountPointPath(const MountPoint& mountPoint, std::wstring& path) const
	{
		// Check if path starts with the mount point
		if (!mountPoint.mPrefixReplacement.empty() && !startsWith(path, mountPoint.mPrefixReplacement))
			return;

		if (mountPoint.mNeedsPrefixConversion)
		{
			path = mountPoint.mMountPoint + path.substr(mountPoint.mPrefixReplacement.length());
		}
	}

}
