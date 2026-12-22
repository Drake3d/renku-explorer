/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef FILE_VIEW_H
#define FILE_VIEW_H


#include <Entry.h>
#include <Node.h>
#include <String.h>
#include <View.h>

#include <Message.h>

#include <set>
#include <vector>


class BBitmap;
class BMessage;
class BTextView;
class ColumnHeaderView;


enum view_mode {
	VIEW_GRID = 0,
	VIEW_LIST = 1
};

enum sort_column {
	SORT_NAME = 0,
	SORT_MODIFIED,
	SORT_SIZE,
	SORT_KIND,
	SORT_COLUMN_COUNT
};


struct FileEntry {
								FileEntry();
								~FileEntry();

			entry_ref			ref;
			ino_t				node;
				// The entry's own node, not a link's target
			BString				name;
	mutable	BString				type;
			off_t				size;
			time_t				modified;
			bool				isDirectory;
			bool				isFile;
				// A regular file (or a link to one), not a pipe or device
	mutable	bool				typeGuessed;
				// The type isn't stored, it comes from the name or contents
	mutable	bool				typeResolved;
				// Guessing a type reads the file, so it's done when needed
			bool				hidden;
				// Shown only with hidden files, like a volume's trash folder
			bool				removed;
				// Gone from the folder; dropped at the next rebuild
			bool				selected;
			BBitmap*			smallIcon;
			BBitmap*			largeIcon;
};


// The contents of one folder, as a grid of icons or a list with details
class FileView : public BView {
public:
								FileView();
	virtual						~FileView();

			status_t			SetFolder(const entry_ref& folder);
			const entry_ref&	Folder() const { return fFolder; }
			const node_ref&		FolderNode() const { return fFolderNode; }
									// A volume root's ref has the device of
									// the volume it is mounted on, this has
									// its own
			void				Reload();

			void				SetMode(view_mode mode);
			view_mode			Mode() const { return fMode; }
			void				SetFilter(const char* filter);
			void				SetShowHidden(bool show);
			bool				ShowHidden() const { return fShowHidden; }
			void				SetSort(int32 column, bool ascending);
			int32				SortColumn() const { return fSortColumn; }
			bool				SortAscending() const
									{ return fSortAscending; }

			void				GetSelectedRefs(BMessage& refs) const;
			int32				CountSelected() const;
			off_t				SelectedSize() const;
			int32				CountVisible() const
									{ return fVisible.size(); }
			const FileEntry*	FirstSelected() const;
			void				SelectAll();
			void				SelectNames(const BMessage& message,
									const char* field);
			void				StartRename();
			void				SelectAndRename(const char* name);
									// Also for an entry that hasn't shown
									// up yet, like a folder just created

			ColumnHeaderView*	Header() const { return fHeader; }
									// Add it above the view's scroll view;
									// it then belongs to the window
			float				ColumnLeft(int32 column) const;
			float				ColumnWidth(int32 column) const;
			BString				KindOf(const FileEntry* entry) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MakeFocus(bool focus);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			struct LoadJob;

			void				_Load();
			void				_CancelLoad();
			void				_FinishLoad(std::vector<FileEntry*>& entries);
			void				_HandleEntryChange(BMessage* message);
			void				_AddEntry(const entry_ref& ref, ino_t node);
			FileEntry*			_FindEntry(ino_t node) const;
			void				_ScheduleRebuild();
			void				_RebuildKeepingState();
			void				_ApplyPendingSelection();
			void				_Clear();
			void				_Rebuild();
			void				_Sort();
			void				_UpdateScrollBar();
			void				_HandleNodeMonitor(BMessage* message);
			void				_UpdateStats();
			void				_SelectionChanged();

			float				_RowHeight() const;
			float				_CellWidth() const;
			float				_CellHeight() const;
			int32				_Columns() const;
			float				_ContentHeight() const;
			BRect				_ItemFrame(int32 index) const;
			BRect				_IconFrame(int32 index) const;
			BRect				_LabelFrame(int32 index) const;
			int32				_IndexAt(BPoint where) const;
			void				_ScrollToIndex(int32 index);
			void				_InvalidateIndex(int32 index);

			void				_DrawItem(int32 index, BRect updateRect);
			void				_DrawGridLabel(const FileEntry* entry,
									BRect frame, rgb_color color);
			void				_DrawEmpty();
			BBitmap*			_Icon(FileEntry* entry, bool large);

			void				_DeselectAll();
			void				_SelectRange(int32 from, int32 to);
			void				_MoveFocus(int32 index, bool extend);
			void				_TypeAhead(const char* bytes);
			void				_ShowContextMenu(BPoint where, int32 index);
			void				_StartDrag(BPoint where);
			void				_UpdateRubberBand(BPoint where);
			void				_HandleDrop(BMessage* message,
									BPoint where);
			void				_FinishRename(bool commit);

private:
			entry_ref			fFolder;
			node_ref			fFolderNode;
			bool				fWatching;
			LoadJob*			fLoadJob;
				// Lists the folder in a thread of its own
			int32				fLoadGeneration;
			std::vector<BMessage> fQueuedChanges;
				// Entries created, removed or moved while loading
			bool				fRebuildPending;
			std::set<ino_t>		fStatChanged;
				// Entries whose size or dates changed, updated together

			std::vector<FileEntry*> fEntries;
			std::vector<FileEntry*> fVisible;

			view_mode			fMode;
			BString				fFilter;
			bool				fShowHidden;
			int32				fSortColumn;
			bool				fSortAscending;

			int32				fFocus;
			int32				fAnchor;
			int32				fHover;
			int32				fDropTarget;

			bool				fMouseDown;
			BPoint				fMouseDownPoint;
			int32				fMouseDownIndex;
			bool				fDragStarted;
			bool				fRubberBanding;
			BRect				fRubberBand;
			std::vector<bool>	fRubberBandBase;

			BString				fTypeAhead;
			bigtime_t			fLastTypeAhead;

			BTextView*			fRenameView;
			int32				fRenameIndex;
			BString				fPendingSelection;
			bool				fPendingRename;

			ColumnHeaderView*	fHeader;
};


// The column titles above the list; clicking one sorts by it
class ColumnHeaderView : public BView {
public:
								ColumnHeaderView(FileView* fileView);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			FileView*			fFileView;
};


#endif	// FILE_VIEW_H
