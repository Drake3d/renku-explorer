/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "PreviewView.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <File.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Path.h>
#include <ScrollView.h>
#include <TextView.h>
#include <TranslationUtils.h>

#include <algorithm>
#include <new>
#include <string.h>

#include "Messages.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PreviewView"


static const off_t kMaxThumbnailFileSize = 64 * 1024 * 1024;
static const size_t kTextPreviewSize = 16 * 1024;


struct ThumbnailJob {
	entry_ref	ref;
	BMessenger	target;
	int32		generation;
};


static status_t
load_thumbnail(void* data)
{
	ThumbnailJob* job = (ThumbnailJob*)data;
	BBitmap* bitmap = BTranslationUtils::GetBitmap(&job->ref);
	if (bitmap != NULL) {
		BMessage message(MSG_THUMBNAIL_LOADED);
		message.AddPointer("bitmap", bitmap);
		message.AddInt32("generation", job->generation);
		if (job->target.SendMessage(&message) != B_OK)
			delete bitmap;
	}
	delete job;
	return B_OK;
}


static bool
is_text_type(const BString& type)
{
	return type.StartsWith("text/") || type == "application/json"
		|| type == "application/xml" || type == "application/javascript"
		|| type == "application/x-sh" || type == "application/x-perl"
		|| type == "application/x-python";
}


PreviewView::PreviewView()
	:
	BView("preview", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fHasRef(false),
	fShowHidden(false),
	fIcon(NULL),
	fThumbnail(NULL),
	fGeneration(0)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fTextView = new BTextView("text");
	fTextView->MakeEditable(false);
	fTextView->SetWordWrap(true);
	fTextView->SetInsets(4, 4, 4, 4);
	BFont font(be_fixed_font);
	font.SetSize(be_plain_font->Size() * 0.9f);
	fTextView->SetFontAndColor(&font);
	fTextScroll = new BScrollView("text scroll", fTextView, 0, false, true);
	AddChild(fTextScroll);
	fTextScroll->Hide();
}


PreviewView::~PreviewView()
{
	delete fIcon;
	delete fThumbnail;
}


void
PreviewView::ShowEntry(const entry_ref& ref, const char* kind,
	const char* knownType, bool typeGuessed, const char* name)
{
	_Reset();
	fRef = ref;
	fHasRef = true;
	fName = name != NULL ? name : ref.name;
	fKind = kind;

	BEntry entry(&ref, true);
	struct stat st = {};
	if (entry.GetStat(&st) == B_OK) {
		if (!S_ISDIR(st.st_mode))
			fSize = Utils::FormatSize(st.st_size);
		else {
			entry_ref folder;
			entry.GetRef(&folder);
			int32 count = Utils::CountItems(folder, fShowHidden);
			fSize.SetToFormat(count == 1 ? B_TRANSLATE("1 item")
				: B_TRANSLATE("%" B_PRId32 " items"), count);
		}
		fModified = Utils::FormatDate(st.st_mtime);
		fCreated = Utils::FormatDate(st.st_crtime);
	}

	BPath path(&ref);
	BPath parent;
	if (path.InitCheck() == B_OK && path.GetParent(&parent) == B_OK)
		fLocation = parent.Path();

	BString type(knownType);
	if (knownType == NULL) {
		BNode node(&ref);
		BNodeInfo info(&node);
		char typeBuffer[B_MIME_TYPE_LENGTH];
		if (info.InitCheck() == B_OK && info.GetType(typeBuffer) == B_OK)
			type = typeBuffer;
		else if (!S_ISDIR(st.st_mode)) {
			// Files copied from other systems often have no type
			BMimeType mimeType;
			if (BMimeType::GuessMimeType(&ref, &mimeType) == B_OK) {
				type = mimeType.Type();
				typeGuessed = true;
			}
		}
	}

	int32 size = (int32)ceilf(96 * Utils::Scale());
	fIcon = new(std::nothrow) BBitmap(BRect(0, 0, size - 1, size - 1),
		B_RGBA32);
	if (fIcon != NULL && Utils::GetIcon(ref, type.String(), typeGuessed,
			fIcon, (icon_size)size) != B_OK) {
		delete fIcon;
		fIcon = NULL;
	}

	if (!S_ISDIR(st.st_mode) && type.StartsWith("image/")
		&& st.st_size <= kMaxThumbnailFileSize) {
		ThumbnailJob* job = new(std::nothrow) ThumbnailJob;
		if (job != NULL) {
			job->ref = ref;
			job->target = BMessenger(this);
			job->generation = fGeneration;
			thread_id thread = spawn_thread(load_thumbnail, "thumbnail",
				B_LOW_PRIORITY, job);
			if (thread < 0 || resume_thread(thread) != B_OK)
				delete job;
		}
	}

	if (!S_ISDIR(st.st_mode) && is_text_type(type)) {
		BFile file(&ref, B_READ_ONLY);
		char* buffer = new(std::nothrow) char[kTextPreviewSize + 1];
		if (buffer != NULL && file.InitCheck() == B_OK) {
			ssize_t read = file.Read(buffer, kTextPreviewSize);
			if (read > 0 && memchr(buffer, '\0', read) == NULL) {
				buffer[read] = '\0';
				fTextView->SetText(buffer, read);
				fTextScroll->Show();
				_LayoutText();
			}
		}
		delete[] buffer;
	}

	Invalidate();
}


void
PreviewView::ShowSummary(int32 count, off_t size)
{
	_Reset();
	fSummary.SetToFormat(B_TRANSLATE("%" B_PRId32 " items selected"), count);
	if (size > 0)
		fSize = Utils::FormatSize(size);
	Invalidate();
}


void
PreviewView::Clear()
{
	_Reset();
	Invalidate();
}


void
PreviewView::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	float scale = Utils::Scale();
	float padding = 14 * scale;
	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);

	SetHighColor(tint_color(base, B_DARKEN_2_TINT));
	StrokeLine(bounds.LeftTop(), bounds.LeftBottom());

	SetLowColor(base);
	float y = padding;

	if (fSummary.Length() > 0) {
		SetHighColor(text);
		SetFont(be_bold_font);
		DrawString(fSummary.String(), BPoint(padding, y + 20 * scale));
		SetFont(be_plain_font);
		y += 30 * scale;
		if (fSize.Length() > 0)
			_DrawLine(B_TRANSLATE("Size"), fSize, y);
		return;
	}
	if (!fHasRef)
		return;

	// The picture, a thumbnail for images
	float pictureSize = std::min(bounds.Width() - 2 * padding,
		200 * scale);
	BRect picture(0, 0, pictureSize - 1, pictureSize - 1);
	BBitmap* bitmap = fThumbnail != NULL ? fThumbnail : fIcon;
	if (bitmap != NULL) {
		BRect source = bitmap->Bounds();
		float factor = std::min(pictureSize / (source.Width() + 1),
			pictureSize / (source.Height() + 1));
		if (fThumbnail == NULL)
			factor = std::min(factor, 1.0f);
		float width = (source.Width() + 1) * factor;
		float height = (source.Height() + 1) * factor;
		picture.Set(0, 0, width - 1, height - 1);
		picture.OffsetTo(floorf((bounds.Width() - width) / 2), y);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(bitmap, source, picture, B_FILTER_BITMAP_BILINEAR);
		SetDrawingMode(B_OP_COPY);
		y = picture.bottom + 12 * scale;
	}

	// The name, centered, on up to three lines
	SetFont(be_bold_font);
	SetHighColor(text);
	font_height height;
	GetFontHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float width = bounds.Width() - 2 * padding;
	BString rest(fName);
	for (int32 i = 0; i < 3 && rest.Length() > 0; i++) {
		BString part(rest);
		if (i < 2 && StringWidth(part) > width) {
			int32 chars = part.CountChars();
			int32 fit = 1;
			for (int32 c = 1; c <= chars; c++) {
				BString test;
				part.CopyCharsInto(test, 0, c);
				if (StringWidth(test) > width)
					break;
				fit = c;
			}
			part.TruncateChars(fit);
			rest.RemoveChars(0, fit);
		} else {
			TruncateString(&part, B_TRUNCATE_MIDDLE, width);
			rest = "";
		}
		y += line;
		DrawString(part.String(), BPoint(floorf((bounds.Width()
			- StringWidth(part)) / 2), y));
	}
	SetFont(be_plain_font);
	y += line;

	_DrawLine(B_TRANSLATE("Kind"), fKind, y);
	if (fSize.Length() > 0)
		_DrawLine(B_TRANSLATE("Size"), fSize, y);
	_DrawLine(B_TRANSLATE("Modified"), fModified, y, true);
	_DrawLine(B_TRANSLATE("Created"), fCreated, y, true);
	_DrawLine(B_TRANSLATE("Where"), fLocation, y);
}


void
PreviewView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_LayoutText();
}


void
PreviewView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_THUMBNAIL_LOADED:
		{
			BBitmap* bitmap = NULL;
			int32 generation = -1;
			message->FindPointer("bitmap", (void**)&bitmap);
			message->FindInt32("generation", &generation);
			if (bitmap == NULL)
				break;
			if (generation != fGeneration) {
				delete bitmap;
				break;
			}
			delete fThumbnail;
			fThumbnail = bitmap;
			_LayoutText();
			Invalidate();
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


BSize
PreviewView::MinSize()
{
	return BSize(160 * Utils::Scale(), 100);
}


BSize
PreviewView::PreferredSize()
{
	return BSize(240 * Utils::Scale(), 300);
}


void
PreviewView::_Reset()
{
	fGeneration++;
	fHasRef = false;
	fName = fKind = fSize = fModified = fCreated = fLocation = fSummary = "";
	delete fIcon;
	fIcon = NULL;
	delete fThumbnail;
	fThumbnail = NULL;
	if (!fTextScroll->IsHidden(fTextScroll))
		fTextScroll->Hide();
	fTextView->SetText("");
}


void
PreviewView::_LayoutText()
{
	if (fTextScroll->IsHidden(fTextScroll))
		return;

	float scale = Utils::Scale();
	BRect bounds = Bounds();
	float top = _InfoBottom() + 8 * scale;
	float padding = 10 * scale;
	if (bounds.bottom - padding - top < 60 * scale)
		top = bounds.bottom - padding - 60 * scale;
	fTextScroll->MoveTo(padding, top);
	fTextScroll->ResizeTo(bounds.Width() - 2 * padding,
		bounds.bottom - padding - top);
}


float
PreviewView::_InfoBottom()
{
	// Where the details end: the picture, the name and five lines
	float scale = Utils::Scale();
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float pictureSize = std::min(Bounds().Width() - 28 * scale, 200 * scale);
	if (fThumbnail == NULL)
		pictureSize = std::min(pictureSize, 96 * scale);
	// Dates too long for the line take a second one
	int32 lines = 5;
	BString first, second;
	if (_SplitValue(fModified, first, second))
		lines++;
	if (_SplitValue(fCreated, first, second))
		lines++;
	return 14 * scale + pictureSize + 12 * scale + line * 2
		+ lines * (line + 4 * scale) + line;
}


float
PreviewView::_LabelWidth()
{
	float labelWidth = 0;
	const char* labels[] = { B_TRANSLATE("Kind"), B_TRANSLATE("Size"),
		B_TRANSLATE("Modified"), B_TRANSLATE("Created"), B_TRANSLATE("Where") };
	for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++)
		labelWidth = std::max(labelWidth, be_plain_font->StringWidth(labels[i]));
	return labelWidth + 10 * Utils::Scale();
}


bool
PreviewView::_SplitValue(const BString& value, BString& first,
	BString& second)
{
	// A value too wide for its line breaks after its last comma or space,
	// so a date keeps whole its date and its time
	float width = Bounds().Width() - 28 * Utils::Scale() - _LabelWidth();
	if (value.Length() == 0 || be_plain_font->StringWidth(value) <= width)
		return false;

	int32 split = value.FindLast(", ");
	int32 skip = 2;
	if (split < 0) {
		split = value.FindLast(' ');
		skip = 1;
	}
	if (split <= 0)
		return false;

	value.CopyInto(first, 0, split);
	value.CopyInto(second, split + skip, value.Length() - split - skip);
	return true;
}


void
PreviewView::_DrawLine(const char* label, const char* value, float& y,
	bool wrap)
{
	if (value == NULL || value[0] == '\0')
		return;

	float scale = Utils::Scale();
	float padding = 14 * scale;
	BRect bounds = Bounds();
	font_height height;
	GetFontHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	y += line + 4 * scale;

	float labelWidth = _LabelWidth();
	SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_3_TINT));
	BString labelText(label);
	TruncateString(&labelText, B_TRUNCATE_END, labelWidth - 6 * scale);
	DrawString(labelText.String(), BPoint(padding, y));

	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	float width = bounds.Width() - 2 * padding - labelWidth;
	BString valueText(value);
	BString first, second;
	if (wrap && _SplitValue(valueText, first, second)) {
		TruncateString(&first, B_TRUNCATE_END, width);
		DrawString(first.String(), BPoint(padding + labelWidth, y));
		y += line;
		valueText = second;
	}
	TruncateString(&valueText, B_TRUNCATE_MIDDLE, width);
	DrawString(valueText.String(), BPoint(padding + labelWidth, y));
}


void
PreviewView::SetShowHidden(bool show)
{
	fShowHidden = show;
}
