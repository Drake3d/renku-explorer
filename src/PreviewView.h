/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef PREVIEW_VIEW_H
#define PREVIEW_VIEW_H


#include <Entry.h>
#include <String.h>
#include <View.h>


class BBitmap;
class BScrollView;
class BTextView;


// Shows the selected file: a picture of it, its details, and the start of
// it when it's text
class PreviewView : public BView {
public:
								PreviewView();
	virtual						~PreviewView();

			void				ShowEntry(const entry_ref& ref,
									const char* kind,
									const char* type = NULL,
									bool typeGuessed = false,
									const char* name = NULL);
									// type is the entry's MIME type when the
									// caller already knows it; name replaces
									// the entry's name in the title
			void				ShowSummary(int32 count, off_t size);
			void				SetShowHidden(bool show);
									// Whether folder sizes count hidden
									// entries, as the file list shows them
			void				Clear();

	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			void				_Reset();
			void				_LayoutText();
			float				_InfoBottom();
			float				_LabelWidth();
			bool				_SplitValue(const BString& value,
									BString& first, BString& second);
			void				_DrawLine(const char* label,
									const char* value, float& y,
									bool wrap = false);

			entry_ref			fRef;
			bool				fHasRef;
			bool				fShowHidden;
			BString				fName;
			BString				fKind;
			BString				fSize;
			BString				fModified;
			BString				fCreated;
			BString				fLocation;
			BString				fSummary;
			BBitmap*			fIcon;
			BBitmap*			fThumbnail;
			int32				fGeneration;
			BTextView*			fTextView;
			BScrollView*		fTextScroll;
};


#endif	// PREVIEW_VIEW_H
