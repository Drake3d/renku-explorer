/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "ToolButton.h"

#include <ControlLook.h>
#include <Window.h>

#include "Utils.h"


ToolButton::ToolButton(const char* name, tool_glyph glyph, BMessage* message,
	const char* toolTip)
	:
	BControl(name, NULL, message, B_WILL_DRAW),
	fGlyph(glyph),
	fToggle(false),
	fHover(false),
	fPressed(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetFlags(Flags() & ~B_NAVIGABLE);
	if (toolTip != NULL)
		SetToolTip(toolTip);
}


void
ToolButton::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	bool on = fToggle && Value() == B_CONTROL_ON;

	if (IsEnabled() && (fHover || fPressed || on)) {
		uint32 flags = 0;
		if (fPressed || on)
			flags |= BControlLook::B_ACTIVATED;
		if (fHover)
			flags |= BControlLook::B_HOVER;
		BRect frame = bounds;
		be_control_look->DrawButtonFrame(this, frame, updateRect, base, base,
			flags);
		be_control_look->DrawButtonBackground(this, frame, updateRect, base,
			flags);
	}

	rgb_color color = ui_color(B_PANEL_TEXT_COLOR);
	if (!IsEnabled())
		color = tint_color(base, B_DISABLED_LABEL_TINT);
	_DrawGlyph(bounds, color);
}


void
ToolButton::MouseDown(BPoint where)
{
	if (!IsEnabled())
		return;
	fPressed = true;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	Invalidate();
}


void
ToolButton::MouseUp(BPoint where)
{
	if (!fPressed)
		return;
	fPressed = false;
	Invalidate();
	if (Bounds().Contains(where)) {
		if (fToggle)
			SetValue(Value() == B_CONTROL_ON ? B_CONTROL_OFF : B_CONTROL_ON);
		Invoke();
	}
}


void
ToolButton::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	bool hover = transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW;
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
}


BSize
ToolButton::MinSize()
{
	float size = ceilf(28 * Utils::Scale());
	return BSize(size, size);
}


BSize
ToolButton::MaxSize()
{
	return MinSize();
}


BSize
ToolButton::PreferredSize()
{
	return MinSize();
}


void
ToolButton::_DrawGlyph(BRect frame, rgb_color color)
{
	float scale = Utils::Scale();
	BPoint center((frame.left + frame.right) / 2,
		(frame.top + frame.bottom) / 2);
	float s = 5 * scale;

	SetHighColor(color);
	SetPenSize(ceilf(1.6f * scale));
	SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	SetDrawingMode(B_OP_ALPHA);

	switch (fGlyph) {
		case GLYPH_BACK:
			StrokeLine(center + BPoint(s * 0.5f, -s), center
				+ BPoint(-s * 0.5f, 0));
			StrokeLine(center + BPoint(-s * 0.5f, 0), center
				+ BPoint(s * 0.5f, s));
			break;
		case GLYPH_FORWARD:
			StrokeLine(center + BPoint(-s * 0.5f, -s), center
				+ BPoint(s * 0.5f, 0));
			StrokeLine(center + BPoint(s * 0.5f, 0), center
				+ BPoint(-s * 0.5f, s));
			break;
		case GLYPH_UP:
			StrokeLine(center + BPoint(-s, s * 0.1f), center
				+ BPoint(0, -s * 0.9f));
			StrokeLine(center + BPoint(0, -s * 0.9f), center
				+ BPoint(s, s * 0.1f));
			StrokeLine(center + BPoint(0, -s * 0.9f), center
				+ BPoint(0, s * 1.1f));
			break;
		case GLYPH_GRID:
		{
			float cell = s * 0.8f;
			float gap = s * 0.4f;
			for (int x = 0; x < 2; x++) {
				for (int y = 0; y < 2; y++) {
					BPoint leftTop = center + BPoint(-cell - gap / 2
						+ x * (cell + gap), -cell - gap / 2 + y * (cell + gap));
					FillRoundRect(BRect(leftTop, leftTop + BPoint(cell, cell)),
						1.5f * scale, 1.5f * scale);
				}
			}
			break;
		}
		case GLYPH_LIST:
			for (int i = -1; i <= 1; i++) {
				float y = center.y + i * s * 0.8f;
				FillEllipse(BPoint(center.x - s, y), 1.1f * scale,
					1.1f * scale);
				StrokeLine(BPoint(center.x - s * 0.4f, y),
					BPoint(center.x + s * 1.1f, y));
			}
			break;
		case GLYPH_PREVIEW:
		{
			BRect box(center.x - s * 1.2f, center.y - s, center.x + s * 1.2f,
				center.y + s);
			SetPenSize(ceilf(1.2f * scale));
			StrokeRoundRect(box, 2 * scale, 2 * scale);
			float split = center.x + s * 0.3f;
			StrokeLine(BPoint(split, box.top), BPoint(split, box.bottom));
			break;
		}
		case GLYPH_MENU:
			for (int i = -1; i <= 1; i++) {
				FillEllipse(center + BPoint(i * s * 0.8f, 0), 1.4f * scale,
					1.4f * scale);
			}
			break;
		case GLYPH_NEW_FOLDER:
		{
			SetPenSize(ceilf(1.2f * scale));
			BRect folder(center.x - s * 1.2f, center.y - s * 0.7f,
				center.x + s * 1.2f, center.y + s);
			StrokeRoundRect(folder, 1.5f * scale, 1.5f * scale);
			StrokeLine(BPoint(folder.left + s * 0.2f, folder.top),
				BPoint(folder.left + s * 0.6f, folder.top - s * 0.4f));
			StrokeLine(BPoint(folder.left + s * 0.6f, folder.top - s * 0.4f),
				BPoint(folder.left + s * 1.1f, folder.top - s * 0.4f));
			BPoint plus(center.x, center.y + s * 0.15f);
			StrokeLine(plus + BPoint(-s * 0.5f, 0), plus + BPoint(s * 0.5f, 0));
			StrokeLine(plus + BPoint(0, -s * 0.5f), plus + BPoint(0, s * 0.5f));
			break;
		}
	}

	SetDrawingMode(B_OP_COPY);
	SetPenSize(1);
}
