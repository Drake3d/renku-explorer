/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef PREVIEW_VIEW_H
#define PREVIEW_VIEW_H


#include <Entry.h>
#include <Locker.h>
#include <OS.h>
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
			void				RefreshStats();
									// Reads the shown entry's size and dates
									// again, keeping the rest; a folder keeps
									// its old count until the new one is in
			void				SetShowHidden(bool show);
									// Whether folder sizes count hidden
									// entries, as the file list shows them
			void				Clear();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			void				_Request(const entry_ref& ref, bool count,
									bool thumbnail);
	static	status_t			_Worker(void* data);
			void				_Work();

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

			// One thread counts folders and decodes pictures, the latest
			// request first; older requests are dropped
			BLocker				fWorkLock;
			sem_id				fWorkSemaphore;
			thread_id			fWorkThread;
			bool				fWorkQuit;
			int32				fWorkStop;
			bool				fRequestPending;
			entry_ref			fRequestRef;
			int32				fRequestGeneration;
			bool				fRequestCount;
			bool				fRequestShowHidden;
			bool				fRequestThumbnail;
			BBitmap*			fResultBitmap;
			int32				fResultGeneration;
};


#endif	// PREVIEW_VIEW_H
