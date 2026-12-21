
#include "sonic3air/pch.h"
#include "sonic3air/menu/Ps3FileBrowser.h"
#include "sonic3air/menu/SharedResources.h"
#include "sonic3air/ConfigurationImpl.h"

#include "oxygen/application/Configuration.h"
#include "oxygen/application/EngineMain.h"
#include "oxygen/application/input/InputManager.h"
#include "oxygen/application/modding/ModManager.h"
#include "oxygen/helper/DrawerHelper.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cell/cell_fs.h>
#include <sys/sys_time.h>
#include <sys/memory.h>
#include <sys/return_code.h>
#include <sysutil/sysutil_common.h>
#include <sysutil/sysutil_oskdialog.h>

namespace
{
	Ps3FileBrowser* sActiveBrowser = nullptr;

	static const int LIST_TOP = 44;
	static const int LIST_HEIGHT = 140;
	static const int ROW_HEIGHT = 14;
	static const int PAGE_JUMP = 8;

	static const uint64 COPY_TIME_BUDGET_US = 12000;
	static const size_t COPY_BUFFER_SIZE = 512 * 1024;
	static const uint64 EXTRACT_MAX_FILE_SIZE = 8 * 1024 * 1024;

	static const char* const EXTRA_ROOTS[] = { "/dev_usb000/", "/dev_usb001/", "/dev_hdd0/" };

	static const int KB_ROWS = 5;
	static const int KB_COLS = 10;
	static const size_t RENAME_MAX_LENGTH = 60;
	static const char* const KB_LOWER[KB_ROWS] = { "abcdefghij", "klmnopqrst", "uvwxyz0123", "456789._-+", "()[]#!,;= " };
	static const char* const KB_UPPER[KB_ROWS] = { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789._-+", "()[]#!,;= " };

	static const int OSK_SYSUTIL_SLOT = 3;
	static const size_t OSK_CONTAINER_SIZE = 3 * 1024 * 1024;
	static const size_t OSK_MAX_LENGTH = 255;
	static const float OSK_INPUT_BLOCK_TIME = 1.0f;

	static const bool USE_SYSTEM_OSK = true;


	void drawPanel(Drawer& drawer, const Recti& rect, float alpha)
	{
		const Color border(0.6f, 0.8f, 1.0f, alpha);
		drawer.drawRect(rect, Color(0.06f, 0.07f, 0.12f, 0.97f * alpha));
		drawer.drawRect(Recti(rect.x, rect.y, rect.width, 1), border);
		drawer.drawRect(Recti(rect.x, rect.y + rect.height - 1, rect.width, 1), border);
		drawer.drawRect(Recti(rect.x, rect.y, 1, rect.height), border);
		drawer.drawRect(Recti(rect.x + rect.width - 1, rect.y, 1, rect.height), border);
	}

	bool deletePathRecursive(const std::string& path)
	{
		CellFsStat st;
		if (cellFsStat(path.c_str(), &st) != CELL_FS_SUCCEEDED)
			return false;

		if (!(st.st_mode & CELL_FS_S_IFDIR))
			return cellFsUnlink(path.c_str()) == CELL_FS_SUCCEEDED;

		std::vector<std::string> names;
		int fd = -1;
		if (cellFsOpendir(path.c_str(), &fd) == CELL_FS_SUCCEEDED)
		{
			CellFsDirent ent;
			uint64_t numRead = 0;
			while (cellFsReaddir(fd, &ent, &numRead) == CELL_FS_SUCCEEDED && numRead > 0)
			{
				if (!strcmp(ent.d_name, ".") || !strcmp(ent.d_name, ".."))
					continue;
				names.push_back(ent.d_name);
			}
			cellFsClosedir(fd);
		}

		bool ok = true;
		for (size_t i = 0; i < names.size(); ++i)
		{
			if (!deletePathRecursive(path + "/" + names[i]))
				ok = false;
		}
		if (cellFsRmdir(path.c_str()) != CELL_FS_SUCCEEDED)
			ok = false;
		return ok;
	}

	struct OskState
	{
		bool mOpen;
		bool mDone;
		sys_memory_container_t mContainer;
		uint16_t mMessage[32];
		uint16_t mInitText[CELL_OSKDIALOG_STRING_SIZE + 1];
		uint16_t mResult[CELL_OSKDIALOG_STRING_SIZE + 1];
		CellOskDialogCallbackReturnParam mOutput;
	};
	OskState sOsk;

	void oskSysutilCallback(uint64_t status, uint64_t param, void* userdata)
	{
		(void)param;
		(void)userdata;

		switch (status)
		{
		case CELL_SYSUTIL_OSKDIALOG_FINISHED:
		{
												memset(&sOsk.mOutput, 0, sizeof(sOsk.mOutput));
												sOsk.mOutput.result = CELL_OSKDIALOG_INPUT_FIELD_RESULT_OK;
												sOsk.mOutput.numCharsResultString = CELL_OSKDIALOG_STRING_SIZE;
												sOsk.mOutput.pResultString = sOsk.mResult;
												cellOskDialogUnloadAsync(&sOsk.mOutput);
												break;
		}

		case CELL_SYSUTIL_OSKDIALOG_UNLOADED:
		{
												sOsk.mDone = true;
												break;
		}

		default:
			break;
		}
	}

	bool isZipName(const std::wstring& name)
	{
		return rmx::endsWithCaseInsensitive(name, L".zip");
	}

	std::wstring shorten(const std::wstring& text, size_t maxChars)
	{
		if (text.size() <= maxChars)
			return text;
		return text.substr(0, maxChars - 3) + L"...";
	}

	std::string formatSize(uint64 size)
	{
		char buffer[32];
		if (size < 1024)
			snprintf(buffer, sizeof(buffer), "%u B", (unsigned)size);
		else if (size < 1024 * 1024)
			snprintf(buffer, sizeof(buffer), "%.1f KB", (double)size / 1024.0);
		else
			snprintf(buffer, sizeof(buffer), "%.1f MB", (double)size / (1024.0 * 1024.0));
		return buffer;
	}

	std::wstring toWide(const std::string& text)
	{
		std::wstring result;
		result.reserve(text.size());
		for (size_t i = 0; i < text.size(); ++i)
			result.push_back((wchar_t)(unsigned char)text[i]);
		return result;
	}

	bool pathExists(const std::wstring& path)
	{
		CellFsStat st;
		return cellFsStat(rmx::convertToUTF8(path).c_str(), &st) == CELL_FS_SUCCEEDED;
	}

	uint64 getFileSize(const std::wstring& path)
	{
		CellFsStat st;
		if (cellFsStat(rmx::convertToUTF8(path).c_str(), &st) != CELL_FS_SUCCEEDED)
			return 0;
		return (uint64)st.st_size;
	}

	bool isInsideModsFolder(const std::wstring& path)
	{
		const std::wstring modsBase = ModManager::instance().getModsBasePath();
		return (!modsBase.empty() && path.compare(0, modsBase.size(), modsBase) == 0);
	}

	bool affectsActiveMod(const std::wstring& fullPath)
	{
		const std::wstring modsBase = ModManager::instance().getModsBasePath();
		if (modsBase.empty() || fullPath.compare(0, modsBase.size(), modsBase) != 0)
			return false;

		std::wstring rel = fullPath.substr(modsBase.size());
		while (!rel.empty() && rel[rel.size() - 1] == L'/')
			rel.erase(rel.size() - 1, 1);
		if (rel.empty())
			return false;
		const std::wstring relSlash = rel + L"/";

		for (const Mod* mod : ModManager::instance().getActiveMods())
		{
			std::wstring modDir = mod->mLocalDirectory;
			if (modDir.empty())
				continue;
			if (modDir[modDir.size() - 1] != L'/')
				modDir += L"/";

			if (modDir.compare(0, relSlash.size(), relSlash) == 0)
				return true;

			if (relSlash.compare(0, modDir.size(), modDir) == 0)
				return true;
		}
		return false;
	}

	bool isInsideDeletableFolder(const std::wstring& path, const std::wstring& gameRoot)
	{
		if (gameRoot.empty())
			return false;

		std::wstring root = gameRoot;
		if (root[root.size() - 1] != L'/')
			root += L"/";

		static const wchar_t* const ALLOWED[] = { L"data/", L"mods/", L"storage/" };
		for (size_t i = 0; i < sizeof(ALLOWED) / sizeof(ALLOWED[0]); ++i)
		{
			const std::wstring allowed = root + ALLOWED[i];
			if (path.compare(0, allowed.size(), allowed) == 0)
				return true;
		}
		return false;
	}

	bool isPasteAllowed(int rootIndex, bool isReadOnlyLocation)
	{
		const int hddRootIndex = (int)(sizeof(EXTRA_ROOTS) / sizeof(EXTRA_ROOTS[0]));
		return !isReadOnlyLocation && rootIndex != hddRootIndex;
	}

	bool mountModZip(const std::wstring& filepath)
	{
		if (!isZipName(filepath) || !isInsideModsFolder(filepath))
			return false;

		const std::wstring modsBase = ModManager::instance().getModsBasePath();
		ModManager::instance().addZipFileProvider(filepath.substr(modsBase.size()));
		return true;
	}

	void unmountModZip(const std::wstring& filepath)
	{
		if (!isZipName(filepath) || !isInsideModsFolder(filepath))
			return;

		const std::wstring modsBase = ModManager::instance().getModsBasePath();
		ModManager::instance().tryRemoveZipFileProvider(filepath.substr(modsBase.size()));
	}

	void removeZipDuplicates(std::vector<std::wstring>& directories, const std::vector<rmx::FileIO::FileEntry>& files)
	{
		for (size_t k = 0; k < directories.size(); ++k)
		{
			if (!isZipName(directories[k]))
				continue;

			bool isAlsoFile = false;
			for (const rmx::FileIO::FileEntry& fileEntry : files)
			{
				if (fileEntry.mFilename == directories[k])
				{
					isAlsoFile = true;
					break;
				}
			}
			if (isAlsoFile)
			{
				directories.erase(directories.begin() + k);
				--k;
			}
		}
	}

	std::wstring findFreeName(const std::wstring& dir, const std::wstring& name, bool isDirectory)
	{
		if (!pathExists(dir + name))
			return name;

		std::wstring stem = name;
		std::wstring ext;
		if (!isDirectory)
		{
			const size_t dot = name.find_last_of(L'.');
			if (dot != std::wstring::npos && dot > 0)
			{
				stem = name.substr(0, dot);
				ext = name.substr(dot);
			}
		}

		for (int i = 1; i < 100; ++i)
		{
			std::wstring suffix = L"_copy";
			if (i > 1)
			{
				char number[16];
				snprintf(number, sizeof(number), "%d", i);
				suffix += toWide(number);
			}
			const std::wstring candidate = stem + suffix + ext;
			if (!pathExists(dir + candidate))
				return candidate;
		}
		return name + L"_copy";
	}

	struct ListedFile
	{
		std::wstring mName;
		uint64 mSize;
		ListedFile() : mSize(0) {}
	};

	std::wstring fromUTF8(const std::string& text)
	{
		std::wstring result;
		const size_t length = text.size();
		for (size_t i = 0; i < length;)
		{
			const unsigned char c = (unsigned char)text[i];
			uint32_t codePoint = c;
			int extraBytes = 0;
			if (c >= 0xF0)		{ codePoint = c & 0x07;  extraBytes = 3; }
			else if (c >= 0xE0)	{ codePoint = c & 0x0F;  extraBytes = 2; }
			else if (c >= 0xC0)	{ codePoint = c & 0x1F;  extraBytes = 1; }
			++i;
			for (int k = 0; k < extraBytes && i < length; ++k, ++i)
				codePoint = (codePoint << 6) | ((unsigned char)text[i] & 0x3F);

			if (sizeof(wchar_t) == 2 && codePoint > 0xFFFF)
			{
				codePoint -= 0x10000;
				result.push_back((wchar_t)(0xD800 + (codePoint >> 10)));
				result.push_back((wchar_t)(0xDC00 + (codePoint & 0x3FF)));
			}
			else
			{
				result.push_back((wchar_t)codePoint);
			}
		}
		return result;
	}

	void listRealDirectory(const std::wstring& dirPath, std::vector<std::wstring>& outDirectories, std::vector<ListedFile>& outFiles)
	{
		std::string base = rmx::convertToUTF8(dirPath);
		if (base.empty() || base[base.size() - 1] != '/')
			base += "/";

		int fd = -1;
		if (cellFsOpendir(base.c_str(), &fd) != CELL_FS_SUCCEEDED)
			return;

		std::vector<std::string> names;
		CellFsDirent ent;
		uint64_t numRead = 0;
		while (cellFsReaddir(fd, &ent, &numRead) == CELL_FS_SUCCEEDED && numRead > 0)
		{
			if (!strcmp(ent.d_name, ".") || !strcmp(ent.d_name, ".."))
				continue;
			names.push_back(ent.d_name);
		}
		cellFsClosedir(fd);

		for (size_t i = 0; i < names.size(); ++i)
		{
			CellFsStat st;
			if (cellFsStat((base + names[i]).c_str(), &st) != CELL_FS_SUCCEEDED)
				continue;

			if (st.st_mode & CELL_FS_S_IFDIR)
			{
				outDirectories.push_back(fromUTF8(names[i]));
			}
			else
			{
				ListedFile file;
				file.mName = fromUTF8(names[i]);
				file.mSize = (uint64)st.st_size;
				outFiles.push_back(file);
			}
		}
	}

	bool prepareZipForReading(const std::wstring& zipPath)
	{
		if (!isZipName(zipPath) || !isInsideModsFolder(zipPath))
			return false;

		ModManager::instance().rescanMods();

		for (int attempt = 0; attempt < 2; ++attempt)
		{
			mountModZip(zipPath);

			std::vector<std::wstring> directories;
			std::vector<rmx::FileIO::FileEntry> files;
			FTX::FileSystem->listDirectories(zipPath + L"/", directories);
			FTX::FileSystem->listFiles(zipPath + L"/", false, files);
			if (!directories.empty() || !files.empty())
				return true;

			unmountModZip(zipPath);
		}
		return false;
	}
}


Ps3FileBrowser::Ps3FileBrowser()
{
	sActiveBrowser = this;
	for (int i = 0; i < NUM_ROOTS; ++i)
		mSavedSelection[i] = 0;
}

Ps3FileBrowser::~Ps3FileBrowser()
{
	if (sActiveBrowser == this)
		sActiveBrowser = nullptr;
}

bool Ps3FileBrowser::isOpen()
{
	return (nullptr != sActiveBrowser && nullptr != sActiveBrowser->getParent());
}

void Ps3FileBrowser::setupBrowser(bool startInModsFolder)
{
	mStartInModsFolder = startInModsFolder;

	mGameRoot = Configuration::instance().mAppDataPath;
	FTX::FileSystem->normalizePath(mGameRoot, true);

	mRootIndex = 0;
	mBasePath = mGameRoot;
	for (int i = 0; i < NUM_ROOTS; ++i)
	{
		mSavedLocalPath[i].clear();
		mSavedSelection[i] = 0;
	}

	mLocalPath.clear();
	if (mStartInModsFolder && FTX::FileSystem->exists(mBasePath + L"mods"))
	{
		mLocalPath.push_back(L"mods");
	}

	mSelectedIndex = 0;
	updateFullPath();
	refreshEntries();
}

GameMenuBase::BaseState Ps3FileBrowser::getBaseState() const
{
	switch (mState)
	{
	case State::APPEAR:			  return BaseState::FADE_IN;
	case State::SHOW:			  return BaseState::SHOW;
	case State::MENU:			  return BaseState::SHOW;
	case State::CONFIRM_DELETE:	  return BaseState::SHOW;
	case State::RENAME:			  return BaseState::SHOW;
	case State::SYSTEM_OSK:		  return BaseState::SHOW;
	case State::COPYING:		  return BaseState::SHOW;
	case State::FADE_OUT:		  return BaseState::FADE_OUT;
	default:					  return BaseState::INACTIVE;
	}
}

void Ps3FileBrowser::setBaseState(BaseState baseState)
{
	switch (baseState)
	{
	case BaseState::INACTIVE: mState = State::INACTIVE;  break;
	case BaseState::FADE_IN:  mState = State::APPEAR;  break;
	case BaseState::SHOW:	  mState = State::SHOW;  break;
	case BaseState::FADE_OUT: mState = State::FADE_OUT;  break;
	}
}

void Ps3FileBrowser::onFadeIn()
{
	if (mBasePath.empty())
		setupBrowser(false);

	mState = State::APPEAR;
	mFadeInDelay = 0.1f;
	refreshControlsDisplay();
}

bool Ps3FileBrowser::canBeRemoved()
{
	return (mState == State::INACTIVE && mVisibility <= 0.0f);
}

void Ps3FileBrowser::updateFullPath()
{
	mFullPath = mBasePath;
	mIsReadOnlyLocation = false;
	for (const std::wstring& dir : mLocalPath)
	{
		mFullPath += dir + L"/";
		if (isZipName(dir))
			mIsReadOnlyLocation = true;
	}
}

void Ps3FileBrowser::refreshEntries()
{
	mEntries.clear();

	std::vector<std::wstring> directories;
	std::vector<ListedFile> files;

	if (mIsReadOnlyLocation)
	{
		std::vector<rmx::FileIO::FileEntry> engineFiles;
		FTX::FileSystem->listDirectories(mFullPath, directories);
		FTX::FileSystem->listFiles(mFullPath, false, engineFiles);
		removeZipDuplicates(directories, engineFiles);
		for (size_t i = 0; i < engineFiles.size(); ++i)
		{
			ListedFile file;
			file.mName = engineFiles[i].mFilename;
			file.mSize = (uint64)engineFiles[i].mSize;
			files.push_back(file);
		}
	}
	else
	{
		listRealDirectory(mFullPath, directories, files);
	}

	std::sort(directories.begin(), directories.end());
	std::sort(files.begin(), files.end(), [](const ListedFile& a, const ListedFile& b) { return a.mName < b.mName; });

	for (size_t i = 0; i < directories.size(); ++i)
	{
		Entry entry;
		entry.mName = directories[i];
		entry.mIsDirectory = true;
		mEntries.push_back(entry);
	}

	for (size_t i = 0; i < files.size(); ++i)
	{
		Entry entry;
		entry.mName = files[i].mName;
		entry.mIsDirectory = false;
		entry.mSize = files[i].mSize;
		mEntries.push_back(entry);
	}

	if (!mClipboard.empty() && isPasteAllowed(mRootIndex, mIsReadOnlyLocation))
	{
		Entry pasteEntry;
		pasteEntry.mIsPasteRow = true;
		mEntries.insert(mEntries.begin(), pasteEntry);
	}

	if (mSelectedIndex >= (int)mEntries.size())
		mSelectedIndex = std::max<int>((int)mEntries.size() - 1, 0);
}

void Ps3FileBrowser::selectEntryByName(const std::wstring& name)
{
	for (size_t i = 0; i < mEntries.size(); ++i)
	{
		if (mEntries[i].mName == name)
		{
			mSelectedIndex = (int)i;
			return;
		}
	}
}

void Ps3FileBrowser::update(float timeElapsed)
{
	GameMenuBase::update(timeElapsed);

	if (mMessageTimer > 0.0f)
		mMessageTimer = std::max(mMessageTimer - timeElapsed, 0.0f);

	if (mInputBlockTimer > 0.0f)
	{
		mInputBlockTimer -= timeElapsed;
		if (!InputManager::instance().anythingPressed() && mInputBlockTimer < OSK_INPUT_BLOCK_TIME - 0.15f)
			mInputBlockTimer = 0.0f;
	}

	if (mState == State::SYSTEM_OSK)
	{
		updateSystemOsk();
	}
	else if (mInputBlockTimer > 0.0f)
	{
	}
	else if (mState == State::SHOW)
	{
		updateBrowseInput();
	}
	else if (mState == State::MENU)
	{
		updateMenuInput();
	}
	else if (mState == State::CONFIRM_DELETE)
	{
		updateConfirmInput();
	}
	else if (mState == State::RENAME)
	{
		updateRenameInput();
	}
	else if (mState == State::COPYING)
	{
		updateCopy();
	}

	mScrolling.setVisibleAreaHeight((float)LIST_HEIGHT);
	mScrolling.update(timeElapsed);

	if (mState == State::APPEAR)
	{
		if (mFadeInDelay > 0.0f)
		{
			mFadeInDelay = std::max(mFadeInDelay - timeElapsed, 0.0f);
		}
		else if (updateFadeIn(timeElapsed * 3.0f))
		{
			mState = State::SHOW;
		}
	}
	else if (mState == State::FADE_OUT)
	{
		if (updateFadeOut(timeElapsed * 3.0f))
		{
			mState = State::INACTIVE;
		}
	}
}

void Ps3FileBrowser::updateBrowseInput()
{
	const InputManager::ControllerScheme& keys = InputManager::instance().getController(0);
	const int count = (int)mEntries.size();

	int change = 0;
	if (keys.Up.justPressedOrRepeat())		change -= 1;
	if (keys.Down.justPressedOrRepeat())	change += 1;
	if (keys.Left.justPressedOrRepeat())	change -= PAGE_JUMP;
	if (keys.Right.justPressedOrRepeat())	change += PAGE_JUMP;

	if (change != 0 && count > 0)
	{
		int newIndex = mSelectedIndex + change;
		if (change == -1 && mSelectedIndex == 0)
			newIndex = count - 1;
		else if (change == 1 && mSelectedIndex == count - 1)
			newIndex = 0;
		else
			newIndex = clamp(newIndex, 0, count - 1);

		if (newIndex != mSelectedIndex)
		{
			mSelectedIndex = newIndex;
			playMenuSound(0x5b);
		}
	}

	if (keys.A.justPressed() && count > 0 && mEntries[mSelectedIndex].mIsPasteRow)
	{
		startPaste();
		return;
	}

	if (keys.A.justPressed() && count > 0 && mEntries[mSelectedIndex].mIsDirectory)
	{
		mLocalPath.push_back(mEntries[mSelectedIndex].mName);
		updateFullPath();
		mSelectedIndex = 0;
		refreshEntries();
		playMenuSound(0x5b);
		return;
	}

	if (keys.B.justPressed())
	{
		goUp();
		return;
	}

	if (keys.Y.justPressed())
	{
		openActionsMenu();
		return;
	}

	if (keys.X.justPressed() && count > 0 && !mEntries[mSelectedIndex].mIsPasteRow)
	{
		mEntries[mSelectedIndex].mMarked = !mEntries[mSelectedIndex].mMarked;
		if (mSelectedIndex < count - 1)
			++mSelectedIndex;
		playMenuSound(0x5b);
		return;
	}

	if (keys.L.justPressed())
	{
		switchRoot(-1);
		return;
	}
	if (keys.R.justPressed())
	{
		switchRoot(1);
		return;
	}

	if (keys.Start.justPressed())
	{
		if (!mClipboard.empty())
		{
			const std::wstring selectedName = (count > 0) ? mEntries[mSelectedIndex].mName : std::wstring();
			mClipboard.clear();
			refreshEntries();
			selectEntryByName(selectedName);
			setMessage("Copy discarded");
			playMenuSound(0x5b);
			refreshControlsDisplay();
		}
		else
		{
			for (Entry& entry : mEntries)
				entry.mMarked = false;
			playMenuSound(0x5b);
		}
	}
}

void Ps3FileBrowser::updateMenuInput()
{
	const InputManager::ControllerScheme& keys = InputManager::instance().getController(0);
	const int count = (int)mMenuItems.size();
	if (count == 0)
	{
		mState = State::SHOW;
		refreshControlsDisplay();
		return;
	}

	if (keys.Up.justPressedOrRepeat())
	{
		mMenuIndex = (mMenuIndex + count - 1) % count;
		playMenuSound(0x5b);
	}
	if (keys.Down.justPressedOrRepeat())
	{
		mMenuIndex = (mMenuIndex + 1) % count;
		playMenuSound(0x5b);
	}

	if (keys.A.justPressed())
	{
		runMenuAction(mMenuItems[mMenuIndex].mAction);
	}
	else if (keys.B.justPressed())
	{
		playMenuSound(0x5b);
		mState = State::SHOW;
		refreshControlsDisplay();
	}
}

void Ps3FileBrowser::updateConfirmInput()
{
	const InputManager::ControllerScheme& keys = InputManager::instance().getController(0);

	if (keys.A.justPressed())
	{
		performDelete();
		mState = State::SHOW;
		refreshControlsDisplay();
	}
	else if (keys.B.justPressed())
	{
		playMenuSound(0x5b);
		mState = State::SHOW;
		refreshControlsDisplay();
	}
}

void Ps3FileBrowser::updateRenameInput()
{
	const InputManager::ControllerScheme& keys = InputManager::instance().getController(0);

	if (keys.Up.justPressedOrRepeat())		mKbRow = (mKbRow + KB_ROWS - 1) % KB_ROWS;
	if (keys.Down.justPressedOrRepeat())	mKbRow = (mKbRow + 1) % KB_ROWS;
	if (keys.Left.justPressedOrRepeat())	mKbCol = (mKbCol + KB_COLS - 1) % KB_COLS;
	if (keys.Right.justPressedOrRepeat())	mKbCol = (mKbCol + 1) % KB_COLS;

	if (keys.A.justPressed())
	{
		const char c = (mKbUpper ? KB_UPPER : KB_LOWER)[mKbRow][mKbCol];
		if (mRenameText.size() < RENAME_MAX_LENGTH)
			mRenameText.push_back((wchar_t)(unsigned char)c);
		playMenuSound(0x5b);
	}

	if (keys.B.justPressed())
	{
		if (!mRenameText.empty())
			mRenameText.erase(mRenameText.size() - 1, 1);
		playMenuSound(0x5b);
	}

	if (keys.Y.justPressed())
	{
		mKbUpper = !mKbUpper;
		playMenuSound(0x5b);
	}

	if (keys.Start.justPressed())
	{
		applyRename();
		return;
	}

	if (keys.X.justPressed())
	{
		playMenuSound(0x5b);
		mState = State::SHOW;
		refreshControlsDisplay();
	}
}

void Ps3FileBrowser::goUp()
{
	if (mLocalPath.empty())
	{
		startFadeOut();
		return;
	}

	const std::wstring cameFrom = mLocalPath.back();
	mLocalPath.pop_back();
	updateFullPath();
	mSelectedIndex = 0;
	refreshEntries();
	selectEntryByName(cameFrom);
	playMenuSound(0x5b);
}

void Ps3FileBrowser::startFadeOut()
{
	playMenuSound(0xad);
	mState = State::FADE_OUT;
}

void Ps3FileBrowser::performDelete()
{
	if (!isInsideDeletableFolder(mFullPath, mGameRoot))
	{
		setMessage("Delete is only allowed inside data/, mods/ and storage/");
		playMenuSound(0xb2);
		return;
	}

	std::vector<int> targets;
	for (size_t i = 0; i < mEntries.size(); ++i)
	{
		if (mEntries[i].mMarked)
			targets.push_back((int)i);
	}
	if (targets.empty())
	{
		if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size() || mEntries[mSelectedIndex].mIsPasteRow)
			return;
		targets.push_back(mSelectedIndex);
	}

	for (size_t i = 0; i < targets.size(); ++i)
	{
		if (affectsActiveMod(mFullPath + mEntries[targets[i]].mName))
		{
			setMessage("Active mod: disable it in the Mods menu first");
			playMenuSound(0xb2);
			return;
		}
	}

	int numDeleted = 0;
	int numFailed = 0;
	for (size_t i = 0; i < targets.size(); ++i)
	{
		const Entry& entry = mEntries[targets[i]];
		const std::wstring fullPath = mFullPath + entry.mName;

		if (!entry.mIsDirectory && isZipName(entry.mName))
			unmountModZip(fullPath);

		if (deletePathRecursive(rmx::convertToUTF8(fullPath)))
			++numDeleted;
		else
			++numFailed;
	}

	char text[64];
	if (numFailed == 0)
	{
		if (numDeleted == 1)
			snprintf(text, sizeof(text), "Deleted");
		else
			snprintf(text, sizeof(text), "Deleted %d items", numDeleted);
		playMenuSound(0x63);
	}
	else
	{
		snprintf(text, sizeof(text), "Deleted %d, %d failed", numDeleted, numFailed);
		playMenuSound(0xb2);
	}
	setMessage(text);

	refreshEntries();
}

void Ps3FileBrowser::setMessage(const std::string& text)
{
	mMessage = text;
	mMessageTimer = 3.0f;
}

void Ps3FileBrowser::refreshControlsDisplay()
{
	mGameMenuControlsDisplay.clear();

	switch (mState)
	{
	case State::MENU:
	{
						mGameMenuControlsDisplay.addControl("Select", false, "@input_icon_button_A");
						mGameMenuControlsDisplay.addControl("Close", true, "@input_icon_button_B");
						break;
	}

	case State::CONFIRM_DELETE:
	{
								  mGameMenuControlsDisplay.addControl("Yes, delete", false, "@input_icon_button_A");
								  mGameMenuControlsDisplay.addControl("No", true, "@input_icon_button_B");
								  break;
	}

	case State::RENAME:
	{
						  mGameMenuControlsDisplay.addControl("Type", false, "@input_icon_button_A");
						  mGameMenuControlsDisplay.addControl("Aa", false, "@input_icon_button_Y");
						  mGameMenuControlsDisplay.addControl("Cancel", false, "@input_icon_button_X");
						  mGameMenuControlsDisplay.addControl("Erase", true, "@input_icon_button_B");
						  break;
	}

	case State::SYSTEM_OSK:
	{
							  break;
	}

	case State::COPYING:
	{
						   mGameMenuControlsDisplay.addControl("Cancel", true, "@input_icon_button_B");
						   break;
	}

	default:
	{
			   mGameMenuControlsDisplay.addControl("Open", false, "@input_icon_button_A");
			   mGameMenuControlsDisplay.addControl("Menu", false, "@input_icon_button_Y");
			   mGameMenuControlsDisplay.addControl("Mark", false, "@input_icon_button_X");
			   mGameMenuControlsDisplay.addControl("Drive", false, "@input_icon_button_L", "@input_icon_button_R");
			   mGameMenuControlsDisplay.addControl("Back", true, "@input_icon_button_B");
			   break;
	}
	}
}

void Ps3FileBrowser::openActionsMenu()
{
	if (mIsReadOnlyLocation)
	{
		setMessage("Zip contents are read-only. Use Extract on the zip itself");
		playMenuSound(0xb2);
		return;
	}

	mMenuItems.clear();

	auto addItem = [&](MenuAction action, const std::string& label)
	{
		MenuItem item;
		item.mAction = action;
		item.mLabel = label;
		mMenuItems.push_back(item);
	};

	int numMarked = 0;
	for (const Entry& other : mEntries)
	{
		if (other.mMarked)
			++numMarked;
	}

	const bool canRename = isInsideModsFolder(mFullPath);
	const bool canDelete = isInsideDeletableFolder(mFullPath, mGameRoot);
	const bool hasRow = (mSelectedIndex >= 0 && mSelectedIndex < (int)mEntries.size() && !mEntries[mSelectedIndex].mIsPasteRow);

	if (hasRow && canRename)
		addItem(MenuAction::RENAME, "Rename");

	if (numMarked > 0 || hasRow)
	{
		char label[32];
		if (numMarked > 0)
		{
			if (canDelete)
			{
				snprintf(label, sizeof(label), "Delete (%d marked)", numMarked);
				addItem(MenuAction::DELETE_ENTRY, label);
			}
			snprintf(label, sizeof(label), "Copy (%d marked)", numMarked);
			addItem(MenuAction::COPY, label);
		}
		else
		{
			if (canDelete)
				addItem(MenuAction::DELETE_ENTRY, "Delete");
			addItem(MenuAction::COPY, "Copy");
		}
	}

	if (hasRow)
	{
		const Entry& entry = mEntries[mSelectedIndex];
		if (!entry.mIsDirectory && isZipName(entry.mName) && isInsideModsFolder(mFullPath + entry.mName))
		{
			addItem(MenuAction::OPEN_ZIP, "Open");
			addItem(MenuAction::EXTRACT_ZIP, "Extract");
		}
	}

	if (isInsideModsFolder(mFullPath))
		addItem(MenuAction::NEW_FOLDER, "Create folder");

	if (mMenuItems.empty())
		return;

	mMenuIndex = 0;
	mState = State::MENU;
	playMenuSound(0x5b);
	refreshControlsDisplay();
}

void Ps3FileBrowser::runMenuAction(MenuAction action)
{
	mState = State::SHOW;

	switch (action)
	{
	case MenuAction::PASTE:			startPaste();  break;
	case MenuAction::RENAME:		openRename();  break;
	case MenuAction::DELETE_ENTRY:	mState = State::CONFIRM_DELETE;  break;
	case MenuAction::COPY:			copySelected();  break;
	case MenuAction::OPEN_ZIP:		openZip();  break;
	case MenuAction::EXTRACT_ZIP:	startExtract();  break;
	case MenuAction::NEW_FOLDER:	openNewFolder();  break;
	}

	refreshControlsDisplay();
}

void Ps3FileBrowser::openRename()
{
	if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size())
		return;

	mTextInputIsNewFolder = false;
	mRenameText = mEntries[mSelectedIndex].mName;
	playMenuSound(0x5b);

	if (USE_SYSTEM_OSK && startSystemOsk(mRenameText, "Rename"))
	{
		mRenameUsesSystemOsk = true;
		mState = State::SYSTEM_OSK;
		return;
	}

	mRenameUsesSystemOsk = false;
	mKbRow = 0;
	mKbCol = 0;
	mKbUpper = false;
	mState = State::RENAME;
}

void Ps3FileBrowser::openNewFolder()
{
	mTextInputIsNewFolder = true;
	mRenameText.clear();
	playMenuSound(0x5b);

	if (USE_SYSTEM_OSK && startSystemOsk(mRenameText, "New folder"))
	{
		mRenameUsesSystemOsk = true;
		mState = State::SYSTEM_OSK;
		return;
	}

	mRenameUsesSystemOsk = false;
	mKbRow = 0;
	mKbCol = 0;
	mKbUpper = false;
	mState = State::RENAME;
}

void Ps3FileBrowser::applyRename()
{
	const bool isNewFolder = mTextInputIsNewFolder;

	if (!isInsideModsFolder(mFullPath))
	{
		setMessage("Rename is only allowed inside mods/");
		playMenuSound(0xb2);
		mState = State::SHOW;
		refreshControlsDisplay();
		return;
	}

	std::wstring oldName;
	bool isDirectory = false;
	if (!isNewFolder)
	{
		if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size())
		{
			mState = State::SHOW;
			refreshControlsDisplay();
			return;
		}
		oldName = mEntries[mSelectedIndex].mName;
		isDirectory = mEntries[mSelectedIndex].mIsDirectory;
	}

	if (!isNewFolder && affectsActiveMod(mFullPath + oldName))
	{
		setMessage("Active mod: disable it in the Mods menu first");
		playMenuSound(0xb2);
		mState = State::SHOW;
		refreshControlsDisplay();
		return;
	}

	std::wstring newName = mRenameText;
	while (!newName.empty() && newName[newName.size() - 1] == L' ')
		newName.erase(newName.size() - 1, 1);

	if (newName.empty() || (!isNewFolder && newName == oldName))
	{
		mState = State::SHOW;
		refreshControlsDisplay();
		return;
	}

	const char* error = nullptr;
	if (newName == L"." || newName == L"..")
	{
		error = "Invalid name";
	}
	else
	{
		for (size_t i = 0; i < newName.size(); ++i)
		{
			const wchar_t c = newName[i];
			if (c == L'/' || c == L'\\' || c == L'*' || c == L'?' || c == L':' || c == L'|' || c == L'<' || c == L'>' || c == L'"')
			{
				error = "Invalid characters in the name";
				break;
			}
		}
	}
	if (nullptr == error && pathExists(mFullPath + newName))
		error = "That name already exists";

	if (nullptr != error)
	{
		setMessage(error);
		playMenuSound(0xb2);
		if (mRenameUsesSystemOsk)
		{
			mState = State::SHOW;
			refreshControlsDisplay();
		}
		return;
	}

	if (isNewFolder)
	{
		const std::string path = rmx::convertToUTF8(mFullPath + newName);
		if (cellFsMkdir(path.c_str(), CELL_FS_DEFAULT_CREATE_MODE_1) == CELL_FS_SUCCEEDED)
		{
			playMenuSound(0x63);
			setMessage("Folder created");
			refreshEntries();
			selectEntryByName(newName);
		}
		else
		{
			playMenuSound(0xb2);
			setMessage("Could not create the folder");
		}
	}
	else
	{
		if (!isDirectory && isZipName(oldName))
			unmountModZip(mFullPath + oldName);

		const std::string from = rmx::convertToUTF8(mFullPath + oldName);
		const std::string to = rmx::convertToUTF8(mFullPath + newName);
		if (cellFsRename(from.c_str(), to.c_str()) == CELL_FS_SUCCEEDED)
		{
			playMenuSound(0x63);
			setMessage("Renamed");
			refreshEntries();
			selectEntryByName(newName);
		}
		else
		{
			playMenuSound(0xb2);
			setMessage("Rename failed");
		}
	}

	mState = State::SHOW;
	refreshControlsDisplay();
}

bool Ps3FileBrowser::startSystemOsk(const std::wstring& initialText, const char* title)
{
	if (sOsk.mOpen)
		return false;

	memset(&sOsk, 0, sizeof(sOsk));
	sOsk.mContainer = SYS_MEMORY_CONTAINER_ID_INVALID;

	if (cellSysutilRegisterCallback(OSK_SYSUTIL_SLOT, oskSysutilCallback, NULL) != CELL_OK)
		return false;

	if (sys_memory_container_create(&sOsk.mContainer, OSK_CONTAINER_SIZE) != CELL_OK)
	{
		sOsk.mContainer = SYS_MEMORY_CONTAINER_ID_INVALID;
		cellSysutilUnregisterCallback(OSK_SYSUTIL_SLOT);
		return false;
	}

	for (size_t i = 0; title[i] != 0 && i < 31; ++i)
		sOsk.mMessage[i] = (uint16_t)title[i];
	for (size_t i = 0; i < initialText.size() && i < OSK_MAX_LENGTH; ++i)
		sOsk.mInitText[i] = (uint16_t)initialText[i];

	CellOskDialogInputFieldInfo field;
	memset(&field, 0, sizeof(field));
	field.message = sOsk.mMessage;
	field.init_text = sOsk.mInitText;
	field.limit_length = (int)OSK_MAX_LENGTH;

	CellOskDialogParam param;
	memset(&param, 0, sizeof(param));
	param.allowOskPanelFlg = CELL_OSKDIALOG_PANELMODE_ALPHABET | CELL_OSKDIALOG_PANELMODE_NUMERAL;
	param.firstViewPanel = CELL_OSKDIALOG_PANELMODE_ALPHABET;
	param.controlPoint.x = 0.0f;
	param.controlPoint.y = 0.0f;
	param.prohibitFlgs = CELL_OSKDIALOG_NO_RETURN;

	cellOskDialogSetKeyLayoutOption(CELL_OSKDIALOG_10KEY_PANEL | CELL_OSKDIALOG_FULLKEY_PANEL);
	cellOskDialogSetInitialKeyLayout(CELL_OSKDIALOG_INITIAL_PANEL_LAYOUT_FULLKEY);

	if (cellOskDialogLoadAsync(sOsk.mContainer, &param, &field) != CELL_OK)
	{
		sys_memory_container_destroy(sOsk.mContainer);
		sOsk.mContainer = SYS_MEMORY_CONTAINER_ID_INVALID;
		cellSysutilUnregisterCallback(OSK_SYSUTIL_SLOT);
		return false;
	}

	sOsk.mOpen = true;
	return true;
}

void Ps3FileBrowser::updateSystemOsk()
{
	cellSysutilCheckCallback();

	if (!sOsk.mDone)
		return;

	cellSysutilUnregisterCallback(OSK_SYSUTIL_SLOT);
	if (sOsk.mContainer != SYS_MEMORY_CONTAINER_ID_INVALID)
	{
		sys_memory_container_destroy(sOsk.mContainer);
		sOsk.mContainer = SYS_MEMORY_CONTAINER_ID_INVALID;
	}
	sOsk.mOpen = false;
	sOsk.mDone = false;

	mInputBlockTimer = OSK_INPUT_BLOCK_TIME;

	if (sOsk.mOutput.result == CELL_OSKDIALOG_INPUT_FIELD_RESULT_OK)
	{
		std::wstring text;
		for (int i = 0; i < CELL_OSKDIALOG_STRING_SIZE && sOsk.mResult[i] != 0; ++i)
			text.push_back((wchar_t)sOsk.mResult[i]);

		if (!text.empty())
		{
			mRenameText = text;
			applyRename();
			return;
		}
	}

	mState = State::SHOW;
	refreshControlsDisplay();
}

void Ps3FileBrowser::openZip()
{
	if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size())
		return;

	const std::wstring zipName = mEntries[mSelectedIndex].mName;
	const std::wstring zipPath = mFullPath + zipName;

	if (!isInsideModsFolder(zipPath))
	{
		setMessage("Open only works for zips inside the mods folder");
		playMenuSound(0xb2);
		return;
	}

	if (!prepareZipForReading(zipPath))
	{
		setMessage("The zip is empty or can't be read");
		playMenuSound(0xb2);
		return;
	}

	mLocalPath.push_back(zipName);
	updateFullPath();
	mSelectedIndex = 0;
	refreshEntries();
	playMenuSound(0x5b);
}

void Ps3FileBrowser::startExtract()
{
	if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size())
		return;

	const std::wstring zipName = mEntries[mSelectedIndex].mName;
	const std::wstring zipPath = mFullPath + zipName;

	if (!isInsideModsFolder(zipPath))
	{
		setMessage("Extract only works for zips inside the mods folder");
		playMenuSound(0xb2);
		return;
	}

	if (!prepareZipForReading(zipPath))
	{
		setMessage("The zip is empty or can't be read");
		playMenuSound(0xb2);
		return;
	}

	std::wstring srcRoot = zipPath;
	{
		std::vector<std::wstring> dirs;
		std::vector<rmx::FileIO::FileEntry> files;
		FTX::FileSystem->listDirectories(zipPath + L"/", dirs);
		FTX::FileSystem->listFiles(zipPath + L"/", false, files);
		removeZipDuplicates(dirs, files);

		if (files.empty() && dirs.size() == 1)
			srcRoot = zipPath + L"/" + dirs[0];
	}

	const std::wstring stem = zipName.substr(0, zipName.size() - 4);
	const std::wstring dstName = findFreeName(mFullPath, stem, true);

	resetCopyJob(true);
	collectCopyTasks(srcRoot, mFullPath + dstName);

	mCopyCurrentName = zipName;
	mState = State::COPYING;
	playMenuSound(0x5b);
}

std::wstring Ps3FileBrowser::getRootPath(int index) const
{
	if (index <= 0)
		return mGameRoot;
	return toWide(EXTRA_ROOTS[index - 1]);
}

bool Ps3FileBrowser::isRootAvailable(int index) const
{
	if (index <= 0)
		return true;
	return pathExists(getRootPath(index));
}

void Ps3FileBrowser::switchRoot(int direction)
{
	for (int step = 1; step < NUM_ROOTS; ++step)
	{
		const int index = ((mRootIndex + direction * step) % NUM_ROOTS + NUM_ROOTS) % NUM_ROOTS;
		if (!isRootAvailable(index))
			continue;

		std::vector<std::wstring> savedPath;
		for (const std::wstring& dir : mLocalPath)
		{
			if (isZipName(dir))
				break;
			savedPath.push_back(dir);
		}
		mSavedLocalPath[mRootIndex] = savedPath;
		mSavedSelection[mRootIndex] = mIsReadOnlyLocation ? 0 : mSelectedIndex;

		mRootIndex = index;
		mBasePath = getRootPath(index);
		mLocalPath = mSavedLocalPath[index];
		updateFullPath();
		if (!mLocalPath.empty() && !pathExists(mFullPath))
		{
			mLocalPath.clear();
			updateFullPath();
			mSavedSelection[index] = 0;
		}

		mSelectedIndex = mSavedSelection[index];
		refreshEntries();
		playMenuSound(0x5b);
		return;
	}

	setMessage("No other drive found");
	playMenuSound(0xb2);
}


void Ps3FileBrowser::copySelected()
{
	mClipboard.clear();

	for (const Entry& entry : mEntries)
	{
		if (entry.mMarked)
		{
			ClipboardItem item;
			item.mFullPath = mFullPath + entry.mName;
			item.mName = entry.mName;
			item.mIsDirectory = entry.mIsDirectory;
			mClipboard.push_back(item);
		}
	}

	if (mClipboard.empty())
	{
		if (mSelectedIndex < 0 || mSelectedIndex >= (int)mEntries.size() || mEntries[mSelectedIndex].mIsPasteRow)
			return;

		const Entry& entry = mEntries[mSelectedIndex];
		ClipboardItem item;
		item.mFullPath = mFullPath + entry.mName;
		item.mName = entry.mName;
		item.mIsDirectory = entry.mIsDirectory;
		mClipboard.push_back(item);
	}

	for (Entry& entry : mEntries)
		entry.mMarked = false;

	const std::wstring selectedName = (mSelectedIndex >= 0 && mSelectedIndex < (int)mEntries.size()) ? mEntries[mSelectedIndex].mName : std::wstring();

	if (mClipboard.size() == 1)
	{
		setMessage("Copied. Go to the destination and select 'Paste here'");
	}
	else
	{
		char text[96];
		snprintf(text, sizeof(text), "%u items copied. Go to the destination and select 'Paste here'", (unsigned)mClipboard.size());
		setMessage(text);
	}

	refreshEntries();
	selectEntryByName(selectedName);

	playMenuSound(0x63);
	refreshControlsDisplay();
}

void Ps3FileBrowser::resetCopyJob(bool fromZip)
{
	mCopyTasks.clear();
	mCopyTaskIndex = 0;
	mCopyTotalBytes = 0;
	mCopyDoneBytes = 0;
	mCopyErrors = 0;
	mCopySrcFd = -1;
	mCopyDstFd = -1;
	mCopyFromZip = fromZip;
}

void Ps3FileBrowser::collectCopyTasks(const std::wstring& srcDir, const std::wstring& dstDir)
{
	CopyTask dirTask;
	dirTask.mSrc = srcDir;
	dirTask.mDst = dstDir;
	dirTask.mIsDirectory = true;
	mCopyTasks.push_back(dirTask);

	std::vector<std::wstring> directories;
	std::vector<ListedFile> files;

	if (mCopyFromZip)
	{
		std::vector<rmx::FileIO::FileEntry> engineFiles;
		FTX::FileSystem->listDirectories(srcDir + L"/", directories);
		FTX::FileSystem->listFiles(srcDir + L"/", false, engineFiles);
		removeZipDuplicates(directories, engineFiles);
		for (size_t i = 0; i < engineFiles.size(); ++i)
		{
			ListedFile file;
			file.mName = engineFiles[i].mFilename;
			file.mSize = (uint64)engineFiles[i].mSize;
			files.push_back(file);
		}
	}
	else
	{
		listRealDirectory(srcDir + L"/", directories, files);
	}

	for (size_t i = 0; i < directories.size(); ++i)
	{
		collectCopyTasks(srcDir + L"/" + directories[i], dstDir + L"/" + directories[i]);
	}

	for (size_t i = 0; i < files.size(); ++i)
	{
		CopyTask fileTask;
		fileTask.mSrc = srcDir + L"/" + files[i].mName;
		fileTask.mDst = dstDir + L"/" + files[i].mName;
		fileTask.mIsDirectory = false;
		fileTask.mSize = files[i].mSize;
		mCopyTasks.push_back(fileTask);
		mCopyTotalBytes += fileTask.mSize;
	}
}

void Ps3FileBrowser::startPaste()
{
	if (mClipboard.empty())
		return;

	if (!isPasteAllowed(mRootIndex, mIsReadOnlyLocation))
	{
		setMessage("Paste is not allowed here");
		playMenuSound(0xb2);
		return;
	}

	resetCopyJob(false);

	for (const ClipboardItem& item : mClipboard)
	{
		const std::wstring& src = item.mFullPath;

		if (!pathExists(src))
		{
			++mCopyErrors;
			continue;
		}

		if (item.mIsDirectory)
		{
			const std::wstring srcSlash = src + L"/";
			if (mFullPath.compare(0, srcSlash.size(), srcSlash) == 0)
			{
				++mCopyErrors;
				continue;
			}
		}

		const std::wstring dstName = findFreeName(mFullPath, item.mName, item.mIsDirectory);
		const std::wstring dst = mFullPath + dstName;

		if (item.mIsDirectory)
		{
			collectCopyTasks(src, dst);
		}
		else
		{
			CopyTask fileTask;
			fileTask.mSrc = src;
			fileTask.mDst = dst;
			fileTask.mIsDirectory = false;
			fileTask.mSize = getFileSize(src);
			mCopyTasks.push_back(fileTask);
			mCopyTotalBytes += fileTask.mSize;
		}
	}

	if (mCopyTasks.empty())
	{
		mClipboard.clear();
		refreshEntries();
		setMessage("Nothing to copy (missing items, or folder into itself)");
		playMenuSound(0xb2);
		refreshControlsDisplay();
		return;
	}

	mCopyBuffer.resize(COPY_BUFFER_SIZE);
	mCopyCurrentName = mClipboard[0].mName;
	mState = State::COPYING;
	playMenuSound(0x5b);
	refreshControlsDisplay();
}

void Ps3FileBrowser::updateCopy()
{
	const InputManager::ControllerScheme& keys = InputManager::instance().getController(0);
	if (keys.B.justPressed())
	{
		finishCopy(true);
		return;
	}

	const uint64 start = (uint64)sys_time_get_system_time();
	do
	{
		if (!stepCopy())
		{
			finishCopy(false);
			return;
		}
	} while ((uint64)sys_time_get_system_time() - start < COPY_TIME_BUDGET_US);
}

bool Ps3FileBrowser::stepCopy()
{
	if (mCopySrcFd >= 0 && mCopyDstFd >= 0)
	{
		uint64_t numRead = 0;
		if (cellFsRead(mCopySrcFd, &mCopyBuffer[0], mCopyBuffer.size(), &numRead) != CELL_FS_SUCCEEDED)
		{
			++mCopyErrors;
			closeCopyFiles();
			return true;
		}
		if (numRead == 0)
		{
			closeCopyFiles();
			return true;
		}

		uint64_t numWritten = 0;
		if (cellFsWrite(mCopyDstFd, &mCopyBuffer[0], numRead, &numWritten) != CELL_FS_SUCCEEDED || numWritten != numRead)
		{
			++mCopyErrors;
			closeCopyFiles();
			return true;
		}

		mCopyDoneBytes += numRead;
		return true;
	}

	if (mCopyTaskIndex >= mCopyTasks.size())
		return false;

	const CopyTask& task = mCopyTasks[mCopyTaskIndex];
	++mCopyTaskIndex;

	const std::string dst = rmx::convertToUTF8(task.mDst);

	if (task.mIsDirectory)
	{
		if (cellFsMkdir(dst.c_str(), CELL_FS_DEFAULT_CREATE_MODE_1) != CELL_FS_SUCCEEDED)
			++mCopyErrors;
		return true;
	}

	const size_t slash = task.mSrc.find_last_of(L'/');
	mCopyCurrentName = (slash == std::wstring::npos) ? task.mSrc : task.mSrc.substr(slash + 1);

	if (mCopyFromZip)
	{
		if (task.mSize > EXTRACT_MAX_FILE_SIZE)
		{
			++mCopyErrors;
			mCopyDoneBytes += task.mSize;
			return true;
		}

		bool ok = false;
		{
			std::vector<uint8> content;
			ok = FTX::FileSystem->readFile(task.mSrc, content);

			if (ok)
			{
				int fd = -1;
				if (cellFsOpen(dst.c_str(), CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &fd, NULL, 0) == CELL_FS_SUCCEEDED)
				{
					uint64_t numWritten = 0;
					int result = CELL_FS_SUCCEEDED;
					if (!content.empty())
						result = cellFsWrite(fd, &content[0], content.size(), &numWritten);
					cellFsClose(fd);
					if (result != CELL_FS_SUCCEEDED || numWritten != content.size())
						ok = false;
				}
				else
				{
					ok = false;
				}
			}
		}

		if (!ok)
			++mCopyErrors;
		mCopyDoneBytes += task.mSize;
		return true;
	}

	const std::string src = rmx::convertToUTF8(task.mSrc);
	int srcFd = -1;
	int dstFd = -1;
	if (cellFsOpen(src.c_str(), CELL_FS_O_RDONLY, &srcFd, NULL, 0) != CELL_FS_SUCCEEDED)
	{
		++mCopyErrors;
		return true;
	}
	if (cellFsOpen(dst.c_str(), CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &dstFd, NULL, 0) != CELL_FS_SUCCEEDED)
	{
		cellFsClose(srcFd);
		++mCopyErrors;
		return true;
	}
	mCopySrcFd = srcFd;
	mCopyDstFd = dstFd;
	return true;
}

void Ps3FileBrowser::closeCopyFiles()
{
	if (mCopySrcFd >= 0)
		cellFsClose(mCopySrcFd);
	if (mCopyDstFd >= 0)
	{
		cellFsFsync(mCopyDstFd);
		cellFsClose(mCopyDstFd);
	}
	mCopySrcFd = -1;
	mCopyDstFd = -1;
}

void Ps3FileBrowser::finishCopy(bool cancelled)
{
	closeCopyFiles();
	std::vector<uint8>().swap(mCopyBuffer);
	std::vector<CopyTask>().swap(mCopyTasks);
	if (!mCopyFromZip)
		mClipboard.clear();
	mState = State::SHOW;

	const char* verb = mCopyFromZip ? "Extract" : "Copy";
	char text[96];
	if (cancelled)
	{
		snprintf(text, sizeof(text), "%s cancelled (partial files may remain)", verb);
		setMessage(text);
		playMenuSound(0xb2);
	}
	else if (mCopyErrors > 0)
	{
		snprintf(text, sizeof(text), "%s finished with %d error(s)", verb, mCopyErrors);
		setMessage(text);
		playMenuSound(0xb2);
	}
	else
	{
		snprintf(text, sizeof(text), "%s finished", verb);
		setMessage(text);
		playMenuSound(0x63);
	}

	refreshEntries();
	refreshControlsDisplay();
}

void Ps3FileBrowser::render()
{
	GuiBase::render();

	Drawer& drawer = EngineMain::instance().getDrawer();
	const float alpha = mVisibility;

	drawer.drawRect(Recti(0, 0, 400, 224), Color(0.0f, 0.0f, 0.0f, alpha * 0.95f));

	drawer.printText(global::mSonicFontB, Recti(20, 10, 300, 18), "File Browser", 1, Color(0.6f, 0.8f, 1.0f, alpha));
	{
		std::string path = (mRootIndex == 0) ? std::string("AppData/") : rmx::convertToUTF8(mBasePath);
		for (const std::wstring& dir : mLocalPath)
			path += rmx::convertToUTF8(dir) + "/";
		if (path.size() > 56)
			path = "..." + path.substr(path.size() - 53);
		drawer.printText(global::mOxyfontTinySimple, Recti(20, 30, 360, 11), path, 1, Color(1.0f, 1.0f, 1.0f, alpha * 0.8f));
	}

	if (!mEntries.empty())
	{
		const std::string counter = std::to_string(mSelectedIndex + 1) + " / " + std::to_string(mEntries.size());
		drawer.printText(global::mOxyfontTinySimple, Recti(280, 12, 100, 11), counter, 3, Color(1.0f, 1.0f, 1.0f, alpha * 0.8f));
	}

	drawer.pushScissor(Recti(0, LIST_TOP, 400, LIST_HEIGHT));
	{
		const int scrollY = mScrolling.getScrollOffsetYInt();

		if (mEntries.empty())
		{
			drawer.printText(global::mOxyfontSmall, Recti(20, LIST_TOP, 300, ROW_HEIGHT), "- Empty -", 1, Color(0.7f, 0.7f, 0.7f, alpha));
		}

		for (int i = 0; i < (int)mEntries.size(); ++i)
		{
			const Entry& entry = mEntries[i];
			const int contentY = i * ROW_HEIGHT;
			const int y = LIST_TOP + contentY - scrollY;
			const bool isSelected = (i == mSelectedIndex);

			if (isSelected)
			{
				drawer.drawRect(Recti(14, y, 372, ROW_HEIGHT), Color(1.0f, 1.0f, 1.0f, alpha * 0.15f));
				mScrolling.setCurrentSelection(contentY - 14, contentY + ROW_HEIGHT + 14);
			}

			if (y + ROW_HEIGHT < LIST_TOP || y > LIST_TOP + LIST_HEIGHT)
				continue;

			if (entry.mIsPasteRow)
			{
				std::wstring label = L">> Paste here";
				if (mClipboard.size() == 1)
				{
					label += L"  (" + shorten(mClipboard[0].mName, 26) + L")";
				}
				else
				{
					char number[16];
					snprintf(number, sizeof(number), "%u", (unsigned)mClipboard.size());
					label += L"  (" + toWide(number) + L" items)";
				}
				Color pasteColor = isSelected ? Color::YELLOW : Color(0.6f, 1.0f, 0.6f);
				pasteColor.a *= alpha;
				drawer.printText(global::mOxyfontSmall, Recti(20, y, 340, ROW_HEIGHT), label, 1, pasteColor);
				continue;
			}

			Color color = isSelected ? Color::YELLOW : (entry.mMarked ? Color(0.6f, 1.0f, 0.6f) : (entry.mIsDirectory ? Color(0.6f, 0.8f, 1.0f) : Color::WHITE));
			color.a *= alpha;

			const std::wstring name = std::wstring(entry.mMarked ? L"+ " : L"") + shorten(entry.mName, 40) + (entry.mIsDirectory ? L"/" : L"");
			drawer.printText(global::mOxyfontSmall, Recti(20, y, 300, ROW_HEIGHT), name, 1, color);

			if (!entry.mIsDirectory)
			{
				drawer.printText(global::mOxyfontTinySimple, Recti(280, y + 2, 100, ROW_HEIGHT), formatSize(entry.mSize), 3, Color(1.0f, 1.0f, 1.0f, alpha * 0.8f));
			}
		}
	}
	drawer.popScissor();

	if (mMessageTimer > 0.0f && !mMessage.empty())
	{
		drawer.printText(global::mOxyfontTinySimple, Recti(20, 188, 360, 11), mMessage, 1, Color(1.0f, 1.0f, 0.5f, alpha));
	}

	if (!mClipboard.empty())
	{
		std::wstring text;
		if (mClipboard.size() == 1)
		{
			text = L"Copied: " + shorten(mClipboard[0].mName, 44);
		}
		else
		{
			char number[16];
			snprintf(number, sizeof(number), "%u", (unsigned)mClipboard.size());
			text = L"Copied: " + toWide(number) + L" items";
		}
		drawer.printText(global::mOxyfontTinySimple, Recti(20, 200, 360, 11), text, 1, Color(0.6f, 1.0f, 0.6f, alpha));
	}

	if (mState == State::MENU || mState == State::CONFIRM_DELETE || mState == State::RENAME || mState == State::COPYING)
	{
		drawer.drawRect(Recti(0, 0, 400, 224), Color(0.0f, 0.0f, 0.0f, alpha * 0.6f));
	}

	if (mState == State::MENU)
	{
		const int itemHeight = 15;
		const int width = 160;
		const int height = 26 + (int)mMenuItems.size() * itemHeight + 6;
		const Recti rect(200 - width / 2, 112 - height / 2, width, height);
		drawPanel(drawer, rect, alpha);

		const bool titleHasRow = (mSelectedIndex >= 0 && mSelectedIndex < (int)mEntries.size() && !mEntries[mSelectedIndex].mIsPasteRow);
		const std::wstring title = titleHasRow ? shorten(mEntries[mSelectedIndex].mName, 24) : std::wstring(L"Options");
		drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 6, rect.width, 11), title, 5, Color(0.6f, 0.8f, 1.0f, alpha));
		drawer.drawRect(Recti(rect.x + 8, rect.y + 19, rect.width - 16, 1), Color(0.6f, 0.8f, 1.0f, alpha * 0.4f));

		for (int i = 0; i < (int)mMenuItems.size(); ++i)
		{
			const int y = rect.y + 24 + i * itemHeight;
			const bool isSelected = (i == mMenuIndex);
			if (isSelected)
				drawer.drawRect(Recti(rect.x + 6, y, rect.width - 12, itemHeight), Color(0.6f, 0.8f, 1.0f, alpha * 0.28f));
			drawer.printText(global::mOxyfontSmall, Recti(rect.x + 16, y, rect.width - 20, itemHeight), mMenuItems[i].mLabel, 1, isSelected ? Color::YELLOW : Color::WHITE);
		}
	}

	if (mState == State::CONFIRM_DELETE && mSelectedIndex >= 0 && mSelectedIndex < (int)mEntries.size())
	{
		int numMarked = 0;
		std::wstring firstMarked;
		for (size_t i = 0; i < mEntries.size(); ++i)
		{
			if (mEntries[i].mMarked)
			{
				if (numMarked == 0)
					firstMarked = mEntries[i].mName;
				++numMarked;
			}
		}

		const Entry& entry = mEntries[mSelectedIndex];
		const Recti rect(60, 78, 280, 62);
		drawPanel(drawer, rect, alpha);

		if (numMarked > 0)
		{
			char title[48];
			snprintf(title, sizeof(title), "Delete %d marked items?", numMarked);
			drawer.printText(global::mOxyfontSmall, Recti(rect.x, rect.y + 6, rect.width, 14), title, 5, Color::WHITE);
			drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 24, rect.width, 11), shorten(firstMarked, 34) + (numMarked > 1 ? L" ..." : L""), 5, Color(1.0f, 1.0f, 0.5f));
		}
		else
		{
			drawer.printText(global::mOxyfontSmall, Recti(rect.x, rect.y + 6, rect.width, 14), entry.mIsDirectory ? "Delete this folder?" : "Delete this file?", 5, Color::WHITE);
			drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 24, rect.width, 11), shorten(entry.mName, 38), 5, Color(1.0f, 1.0f, 0.5f));
		}
		drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 42, rect.width, 11), "This can't be undone", 5, Color(1.0f, 0.6f, 0.6f));
	}

	if (mState == State::RENAME)
	{
		const Recti rect(40, 50, 320, 140);
		drawPanel(drawer, rect, alpha);

		drawer.printText(global::mOxyfontSmall, Recti(rect.x, rect.y + 4, rect.width, 14), mTextInputIsNewFolder ? "New folder" : "Rename", 5, Color::WHITE);

		std::wstring shown = mRenameText;
		if (shown.size() > 38)
			shown = shown.substr(shown.size() - 38);
		drawer.printText(global::mOxyfontSmall, Recti(rect.x + 10, rect.y + 20, rect.width - 20, 14), shown + L"_", 1, Color(1.0f, 1.0f, 0.5f));

		const int cellWidth = 28;
		const int cellHeight = 15;
		const int gridX = rect.x + (rect.width - KB_COLS * cellWidth) / 2;
		const int gridY = rect.y + 40;
		for (int row = 0; row < KB_ROWS; ++row)
		{
			for (int col = 0; col < KB_COLS; ++col)
			{
				const char c = (mKbUpper ? KB_UPPER : KB_LOWER)[row][col];
				const Recti cell(gridX + col * cellWidth, gridY + row * cellHeight, cellWidth, cellHeight);
				const bool isSelected = (row == mKbRow && col == mKbCol);
				if (isSelected)
					drawer.drawRect(cell, Color(0.6f, 0.8f, 1.0f, 0.3f));

				const std::string label = (c == ' ') ? std::string("SP") : std::string(1, c);
				drawer.printText(global::mOxyfontSmall, cell, label, 5, isSelected ? Color::YELLOW : Color::WHITE);
			}
		}

		drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 122, rect.width, 11), "START: accept    SQUARE: cancel", 5, Color(1.0f, 1.0f, 1.0f, 0.7f));
	}

	if (mState == State::COPYING)
	{
		const Recti rect(60, 70, 280, 76);
		drawPanel(drawer, rect, alpha);

		drawer.printText(global::mOxyfontSmall, Recti(rect.x, rect.y + 6, rect.width, 14), mCopyFromZip ? "Extracting..." : "Copying...", 5, Color::WHITE);
		drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 24, rect.width, 11), shorten(mCopyCurrentName, 38), 5, Color(1.0f, 1.0f, 0.5f));

		const int barWidth = 260;
		int fill = 0;
		if (mCopyTotalBytes > 0)
			fill = (int)((double)barWidth * (double)mCopyDoneBytes / (double)mCopyTotalBytes);
		else if (!mCopyTasks.empty())
			fill = (int)((double)barWidth * (double)mCopyTaskIndex / (double)mCopyTasks.size());
		drawer.drawRect(Recti(rect.x + 10, rect.y + 42, barWidth, 8), Color(0.2f, 0.2f, 0.25f, 1.0f));
		drawer.drawRect(Recti(rect.x + 10, rect.y + 42, std::min(fill, barWidth), 8), Color(0.4f, 0.8f, 1.0f, 1.0f));

		if (mCopyTotalBytes > 0)
		{
			char amount[48];
			snprintf(amount, sizeof(amount), "%s / %s", formatSize(mCopyDoneBytes).c_str(), formatSize(mCopyTotalBytes).c_str());
			drawer.printText(global::mOxyfontTinySimple, Recti(rect.x, rect.y + 54, rect.width, 11), amount, 5, Color(1.0f, 1.0f, 1.0f));
		}
	}

	if (ConfigurationImpl::instance().mShowControlsDisplay)
	{
		mGameMenuControlsDisplay.render(drawer, mVisibility * 3.0f - 2.0f);
	}

	drawer.performRendering();
}