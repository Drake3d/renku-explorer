/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "Sidebar.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <MenuItem.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <Window.h>

#include <algorithm>
#include <fs_info.h>
#include <string.h>
#include <new>

#include "Messages.h"
#include "Settings.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Sidebar"


static rgb_color
sidebar_color()
{
	return tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), 1.03f);
}


Sidebar::Sidebar()
	:
	BView("sidebar", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fHover(-1),
	fDropTarget(-1),
	fLayoutWidth(-1)
{
	SetViewColor(sidebar_color());
	_Rebuild();
}


Sidebar::~Sidebar()
{
	_Clear();
}


void
Sidebar::SetCurrent(const entry_ref& folder)
{
	fCurrent = folder;
	Invalidate();
}


void
Sidebar::ReloadFavorites()
{
	_Rebuild();
	Invalidate();
}


void
Sidebar::AttachedToWindow()
{
	BView::AttachedToWindow();
	watch_node(NULL, B_WATCH_MOUNT, this);
	_Layout();
}


void
Sidebar::DetachedFromWindow()
{
	stop_watching(this);
	BView::DetachedFromWindow();
}


void
Sidebar::Draw(BRect updateRect)
{
	// The update for a new size can come before FrameResized()
	if (Bounds().Width() != fLayoutWidth)
		_Layout();

	float scale = Utils::Scale();
	rgb_color background = sidebar_color();
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color selection = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);

	font_height height;
	GetFontHeight(&height);

	for (size_t i = 0; i < fItems.size(); i++) {
		const Item& item = fItems[i];
		if (!item.frame.Intersects(updateRect))
			continue;

		float baseline = floorf((item.frame.top + item.frame.bottom
			+ height.ascent - height.descent) / 2);

		if (item.kind == ITEM_HEADER) {
			BFont font(be_bold_font);
			font.SetSize(be_plain_font->Size() * 0.85f);
			SetFont(&font);
			SetHighColor(tint_color(background, B_DARKEN_3_TINT));
			SetLowColor(background);
			DrawString(item.label.String(),
				BPoint(item.frame.left + 8 * scale, item.frame.bottom
					- 5 * scale));
			SetFont(be_plain_font);
			continue;
		}

		bool current = item.ref == fCurrent;
		rgb_color fill = background;
		if (current || (int32)i == fDropTarget) {
			fill = tint_color(selection, B_LIGHTEN_1_TINT);
			if ((int32)i == fDropTarget)
				fill = selection;
		} else if ((int32)i == fHover)
			fill = tint_color(background, B_DARKEN_1_TINT);

		if (fill != background) {
			SetHighColor(fill);
			FillRoundRect(item.frame, 5 * scale, 5 * scale);
		}

		if (item.icon != NULL) {
			BRect bounds = item.icon->Bounds();
			float top = floorf((item.frame.top + item.frame.bottom
				- bounds.Height()) / 2);
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmapAsync(item.icon, BPoint(item.frame.left + 8 * scale,
				top));
			SetDrawingMode(B_OP_COPY);
		}

		BString label(item.label);
		float left = item.frame.left + 34 * scale;
		TruncateString(&label, B_TRUNCATE_END, item.frame.right - left
			- 4 * scale);
		SetHighColor((int32)i == fDropTarget
			? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR) : text);
		SetLowColor(fill);
		DrawString(label.String(), BPoint(left, baseline));
	}

	// The edge next to the files
	BRect bounds = Bounds();
	SetHighColor(tint_color(background, B_DARKEN_2_TINT));
	StrokeLine(bounds.RightTop(), bounds.RightBottom());
}


void
Sidebar::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_Layout();
	Invalidate();
}


void
Sidebar::MouseDown(BPoint where)
{
	int32 index = _ItemAt(where);
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	Window()->CurrentMessage()->FindInt32("buttons", &buttons);

	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		if (index >= 0)
			_ShowContextMenu(ConvertToScreen(where), index);
		return;
	}
	if (index < 0)
		return;

	BMessage message(MSG_GO_TO);
	message.AddRef("refs", &fItems[index].ref);
	message.AddBool("tab", (buttons & B_TERTIARY_MOUSE_BUTTON) != 0);
	Window()->PostMessage(&message);
}


void
Sidebar::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	bool inside = transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW;
	int32 index = inside ? _ItemAt(where) : -1;

	if (dragMessage != NULL) {
		int32 target = dragMessage->HasRef("refs") ? index : -1;
		if (target != fDropTarget) {
			fDropTarget = target;
			Invalidate();
		}
		return;
	}

	if (index != fHover) {
		fHover = index;
		Invalidate();
	}
}


void
Sidebar::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && message->HasRef("refs")) {
		int32 index = _ItemAt(ConvertFromScreen(message->DropPoint()));
		fDropTarget = -1;
		Invalidate();

		entry_ref ref;
		if (index < 0) {
			// Folders dropped below the items become favorites
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK;
					i++) {
				BEntry entry(&ref, true);
				if (entry.IsDirectory() && entry.GetRef(&ref) == B_OK) {
					BMessage favorite(MSG_ADD_FAVORITE);
					favorite.AddRef("refs", &ref);
					Window()->PostMessage(&favorite);
				}
			}
			return;
		}

		BMessage drop(MSG_DROP_REFS);
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
			drop.AddRef("refs", &ref);
		drop.AddRef("target", &fItems[index].ref);
		drop.AddBool("copy", (modifiers() & B_OPTION_KEY) != 0);
		Window()->PostMessage(&drop);
		return;
	}

	switch (message->what) {
		case B_NODE_MONITOR:
		{
			int32 opcode;
			if (message->FindInt32("opcode", &opcode) == B_OK
				&& (opcode == B_DEVICE_MOUNTED
					|| opcode == B_DEVICE_UNMOUNTED)) {
				_Rebuild();
				Invalidate();
			}
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


BSize
Sidebar::MinSize()
{
	return BSize(120 * Utils::Scale(), 100);
}


BSize
Sidebar::PreferredSize()
{
	return BSize(180 * Utils::Scale(), 300);
}


void
Sidebar::_Rebuild()
{
	_Clear();

	Item header;
	header.kind = ITEM_HEADER;
	header.device = -1;
	header.icon = NULL;
	header.label = B_TRANSLATE("Favorites");
	fItems.push_back(header);

	BPath path;
	entry_ref ref;
	if (find_directory(B_USER_DIRECTORY, &path) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK)
		_AddPlace(ITEM_PLACE, B_TRANSLATE("Home"), ref);
	if (find_directory(B_DESKTOP_DIRECTORY, &path) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK)
		_AddPlace(ITEM_PLACE, B_TRANSLATE("Desktop"), ref);
	if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK)
		_AddPlace(ITEM_PLACE, B_TRANSLATE("Applications"), ref);

	std::vector<entry_ref> favorites = Settings::Favorites();
	for (size_t i = 0; i < favorites.size(); i++)
		_AddPlace(ITEM_FAVORITE, favorites[i].name, favorites[i]);

	BVolumeRoster roster;
	BVolume bootVolume;
	roster.GetBootVolume(&bootVolume);
	BDirectory trash;
	if (Utils::TrashDirectory(bootVolume.Device(), trash, true) == B_OK) {
		BEntry trashEntry;
		trash.GetEntry(&trashEntry);
		if (trashEntry.GetRef(&ref) == B_OK)
			_AddPlace(ITEM_TRASH, B_TRANSLATE("Trash"), ref);
	}

	header.label = B_TRANSLATE("Volumes");
	fItems.push_back(header);

	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		// Leave out the package file systems mounted inside the boot volume
		fs_info info;
		if (!volume.IsPersistent()
			|| (fs_stat_dev(volume.Device(), &info) == B_OK
				&& strcmp(info.fsh_name, "packagefs") == 0))
			continue;
		BDirectory root;
		BEntry rootEntry;
		char name[B_FILE_NAME_LENGTH];
		if (volume.GetRootDirectory(&root) != B_OK
			|| root.GetEntry(&rootEntry) != B_OK
			|| rootEntry.GetRef(&ref) != B_OK
			|| volume.GetName(name) != B_OK)
			continue;

		Item item;
		item.kind = ITEM_VOLUME;
		item.label = name[0] != '\0' ? name : ref.name;
		item.ref = ref;
		item.device = volume.Device();
		int32 size = (int32)ceilf(16 * Utils::Scale());
		item.icon = new(std::nothrow) BBitmap(BRect(0, 0, size - 1,
			size - 1), B_RGBA32);
		if (item.icon != NULL
			&& volume.GetIcon(item.icon, (icon_size)size) != B_OK) {
			delete item.icon;
			item.icon = NULL;
		}
		fItems.push_back(item);
	}

	fHover = fDropTarget = -1;
	_Layout();
}


void
Sidebar::_AddPlace(item_kind kind, const char* label, const entry_ref& ref)
{
	Item item;
	item.kind = kind;
	item.label = label;
	item.ref = ref;
	item.device = ref.device;

	int32 size = (int32)ceilf(16 * Utils::Scale());
	item.icon = new(std::nothrow) BBitmap(BRect(0, 0, size - 1, size - 1),
		B_RGBA32);
	if (item.icon != NULL
		&& BNodeInfo::GetTrackerIcon(&ref, item.icon, (icon_size)size)
			!= B_OK) {
		delete item.icon;
		item.icon = NULL;
	}
	fItems.push_back(item);
}


void
Sidebar::_Layout()
{
	float scale = Utils::Scale();
	font_height height;
	be_plain_font->GetHeight(&height);
	float row = std::max(ceilf(height.ascent + height.descent + 10),
		ceilf(26 * scale));
	float headerHeight = ceilf(row * 1.1f);

	BRect bounds = Bounds();
	fLayoutWidth = bounds.Width();
	float y = 6 * scale;
	for (size_t i = 0; i < fItems.size(); i++) {
		float itemHeight = fItems[i].kind == ITEM_HEADER ? headerHeight : row;
		if (fItems[i].kind == ITEM_HEADER && i > 0)
			y += 8 * scale;
		fItems[i].frame.Set(bounds.left + 6 * scale, y,
			bounds.right - 7 * scale, y + itemHeight - 1);
		y += itemHeight;
	}
}


void
Sidebar::_Clear()
{
	for (size_t i = 0; i < fItems.size(); i++)
		delete fItems[i].icon;
	fItems.clear();
}


int32
Sidebar::_ItemAt(BPoint where) const
{
	for (size_t i = 0; i < fItems.size(); i++) {
		if (fItems[i].kind != ITEM_HEADER && fItems[i].frame.Contains(where))
			return i;
	}
	return -1;
}


void
Sidebar::_ShowContextMenu(BPoint where, int32 index)
{
	const Item& item = fItems[index];
	BPopUpMenu* menu = new BPopUpMenu("sidebar", false, false);

	BMessage* tab = new BMessage(MSG_GO_TO);
	tab->AddRef("refs", &item.ref);
	tab->AddBool("tab", true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open in new tab"), tab));

	if (item.kind == ITEM_FAVORITE) {
		BMessage* remove = new BMessage(MSG_REMOVE_FAVORITE);
		remove->AddRef("refs", &item.ref);
		menu->AddItem(new BMenuItem(B_TRANSLATE("Remove from Favorites"),
			remove));
	} else if (item.kind == ITEM_TRASH) {
		menu->AddSeparatorItem();
		menu->AddItem(new BMenuItem(B_TRANSLATE("Empty Trash" B_UTF8_ELLIPSIS),
			new BMessage(MSG_EMPTY_TRASH)));
	} else if (item.kind == ITEM_VOLUME) {
		BVolumeRoster roster;
		BVolume bootVolume;
		roster.GetBootVolume(&bootVolume);
		if (item.device != bootVolume.Device()) {
			BMessage* unmount = new BMessage(MSG_UNMOUNT);
			unmount->AddInt32("device", item.device);
			menu->AddSeparatorItem();
			menu->AddItem(new BMenuItem(B_TRANSLATE("Unmount"), unmount));
		}
	}

	menu->SetTargetForItems(Window());
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}
