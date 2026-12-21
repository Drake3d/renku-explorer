/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "PathBar.h"

#include <Catalog.h>
#include <ControlLook.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <MessageFilter.h>
#include <Path.h>
#include <TextControl.h>
#include <Volume.h>
#include <Window.h>

#include <algorithm>
#include <fs_info.h>
#include <string.h>

#include "Messages.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PathBar"


static const uint32 kMsgPathEntered = 'pent';
static const uint32 kMsgPathCanceled = 'pcan';


// Escape in the path field goes back to the breadcrumbs
static filter_result
escape_filter(BMessage* message, BHandler** target, BMessageFilter* filter)
{
	const char* bytes;
	if (message->FindString("bytes", &bytes) == B_OK
		&& bytes[0] == B_ESCAPE) {
		BView* view = dynamic_cast<BView*>(*target);
		if (view != NULL && view->Parent() != NULL
			&& view->Parent()->Parent() != NULL)
			BMessenger(view->Parent()->Parent()).SendMessage(kMsgPathCanceled);
		return B_SKIP_MESSAGE;
	}
	return B_DISPATCH_MESSAGE;
}


PathBar::PathBar()
	:
	BView("path bar", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fHover(-1),
	fTextControl(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
PathBar::SetFolder(const entry_ref& folder)
{
	fFolder = folder;
	fCrumbs.clear();

	BPath homePath;
	find_directory(B_USER_DIRECTORY, &homePath);
	BEntry homeEntry(homePath.Path());
	node_ref homeNode;
	homeEntry.GetNodeRef(&homeNode);

	BEntry entry(&folder);
	while (entry.InitCheck() == B_OK) {
		Crumb crumb;
		crumb.visible = true;
		entry.GetRef(&crumb.ref);

		node_ref node;
		entry.GetNodeRef(&node);
		BDirectory directory(&entry);
		if (node == homeNode) {
			crumb.label = B_TRANSLATE("Home");
			fCrumbs.insert(fCrumbs.begin(), crumb);
			break;
		}
		// The package file systems mounted inside the boot volume, such as
		// ~/config and /boot/system, read as the folders they look like
		fs_info info;
		bool packageFS = fs_stat_dev(node.device, &info) == B_OK
			&& strcmp(info.fsh_name, "packagefs") == 0;
		if (directory.IsRootDirectory() && !packageFS) {
			// A volume's mount point: show the volume's name
			char name[B_FILE_NAME_LENGTH];
			BVolume volume(node.device);
			if (strcmp(crumb.ref.name, "/") == 0 || crumb.ref.name[0] == '\0')
				crumb.label = "/";
			else if (volume.GetName(name) == B_OK && name[0] != '\0')
				crumb.label = name;
			else
				crumb.label = crumb.ref.name;
			fCrumbs.insert(fCrumbs.begin(), crumb);
			break;
		}
		crumb.label = Utils::IsTrash(crumb.ref) ? B_TRANSLATE("Trash")
			: crumb.ref.name;
		fCrumbs.insert(fCrumbs.begin(), crumb);

		BEntry parent;
		if (entry.GetParent(&parent) != B_OK)
			break;
		entry = parent;
	}

	fHover = -1;
	_Layout();
	Invalidate();
}


void
PathBar::StartEditing()
{
	if (fTextControl != NULL) {
		fTextControl->MakeFocus(true);
		return;
	}

	fTextControl = new BTextControl("path", NULL,
		Utils::RefPath(fFolder).String(), new BMessage(kMsgPathEntered));
	BRect bounds = Bounds();
	fTextControl->MoveTo(bounds.LeftTop());
	fTextControl->ResizeTo(bounds.Width(), bounds.Height());
	AddChild(fTextControl);
	fTextControl->SetTarget(this);
	fTextControl->MakeFocus(true);
	fTextControl->TextView()->SelectAll();
	fTextControl->TextView()->AddFilter(new BMessageFilter(B_KEY_DOWN,
		escape_filter));
	Invalidate();
}


void
PathBar::StopEditing()
{
	if (fTextControl == NULL)
		return;
	BTextControl* control = fTextControl;
	fTextControl = NULL;
	control->RemoveSelf();
	delete control;
	Invalidate();
}


void
PathBar::Draw(BRect updateRect)
{
	if (fTextControl != NULL)
		return;

	BRect bounds = Bounds();
	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color field = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	float scale = Utils::Scale();

	BRect frame = bounds;
	be_control_look->DrawTextControlBorder(this, frame, updateRect, base);
	SetHighColor(field);
	FillRect(frame);

	font_height height;
	GetFontHeight(&height);
	float baseline = floorf((bounds.Height() + height.ascent
		- height.descent) / 2);
	SetLowColor(field);

	rgb_color dim = tint_color(field, B_DARKEN_3_TINT);
	if (fEllipsisFrame.IsValid()) {
		SetHighColor(dim);
		DrawString(B_UTF8_ELLIPSIS, BPoint(fEllipsisFrame.left + 4 * scale,
			baseline));
	}

	for (size_t i = 0; i < fCrumbs.size(); i++) {
		const Crumb& crumb = fCrumbs[i];
		if (!crumb.visible)
			continue;

		if ((int32)i == fHover) {
			SetHighColor(tint_color(field, B_DARKEN_1_TINT));
			FillRoundRect(crumb.frame.InsetByCopy(0, 3 * scale), 3 * scale,
				3 * scale);
			SetLowColor(HighColor());
		} else
			SetLowColor(field);

		bool last = i == fCrumbs.size() - 1;
		SetHighColor(text);
		if (last)
			SetFont(be_bold_font, B_FONT_FACE);
		BString label(crumb.label);
		TruncateString(&label, B_TRUNCATE_MIDDLE,
			crumb.frame.Width() - 8 * scale);
		DrawString(label.String(), BPoint(crumb.frame.left + 4 * scale,
			baseline));
		if (last)
			SetFont(be_plain_font, B_FONT_FACE);

		if (!last) {
			// A small chevron between crumbs
			float x = crumb.frame.right + 5 * scale;
			float y = (bounds.top + bounds.bottom) / 2;
			float s = 3 * scale;
			SetHighColor(dim);
			SetPenSize(ceilf(1.2f * scale));
			SetDrawingMode(B_OP_ALPHA);
			StrokeLine(BPoint(x - s / 2, y - s), BPoint(x + s / 2, y));
			StrokeLine(BPoint(x + s / 2, y), BPoint(x - s / 2, y + s));
			SetDrawingMode(B_OP_COPY);
			SetPenSize(1);
		}
	}
}


void
PathBar::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	if (fTextControl != NULL)
		fTextControl->ResizeTo(width, height);
	_Layout();
	Invalidate();
}


void
PathBar::MouseDown(BPoint where)
{
	int32 index = _CrumbAt(where);
	if (index >= 0) {
		BMessage message(MSG_GO_TO);
		message.AddRef("refs", &fCrumbs[index].ref);
		int32 buttons = 0;
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
		message.AddBool("tab", (buttons & B_TERTIARY_MOUSE_BUTTON) != 0);
		Window()->PostMessage(&message);
		return;
	}

	if (fEllipsisFrame.Contains(where)) {
		// Go to the deepest folder that doesn't fit
		for (int32 i = fCrumbs.size() - 1; i >= 0; i--) {
			if (!fCrumbs[i].visible) {
				BMessage message(MSG_GO_TO);
				message.AddRef("refs", &fCrumbs[i].ref);
				Window()->PostMessage(&message);
				return;
			}
		}
	}

	StartEditing();
}


void
PathBar::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	int32 hover = -1;
	if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW)
		hover = _CrumbAt(where);
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
}


void
PathBar::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && message->HasRef("refs")) {
		int32 index = _CrumbAt(ConvertFromScreen(message->DropPoint()));
		if (index >= 0 && index < (int32)fCrumbs.size() - 1) {
			BMessage drop(MSG_DROP_REFS);
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				drop.AddRef("refs", &ref);
			drop.AddRef("target", &fCrumbs[index].ref);
			drop.AddBool("copy", (modifiers() & B_OPTION_KEY) != 0);
			Window()->PostMessage(&drop);
		}
		fHover = -1;
		Invalidate();
		return;
	}

	switch (message->what) {
		case kMsgPathEntered:
		{
			if (fTextControl == NULL)
				break;
			BString path(fTextControl->Text());
			path.Trim();
			if (path.StartsWith("~")) {
				BPath home;
				find_directory(B_USER_DIRECTORY, &home);
				path.Replace("~", home.Path(), 1);
			}
			BMessage go(MSG_GO_TO_PATH);
			go.AddString("path", path);
			Window()->PostMessage(&go);
			StopEditing();
			break;
		}
		case kMsgPathCanceled:
			StopEditing();
			break;
		default:
			BView::MessageReceived(message);
	}
}


BSize
PathBar::MinSize()
{
	return BSize(80 * Utils::Scale(), PreferredSize().height);
}


BSize
PathBar::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, PreferredSize().height);
}


BSize
PathBar::PreferredSize()
{
	return BSize(400 * Utils::Scale(), ceilf(28 * Utils::Scale()));
}


void
PathBar::_Layout()
{
	BRect bounds = Bounds();
	float scale = Utils::Scale();
	float padding = 6 * scale;
	float chevron = 12 * scale;
	float available = bounds.Width() - 2 * padding;

	BFont bold(be_bold_font);
	std::vector<float> widths(fCrumbs.size());
	float total = 0;
	for (size_t i = 0; i < fCrumbs.size(); i++) {
		const BFont& font = i == fCrumbs.size() - 1 ? bold : *be_plain_font;
		widths[i] = std::min(font.StringWidth(fCrumbs[i].label.String())
			+ 8 * scale, 220 * scale);
		total += widths[i] + (i > 0 ? chevron : 0);
		fCrumbs[i].visible = true;
	}

	// Hide crumbs from the left, never the last one, until the rest fits
	float ellipsis = StringWidth(B_UTF8_ELLIPSIS) + 8 * scale + chevron;
	fEllipsisFrame = BRect();
	size_t first = 0;
	while (total > available && first + 1 < fCrumbs.size()) {
		fCrumbs[first].visible = false;
		total -= widths[first] + chevron;
		if (first == 0)
			total += ellipsis;
		first++;
	}

	float x = bounds.left + padding;
	if (first > 0) {
		fEllipsisFrame.Set(x, bounds.top, x + ellipsis - chevron,
			bounds.bottom);
		x += ellipsis;
	}
	for (size_t i = first; i < fCrumbs.size(); i++) {
		float width = std::min(widths[i], bounds.right - padding - x);
		fCrumbs[i].frame.Set(x, bounds.top + 1, x + width,
			bounds.bottom - 1);
		x += width + chevron;
	}
}


int32
PathBar::_CrumbAt(BPoint where) const
{
	for (size_t i = 0; i < fCrumbs.size(); i++) {
		if (fCrumbs[i].visible && fCrumbs[i].frame.Contains(where))
			return i;
	}
	return -1;
}
