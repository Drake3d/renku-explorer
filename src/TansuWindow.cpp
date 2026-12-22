/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "TansuWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <ControlLook.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <StringView.h>
#include <TextControl.h>
#include <Volume.h>

#include <algorithm>
#include <string.h>

#include "FileOperations.h"
#include "FileView.h"
#include "Messages.h"
#include "PathBar.h"
#include "PreviewView.h"
#include "Settings.h"
#include "Sidebar.h"
#include "TabBar.h"
#include "ToolButton.h"
#include "Utils.h"


// mount_server's protocol, as Haiku's private MountServer.h defines it
static const char* kMountServerSignature
	= "application/x-vnd.Haiku-mount_server";
static const uint32 kUnmountVolume = 'umnt';
	// "device_id": int32


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TansuWindow"


static entry_ref
home_ref()
{
	BPath path;
	entry_ref ref;
	if (find_directory(B_USER_DIRECTORY, &path) == B_OK)
		get_ref_for_path(path.Path(), &ref);
	return ref;
}


int32 TansuWindow::sWindowCount = 0;


/*static*/ bool
TansuWindow::ConfirmStopOperations()
{
	if (FileOperations::CountRunning() == 0)
		return true;

	BAlert* alert = new BAlert(B_TRANSLATE("RenkuOS Tansu"),
		B_TRANSLATE("Files are still being copied, moved or deleted. Quitting "
			"stops that partway: the file being copied is left out, and the "
			"items not reached yet stay where they are."),
		B_TRANSLATE("Stop and quit"), B_TRANSLATE("Keep working"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(1, B_ESCAPE);
	if (alert->Go() != 0)
		return false;

	FileOperations::StopAll();
	return true;
}


TansuWindow::TansuWindow(BRect frame, const entry_ref& folder)
	:
	BWindow(frame, B_TRANSLATE_SYSTEM_NAME("RenkuOS Tansu"), B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS),
	fCurrentTab(-1),
	fOperations(0),
	fPreviewShowsRef(false)
{
	atomic_add(&sWindowCount, 1);

	fBackButton = new ToolButton("back", GLYPH_BACK,
		new BMessage(MSG_GO_BACK), B_TRANSLATE("Back"));
	fForwardButton = new ToolButton("forward", GLYPH_FORWARD,
		new BMessage(MSG_GO_FORWARD), B_TRANSLATE("Forward"));
	fParentButton = new ToolButton("parent", GLYPH_UP,
		new BMessage(MSG_GO_PARENT), B_TRANSLATE("Enclosing folder"));
	ToolButton* newFolderButton = new ToolButton("new folder",
		GLYPH_NEW_FOLDER, new BMessage(MSG_NEW_FOLDER),
		B_TRANSLATE("New folder"));
	fGridButton = new ToolButton("grid", GLYPH_GRID,
		new BMessage(MSG_VIEW_GRID), B_TRANSLATE("Icons"));
	fListButton = new ToolButton("list", GLYPH_LIST,
		new BMessage(MSG_VIEW_LIST), B_TRANSLATE("List"));
	fPreviewButton = new ToolButton("preview", GLYPH_PREVIEW,
		new BMessage(MSG_TOGGLE_PREVIEW), B_TRANSLATE("Preview"));
	fMenuButton = new ToolButton("menu", GLYPH_MENU,
		new BMessage(MSG_SHOW_MENU), B_TRANSLATE("More"));
	fGridButton->SetToggle(true);
	fListButton->SetToggle(true);
	fPreviewButton->SetToggle(true);

	fPathBar = new PathBar();
	fSearchField = new BTextControl("search", NULL, "",
		new BMessage(MSG_SEARCH_CHANGED));
	fSearchField->SetModificationMessage(new BMessage(MSG_SEARCH_CHANGED));
	fSearchField->SetToolTip(B_TRANSLATE("Search this folder (Command-F)"));
	fSearchField->SetExplicitPreferredSize(BSize(180 * Utils::Scale(),
		B_SIZE_UNSET));

	fTabBar = new TabBar();
	fSidebar = new Sidebar();
	fFileView = new FileView();
	fPreview = new PreviewView();
	fStatus = new BStringView("status", "");
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BFont statusFont(be_plain_font);
	statusFont.SetSize(be_plain_font->Size() * 0.9f);
	fStatus->SetFont(&statusFont);

	BScrollView* scrollView = new BScrollView("files scroll", fFileView, 0,
		false, true, B_NO_BORDER);

	float spacing = be_control_look->DefaultItemSpacing();
	fSplitView = new BSplitView(B_HORIZONTAL, 0);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL, spacing / 2)
			.SetInsets(spacing / 2, spacing / 2, spacing / 2, spacing / 2)
			.Add(fBackButton)
			.Add(fForwardButton)
			.Add(fParentButton)
			.Add(fPathBar, 10)
			.Add(newFolderButton)
			.Add(fSearchField, 3)
			.AddStrut(spacing / 2)
			.Add(fGridButton)
			.Add(fListButton)
			.Add(fPreviewButton)
			.Add(fMenuButton)
		.End()
		.Add(fTabBar)
		.AddSplit(fSplitView)
			.Add(fSidebar, 0.2f)
			.AddGroup(B_VERTICAL, 0, 0.6f)
				.Add(fFileView->Header())
				.Add(scrollView)
			.End()
			.Add(fPreview, 0.2f)
		.End()
		.AddGroup(B_HORIZONTAL)
			.SetInsets(spacing, 2, B_USE_WINDOW_SPACING, 2)
			.Add(fStatus)
		.End();

	fSplitView->SetCollapsible(0, false);
	fSplitView->SetCollapsible(1, false);
	fSplitView->SetCollapsible(2, false);

	// Restore the view as it was left
	fFileView->SetShowHidden(Settings::Bool("show hidden", false));
	fPreview->SetShowHidden(fFileView->ShowHidden());
	fFileView->SetSort(Settings::Int("sort column", SORT_NAME),
		Settings::Bool("sort ascending", true));
	_SetMode(Settings::Int("view mode", VIEW_GRID));
	if (!Settings::Bool("show preview", true)) {
		fPreview->Hide();
		fPreviewButton->SetValue(B_CONTROL_OFF);
	} else
		fPreviewButton->SetValue(B_CONTROL_ON);
	float sidebarWeight = Settings::Float("sidebar weight", 0.2f);
	float previewWeight = Settings::Float("preview weight", 0.2f);
	fSplitView->SetItemWeight(0, sidebarWeight, false);
	fSplitView->SetItemWeight(1, 1.0f - sidebarWeight - previewWeight, false);
	fSplitView->SetItemWeight(2, previewWeight, true);

	AddShortcut('N', B_COMMAND_KEY, new BMessage(MSG_NEW_WINDOW));
	AddShortcut('T', B_COMMAND_KEY, new BMessage(MSG_NEW_TAB));
	AddShortcut('W', B_COMMAND_KEY, new BMessage(MSG_CLOSE_TAB));
	AddShortcut('N', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(MSG_NEW_FOLDER));
	AddShortcut('L', B_COMMAND_KEY, new BMessage(MSG_EDIT_PATH));
	AddShortcut('F', B_COMMAND_KEY, new BMessage(MSG_FOCUS_SEARCH));
	AddShortcut('1', B_COMMAND_KEY, new BMessage(MSG_VIEW_GRID));
	AddShortcut('2', B_COMMAND_KEY, new BMessage(MSG_VIEW_LIST));
	AddShortcut('I', B_COMMAND_KEY, new BMessage(MSG_TOGGLE_PREVIEW));
	AddShortcut('H', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(MSG_TOGGLE_HIDDEN));
	AddShortcut(B_LEFT_ARROW, B_COMMAND_KEY, new BMessage(MSG_GO_BACK));
	AddShortcut(B_RIGHT_ARROW, B_COMMAND_KEY, new BMessage(MSG_GO_FORWARD));
	AddShortcut(B_UP_ARROW, B_COMMAND_KEY, new BMessage(MSG_GO_PARENT));
	AddShortcut(B_RIGHT_ARROW, B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(MSG_NEXT_TAB));
	AddShortcut(B_LEFT_ARROW, B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(MSG_PREVIOUS_TAB));

	AddTab(folder, true);
	fFileView->MakeFocus(true);
}


TansuWindow::~TansuWindow()
{
	atomic_add(&sWindowCount, -1);
}


void
TansuWindow::AddTab(const entry_ref& folder, bool select)
{
	Tab tab;
	tab.folder = folder;
	fTabs.push_back(tab);
	fTabBar->AddTab(folder.name);
	if (select || fCurrentTab < 0)
		_SelectTab(fTabs.size() - 1);
	_UpdateTabBar();
}


void
TansuWindow::SelectName(const char* name)
{
	BMessage names;
	names.AddString("name", name);
	fFileView->SelectNames(names, "name");
}


void
TansuWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_GO_BACK:
			_GoBack();
			break;
		case MSG_GO_FORWARD:
			_GoForward();
			break;
		case MSG_GO_PARENT:
			_GoParent();
			break;

		case MSG_GO_TO:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK)
				break;
			BEntry entry(&ref, true);
			if (!entry.IsDirectory() || entry.GetRef(&ref) != B_OK)
				break;
			if (message->GetBool("tab", false))
				AddTab(ref, true);
			else
				_Navigate(ref, true);
			break;
		}

		case MSG_GO_TO_PATH:
		{
			const char* path;
			if (message->FindString("path", &path) == B_OK)
				_GoToPath(path);
			break;
		}

		case MSG_EDIT_PATH:
			fPathBar->StartEditing();
			break;

		case MSG_NEW_TAB:
			AddTab(fTabs[fCurrentTab].folder, true);
			break;
		case MSG_CLOSE_TAB:
			_CloseTab(message->GetInt32("index", fCurrentTab));
			break;
		case MSG_SELECT_TAB:
			_SelectTab(message->GetInt32("index", fCurrentTab));
			break;
		case MSG_NEXT_TAB:
			_SelectTab((fCurrentTab + 1) % fTabs.size());
			break;
		case MSG_PREVIOUS_TAB:
			_SelectTab((fCurrentTab + fTabs.size() - 1) % fTabs.size());
			break;

		case MSG_NEW_WINDOW:
		{
			BMessage open(MSG_NEW_WINDOW);
			open.AddRef("refs", &fTabs[fCurrentTab].folder);
			be_app->PostMessage(&open);
			break;
		}

		case MSG_VIEW_GRID:
			_SetMode(VIEW_GRID);
			break;
		case MSG_VIEW_LIST:
			_SetMode(VIEW_LIST);
			break;
		case MSG_TOGGLE_PREVIEW:
			_TogglePreview();
			break;
		case MSG_TOGGLE_HIDDEN:
			fFileView->SetShowHidden(!fFileView->ShowHidden());
			fPreview->SetShowHidden(fFileView->ShowHidden());
			Settings::SetBool("show hidden", fFileView->ShowHidden());
			_UpdatePreview();
			break;

		case MSG_SORT_BY:
		{
			int32 column = message->GetInt32("column", SORT_NAME);
			bool ascending = true;
			if (column == fFileView->SortColumn())
				ascending = !fFileView->SortAscending();
			else if (column == SORT_MODIFIED || column == SORT_SIZE)
				ascending = false;
			fFileView->SetSort(column, ascending);
			Settings::SetInt("sort column", column);
			Settings::SetBool("sort ascending", ascending);
			break;
		}

		case MSG_SEARCH_CHANGED:
			fFileView->SetFilter(fSearchField->Text());
			break;
		case MSG_FOCUS_SEARCH:
			fSearchField->MakeFocus(true);
			fSearchField->TextView()->SelectAll();
			break;
		case MSG_SHOW_MENU:
			_ShowMenu();
			break;
		case MSG_ABOUT:
			be_app->PostMessage(B_ABOUT_REQUESTED);
			break;

		case MSG_SELECTION_CHANGED:
			// The list says so also when it was only rebuilt
			_FolderChanged();
			break;
		case MSG_FOLDER_LOADED:
			_FolderLoaded();
			break;
		case MSG_FOLDER_CHANGED:
			_FolderChanged();
			break;
		case MSG_OPEN_SELECTION:
			_OpenSelection(message->GetBool("tab", false));
			break;
		case MSG_FOLDER_GONE:
		{
			// The folder was deleted: go to the nearest one that's left
			BPath path(&fTabs[fCurrentTab].folder);
			while (path.InitCheck() == B_OK && path.GetParent(&path) == B_OK) {
				BEntry entry(path.Path());
				entry_ref ref;
				if (entry.IsDirectory() && entry.GetRef(&ref) == B_OK) {
					_Navigate(ref, false);
					return;
				}
			}
			_Navigate(home_ref(), false);
			break;
		}

		case MSG_CUT:
		case MSG_COPY:
		{
			BMessage refs;
			fFileView->GetSelectedRefs(refs);
			if (!refs.IsEmpty())
				FileClipboard::Set(refs, message->what == MSG_CUT);
			break;
		}
		case MSG_PASTE:
			_Paste();
			break;
		case MSG_RENAME:
			fFileView->StartRename();
			break;
		case MSG_MOVE_TO_TRASH:
		{
			if (Utils::IsTrash(fFileView->Folder())) {
				_DeleteSelection();
				break;
			}
			BMessage refs;
			fFileView->GetSelectedRefs(refs);
			if (!refs.IsEmpty())
				_StartOperation(FileOperations::OP_TRASH, refs, NULL);
			break;
		}
		case MSG_DELETE:
			_DeleteSelection();
			break;
		case MSG_RESTORE:
		{
			BMessage refs;
			fFileView->GetSelectedRefs(refs);
			if (!refs.IsEmpty())
				_StartOperation(FileOperations::OP_RESTORE, refs, NULL);
			break;
		}
		case MSG_EMPTY_TRASH:
			_EmptyTrash();
			break;
		case MSG_NEW_FOLDER:
		{
			if (Utils::IsTrash(fFileView->Folder()))
				break;
			BString name;
			status_t status = FileOperations::CreateFolder(
				fFileView->Folder(), name);
			if (status != B_OK) {
				BString text;
				text.SetToFormat(B_TRANSLATE("The folder couldn't be "
					"created: %s"), strerror(status));
				(new BAlert(B_TRANSLATE("RenkuOS Tansu"), text, B_TRANSLATE("OK"),
					NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
				break;
			}
			// It shows up through the node monitor, maybe only later
			fFileView->SelectAndRename(name.String());
			break;
		}
		case MSG_COPY_PATH:
		{
			BMessage refs;
			fFileView->GetSelectedRefs(refs);
			BString text;
			entry_ref ref;
			for (int32 i = 0; refs.FindRef("refs", i, &ref) == B_OK; i++) {
				if (i > 0)
					text << "\n";
				text << Utils::RefPath(ref);
			}
			if (text.Length() > 0 && be_clipboard->Lock()) {
				be_clipboard->Clear();
				be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE,
					text.String(), text.Length());
				be_clipboard->Commit();
				be_clipboard->Unlock();
			}
			break;
		}
		case MSG_SELECT_ALL:
			fFileView->SelectAll();
			break;

		case MSG_ADD_FAVORITE:
		case MSG_REMOVE_FAVORITE:
		{
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK;
					i++) {
				if (message->what == MSG_ADD_FAVORITE)
					Settings::AddFavorite(ref);
				else
					Settings::RemoveFavorite(ref);
			}
			Settings::Save();
			be_app->PostMessage(MSG_FAVORITES_CHANGED);
			break;
		}
		case MSG_FAVORITES_CHANGED:
			fSidebar->ReloadFavorites();
			break;

		case MSG_UNMOUNT:
			_Unmount(message->GetInt32("device", -1));
			break;
		case MSG_DROP_REFS:
			_Drop(message);
			break;

		case MSG_OPERATION_STARTED:
			fOperations++;
			fOperationText = message->GetString("text", "");
			_UpdateStatus();
			break;
		case MSG_OPERATION_DONE:
		{
			if (fOperations > 0)
				fOperations--;
			if (fOperations == 0)
				fOperationText = "";
			// Copies are written after their entries show up: read the
			// folder again for their final size and type
			fFileView->Reload();
			entry_ref target;
			if (message->FindRef("target", &target) == B_OK
				&& target == fFileView->Folder()
				&& message->HasString("select")) {
				fFileView->SelectNames(*message, "select");
			}
			_UpdateStatus();
			break;
		}

		default:
			BWindow::MessageReceived(message);
	}
}


bool
TansuWindow::QuitRequested()
{
	// Closing the last window quits
	if (atomic_get(&sWindowCount) == 1 && !ConfirmStopOperations())
		return false;

	_SaveSettings();
	be_app->PostMessage(MSG_WINDOW_CLOSED);
	return true;
}


// #pragma mark - private


void
TansuWindow::_Navigate(const entry_ref& folder, bool addToHistory)
{
	Tab& tab = fTabs[fCurrentTab];
	BEntry entry(&folder, true);
	entry_ref resolved;
	if (!entry.IsDirectory() || entry.GetRef(&resolved) != B_OK)
		return;

	if (addToHistory && resolved != tab.folder) {
		tab.back.push_back(tab.folder);
		tab.forward.clear();
	}

	// Coming up from a folder selects it
	BString select;
	if (Utils::IsSameOrInside(tab.folder, resolved)
		&& tab.folder != resolved) {
		BPath path(&tab.folder);
		BPath parent;
		while (path.GetParent(&parent) == B_OK) {
			entry_ref parentRef;
			if (get_ref_for_path(parent.Path(), &parentRef) == B_OK
				&& parentRef == resolved) {
				select = path.Leaf();
				break;
			}
			path = parent;
		}
	}

	tab.folder = resolved;
	fPathBar->StopEditing();
	if (strlen(fSearchField->Text()) > 0)
		fSearchField->SetText("");
	fFileView->SetFolder(resolved);
	if (select.Length() > 0)
		SelectName(select);
	fFileView->MakeFocus(true);
}


void
TansuWindow::_GoBack()
{
	Tab& tab = fTabs[fCurrentTab];
	while (!tab.back.empty()) {
		entry_ref ref = tab.back.back();
		tab.back.pop_back();
		BEntry entry(&ref);
		if (!entry.IsDirectory())
			continue;
		tab.forward.push_back(tab.folder);
		_Navigate(ref, false);
		return;
	}
}


void
TansuWindow::_GoForward()
{
	Tab& tab = fTabs[fCurrentTab];
	while (!tab.forward.empty()) {
		entry_ref ref = tab.forward.back();
		tab.forward.pop_back();
		BEntry entry(&ref);
		if (!entry.IsDirectory())
			continue;
		tab.back.push_back(tab.folder);
		_Navigate(ref, false);
		return;
	}
}


void
TansuWindow::_GoParent()
{
	BEntry entry(&fTabs[fCurrentTab].folder);
	BEntry parent;
	entry_ref ref;
	if (entry.GetParent(&parent) == B_OK && parent.GetRef(&ref) == B_OK)
		_Navigate(ref, true);
}


void
TansuWindow::_GoToPath(const char* path)
{
	BEntry entry(path, true);
	entry_ref ref;
	if (entry.Exists() && entry.GetRef(&ref) == B_OK) {
		if (entry.IsDirectory()) {
			_Navigate(ref, true);
			return;
		}
		// A file: show it in its folder
		BEntry parent;
		entry_ref parentRef;
		if (entry.GetParent(&parent) == B_OK
			&& parent.GetRef(&parentRef) == B_OK) {
			_Navigate(parentRef, true);
			SelectName(ref.name);
			return;
		}
	}

	BString text;
	text.SetToFormat(B_TRANSLATE("There's no folder or file at \"%s\"."),
		path);
	(new BAlert(B_TRANSLATE("RenkuOS Tansu"), text, B_TRANSLATE("OK"), NULL, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
}


void
TansuWindow::_OpenSelection(bool inTabs)
{
	BMessage refs;
	fFileView->GetSelectedRefs(refs);

	std::vector<entry_ref> folders;
	BMessage files(B_REFS_RECEIVED);
	entry_ref ref;
	for (int32 i = 0; refs.FindRef("refs", i, &ref) == B_OK; i++) {
		BEntry entry(&ref, true);
		entry_ref resolved;
		if (entry.IsDirectory() && entry.GetRef(&resolved) == B_OK)
			folders.push_back(resolved);
		else
			files.AddRef("refs", &ref);
	}

	if (folders.size() == 1 && !inTabs)
		_Navigate(folders[0], true);
	else {
		for (size_t i = 0; i < folders.size(); i++)
			AddTab(folders[i], i == 0);
	}

	for (int32 i = 0; files.FindRef("refs", i, &ref) == B_OK; i++) {
		status_t status = be_roster->Launch(&ref);
		if (status != B_OK && status != B_ALREADY_RUNNING) {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" couldn't be opened: %s"),
				ref.name, status == B_LAUNCH_FAILED_NO_PREFERRED_APP
					? B_TRANSLATE("no application is set to open it")
					: strerror(status));
			(new BAlert(B_TRANSLATE("RenkuOS Tansu"), text, B_TRANSLATE("OK"), NULL,
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
		}
	}
}


void
TansuWindow::_SelectTab(int32 index)
{
	if (index < 0 || index >= (int32)fTabs.size() || index == fCurrentTab)
		return;
	fCurrentTab = index;
	fTabBar->Select(index);
	fPathBar->StopEditing();
	if (strlen(fSearchField->Text()) > 0)
		fSearchField->SetText("");
	if (fFileView->SetFolder(fTabs[index].folder) != B_OK)
		_Navigate(home_ref(), false);
}


void
TansuWindow::_CloseTab(int32 index)
{
	if (index < 0 || index >= (int32)fTabs.size())
		return;
	if (fTabs.size() == 1) {
		PostMessage(B_QUIT_REQUESTED);
		return;
	}

	fTabs.erase(fTabs.begin() + index);
	fTabBar->RemoveTab(index);
	if (index < fCurrentTab)
		fCurrentTab--;
	else if (index == fCurrentTab) {
		fCurrentTab = -1;
		_SelectTab(std::min(index, (int32)fTabs.size() - 1));
	}
	fTabBar->Select(fCurrentTab);
	_UpdateTabBar();
}


void
TansuWindow::_FolderLoaded()
{
	if (fCurrentTab < 0)
		return;
	Tab& tab = fTabs[fCurrentTab];
	tab.folder = fFileView->Folder();

	BString label(tab.folder.name);
	BPath home;
	find_directory(B_USER_DIRECTORY, &home);
	if (Utils::RefPath(tab.folder) == home.Path())
		label = B_TRANSLATE("Home");
	else if (Utils::IsTrash(tab.folder))
		label = B_TRANSLATE("Trash");
	else if (strcmp(tab.folder.name, "/") == 0)
		label = "/";
	SetTitle(label.String());
	fTabBar->SetLabel(fCurrentTab, label.String());

	fPathBar->SetFolder(tab.folder);
	fSidebar->SetCurrent(tab.folder);
	fBackButton->SetEnabled(!tab.back.empty());
	fForwardButton->SetEnabled(!tab.forward.empty());
	fParentButton->SetEnabled(strcmp(Utils::RefPath(tab.folder).String(),
		"/") != 0);
	_UpdateStatus();
	_UpdatePreview();
}


void
TansuWindow::_UpdateStatus()
{
	BString text;
	int32 count = fFileView->CountVisible();
	int32 selected = fFileView->CountSelected();

	if (selected > 0) {
		text.SetToFormat(B_TRANSLATE("%" B_PRId32 " of %" B_PRId32
			" selected"), selected, count);
		off_t size = fFileView->SelectedSize();
		if (size > 0)
			text << " (" << Utils::FormatSize(size) << ")";
	} else {
		text.SetToFormat(count == 1 ? B_TRANSLATE("1 item")
			: B_TRANSLATE("%" B_PRId32 " items"), count);
		BVolume volume(fFileView->FolderNode().device);
		if (volume.InitCheck() == B_OK && volume.Capacity() > 0) {
			BString space;
			space.SetToFormat(B_TRANSLATE("%s free"),
				Utils::FormatSize(volume.FreeBytes()).String());
			text << " " B_UTF8_BULLET " " << space;
		}
	}

	if (fOperationText.Length() > 0)
		text << "    " << fOperationText;
	fStatus->SetText(text.String());
}


void
TansuWindow::_UpdatePreview()
{
	fPreviewShowsRef = false;
	if (fPreview->IsHidden(fPreview))
		return;

	int32 selected = fFileView->CountSelected();
	if (selected == 1) {
		const FileEntry* entry = fFileView->FirstSelected();
		// Before the type is read: finding the kind may guess it
		BString kind = fFileView->KindOf(entry);
		fPreview->ShowEntry(entry->ref, kind, entry->type.String(),
			entry->typeGuessed);
		fPreviewRef = entry->ref;
		fPreviewShowsRef = true;
	} else if (selected > 1)
		fPreview->ShowSummary(selected, fFileView->SelectedSize());
	else {
		fPreview->ShowEntry(fFileView->Folder(), B_TRANSLATE("Folder"), NULL,
			false, Title());
		fPreviewRef = fFileView->Folder();
		fPreviewShowsRef = true;
	}
}


void
TansuWindow::_FolderChanged()
{
	_UpdateStatus();

	// Entries change often while files are copied in: when the preview
	// still shows the same one, only read its numbers again, rather than
	// starting over on its picture or folder count every time
	int32 selected = fFileView->CountSelected();
	const FileEntry* entry = selected == 1 ? fFileView->FirstSelected() : NULL;
	if (fPreviewShowsRef && !fPreview->IsHidden(fPreview)
		&& ((entry != NULL && entry->ref == fPreviewRef)
			|| (selected == 0 && fFileView->Folder() == fPreviewRef))) {
		fPreview->RefreshStats();
		return;
	}
	_UpdatePreview();
}


void
TansuWindow::_UpdateTabBar()
{
	bool show = fTabs.size() > 1;
	if (show && fTabBar->IsHidden(fTabBar))
		fTabBar->Show();
	else if (!show && !fTabBar->IsHidden(fTabBar))
		fTabBar->Hide();
}


void
TansuWindow::_SetMode(int32 mode)
{
	if (mode != VIEW_GRID && mode != VIEW_LIST)
		mode = VIEW_GRID;
	fFileView->SetMode((view_mode)mode);
	BView* header = fFileView->Header();
	if (mode == VIEW_GRID && !header->IsHidden(header))
		header->Hide();
	else if (mode == VIEW_LIST && header->IsHidden(header))
		header->Show();
	fGridButton->SetValue(mode == VIEW_GRID ? B_CONTROL_ON : B_CONTROL_OFF);
	fListButton->SetValue(mode == VIEW_LIST ? B_CONTROL_ON : B_CONTROL_OFF);
	Settings::SetInt("view mode", mode);
}


void
TansuWindow::_TogglePreview()
{
	bool show = fPreview->IsHidden(fPreview);
	if (show) {
		fPreview->Show();
		_UpdatePreview();
	} else
		fPreview->Hide();
	fPreviewButton->SetValue(show ? B_CONTROL_ON : B_CONTROL_OFF);
	Settings::SetBool("show preview", show);
}


void
TansuWindow::_ShowMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("menu", false, false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("New window"),
		new BMessage(MSG_NEW_WINDOW), 'N'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("New tab"),
		new BMessage(MSG_NEW_TAB), 'T'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("New folder"),
		new BMessage(MSG_NEW_FOLDER), 'N', B_SHIFT_KEY));
	menu->AddSeparatorItem();

	BMenuItem* item = new BMenuItem(B_TRANSLATE("Show hidden files"),
		new BMessage(MSG_TOGGLE_HIDDEN), 'H', B_SHIFT_KEY);
	item->SetMarked(fFileView->ShowHidden());
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Show preview"),
		new BMessage(MSG_TOGGLE_PREVIEW), 'I');
	item->SetMarked(!fPreview->IsHidden(fPreview));
	menu->AddItem(item);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Go to path" B_UTF8_ELLIPSIS),
		new BMessage(MSG_EDIT_PATH), 'L'));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Empty Trash" B_UTF8_ELLIPSIS),
		new BMessage(MSG_EMPTY_TRASH)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("About RenkuOS Tansu"),
		new BMessage(MSG_ABOUT)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Close window"),
		new BMessage(B_QUIT_REQUESTED)));
	BMenuItem* quit = new BMenuItem(B_TRANSLATE("Quit"),
		new BMessage(B_QUIT_REQUESTED), 'Q');
	quit->SetTarget(be_app);
	menu->AddItem(quit);

	menu->SetTargetForItems(this);
	quit->SetTarget(be_app);
	BRect frame = fMenuButton->Bounds();
	BPoint where = fMenuButton->ConvertToScreen(frame.LeftBottom());
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, fMenuButton->ConvertToScreen(frame), true);
}


void
TansuWindow::_StartOperation(int32 type, const BMessage& refs,
	const entry_ref* target)
{
	status_t status = FileOperations::Start(
		(FileOperations::operation_type)type, refs, target,
		BMessenger(this));
	if (status != B_OK) {
		BString text;
		text.SetToFormat(B_TRANSLATE("The operation couldn't be started: %s"),
			strerror(status));
		(new BAlert(B_TRANSLATE("RenkuOS Tansu"), text, B_TRANSLATE("OK"), NULL,
			NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
	}
}


void
TansuWindow::_DeleteSelection()
{
	BMessage refs;
	fFileView->GetSelectedRefs(refs);
	int32 count = fFileView->CountSelected();
	if (count == 0)
		return;

	BString text;
	if (count == 1) {
		text.SetToFormat(B_TRANSLATE("Delete \"%s\" permanently?\n\n"
			"This can't be undone."), fFileView->FirstSelected()->name.String());
	} else {
		text.SetToFormat(B_TRANSLATE("Delete %" B_PRId32 " items "
			"permanently?\n\nThis can't be undone."), count);
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Delete"), text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Delete"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	if (alert->Go() == 1)
		_StartOperation(FileOperations::OP_DELETE, refs, NULL);
}


void
TansuWindow::_EmptyTrash()
{
	BAlert* alert = new BAlert(B_TRANSLATE("Empty Trash"),
		B_TRANSLATE("Permanently delete everything in the Trash?\n\n"
			"This can't be undone."),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Empty Trash"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	if (alert->Go() == 1) {
		BMessage none;
		_StartOperation(FileOperations::OP_EMPTY_TRASH, none, NULL);
	}
}


void
TansuWindow::_Paste()
{
	BMessage refs;
	bool cut;
	if (!FileClipboard::Get(refs, cut))
		return;
	entry_ref target = fFileView->Folder();
	if (Utils::IsTrash(target))
		return;
	_StartOperation(cut ? FileOperations::OP_MOVE : FileOperations::OP_COPY,
		refs, &target);
	if (cut)
		FileClipboard::Clear();
}


void
TansuWindow::_Drop(BMessage* message)
{
	entry_ref target;
	if (message->FindRef("target", &target) != B_OK)
		return;

	// Compare the volumes the entries are on, not their refs: a volume
	// root's ref names the volume it is mounted on
	node_ref targetNode;
	BDirectory(&target).GetNodeRef(&targetNode);

	BMessage refs;
	entry_ref ref;
	bool otherVolume = false;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		refs.AddRef("refs", &ref);
		struct stat st;
		if (BEntry(&ref).GetStat(&st) != B_OK || st.st_dev != targetNode.device)
			otherVolume = true;
	}
	if (refs.IsEmpty())
		return;

	if (Utils::IsTrash(target)) {
		_StartOperation(FileOperations::OP_TRASH, refs, NULL);
		return;
	}

	// Within a volume a drop moves, across volumes it copies; holding
	// Option always copies.
	bool copy = message->GetBool("copy", false) || otherVolume;
	_StartOperation(copy ? FileOperations::OP_COPY : FileOperations::OP_MOVE,
		refs, &target);
}


void
TansuWindow::_Unmount(dev_t device)
{
	if (device < 0)
		return;

	// Leave the volume first. A volume root's ref carries the device of
	// the volume it is mounted on, so compare the folders' own nodes.
	for (size_t i = 0; i < fTabs.size(); i++) {
		BEntry entry(&fTabs[i].folder);
		node_ref node;
		if (entry.GetNodeRef(&node) == B_OK && node.device == device)
			fTabs[i].folder = home_ref();
	}
	if (fFileView->FolderNode().device == device)
		_Navigate(home_ref(), false);

	// Let mount_server unmount it, as Tracker does: it offers to force the
	// unmount when the volume is busy and reports errors itself.
	BMessage message(kUnmountVolume);
	message.AddInt32("device_id", device);
	status_t status = BMessenger(kMountServerSignature).SendMessage(&message);
	if (status != B_OK) {
		BString text;
		text.SetToFormat(
			B_TRANSLATE("The volume couldn't be unmounted: %s"),
			strerror(status));
		(new BAlert(B_TRANSLATE("RenkuOS Tansu"), text, B_TRANSLATE("OK"), NULL,
			NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
	}
}


void
TansuWindow::_SaveSettings()
{
	Settings::SetFrame(Frame());
	Settings::SetInt("view mode", fFileView->Mode());
	Settings::SetBool("show preview", !fPreview->IsHidden(fPreview));
	Settings::SetBool("show hidden", fFileView->ShowHidden());
	Settings::SetInt("sort column", fFileView->SortColumn());
	Settings::SetBool("sort ascending", fFileView->SortAscending());
	float total = 0;
	for (int32 i = 0; i < 3; i++)
		total += fSplitView->ItemWeight(i);
	if (total > 0) {
		Settings::SetFloat("sidebar weight", fSplitView->ItemWeight(0) / total);
		Settings::SetFloat("preview weight", fSplitView->ItemWeight(2) / total);
	}
	Settings::Save();
}
