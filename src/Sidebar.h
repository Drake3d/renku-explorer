/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef SIDEBAR_H
#define SIDEBAR_H


#include <Entry.h>
#include <String.h>
#include <View.h>

#include <vector>


class BBitmap;


// Places, favorite folders and volumes down the left of the window
class Sidebar : public BView {
public:
								Sidebar();
	virtual						~Sidebar();

			void				SetCurrent(const entry_ref& folder);
			void				ReloadFavorites();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
	enum item_kind {
		ITEM_HEADER,
		ITEM_PLACE,
		ITEM_FAVORITE,
		ITEM_TRASH,
		ITEM_VOLUME
	};

	struct Item {
		item_kind	kind;
		BString		label;
		entry_ref	ref;
		dev_t		device;
		BBitmap*	icon;
		BRect		frame;
	};

			void				_Rebuild();
			void				_AddPlace(item_kind kind, const char* label,
									const entry_ref& ref);
			void				_Layout();
			void				_Clear();
			int32				_ItemAt(BPoint where) const;
			void				_ShowContextMenu(BPoint where, int32 index);

			std::vector<Item>	fItems;
			entry_ref			fCurrent;
			int32				fHover;
			int32				fDropTarget;
			float				fLayoutWidth;
				// The width the items were laid out for
};


#endif	// SIDEBAR_H
