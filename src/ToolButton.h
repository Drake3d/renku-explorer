/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef TOOL_BUTTON_H
#define TOOL_BUTTON_H


#include <Control.h>


enum tool_glyph {
	GLYPH_BACK,
	GLYPH_FORWARD,
	GLYPH_UP,
	GLYPH_GRID,
	GLYPH_LIST,
	GLYPH_PREVIEW,
	GLYPH_MENU,
	GLYPH_NEW_FOLDER
};


// A flat toolbar button that draws its own symbol; it only shows a frame
// while the pointer is over it or while it's switched on.
class ToolButton : public BControl {
public:
								ToolButton(const char* name, tool_glyph glyph,
									BMessage* message,
									const char* toolTip = NULL);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			void				SetToggle(bool toggle) { fToggle = toggle; }

private:
			void				_DrawGlyph(BRect frame, rgb_color color);

			tool_glyph			fGlyph;
			bool				fToggle;
			bool				fHover;
			bool				fPressed;
};


#endif	// TOOL_BUTTON_H
