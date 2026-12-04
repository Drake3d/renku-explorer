/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef TAB_BAR_H
#define TAB_BAR_H


#include <String.h>
#include <View.h>

#include <vector>


// The row of tabs above the files, one per open folder, with a button to
// add one. Middle-click a tab or its x to close it.
class TabBar : public BView {
public:
								TabBar();

			void				AddTab(const char* label);
			void				RemoveTab(int32 index);
			void				SetLabel(int32 index, const char* label);
			void				Select(int32 index);
			int32				Selected() const { return fSelected; }
			int32				CountTabs() const { return fLabels.size(); }

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				_TabWidth() const;
			BRect				_TabFrame(int32 index) const;
			BRect				_CloseFrame(int32 index) const;
			BRect				_AddFrame() const;

			std::vector<BString> fLabels;
			int32				fSelected;
			int32				fHover;
			bool				fHoverClose;
};


#endif	// TAB_BAR_H
