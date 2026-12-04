/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef PATH_BAR_H
#define PATH_BAR_H


#include <Entry.h>
#include <String.h>
#include <View.h>

#include <vector>


class BTextControl;


// Breadcrumbs of the current folder; click one to go there, drop files on
// one to move them there. Click the empty part, or press Command-L, to type
// a path instead.
class PathBar : public BView {
public:
								PathBar();

			void				SetFolder(const entry_ref& folder);
			void				StartEditing();
			void				StopEditing();
			bool				IsEditing() const
									{ return fTextControl != NULL; }

	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
	struct Crumb {
		BString		label;
		entry_ref	ref;
		BRect		frame;
		bool		visible;
	};

			void				_Layout();
			int32				_CrumbAt(BPoint where) const;

			entry_ref			fFolder;
			std::vector<Crumb>	fCrumbs;
			BRect				fEllipsisFrame;
			int32				fHover;
			BTextControl*		fTextControl;
};


#endif	// PATH_BAR_H
