/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef EXPLORER_WINDOW_H
#define EXPLORER_WINDOW_H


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


class ExplorerWindow : public BWindow {
public:
								ExplorerWindow(BRect frame,
									const entry_ref& folder);
	virtual						~ExplorerWindow();

			void				AddTab(const entry_ref& folder,
									bool select);
			void				SelectName(const char* name);

	virtual	void				MessageReceived(BMessage* message);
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
			int32				fOperations;
};


#endif	// EXPLORER_WINDOW_H
