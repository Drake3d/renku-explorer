/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef TANSU_WINDOW_H
#define TANSU_WINDOW_H


#include <Entry.h>
#include <String.h>
#include <Window.h>

#include <vector>


class BSplitView;
class BStringView;
class BTextControl;
class FileView;
class PathBar;
class PreviewView;
class Sidebar;
class TabBar;
class ToolButton;


class TansuWindow : public BWindow {
public:
								TansuWindow(BRect frame,
									const entry_ref& folder);
	virtual						~TansuWindow();

			void				AddTab(const entry_ref& folder,
									bool select);
			void				SelectName(const char* name);

	virtual	void				MessageReceived(BMessage* message);
	static	bool				ConfirmStopOperations();
									// Asks whether to stop the file operations
									// still running, and stops them if so;
									// false means don't quit
	virtual	bool				QuitRequested();

private:
	struct Tab {
		entry_ref				folder;
		std::vector<entry_ref>	back;
		std::vector<entry_ref>	forward;
	};

			void				_Navigate(const entry_ref& folder,
									bool addToHistory);
			void				_GoBack();
			void				_GoForward();
			void				_GoParent();
			void				_GoToPath(const char* path);
			void				_OpenSelection(bool inTabs);
			void				_SelectTab(int32 index);
			void				_CloseTab(int32 index);
			void				_FolderLoaded();
			void				_UpdateStatus();
			void				_UpdatePreview();
			void				_FolderChanged();
			void				_UpdateTabBar();
			void				_SetMode(int32 mode);
			void				_TogglePreview();
			void				_ShowMenu();
			void				_StartOperation(int32 type,
									const BMessage& refs,
									const entry_ref* target);
			void				_DeleteSelection();
			void				_EmptyTrash();
			void				_Paste();
			void				_Drop(BMessage* message);
			void				_Unmount(dev_t device);
			void				_SaveSettings();

			std::vector<Tab>	fTabs;
			int32				fCurrentTab;

			ToolButton*			fBackButton;
			ToolButton*			fForwardButton;
			ToolButton*			fParentButton;
			ToolButton*			fGridButton;
			ToolButton*			fListButton;
			ToolButton*			fPreviewButton;
			ToolButton*			fMenuButton;
			PathBar*			fPathBar;
			BTextControl*		fSearchField;
			TabBar*				fTabBar;
			BSplitView*			fSplitView;
			Sidebar*			fSidebar;
			FileView*			fFileView;
			PreviewView*		fPreview;
			BStringView*		fStatus;
			BString				fOperationText;
	static	int32				sWindowCount;
			int32				fOperations;
			entry_ref			fPreviewRef;
			bool				fPreviewShowsRef;
				// What the preview shows, when it's one entry
};


#endif	// TANSU_WINDOW_H
