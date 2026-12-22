/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "FileView.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Autolock.h>
#include <Directory.h>
#include <Locker.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <PopUpMenu.h>
#include <ScrollBar.h>
#include <TextView.h>
#include <Volume.h>
#include <Window.h>

#include <algorithm>
#include <ctype.h>
#include <map>
#include <math.h>
#include <new>
#include <string.h>

#include "FileOperations.h"
#include "Messages.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileView"


static const uint32 kMsgLoaded = 'lodd';
static const uint32 kMsgRebuild = 'rbld';
static const uint32 kMsgStatChanged = 'stch';
static const uint32 kMsgRenameDone = 'rndn';

// Every file being written reports each change: show them at most this often
static const bigtime_t kStatUpdateDelay = 250000;
// Entries come and go in bursts: sort and redraw for them this often
static const bigtime_t kRebuildDelay = 100000;

// The folder's entries and, for its children, their sizes and dates
static const uint32 kWatchFlags = B_WATCH_DIRECTORY | B_WATCH_NAME
	| B_WATCH_CHILDREN | B_WATCH_STAT | B_WATCH_INTERIM_STAT;
static const bigtime_t kTypeAheadTimeout = 1000000;
static const char* kDirectoryType = "application/x-vnd.Be-directory";


static rgb_color
mix_color(rgb_color a, rgb_color b, float amount)
{
	rgb_color color;
	color.red = (uint8)(a.red + (b.red - a.red) * amount);
	color.green = (uint8)(a.green + (b.green - a.green) * amount);
	color.blue = (uint8)(a.blue + (b.blue - a.blue) * amount);
	color.alpha = 255;
	return color;
}


// Compares names the way people read them: "File 9" before "File 10"
static int
natural_compare(const char* a, const char* b)
{
	while (*a != '\0' && *b != '\0') {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			while (*a == '0')
				a++;
			while (*b == '0')
				b++;
			const char* digitsA = a;
			const char* digitsB = b;
			while (isdigit((unsigned char)*a))
				a++;
			while (isdigit((unsigned char)*b))
				b++;
			ptrdiff_t lengthA = a - digitsA;
			ptrdiff_t lengthB = b - digitsB;
			if (lengthA != lengthB)
				return lengthA < lengthB ? -1 : 1;
			int result = strncmp(digitsA, digitsB, lengthA);
			if (result != 0)
				return result;
			continue;
		}
		int charA = tolower((unsigned char)*a);
		int charB = tolower((unsigned char)*b);
		if (charA != charB)
			return charA < charB ? -1 : 1;
		a++;
		b++;
	}
	if (*a == *b)
		return 0;
	return *a == '\0' ? -1 : 1;
}


// #pragma mark - RenameTextView


class RenameTextView : public BTextView {
public:
	RenameTextView(BHandler* target)
		:
		BTextView("rename"),
		fTarget(target),
		fDone(false)
	{
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (bytes[0] == B_ENTER) {
			_Done(true);
			return;
		}
		if (bytes[0] == B_ESCAPE) {
			_Done(false);
			return;
		}
		if (bytes[0] == B_TAB)
			return;
		BTextView::KeyDown(bytes, numBytes);
	}

	virtual void MakeFocus(bool focus)
	{
		BTextView::MakeFocus(focus);
		if (!focus)
			_Done(true);
	}

private:
	void _Done(bool commit)
	{
		if (fDone)
			return;
		fDone = true;
		BMessage message(kMsgRenameDone);
		message.AddBool("commit", commit);
		message.AddPointer("view", this);
		BMessenger(fTarget).SendMessage(&message);
	}

	BHandler*	fTarget;
	bool		fDone;
};


// #pragma mark - FileEntry


FileEntry::FileEntry()
	:
	node(0),
	size(0),
	modified(0),
	isDirectory(false),
	isFile(false),
	typeGuessed(false),
	typeResolved(false),
	hidden(false),
	removed(false),
	selected(false),
	smallIcon(NULL),
	largeIcon(NULL)
{
}


FileEntry::~FileEntry()
{
	delete smallIcon;
	delete largeIcon;
}


// Reads an entry's details; the type only if it's stored, see resolve_type()
static FileEntry*
make_entry(const entry_ref& ref, bool isVolumeRoot)
{
	FileEntry* entry = new(std::nothrow) FileEntry;
	if (entry == NULL)
		return NULL;
	entry->ref = ref;
	entry->name = ref.name;

	// A link shows its target's size and dates, or its own if broken
	struct stat st = {};
	BEntry(&ref, false).GetStat(&st);
	entry->node = st.st_ino;
	if (S_ISLNK(st.st_mode)) {
		struct stat target;
		if (BEntry(&ref, true).GetStat(&target) == B_OK)
			st = target;
	}
	entry->isDirectory = S_ISDIR(st.st_mode);
	entry->isFile = S_ISREG(st.st_mode);
	entry->size = st.st_size;
	entry->modified = st.st_mtime;

	BNode node(&ref);
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH];
	if (info.InitCheck() == B_OK && info.GetType(type) == B_OK)
		entry->type = type;
	if (entry->type.Length() == 0 && entry->isDirectory)
		entry->type = kDirectoryType;
	entry->typeResolved = entry->type.Length() > 0;

	entry->hidden = isVolumeRoot && entry->isDirectory && Utils::IsTrash(ref);
	return entry;
}


// Files copied from other systems often have no type: guess it from the
// name or contents. Only for files: opening a pipe could block.
static void
resolve_type(const FileEntry* entry)
{
	if (entry->typeResolved)
		return;
	entry->typeResolved = true;
	if (!entry->isFile)
		return;
	BMimeType mimeType;
	if (BMimeType::GuessMimeType(&entry->ref, &mimeType) == B_OK) {
		entry->type = mimeType.Type();
		entry->typeGuessed = true;
	}
}


struct FileView::LoadJob {
	entry_ref				folder;
	bool					isVolumeRoot;
	std::vector<FileEntry*>	entries;
	int32					cancel;
	BMessenger				target;
	int32					generation;
	thread_id				thread;

	LoadJob()
		:
		isVolumeRoot(false),
		cancel(0),
		generation(0),
		thread(-1)
	{
	}

	~LoadJob()
	{
		for (size_t i = 0; i < entries.size(); i++)
			delete entries[i];
	}

	void Run()
	{
		BDirectory directory(&folder);
		entry_ref ref;
		while (atomic_get(&cancel) == 0 && directory.GetNextRef(&ref) == B_OK) {
			FileEntry* entry = make_entry(ref, isVolumeRoot);
			if (entry == NULL)
				break;
			entries.push_back(entry);
		}
	}

	static status_t Thread(void* data)
	{
		LoadJob* job = (LoadJob*)data;
		job->Run();
		BMessage done(kMsgLoaded);
		done.AddInt32("generation", job->generation);
		Utils::SendUnlessStopped(job->target, &done, &job->cancel);
		return B_OK;
	}
};


// #pragma mark - FileView


FileView::FileView()
	:
	BView("files", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fWatching(false),
	fLoadJob(NULL),
	fLoadGeneration(0),
	fRebuildPending(false),
	fMode(VIEW_GRID),
	fShowHidden(false),
	fSortColumn(SORT_NAME),
	fSortAscending(true),
	fFocus(-1),
	fAnchor(-1),
	fHover(-1),
	fDropTarget(-1),
	fMouseDown(false),
	fMouseDownIndex(-1),
	fDragStarted(false),
	fRubberBanding(false),
	fLastTypeAhead(0),
	fRenameView(NULL),
	fRenameIndex(-1),
	fPendingRename(false)
{
	SetViewUIColor(B_LIST_BACKGROUND_COLOR);
	SetLowUIColor(B_LIST_BACKGROUND_COLOR);
	fHeader = new ColumnHeaderView(this);
}


FileView::~FileView()
{
	// The header belongs to the view hierarchy the window adds it to
	_CancelLoad();
	_Clear();
}


status_t
FileView::SetFolder(const entry_ref& folder)
{
	BEntry entry(&folder, true);
	if (!entry.IsDirectory())
		return B_NOT_A_DIRECTORY;

	entry_ref resolved;
	status_t status = entry.GetRef(&resolved);
	if (status != B_OK)
		return status;

	_FinishRename(false);
	// _Load() keeps the selection by name, which only a reload should do
	_DeselectAll();
	fFocus = fAnchor = -1;
	fFolder = resolved;
	entry.GetNodeRef(&fFolderNode);
	fFilter = "";
	fPendingSelection = "";
	fPendingRename = false;

	if (fWatching)
		stop_watching(this);
	fWatching = Looper() != NULL
		&& watch_node(&fFolderNode, kWatchFlags, this) == B_OK;

	// Show the new folder empty until it's listed
	_CancelLoad();
	_Clear();
	_UpdateScrollBar();
	Invalidate();
	_Load();
	ScrollTo(0, 0);
	return B_OK;
}


void
FileView::Reload()
{
	_Load();
}


void
FileView::SetMode(view_mode mode)
{
	if (mode == fMode)
		return;
	_FinishRename(false);
	fMode = mode;
	_UpdateScrollBar();
	_ScrollToIndex(fFocus);
	Invalidate();
}


void
FileView::SetFilter(const char* filter)
{
	if (fFilter == filter)
		return;
	fFilter = filter;
	_Rebuild();
	ScrollTo(0, 0);
}


void
FileView::SetShowHidden(bool show)
{
	if (show == fShowHidden)
		return;
	fShowHidden = show;
	_Rebuild();
}


void
FileView::SetSort(int32 column, bool ascending)
{
	if (column < 0 || column >= SORT_COLUMN_COUNT)
		return;
	fSortColumn = column;
	fSortAscending = ascending;
	_Rebuild();
	fHeader->Invalidate();
}


void
FileView::GetSelectedRefs(BMessage& refs) const
{
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->selected)
			refs.AddRef("refs", &fVisible[i]->ref);
	}
}


int32
FileView::CountSelected() const
{
	int32 count = 0;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->selected)
			count++;
	}
	return count;
}


off_t
FileView::SelectedSize() const
{
	off_t size = 0;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->selected && !fVisible[i]->isDirectory)
			size += fVisible[i]->size;
	}
	return size;
}


const FileEntry*
FileView::FirstSelected() const
{
	if (fFocus >= 0 && fFocus < (int32)fVisible.size()
		&& fVisible[fFocus]->selected)
		return fVisible[fFocus];
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->selected)
			return fVisible[i];
	}
	return NULL;
}


void
FileView::SelectAll()
{
	for (size_t i = 0; i < fVisible.size(); i++)
		fVisible[i]->selected = true;
	Invalidate();
	_SelectionChanged();
}


void
FileView::SelectNames(const BMessage& message, const char* field)
{
	// Entries renamed in place may still be left out of the list
	if (fRebuildPending)
		_RebuildKeepingState();

	const char* name;
	bool first = true;
	for (int32 i = 0; message.FindString(field, i, &name) == B_OK; i++) {
		bool found = false;
		for (size_t j = 0; j < fVisible.size(); j++) {
			if (fVisible[j]->name == name) {
				if (first) {
					_DeselectAll();
					fFocus = fAnchor = j;
					first = false;
				}
				fVisible[j]->selected = true;
				found = true;
				break;
			}
		}
		// It may not have shown up yet: select it once it does
		if (!found && i == 0) {
			fPendingSelection = name;
			fPendingRename = false;
		}
	}
	if (!first) {
		_ScrollToIndex(fFocus);
		Invalidate();
		_SelectionChanged();
	}
}


void
FileView::SelectAndRename(const char* name)
{
	if (fRebuildPending)
		_RebuildKeepingState();
	fPendingSelection = name;
	fPendingRename = true;
	_ApplyPendingSelection();
}


void
FileView::StartRename()
{
	const FileEntry* entry = FirstSelected();
	if (entry == NULL || Window() == NULL)
		return;

	int32 index = -1;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i] == entry)
			index = i;
	}
	_FinishRename(false);
	_ScrollToIndex(index);

	BRect frame = _LabelFrame(index);
	if (fMode == VIEW_GRID) {
		font_height height;
		GetFontHeight(&height);
		frame.bottom = frame.top + ceilf(height.ascent + height.descent) + 4;
		frame.InsetBy(-4 * Utils::Scale(), 0);
	} else {
		frame.right = std::min(frame.right,
			ColumnLeft(SORT_MODIFIED) - 4);
		frame.InsetBy(0, 1);
	}

	RenameTextView* view = new RenameTextView(this);
	view->MoveTo(frame.LeftTop());
	view->ResizeTo(frame.Width(), frame.Height());
	view->SetText(entry->name.String());
	view->SetWordWrap(false);
	view->SetAlignment(fMode == VIEW_GRID ? B_ALIGN_CENTER : B_ALIGN_LEFT);
	view->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	view->SetInsets(2, 1, 2, 1);
	view->SetMaxBytes(B_FILE_NAME_LENGTH - 1);
	AddChild(view);

	// Select the name without its extension, as people mostly change that
	int32 end = entry->name.Length();
	int32 dot = entry->name.FindLast('.');
	if (!entry->isDirectory && dot > 0)
		end = dot;
	view->Select(0, end);
	view->MakeFocus(true);

	fRenameView = view;
	fRenameIndex = index;
}


float
FileView::ColumnWidth(int32 column) const
{
	float scale = Utils::Scale();
	switch (column) {
		case SORT_MODIFIED:
			return 150 * scale;
		case SORT_SIZE:
			return 90 * scale;
		case SORT_KIND:
			return 150 * scale;
		case SORT_NAME:
		default:
		{
			float rest = Bounds().Width() - ColumnWidth(SORT_MODIFIED)
				- ColumnWidth(SORT_SIZE) - ColumnWidth(SORT_KIND);
			return std::max(rest, 160 * scale);
		}
	}
}


float
FileView::ColumnLeft(int32 column) const
{
	float left = 0;
	for (int32 i = 0; i < column; i++)
		left += ColumnWidth(i);
	return left;
}


BString
FileView::KindOf(const FileEntry* entry) const
{
	resolve_type(entry);
	if (entry->isDirectory && entry->type == kDirectoryType)
		return B_TRANSLATE("Folder");

	// Shared by every window, each with a thread of its own
	static BLocker sKindsLock("kinds");
	static std::map<BString, BString> sKinds;
	BAutolock _(sKindsLock);
	std::map<BString, BString>::iterator found = sKinds.find(entry->type);
	if (found != sKinds.end())
		return found->second;

	BString kind;
	char description[B_MIME_TYPE_LENGTH];
	BMimeType mimeType(entry->type.String());
	if (mimeType.GetShortDescription(description) == B_OK
		&& description[0] != '\0')
		kind = description;
	else if (entry->type.Length() > 0)
		kind = entry->type;
	else
		kind = B_TRANSLATE("Unknown");
	sKinds[entry->type] = kind;
	return kind;
}


void
FileView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (!fWatching && fFolderNode.node != 0) {
		fWatching = watch_node(&fFolderNode, kWatchFlags, this) == B_OK;
	}
	_UpdateScrollBar();
}


void
FileView::DetachedFromWindow()
{
	if (fWatching) {
		stop_watching(this);
		fWatching = false;
	}
	_CancelLoad();
	BView::DetachedFromWindow();
}


void
FileView::Draw(BRect updateRect)
{
	if (fVisible.empty()) {
		if (fLoadJob == NULL)
			_DrawEmpty();
		return;
	}

	for (size_t i = 0; i < fVisible.size(); i++) {
		if (_ItemFrame(i).Intersects(updateRect))
			_DrawItem(i, updateRect);
	}

	if (fRubberBanding && fRubberBand.IsValid()) {
		rgb_color selection = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(selection.red, selection.green, selection.blue, 50);
		FillRect(fRubberBand);
		SetHighColor(selection.red, selection.green, selection.blue, 200);
		StrokeRect(fRubberBand);
		SetDrawingMode(B_OP_COPY);
	}
}


void
FileView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_UpdateScrollBar();
	Invalidate();
	fHeader->Invalidate();
}


void
FileView::MouseDown(BPoint where)
{
	if (!IsFocus())
		MakeFocus(true);

	BMessage* message = Window()->CurrentMessage();
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	int32 clicks = 1;
	message->FindInt32("buttons", &buttons);
	message->FindInt32("clicks", &clicks);
	uint32 mods = modifiers();

	int32 index = _IndexAt(where);

	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		if (index >= 0 && !fVisible[index]->selected) {
			_DeselectAll();
			fVisible[index]->selected = true;
			fFocus = fAnchor = index;
			Invalidate();
			_SelectionChanged();
		} else if (index < 0 && CountSelected() > 0) {
			_DeselectAll();
			Invalidate();
			_SelectionChanged();
		}
		_ShowContextMenu(ConvertToScreen(where), index);
		return;
	}

	if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0) {
		if (index >= 0 && fVisible[index]->isDirectory) {
			BMessage open(MSG_GO_TO);
			open.AddRef("refs", &fVisible[index]->ref);
			open.AddBool("tab", true);
			Window()->PostMessage(&open);
		}
		return;
	}

	if (index >= 0) {
		FileEntry* entry = fVisible[index];
		if ((mods & B_SHIFT_KEY) != 0 && fAnchor >= 0) {
			if ((mods & B_COMMAND_KEY) == 0)
				_DeselectAll();
			_SelectRange(fAnchor, index);
			fFocus = index;
		} else if ((mods & B_COMMAND_KEY) != 0) {
			entry->selected = !entry->selected;
			fFocus = fAnchor = index;
		} else if (!entry->selected) {
			_DeselectAll();
			entry->selected = true;
			fFocus = fAnchor = index;
		} else
			fFocus = index;

		Invalidate();
		_SelectionChanged();

		if (clicks == 2 && entry->selected
			&& (mods & (B_SHIFT_KEY | B_COMMAND_KEY)) == 0) {
			BMessage open(MSG_OPEN_SELECTION);
			Window()->PostMessage(&open);
			return;
		}
	} else {
		if ((mods & (B_SHIFT_KEY | B_COMMAND_KEY)) == 0 && CountSelected() > 0) {
			_DeselectAll();
			Invalidate();
			_SelectionChanged();
		}
		fRubberBanding = true;
		fRubberBand = BRect();
		fRubberBandBase.resize(fVisible.size());
		for (size_t i = 0; i < fVisible.size(); i++)
			fRubberBandBase[i] = fVisible[i]->selected;
	}

	fMouseDown = true;
	fMouseDownPoint = where;
	fMouseDownIndex = index;
	fDragStarted = false;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
FileView::MouseUp(BPoint where)
{
	if (fMouseDown && !fDragStarted && !fRubberBanding
		&& fMouseDownIndex >= 0 && fMouseDownIndex == _IndexAt(where)
		&& (modifiers() & (B_SHIFT_KEY | B_COMMAND_KEY)) == 0
		&& CountSelected() > 1) {
		// A click on one of several selected items selects just it
		_DeselectAll();
		fVisible[fMouseDownIndex]->selected = true;
		fFocus = fAnchor = fMouseDownIndex;
		Invalidate();
		_SelectionChanged();
	}

	if (fRubberBanding) {
		fRubberBanding = false;
		Invalidate(fRubberBand.InsetByCopy(-2, -2));
		fRubberBand = BRect();
	}
	fMouseDown = false;
	fMouseDownIndex = -1;
}


void
FileView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (dragMessage != NULL) {
		int32 target = -1;
		if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW
			&& dragMessage->HasRef("refs")) {
			int32 index = _IndexAt(where);
			if (index >= 0 && fVisible[index]->isDirectory
				&& !fVisible[index]->selected)
				target = index;
		}
		if (target != fDropTarget) {
			_InvalidateIndex(fDropTarget);
			fDropTarget = target;
			_InvalidateIndex(fDropTarget);
		}
		return;
	}

	if (fMouseDown) {
		if (fRubberBanding) {
			_UpdateRubberBand(where);
			return;
		}
		if (!fDragStarted && fMouseDownIndex >= 0
			&& (fabs(where.x - fMouseDownPoint.x) > 4
				|| fabs(where.y - fMouseDownPoint.y) > 4)) {
			fDragStarted = true;
			_StartDrag(fMouseDownPoint);
		}
		return;
	}

	int32 hover = -1;
	if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW)
		hover = _IndexAt(where);
	if (hover != fHover) {
		_InvalidateIndex(fHover);
		fHover = hover;
		_InvalidateIndex(fHover);
	}
}


void
FileView::KeyDown(const char* bytes, int32 numBytes)
{
	uint32 mods = modifiers();
	bool extend = (mods & B_SHIFT_KEY) != 0;
	int32 columns = fMode == VIEW_GRID ? _Columns() : 1;
	int32 page = std::max((int32)1,
		(int32)(Bounds().Height() / (fMode == VIEW_GRID
			? _CellHeight() : _RowHeight())) * columns);
	int32 focus = fFocus;

	switch (bytes[0]) {
		case B_ENTER:
			Window()->PostMessage(MSG_OPEN_SELECTION);
			return;
		case B_DELETE:
			Window()->PostMessage(MSG_MOVE_TO_TRASH);
			return;
		case B_BACKSPACE:
			if (fTypeAhead.Length() > 0
				&& system_time() - fLastTypeAhead < kTypeAheadTimeout) {
				fTypeAhead.Truncate(fTypeAhead.Length() - 1);
				return;
			}
			Window()->PostMessage(MSG_GO_BACK);
			return;
		case B_ESCAPE:
			if (CountSelected() > 0) {
				_DeselectAll();
				Invalidate();
				_SelectionChanged();
			}
			return;
		case B_UP_ARROW:
			if ((mods & B_COMMAND_KEY) != 0) {
				Window()->PostMessage(MSG_GO_PARENT);
				return;
			}
			_MoveFocus(focus < 0 ? 0 : focus - columns, extend);
			return;
		case B_DOWN_ARROW:
			if ((mods & B_COMMAND_KEY) != 0) {
				Window()->PostMessage(MSG_OPEN_SELECTION);
				return;
			}
			_MoveFocus(focus < 0 ? 0 : focus + columns, extend);
			return;
		case B_LEFT_ARROW:
			if (fMode == VIEW_GRID)
				_MoveFocus(focus < 0 ? 0 : focus - 1, extend);
			return;
		case B_RIGHT_ARROW:
			if (fMode == VIEW_GRID)
				_MoveFocus(focus < 0 ? 0 : focus + 1, extend);
			return;
		case B_HOME:
			_MoveFocus(0, extend);
			return;
		case B_END:
			_MoveFocus(fVisible.size() - 1, extend);
			return;
		case B_PAGE_UP:
			_MoveFocus(focus < 0 ? 0 : focus - page, extend);
			return;
		case B_PAGE_DOWN:
			_MoveFocus(focus < 0 ? 0 : focus + page, extend);
			return;
		case B_FUNCTION_KEY:
		{
			int32 key = 0;
			Window()->CurrentMessage()->FindInt32("key", &key);
			if (key == B_F2_KEY) {
				StartRename();
				return;
			}
			break;
		}
		default:
			if ((mods & (B_COMMAND_KEY | B_CONTROL_KEY)) == 0
				&& (uint8)bytes[0] >= ' ') {
				_TypeAhead(bytes);
				return;
			}
			break;
	}
	BView::KeyDown(bytes, numBytes);
}


void
FileView::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	Invalidate();
}


void
FileView::WindowActivated(bool active)
{
	BView::WindowActivated(active);
	Invalidate();
}


BSize
FileView::MinSize()
{
	// BView would make the current size the minimum, and the window could
	// never get smaller again
	return BSize(150 * Utils::Scale(), 100 * Utils::Scale());
}


BSize
FileView::PreferredSize()
{
	return BSize(500 * Utils::Scale(), 360 * Utils::Scale());
}


void
FileView::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && message->HasRef("refs")) {
		_HandleDrop(message, message->DropPoint());
		return;
	}

	switch (message->what) {
		case B_NODE_MONITOR:
			_HandleNodeMonitor(message);
			break;

		case kMsgLoaded:
		{
			int32 generation;
			if (fLoadJob == NULL
				|| message->FindInt32("generation", &generation) != B_OK
				|| generation != fLoadJob->generation)
				break;
			status_t result;
			wait_for_thread(fLoadJob->thread, &result);
			std::vector<FileEntry*> entries;
			entries.swap(fLoadJob->entries);
			delete fLoadJob;
			fLoadJob = NULL;
			_FinishLoad(entries);
			break;
		}

		case kMsgRebuild:
			fRebuildPending = false;
			_RebuildKeepingState();
			if (Window() != NULL)
				Window()->PostMessage(MSG_FOLDER_CHANGED);
			break;

		case kMsgStatChanged:
			_UpdateStats();
			break;

		// Command-X, C, V and A go to the focus view
		case B_CUT:
			Window()->PostMessage(MSG_CUT);
			break;
		case B_COPY:
			Window()->PostMessage(MSG_COPY);
			break;
		case B_PASTE:
			Window()->PostMessage(MSG_PASTE);
			break;
		case B_SELECT_ALL:
			SelectAll();
			break;

		case kMsgRenameDone:
		{
			void* view = NULL;
			message->FindPointer("view", &view);
			if (view != NULL && view == fRenameView)
				_FinishRename(message->GetBool("commit", false));
			break;
		}

		default:
			BView::MessageReceived(message);
	}
}


// #pragma mark - private


void
FileView::_Load()
{
	_CancelLoad();
	fQueuedChanges.clear();

	LoadJob* job = new(std::nothrow) LoadJob;
	if (job == NULL)
		return;
	job->folder = fFolder;
	// Like Tracker, hide the trash folder at a volume's root
	job->isVolumeRoot = Utils::IsVolumeRoot(fFolderNode);
	job->generation = ++fLoadGeneration;

	if (Looper() == NULL) {
		// Not shown yet: nothing to keep responsive
		job->Run();
		std::vector<FileEntry*> entries;
		entries.swap(job->entries);
		delete job;
		_FinishLoad(entries);
		return;
	}

	job->target = BMessenger(this);
	job->thread = spawn_thread(LoadJob::Thread, "list folder",
		B_NORMAL_PRIORITY, job);
	if (job->thread < 0 || resume_thread(job->thread) != B_OK) {
		delete job;
		return;
	}
	fLoadJob = job;
}


void
FileView::_CancelLoad()
{
	if (fLoadJob == NULL)
		return;
	atomic_set(&fLoadJob->cancel, 1);
	status_t result;
	wait_for_thread(fLoadJob->thread, &result);
	delete fLoadJob;
	fLoadJob = NULL;
}


void
FileView::_FinishLoad(std::vector<FileEntry*>& entries)
{
	// Keep the selection by name across the reload
	BMessage selected;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->selected)
			selected.AddString("name", fVisible[i]->name);
	}
	BString focusName;
	if (fFocus >= 0 && fFocus < (int32)fVisible.size())
		focusName = fVisible[fFocus]->name;
	BString renameName;
	if (fRenameView != NULL && fRenameIndex >= 0
		&& fRenameIndex < (int32)fVisible.size())
		renameName = fVisible[fRenameIndex]->name;

	_Clear();
	fEntries.swap(entries);

	// What changed while listing may or may not be in the list
	for (size_t i = 0; i < fQueuedChanges.size(); i++)
		_HandleEntryChange(&fQueuedChanges[i]);
	fQueuedChanges.clear();

	_Rebuild();

	for (size_t i = 0; i < fVisible.size(); i++) {
		const char* name;
		for (int32 j = 0; selected.FindString("name", j, &name) == B_OK;
				j++) {
			if (fVisible[i]->name == name) {
				fVisible[i]->selected = true;
				break;
			}
		}
		if (fVisible[i]->name == focusName)
			fFocus = fAnchor = i;
	}

	if (fRenameView != NULL) {
		// Keep renaming the same entry, wherever it is now
		fRenameIndex = -1;
		for (size_t i = 0; i < fVisible.size(); i++) {
			if (fVisible[i]->name == renameName)
				fRenameIndex = i;
		}
		if (fRenameIndex < 0)
			_FinishRename(false);
		else
			fRenameView->MoveTo(fMode == VIEW_GRID
				? _LabelFrame(fRenameIndex).LeftTop()
					- BPoint(4 * Utils::Scale(), 0)
				: _LabelFrame(fRenameIndex).LeftTop() + BPoint(0, 1));
	}

	_ApplyPendingSelection();

	Invalidate();
	_SelectionChanged();
	if (Window() != NULL)
		Window()->PostMessage(MSG_FOLDER_LOADED);
}


void
FileView::_ApplyPendingSelection()
{
	if (fPendingSelection.Length() == 0)
		return;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->name == fPendingSelection) {
			_DeselectAll();
			fVisible[i]->selected = true;
			fFocus = fAnchor = i;
			fPendingSelection = "";
			_ScrollToIndex(i);
			Invalidate();
			_SelectionChanged();
			if (fPendingRename) {
				fPendingRename = false;
				StartRename();
			}
			break;
		}
	}
}


// Updates the list for one entry created, removed or moved, instead of
// listing the whole folder again
void
FileView::_HandleEntryChange(BMessage* message)
{
	int32 opcode;
	dev_t device;
	ino_t node;
	if (message->FindInt32("opcode", &opcode) != B_OK
		|| message->FindInt32("device", &device) != B_OK
		|| message->FindInt64("node", &node) != B_OK
		|| device != fFolderNode.device)
		return;

	const char* name;
	switch (opcode) {
		case B_ENTRY_CREATED:
		{
			ino_t directory;
			if (message->FindInt64("directory", &directory) == B_OK
				&& directory == fFolderNode.node
				&& message->FindString("name", &name) == B_OK)
				_AddEntry(entry_ref(device, directory, name), node);
			break;
		}

		case B_ENTRY_REMOVED:
		{
			ino_t directory;
			FileEntry* entry = _FindEntry(node);
			if (entry != NULL
				&& message->FindInt64("directory", &directory) == B_OK
				&& directory == fFolderNode.node) {
				entry->removed = true;
				_ScheduleRebuild();
			}
			break;
		}

		case B_ENTRY_MOVED:
		{
			ino_t from;
			ino_t to;
			if (message->FindInt64("from directory", &from) != B_OK
				|| message->FindInt64("to directory", &to) != B_OK
				|| message->FindString("name", &name) != B_OK)
				break;
			FileEntry* entry = _FindEntry(node);
			if (from == fFolderNode.node && to == fFolderNode.node) {
				// Renamed
				if (entry == NULL) {
					_AddEntry(entry_ref(device, to, name), node);
					break;
				}
				entry->name = name;
				entry->ref.set_name(name);
				if (entry->typeGuessed) {
					// Guessed from the old name, perhaps
					entry->type = "";
					entry->typeGuessed = false;
					entry->typeResolved = false;
				}
				delete entry->smallIcon;
				entry->smallIcon = NULL;
				delete entry->largeIcon;
				entry->largeIcon = NULL;
				_ScheduleRebuild();
			} else if (from == fFolderNode.node) {
				if (entry != NULL) {
					entry->removed = true;
					_ScheduleRebuild();
				}
			} else if (to == fFolderNode.node)
				_AddEntry(entry_ref(device, to, name), node);
			break;
		}
	}
}


void
FileView::_AddEntry(const entry_ref& ref, ino_t node)
{
	if (_FindEntry(node) != NULL)
		return;
	FileEntry* entry = make_entry(ref, Utils::IsVolumeRoot(fFolderNode));
	if (entry == NULL)
		return;
	if (entry->node != node) {
		// Gone again, or replaced, already
		delete entry;
		return;
	}
	fEntries.push_back(entry);
	_ScheduleRebuild();
}


FileEntry*
FileView::_FindEntry(ino_t node) const
{
	for (size_t i = 0; i < fEntries.size(); i++) {
		if (fEntries[i]->node == node && !fEntries[i]->removed)
			return fEntries[i];
	}
	return NULL;
}


void
FileView::_ScheduleRebuild()
{
	if (fRebuildPending || Looper() == NULL)
		return;
	fRebuildPending = true;
	BMessage rebuild(kMsgRebuild);
	BMessageRunner::StartSending(BMessenger(this), &rebuild, kRebuildDelay,
		1);
}


void
FileView::_RebuildKeepingState()
{
	FileEntry* renaming = NULL;
	if (fRenameView != NULL && fRenameIndex >= 0
		&& fRenameIndex < (int32)fVisible.size())
		renaming = fVisible[fRenameIndex];
	FileEntry* pressed = NULL;
	if (fMouseDownIndex >= 0 && fMouseDownIndex < (int32)fVisible.size())
		pressed = fVisible[fMouseDownIndex];

	_Rebuild();

	// Indexes into the list follow their entries to where they are now
	fMouseDownIndex = -1;
	for (size_t i = 0; pressed != NULL && i < fVisible.size(); i++) {
		if (fVisible[i] == pressed)
			fMouseDownIndex = i;
	}
	fRubberBandBase.resize(fVisible.size());

	if (fRenameView != NULL) {
		fRenameIndex = -1;
		for (size_t i = 0; i < fVisible.size(); i++) {
			if (fVisible[i] == renaming)
				fRenameIndex = i;
		}
		if (fRenameIndex < 0)
			_FinishRename(false);
		else
			fRenameView->MoveTo(fMode == VIEW_GRID
				? _LabelFrame(fRenameIndex).LeftTop()
					- BPoint(4 * Utils::Scale(), 0)
				: _LabelFrame(fRenameIndex).LeftTop() + BPoint(0, 1));
	}
	_ApplyPendingSelection();
}


void
FileView::_Clear()
{
	for (size_t i = 0; i < fEntries.size(); i++)
		delete fEntries[i];
	fEntries.clear();
	fVisible.clear();
	fFocus = fAnchor = fHover = fDropTarget = -1;
	fMouseDownIndex = -1;
}


void
FileView::_Rebuild()
{
	FileEntry* focused = NULL;
	if (fFocus >= 0 && fFocus < (int32)fVisible.size())
		focused = fVisible[fFocus];

	fVisible.clear();
	size_t kept = 0;
	for (size_t i = 0; i < fEntries.size(); i++) {
		FileEntry* entry = fEntries[i];
		if (entry->removed) {
			delete entry;
			continue;
		}
		fEntries[kept++] = entry;
		bool visible = (fShowHidden
				|| (entry->name.ByteAt(0) != '.' && !entry->hidden))
			&& (fFilter.Length() == 0 || entry->name.IFindFirst(fFilter) >= 0);
		if (visible)
			fVisible.push_back(entry);
		else
			entry->selected = false;
	}
	fEntries.resize(kept);
	_Sort();

	fFocus = fAnchor = fHover = fDropTarget = -1;
	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i] == focused)
			fFocus = fAnchor = i;
	}
	_UpdateScrollBar();
	Invalidate();
	_SelectionChanged();
}


void
FileView::_Sort()
{
	const int32 column = fSortColumn;
	const bool ascending = fSortAscending;
	const FileView* view = this;

	if (column == SORT_KIND) {
		// Sorting by kind needs every type
		for (size_t i = 0; i < fVisible.size(); i++)
			resolve_type(fVisible[i]);
	}

	std::stable_sort(fVisible.begin(), fVisible.end(),
		[column, ascending, view](const FileEntry* a, const FileEntry* b) {
			// Folders always come first
			if (a->isDirectory != b->isDirectory)
				return a->isDirectory;

			int result = 0;
			switch (column) {
				case SORT_MODIFIED:
					result = a->modified < b->modified ? -1
						: a->modified > b->modified ? 1 : 0;
					break;
				case SORT_SIZE:
					if (!a->isDirectory) {
						result = a->size < b->size ? -1
							: a->size > b->size ? 1 : 0;
					}
					break;
				case SORT_KIND:
					result = view->KindOf(a).ICompare(view->KindOf(b));
					break;
			}
			if (result == 0)
				result = natural_compare(a->name.String(), b->name.String());
			return ascending ? result < 0 : result > 0;
		});
}


void
FileView::_UpdateScrollBar()
{
	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar == NULL)
		return;

	float height = Bounds().Height();
	float content = _ContentHeight();
	float range = std::max(0.0f, content - height);
	bar->SetRange(0, range);
	bar->SetProportion(content > 0 ? std::min(1.0f, height / content) : 1.0f);
	float step = fMode == VIEW_GRID ? _CellHeight() / 2 : _RowHeight();
	bar->SetSteps(step, std::max(step, height - step));
}


void
FileView::_HandleNodeMonitor(BMessage* message)
{
	int32 opcode;
	if (message->FindInt32("opcode", &opcode) != B_OK)
		return;

	ino_t node;
	dev_t device;
	bool aboutFolder = message->FindInt64("node", &node) == B_OK
		&& message->FindInt32("device", &device) == B_OK
		&& node == fFolderNode.node && device == fFolderNode.device;

	if (aboutFolder && opcode == B_ENTRY_REMOVED) {
		Window()->PostMessage(MSG_FOLDER_GONE);
		return;
	}
	if (aboutFolder && opcode == B_ENTRY_MOVED) {
		// The folder itself was renamed or moved
		ino_t directory;
		const char* name;
		if (message->FindInt64("to directory", &directory) == B_OK
			&& message->FindString("name", &name) == B_OK) {
			fFolder.directory = directory;
			fFolder.set_name(name);
			Window()->PostMessage(MSG_FOLDER_LOADED);
		}
		return;
	}

	if (opcode == B_STAT_CHANGED && !aboutFolder
		&& device == fFolderNode.device) {
		// A file being written: show its new size and date soon
		bool first = fStatChanged.empty();
		fStatChanged.insert(node);
		if (first) {
			BMessage update(kMsgStatChanged);
			BMessageRunner::StartSending(BMessenger(this), &update,
				kStatUpdateDelay, 1);
		}
		return;
	}

	if (opcode == B_ENTRY_CREATED || opcode == B_ENTRY_REMOVED
		|| opcode == B_ENTRY_MOVED) {
		if (fLoadJob != NULL)
			fQueuedChanges.push_back(*message);
		else
			_HandleEntryChange(message);
	}
}


void
FileView::_UpdateStats()
{
	bool selectedChanged = false;
	bool changed = false;
	for (size_t i = 0; i < fEntries.size(); i++) {
		FileEntry* entry = fEntries[i];
		if (entry->removed
			|| fStatChanged.find(entry->node) == fStatChanged.end())
			continue;

		struct stat st;
		if (BEntry(&entry->ref, true).GetStat(&st) != B_OK
			|| (st.st_size == entry->size && st.st_mtime == entry->modified))
			continue;
		entry->size = st.st_size;
		entry->modified = st.st_mtime;
		changed = true;
		if (entry->selected)
			selectedChanged = true;
	}
	fStatChanged.clear();

	if (changed)
		Invalidate();
	if (selectedChanged)
		_SelectionChanged();
}


void
FileView::_SelectionChanged()
{
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}


float
FileView::_RowHeight() const
{
	font_height height;
	GetFontHeight(&height);
	return std::max(ceilf(height.ascent + height.descent + 8),
		ceilf(22 * Utils::Scale()));
}


float
FileView::_CellWidth() const
{
	float padding = 8 * Utils::Scale();
	float minimum = 104 * Utils::Scale();
	float available = Bounds().Width() - 2 * padding;
	int32 columns = std::max((int32)1, (int32)(available / minimum));
	return std::max(minimum, available / columns);
}


float
FileView::_CellHeight() const
{
	font_height height;
	GetFontHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	return ceilf(48 * Utils::Scale()) + 2 * line + 22 * Utils::Scale();
}


int32
FileView::_Columns() const
{
	float padding = 8 * Utils::Scale();
	return std::max((int32)1,
		(int32)((Bounds().Width() - 2 * padding) / _CellWidth() + 0.01f));
}


float
FileView::_ContentHeight() const
{
	if (fMode == VIEW_LIST)
		return fVisible.size() * _RowHeight();

	int32 columns = _Columns();
	int32 rows = (fVisible.size() + columns - 1) / columns;
	return rows * _CellHeight() + 16 * Utils::Scale();
}


BRect
FileView::_ItemFrame(int32 index) const
{
	if (index < 0 || index >= (int32)fVisible.size())
		return BRect();

	if (fMode == VIEW_LIST) {
		float height = _RowHeight();
		return BRect(0, index * height, Bounds().Width(),
			(index + 1) * height - 1);
	}

	int32 columns = _Columns();
	float padding = 8 * Utils::Scale();
	float width = _CellWidth();
	float height = _CellHeight();
	float left = padding + (index % columns) * width;
	float top = padding + (index / columns) * height;
	return BRect(left, top, left + width - 1, top + height - 1);
}


BRect
FileView::_IconFrame(int32 index) const
{
	BRect frame = _ItemFrame(index);
	float scale = Utils::Scale();
	if (fMode == VIEW_LIST) {
		float size = ceilf(16 * scale);
		float top = floorf(frame.top + (frame.Height() - size) / 2);
		return BRect(frame.left + 8 * scale, top,
			frame.left + 8 * scale + size - 1, top + size - 1);
	}

	float size = ceilf(48 * scale);
	float left = floorf(frame.left + (frame.Width() - size) / 2);
	float top = frame.top + 6 * scale;
	return BRect(left, top, left + size - 1, top + size - 1);
}


BRect
FileView::_LabelFrame(int32 index) const
{
	BRect frame = _ItemFrame(index);
	BRect icon = _IconFrame(index);
	float scale = Utils::Scale();
	if (fMode == VIEW_LIST) {
		return BRect(icon.right + 6 * scale, frame.top,
			ColumnLeft(SORT_MODIFIED) - 4 * scale, frame.bottom);
	}
	return BRect(frame.left + 4 * scale, icon.bottom + 4 * scale,
		frame.right - 4 * scale, frame.bottom - 4 * scale);
}


int32
FileView::_IndexAt(BPoint where) const
{
	if (fVisible.empty())
		return -1;

	if (fMode == VIEW_LIST) {
		int32 index = (int32)(where.y / _RowHeight());
		if (where.y < 0 || index >= (int32)fVisible.size())
			return -1;
		return index;
	}

	float padding = 8 * Utils::Scale();
	int32 columns = _Columns();
	int32 column = (int32)((where.x - padding) / _CellWidth());
	int32 row = (int32)((where.y - padding) / _CellHeight());
	if (where.x < padding || where.y < padding || column >= columns)
		return -1;
	int32 index = row * columns + column;
	if (index >= (int32)fVisible.size())
		return -1;

	// Only the icon and the label count, not the gaps around them
	BRect icon = _IconFrame(index).InsetByCopy(-4, -4);
	BRect label = _LabelFrame(index);
	if (icon.Contains(where) || label.Contains(where))
		return index;
	return -1;
}


void
FileView::_ScrollToIndex(int32 index)
{
	if (index < 0 || index >= (int32)fVisible.size())
		return;

	BRect frame = _ItemFrame(index);
	BRect bounds = Bounds();
	if (frame.top < bounds.top)
		ScrollTo(0, std::max(0.0f, frame.top - 8 * Utils::Scale()));
	else if (frame.bottom > bounds.bottom)
		ScrollTo(0, frame.bottom - bounds.Height() + 8 * Utils::Scale());
}


void
FileView::_InvalidateIndex(int32 index)
{
	if (index >= 0 && index < (int32)fVisible.size())
		Invalidate(_ItemFrame(index));
}


void
FileView::_DrawItem(int32 index, BRect updateRect)
{
	FileEntry* entry = fVisible[index];
	float scale = Utils::Scale();
	bool active = Window()->IsActive() && IsFocus();

	rgb_color background = ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color selection = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_LIST_ITEM_TEXT_COLOR);

	rgb_color fill = background;
	bool filled = false;
	if (entry->selected) {
		fill = active ? selection : mix_color(background, selection, 0.45f);
		if (active)
			text = ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR);
		filled = true;
	} else if (index == fDropTarget) {
		fill = mix_color(background, selection, 0.6f);
		filled = true;
	} else if (index == fHover) {
		fill = mix_color(background, selection, 0.12f);
		filled = true;
	}

	BRect frame = _ItemFrame(index);
	BRect icon = _IconFrame(index);
	BRect label = _LabelFrame(index);
	float radius = 5 * scale;

	if (fMode == VIEW_LIST) {
		if (!filled && index % 2 == 1) {
			fill = tint_color(background, 1.03f);
			filled = true;
		}
		if (filled) {
			SetHighColor(fill);
			BRect row = frame.InsetByCopy(4 * scale, 1);
			if (entry->selected || index == fHover || index == fDropTarget)
				FillRoundRect(row, radius, radius);
			else
				FillRect(frame);
		}
	} else if (filled) {
		// A soft tile behind the icon, the name highlighted below it
		SetHighColor(entry->selected
			? mix_color(background, selection, active ? 0.3f : 0.2f) : fill);
		FillRoundRect(icon.InsetByCopy(-6 * scale, -4 * scale), radius,
			radius);
	}

	BBitmap* bitmap = _Icon(entry, fMode == VIEW_GRID);
	if (bitmap != NULL) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmapAsync(bitmap, bitmap->Bounds(), icon);
		SetDrawingMode(B_OP_COPY);
	}

	font_height height;
	GetFontHeight(&height);

	if (fMode == VIEW_GRID) {
		if (fRenameView != NULL && index == fRenameIndex)
			return;
		_DrawGridLabel(entry, label, entry->selected
			? (active ? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR) : text)
			: text);
		return;
	}

	float baseline = floorf(frame.top + (frame.Height() + height.ascent
		- height.descent) / 2);
	SetHighColor(text);
	SetLowColor(fill);

	if (fRenameView == NULL || index != fRenameIndex) {
		BString name(entry->name);
		TruncateString(&name, B_TRUNCATE_MIDDLE, label.Width());
		DrawString(name.String(), BPoint(label.left, baseline));
	}

	rgb_color dim = entry->selected && active ? text
		: mix_color(text, background, 0.4f);
	SetHighColor(dim);
	float padding = 8 * scale;

	BString modified = Utils::FormatDate(entry->modified);
	TruncateString(&modified, B_TRUNCATE_END,
		ColumnWidth(SORT_MODIFIED) - 2 * padding);
	DrawString(modified.String(),
		BPoint(ColumnLeft(SORT_MODIFIED) + padding, baseline));

	if (!entry->isDirectory) {
		BString size = Utils::FormatSize(entry->size);
		float right = ColumnLeft(SORT_SIZE) + ColumnWidth(SORT_SIZE) - padding;
		DrawString(size.String(), BPoint(right - StringWidth(size), baseline));
	}

	BString kind = KindOf(entry);
	TruncateString(&kind, B_TRUNCATE_END, ColumnWidth(SORT_KIND) - 2 * padding);
	DrawString(kind.String(), BPoint(ColumnLeft(SORT_KIND) + padding,
		baseline));
}


void
FileView::_DrawGridLabel(const FileEntry* entry, BRect frame, rgb_color color)
{
	font_height height;
	GetFontHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float width = frame.Width() - 4;

	// Up to two lines, broken after a space, dot, dash or underscore
	BString first(entry->name);
	BString second;
	if (StringWidth(first) > width) {
		int32 length = first.CountChars();
		int32 fit = 0;
		int32 breakAt = -1;
		for (int32 i = 1; i <= length; i++) {
			BString part;
			first.CopyCharsInto(part, 0, i);
			if (StringWidth(part) > width)
				break;
			fit = i;
			int32 lastByte = part.Length() - 1;
			char c = part.ByteAt(lastByte);
			if (c == ' ' || c == '.' || c == '-' || c == '_')
				breakAt = i;
		}
		if (breakAt > fit / 2)
			fit = breakAt;
		if (fit < 1)
			fit = 1;
		BString rest;
		first.CopyCharsInto(rest, fit, length - fit);
		first.TruncateChars(fit);
		second = rest;
		TruncateString(&second, B_TRUNCATE_MIDDLE, width);
	}

	float firstWidth = StringWidth(first);
	float secondWidth = second.Length() > 0 ? StringWidth(second) : 0;
	float center = (frame.left + frame.right) / 2;

	if (entry->selected) {
		float scale = Utils::Scale();
		bool active = Window()->IsActive() && IsFocus();
		rgb_color selection = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		SetHighColor(active ? selection
			: mix_color(ui_color(B_LIST_BACKGROUND_COLOR), selection, 0.45f));
		float wide = std::max(firstWidth, secondWidth);
		BRect back(center - wide / 2 - 4 * scale, frame.top,
			center + wide / 2 + 4 * scale,
			frame.top + line * (second.Length() > 0 ? 2 : 1) + 2);
		FillRoundRect(back, 4 * scale, 4 * scale);
		SetLowColor(HighColor());
	} else
		SetLowColor(ViewColor());

	SetHighColor(color);
	float baseline = frame.top + 1 + height.ascent;
	DrawString(first.String(), BPoint(floorf(center - firstWidth / 2),
		baseline));
	if (second.Length() > 0) {
		DrawString(second.String(), BPoint(floorf(center - secondWidth / 2),
			baseline + line));
	}
}


void
FileView::_DrawEmpty()
{
	BString text;
	if (fFilter.Length() > 0) {
		text.SetToFormat(B_TRANSLATE("No items match \"%s\""),
			fFilter.String());
	} else
		text = B_TRANSLATE("This folder is empty");

	rgb_color color = mix_color(ui_color(B_LIST_ITEM_TEXT_COLOR),
		ui_color(B_LIST_BACKGROUND_COLOR), 0.5f);
	SetHighColor(color);
	SetLowColor(ViewColor());
	BRect bounds = Bounds();
	float width = StringWidth(text);
	DrawString(text.String(), BPoint(floorf((bounds.Width() - width) / 2),
		bounds.top + 60 * Utils::Scale()));
}


BBitmap*
FileView::_Icon(FileEntry* entry, bool large)
{
	BBitmap*& icon = large ? entry->largeIcon : entry->smallIcon;
	if (icon != NULL)
		return icon;

	resolve_type(entry);
	int32 size = (int32)ceilf((large ? 48 : 16) * Utils::Scale());
	icon = new(std::nothrow) BBitmap(BRect(0, 0, size - 1, size - 1),
		B_RGBA32);
	if (icon == NULL)
		return NULL;
	if (Utils::GetIcon(entry->ref, entry->type.String(), entry->typeGuessed,
			icon, (icon_size)size) != B_OK) {
		delete icon;
		icon = NULL;
	}
	return icon;
}


void
FileView::_DeselectAll()
{
	for (size_t i = 0; i < fVisible.size(); i++)
		fVisible[i]->selected = false;
}


void
FileView::_SelectRange(int32 from, int32 to)
{
	if (from > to)
		std::swap(from, to);
	for (int32 i = std::max((int32)0, from);
			i <= to && i < (int32)fVisible.size(); i++)
		fVisible[i]->selected = true;
}


void
FileView::_MoveFocus(int32 index, bool extend)
{
	if (fVisible.empty())
		return;
	index = std::max((int32)0, std::min(index, (int32)fVisible.size() - 1));

	if (extend && fAnchor >= 0) {
		_DeselectAll();
		_SelectRange(fAnchor, index);
	} else {
		_DeselectAll();
		fVisible[index]->selected = true;
		fAnchor = index;
	}
	fFocus = index;
	_ScrollToIndex(index);
	Invalidate();
	_SelectionChanged();
}


void
FileView::_TypeAhead(const char* bytes)
{
	bigtime_t now = system_time();
	if (now - fLastTypeAhead > kTypeAheadTimeout)
		fTypeAhead = "";
	fLastTypeAhead = now;
	fTypeAhead << bytes;

	for (size_t i = 0; i < fVisible.size(); i++) {
		if (fVisible[i]->name.ICompare(fTypeAhead, fTypeAhead.Length())
				== 0) {
			_MoveFocus(i, false);
			return;
		}
	}
}


void
FileView::_ShowContextMenu(BPoint where, int32 index)
{
	BPopUpMenu* menu = new BPopUpMenu("context", false, false);
	bool inTrash = Utils::IsTrash(fFolder);
	int32 selected = CountSelected();

	if (index >= 0) {
		const FileEntry* entry = fVisible[index];
		menu->AddItem(new BMenuItem(B_TRANSLATE("Open"),
			new BMessage(MSG_OPEN_SELECTION)));
		if (entry->isDirectory && selected == 1) {
			BMessage* tab = new BMessage(MSG_GO_TO);
			tab->AddRef("refs", &entry->ref);
			tab->AddBool("tab", true);
			menu->AddItem(new BMenuItem(B_TRANSLATE("Open in new tab"), tab));
		}
		menu->AddSeparatorItem();

		if (inTrash) {
			menu->AddItem(new BMenuItem(B_TRANSLATE("Restore"),
				new BMessage(MSG_RESTORE)));
			menu->AddItem(new BMenuItem(
				B_TRANSLATE("Delete permanently" B_UTF8_ELLIPSIS),
				new BMessage(MSG_DELETE)));
		} else {
			menu->AddItem(new BMenuItem(B_TRANSLATE("Cut"),
				new BMessage(MSG_CUT), 'X'));
			menu->AddItem(new BMenuItem(B_TRANSLATE("Copy"),
				new BMessage(MSG_COPY), 'C'));
			BMenuItem* rename = new BMenuItem(B_TRANSLATE("Rename"),
				new BMessage(MSG_RENAME));
			rename->SetEnabled(selected == 1);
			menu->AddItem(rename);
			menu->AddItem(new BMenuItem(B_TRANSLATE("Copy path"),
				new BMessage(MSG_COPY_PATH)));
			if (entry->isDirectory && selected == 1) {
				BMessage* favorite = new BMessage(MSG_ADD_FAVORITE);
				favorite->AddRef("refs", &entry->ref);
				menu->AddItem(new BMenuItem(B_TRANSLATE("Add to Favorites"),
					favorite));
			}
			menu->AddSeparatorItem();
			menu->AddItem(new BMenuItem(B_TRANSLATE("Move to Trash"),
				new BMessage(MSG_MOVE_TO_TRASH)));
		}
	} else {
		if (inTrash) {
			menu->AddItem(new BMenuItem(
				B_TRANSLATE("Empty Trash" B_UTF8_ELLIPSIS),
				new BMessage(MSG_EMPTY_TRASH)));
		} else {
			menu->AddItem(new BMenuItem(B_TRANSLATE("New folder"),
				new BMessage(MSG_NEW_FOLDER), 'N', B_SHIFT_KEY));
			BMenuItem* paste = new BMenuItem(B_TRANSLATE("Paste"),
				new BMessage(MSG_PASTE), 'V');
			paste->SetEnabled(!FileClipboard::IsEmpty());
			menu->AddItem(paste);
		}
		menu->AddSeparatorItem();

		BMenuItem* grid = new BMenuItem(B_TRANSLATE("Icons"),
			new BMessage(MSG_VIEW_GRID), '1');
		grid->SetMarked(fMode == VIEW_GRID);
		menu->AddItem(grid);
		BMenuItem* list = new BMenuItem(B_TRANSLATE("List"),
			new BMessage(MSG_VIEW_LIST), '2');
		list->SetMarked(fMode == VIEW_LIST);
		menu->AddItem(list);

		BMenu* sortMenu = new BMenu(B_TRANSLATE("Sort by"));
		const char* labels[] = {
			B_TRANSLATE("Name"), B_TRANSLATE("Date modified"),
			B_TRANSLATE("Size"), B_TRANSLATE("Kind")
		};
		for (int32 i = 0; i < SORT_COLUMN_COUNT; i++) {
			BMessage* sort = new BMessage(MSG_SORT_BY);
			sort->AddInt32("column", i);
			BMenuItem* item = new BMenuItem(labels[i], sort);
			item->SetMarked(i == fSortColumn);
			sortMenu->AddItem(item);
		}
		sortMenu->SetTargetForItems(Window());
		menu->AddItem(sortMenu);

		BMenuItem* hidden = new BMenuItem(B_TRANSLATE("Show hidden files"),
			new BMessage(MSG_TOGGLE_HIDDEN), 'H', B_SHIFT_KEY);
		hidden->SetMarked(fShowHidden);
		menu->AddItem(hidden);
	}

	menu->SetTargetForItems(Window());
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


void
FileView::_StartDrag(BPoint where)
{
	BMessage drag(B_SIMPLE_DATA);
	GetSelectedRefs(drag);
	if (!drag.HasRef("refs"))
		return;
	drag.AddInt32("be:actions", B_COPY_TARGET);
	drag.AddInt32("be:actions", B_MOVE_TARGET);

	int32 index = fMouseDownIndex;
	BBitmap* icon = _Icon(fVisible[index], true);
	BRect iconFrame = _IconFrame(index);
	if (fMode == VIEW_LIST) {
		// Center the list's larger drag icon on the pointer
		float size = ceilf(48 * Utils::Scale());
		iconFrame = BRect(where.x - size / 2, where.y - size / 2,
			where.x + size / 2 - 1, where.y + size / 2 - 1);
	}

	if (icon != NULL) {
		BBitmap* dragBitmap = new(std::nothrow) BBitmap(icon);
		if (dragBitmap != NULL) {
			// Fade it a little so the drop target shows through
			uint8* bits = (uint8*)dragBitmap->Bits();
			int32 length = dragBitmap->BitsLength();
			for (int32 i = 3; i < length; i += 4)
				bits[i] = bits[i] * 3 / 4;
			DragMessage(&drag, dragBitmap, B_OP_ALPHA,
				where - iconFrame.LeftTop());
			return;
		}
	}
	DragMessage(&drag, iconFrame);
}


void
FileView::_UpdateRubberBand(BPoint where)
{
	BRect old = fRubberBand;
	fRubberBand.SetLeftTop(BPoint(std::min(where.x, fMouseDownPoint.x),
		std::min(where.y, fMouseDownPoint.y)));
	fRubberBand.SetRightBottom(BPoint(std::max(where.x, fMouseDownPoint.x),
		std::max(where.y, fMouseDownPoint.y)));

	bool toggle = (modifiers() & B_COMMAND_KEY) != 0;
	bool changed = false;
	for (size_t i = 0; i < fVisible.size(); i++) {
		bool inside = fRubberBand.Intersects(_IconFrame(i))
			|| (fMode == VIEW_LIST && fRubberBand.Intersects(_LabelFrame(i)));
		bool base = i < fRubberBandBase.size() && fRubberBandBase[i];
		bool selected = toggle ? base != inside : base || inside;
		if (selected != fVisible[i]->selected) {
			fVisible[i]->selected = selected;
			changed = true;
		}
	}

	// Scroll along when the pointer leaves the view
	BRect bounds = Bounds();
	if (where.y > bounds.bottom)
		ScrollBy(0, std::min(where.y - bounds.bottom,
			_ContentHeight() - bounds.bottom > 0
				? _ContentHeight() - bounds.bottom : 0));
	else if (where.y < bounds.top && bounds.top > 0)
		ScrollBy(0, std::max(where.y - bounds.top, -bounds.top));

	if (changed) {
		Invalidate();
		_SelectionChanged();
	} else
		Invalidate(old.IsValid() ? (old | fRubberBand).InsetByCopy(-2, -2)
			: fRubberBand.InsetByCopy(-2, -2));
}


void
FileView::_HandleDrop(BMessage* message, BPoint dropPoint)
{
	BPoint where = ConvertFromScreen(dropPoint);
	int32 index = _IndexAt(where);

	entry_ref target = fFolder;
	if (index >= 0 && fVisible[index]->isDirectory
		&& !fVisible[index]->selected)
		target = fVisible[index]->ref;

	_InvalidateIndex(fDropTarget);
	fDropTarget = -1;

	BMessage drop(MSG_DROP_REFS);
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
		drop.AddRef("refs", &ref);
	drop.AddRef("target", &target);
	drop.AddBool("copy", (modifiers() & B_OPTION_KEY) != 0);
	Window()->PostMessage(&drop);
}


void
FileView::_FinishRename(bool commit)
{
	if (fRenameView == NULL)
		return;

	BString name(fRenameView->Text());
	int32 index = fRenameIndex;
	BTextView* view = fRenameView;
	fRenameView = NULL;
	fRenameIndex = -1;
	view->RemoveSelf();
	delete view;
	MakeFocus(true);
	Invalidate();

	if (!commit || index < 0 || index >= (int32)fVisible.size())
		return;

	name.Trim();
	FileEntry* entry = fVisible[index];
	if (name.Length() == 0 || name == entry->name)
		return;

	status_t status = FileOperations::Rename(entry->ref, name.String());
	if (status != B_OK) {
		BString text;
		text.SetToFormat(B_TRANSLATE("\"%s\" couldn't be renamed to \"%s\": "
			"%s"), entry->name.String(), name.String(),
			status == B_FILE_EXISTS
				? B_TRANSLATE("an item with that name exists already")
				: strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Rename"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return;
	}
	fPendingSelection = name;
	fPendingRename = false;
}


// #pragma mark - ColumnHeaderView


ColumnHeaderView::ColumnHeaderView(FileView* fileView)
	:
	BView("header", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fFileView(fileView)
{
	SetViewUIColor(B_LIST_BACKGROUND_COLOR);
}


void
ColumnHeaderView::Draw(BRect updateRect)
{
	static const char* labels[SORT_COLUMN_COUNT] = {
		B_TRANSLATE_MARK("Name"), B_TRANSLATE_MARK("Date modified"),
		B_TRANSLATE_MARK("Size"), B_TRANSLATE_MARK("Kind")
	};

	BRect bounds = Bounds();
	float scale = Utils::Scale();
	rgb_color background = ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_LIST_ITEM_TEXT_COLOR);
	rgb_color dim = mix_color(text, background, 0.35f);
	rgb_color line = mix_color(text, background, 0.85f);

	font_height height;
	GetFontHeight(&height);
	float baseline = floorf((bounds.Height() + height.ascent
		- height.descent) / 2);
	float padding = 8 * scale;

	for (int32 i = 0; i < SORT_COLUMN_COUNT; i++) {
		float left = fFileView->ColumnLeft(i);
		float width = fFileView->ColumnWidth(i);
		bool sorted = i == fFileView->SortColumn();

		BString label(B_TRANSLATE_NOCOLLECT(labels[i]));
		float textLeft = left + padding;
		if (i == SORT_NAME)
			textLeft = left + 30 * scale;
		float labelWidth = StringWidth(label);
		if (i == SORT_SIZE)
			textLeft = left + width - padding - labelWidth;

		SetHighColor(sorted ? text : dim);
		SetLowColor(background);
		DrawString(label.String(), BPoint(textLeft, baseline));

		if (sorted) {
			float arrow = 8 * scale;
			float arrowLeft = i == SORT_SIZE ? textLeft - arrow - 4 * scale
				: textLeft + labelWidth + 4 * scale;
			BRect arrowFrame(arrowLeft, floorf((bounds.Height() - arrow) / 2),
				arrowLeft + arrow, floorf((bounds.Height() + arrow) / 2));
			be_control_look->DrawArrowShape(this, arrowFrame, updateRect,
				background, fFileView->SortAscending()
					? BControlLook::B_UP_ARROW : BControlLook::B_DOWN_ARROW,
				0, B_DARKEN_MAX_TINT);
		}

		if (i > 0) {
			SetHighColor(line);
			StrokeLine(BPoint(left, bounds.top + 5 * scale),
				BPoint(left, bounds.bottom - 5 * scale));
		}
	}

	SetHighColor(line);
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
}


void
ColumnHeaderView::MouseDown(BPoint where)
{
	for (int32 i = SORT_COLUMN_COUNT - 1; i >= 0; i--) {
		if (where.x >= fFileView->ColumnLeft(i)) {
			BMessage message(MSG_SORT_BY);
			message.AddInt32("column", i);
			Window()->PostMessage(&message);
			return;
		}
	}
}


BSize
ColumnHeaderView::MinSize()
{
	font_height height;
	GetFontHeight(&height);
	return BSize(50, ceilf(height.ascent + height.descent + 10));
}


BSize
ColumnHeaderView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
ColumnHeaderView::PreferredSize()
{
	return MinSize();
}
