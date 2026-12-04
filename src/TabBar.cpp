/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "TabBar.h"

#include <Catalog.h>
#include <Window.h>

#include <algorithm>

#include "Messages.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TabBar"


TabBar::TabBar()
	:
	BView("tab bar", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fSelected(-1),
	fHover(-1),
	fHoverClose(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
TabBar::AddTab(const char* label)
{
	fLabels.push_back(label);
	Invalidate();
}


void
TabBar::RemoveTab(int32 index)
{
	if (index < 0 || index >= (int32)fLabels.size())
		return;
	fLabels.erase(fLabels.begin() + index);
	if (fSelected >= (int32)fLabels.size())
		fSelected = fLabels.size() - 1;
	fHover = -1;
	Invalidate();
}


void
TabBar::SetLabel(int32 index, const char* label)
{
	if (index < 0 || index >= (int32)fLabels.size())
		return;
	fLabels[index] = label;
	Invalidate();
}


void
TabBar::Select(int32 index)
{
	fSelected = index;
	Invalidate();
}


void
TabBar::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	float scale = Utils::Scale();
	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color active = ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color line = tint_color(base, B_DARKEN_2_TINT);

	SetHighColor(tint_color(base, 1.04f));
	FillRect(bounds);

	font_height height;
	GetFontHeight(&height);
	float radius = 6 * scale;

	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		BRect frame = _TabFrame(i);
		bool selected = i == fSelected;

		if (selected || i == fHover) {
			SetHighColor(selected ? active : tint_color(base, B_DARKEN_1_TINT));
			BRect fill = frame;
			fill.bottom += radius;
			FillRoundRect(fill, radius, radius);
			if (selected) {
				SetHighColor(line);
				StrokeRoundRect(fill, radius, radius);
			}
		} else if (i + 1 != fSelected && i + 1 < (int32)fLabels.size()) {
			// A short divider between tabs that aren't highlighted
			SetHighColor(line);
			StrokeLine(BPoint(frame.right, frame.top + 6 * scale),
				BPoint(frame.right, frame.bottom - 6 * scale));
		}

		BRect close = _CloseFrame(i);
		BString label(fLabels[i]);
		float maxWidth = close.left - frame.left - 14 * scale;
		TruncateString(&label, B_TRUNCATE_END, maxWidth);
		SetHighColor(selected ? ui_color(B_LIST_ITEM_TEXT_COLOR) : text);
		SetLowColor(selected ? active : base);
		float baseline = floorf((frame.top + frame.bottom + height.ascent
			- height.descent) / 2);
		DrawString(label.String(), BPoint(frame.left + 10 * scale, baseline));

		if (selected || i == fHover) {
			if (i == fHover && fHoverClose) {
				SetHighColor(tint_color(selected ? active : base,
					B_DARKEN_2_TINT));
				FillEllipse(close);
			}
			SetHighColor(tint_color(text, B_LIGHTEN_1_TINT));
			SetPenSize(ceilf(1.2f * scale));
			BRect x = close.InsetByCopy(4 * scale, 4 * scale);
			SetDrawingMode(B_OP_ALPHA);
			StrokeLine(x.LeftTop(), x.RightBottom());
			StrokeLine(x.LeftBottom(), x.RightTop());
			SetDrawingMode(B_OP_COPY);
			SetPenSize(1);
		}
	}

	// The line under the tabs, open below the selected one
	SetHighColor(line);
	BRect selectedFrame = _TabFrame(fSelected);
	if (fSelected >= 0) {
		StrokeLine(BPoint(bounds.left, bounds.bottom),
			BPoint(selectedFrame.left, bounds.bottom));
		StrokeLine(BPoint(selectedFrame.right, bounds.bottom),
			BPoint(bounds.right, bounds.bottom));
		SetHighColor(active);
		StrokeLine(BPoint(selectedFrame.left + 1, bounds.bottom),
			BPoint(selectedFrame.right - 1, bounds.bottom));
	} else
		StrokeLine(bounds.LeftBottom(), bounds.RightBottom());

	// The new tab button
	BRect add = _AddFrame();
	SetHighColor(text);
	SetPenSize(ceilf(1.4f * scale));
	BPoint center((add.left + add.right) / 2, (add.top + add.bottom) / 2);
	float s = 5 * scale;
	SetDrawingMode(B_OP_ALPHA);
	StrokeLine(center - BPoint(s, 0), center + BPoint(s, 0));
	StrokeLine(center - BPoint(0, s), center + BPoint(0, s));
	SetDrawingMode(B_OP_COPY);
	SetPenSize(1);
}


void
TabBar::MouseDown(BPoint where)
{
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	Window()->CurrentMessage()->FindInt32("buttons", &buttons);

	if (_AddFrame().Contains(where)) {
		Window()->PostMessage(MSG_NEW_TAB);
		return;
	}

	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		if (!_TabFrame(i).Contains(where))
			continue;
		BMessage message(MSG_SELECT_TAB);
		if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0
			|| _CloseFrame(i).Contains(where))
			message.what = MSG_CLOSE_TAB;
		message.AddInt32("index", i);
		Window()->PostMessage(&message);
		return;
	}
}


void
TabBar::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	int32 hover = -1;
	bool hoverClose = false;
	if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW) {
		for (int32 i = 0; i < (int32)fLabels.size(); i++) {
			if (_TabFrame(i).Contains(where)) {
				hover = i;
				hoverClose = _CloseFrame(i).Contains(where);
			}
		}
	}

	if (dragMessage != NULL && hover >= 0 && hover != fSelected) {
		// Switch tabs while dragging files over them
		BMessage message(MSG_SELECT_TAB);
		message.AddInt32("index", hover);
		Window()->PostMessage(&message);
	}

	if (hover != fHover || hoverClose != fHoverClose) {
		fHover = hover;
		fHoverClose = hoverClose;
		Invalidate();
	}
}


BSize
TabBar::MinSize()
{
	return BSize(100, PreferredSize().height);
}


BSize
TabBar::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, PreferredSize().height);
}


BSize
TabBar::PreferredSize()
{
	font_height height;
	GetFontHeight(&height);
	return BSize(400, ceilf(height.ascent + height.descent + 16
		* Utils::Scale()));
}


float
TabBar::_TabWidth() const
{
	float scale = Utils::Scale();
	float available = Bounds().Width() - _AddFrame().Width() - 12 * scale;
	if (fLabels.empty())
		return 0;
	return std::max(60 * scale, std::min(220 * scale,
		available / fLabels.size()));
}


BRect
TabBar::_TabFrame(int32 index) const
{
	if (index < 0 || index >= (int32)fLabels.size())
		return BRect();
	float scale = Utils::Scale();
	float width = _TabWidth();
	BRect bounds = Bounds();
	float left = bounds.left + 6 * scale + index * width;
	return BRect(left, bounds.top + 4 * scale, left + width - 1,
		bounds.bottom);
}


BRect
TabBar::_CloseFrame(int32 index) const
{
	BRect frame = _TabFrame(index);
	float scale = Utils::Scale();
	float size = 16 * scale;
	float top = floorf((frame.top + frame.bottom - size) / 2);
	return BRect(frame.right - size - 6 * scale, top,
		frame.right - 6 * scale, top + size);
}


BRect
TabBar::_AddFrame() const
{
	BRect bounds = Bounds();
	float scale = Utils::Scale();
	float size = 24 * scale;
	float left = bounds.left + 6 * scale
		+ fLabels.size() * std::max(60 * scale, std::min(220 * scale,
			(bounds.Width() - size - 12 * scale)
				/ std::max((size_t)1, fLabels.size())));
	left = std::min(left, bounds.right - size - 4 * scale);
	float top = floorf((bounds.top + 4 * scale + bounds.bottom - size) / 2);
	return BRect(left + 4 * scale, top, left + 4 * scale + size, top + size);
}
