
#pragma once

#include "sonic3air/menu/GameMenuBase.h"


class Ps3FileBrowser : public GameMenuBase
{
public:
	Ps3FileBrowser();
	virtual ~Ps3FileBrowser();

	void setupBrowser(bool startInModsFolder);

	static bool isOpen();

	virtual BaseState getBaseState() const override;
	virtual void setBaseState(BaseState baseState) override;
	virtual void onFadeIn() override;
	virtual bool canBeRemoved() override;

	virtual void update(float timeElapsed) override;
	virtual void render() override;

private:
	enum class State
	{
		INACTIVE,
		APPEAR,
		SHOW,
		MENU,
		CONFIRM_DELETE,
		RENAME,
		SYSTEM_OSK,
		COPYING,
		FADE_OUT
	};

	enum class MenuAction
	{
		PASTE,
		RENAME,
		DELETE_ENTRY,
		COPY,
		OPEN_ZIP,
		EXTRACT_ZIP,
		NEW_FOLDER
	};

	struct MenuItem
	{
		MenuAction mAction = MenuAction::COPY;
		std::string mLabel;
	};

	struct Entry
	{
		std::wstring mName;
		bool mIsDirectory = false;
		bool mMarked = false;
		bool mIsPasteRow = false;
		uint64 mSize = 0;
	};

	struct ClipboardItem
	{
		std::wstring mFullPath;
		std::wstring mName;
		bool mIsDirectory = false;
	};

	struct CopyTask
	{
		std::wstring mSrc;
		std::wstring mDst;
		bool mIsDirectory = false;
		uint64 mSize = 0;
	};

	static const int NUM_ROOTS = 4;

private:
	void updateFullPath();
	void refreshEntries();
	void selectEntryByName(const std::wstring& name);

	void updateBrowseInput();
	void updateMenuInput();
	void updateConfirmInput();
	void updateRenameInput();

	void goUp();
	void startFadeOut();
	void performDelete();
	void setMessage(const std::string& text);
	void refreshControlsDisplay();

	void openActionsMenu();
	void runMenuAction(MenuAction action);
	void openRename();
	void openNewFolder();
	void applyRename();
	bool startSystemOsk(const std::wstring& initialText, const char* title);
	void updateSystemOsk();
	void openZip();
	void startExtract();

	std::wstring getRootPath(int index) const;
	bool isRootAvailable(int index) const;
	void switchRoot(int direction);

	void copySelected();
	void startPaste();
	void resetCopyJob(bool fromZip);
	void collectCopyTasks(const std::wstring& srcDir, const std::wstring& dstDir);
	void updateCopy();
	bool stepCopy();
	void closeCopyFiles();
	void finishCopy(bool cancelled);

private:
	State mState = State::INACTIVE;
	float mFadeInDelay = 0.0f;
	bool mStartInModsFolder = false;

	std::wstring mGameRoot;
	int mRootIndex = 0;
	std::vector<std::wstring> mSavedLocalPath[NUM_ROOTS];
	int mSavedSelection[NUM_ROOTS];

	std::wstring mBasePath;
	std::vector<std::wstring> mLocalPath;
	std::wstring mFullPath;
	bool mIsReadOnlyLocation = false;

	std::vector<Entry> mEntries;
	int mSelectedIndex = 0;

	GameMenuScrolling mScrolling;
	GameMenuControlsDisplay mGameMenuControlsDisplay;

	std::string mMessage;
	float mMessageTimer = 0.0f;

	std::vector<MenuItem> mMenuItems;
	int mMenuIndex = 0;

	std::wstring mRenameText;
	int mKbRow = 0;
	int mKbCol = 0;
	bool mKbUpper = false;
	bool mRenameUsesSystemOsk = false;
	bool mTextInputIsNewFolder = false;
	float mInputBlockTimer = 0.0f;

	std::vector<ClipboardItem> mClipboard;

	std::vector<CopyTask> mCopyTasks;
	size_t mCopyTaskIndex = 0;
	uint64 mCopyTotalBytes = 0;
	uint64 mCopyDoneBytes = 0;
	int mCopyErrors = 0;
	int mCopySrcFd = -1;
	int mCopyDstFd = -1;
	bool mCopyFromZip = false;
	std::vector<uint8> mCopyBuffer;
	std::wstring mCopyCurrentName;
};