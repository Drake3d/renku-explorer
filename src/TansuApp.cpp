/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include <AboutWindow.h>
#include <Application.h>
#include <Catalog.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Screen.h>

#include "TansuWindow.h"
#include "Messages.h"
#include "Settings.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TansuApp"


class TansuApp : public BApplication {
public:
	TansuApp()
		:
		BApplication(APP_SIGNATURE),
		fWindowCount(0)
	{
		Settings::Load();
	}

	virtual void ArgvReceived(int32 argc, char** argv)
	{
		BMessage refs(B_REFS_RECEIVED);
		for (int32 i = 1; i < argc; i++) {
			BEntry entry(argv[i], true);
			entry_ref ref;
			if (entry.Exists() && entry.GetRef(&ref) == B_OK)
				refs.AddRef("refs", &ref);
		}
		if (!refs.IsEmpty())
			RefsReceived(&refs);
	}

	virtual void RefsReceived(BMessage* message)
	{
		entry_ref ref;
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
			BEntry entry(&ref, true);
			if (entry.IsDirectory()) {
				entry.GetRef(&ref);
				_OpenWindow(ref, NULL);
				continue;
			}
			// A file: show it selected in its folder
			BEntry parent;
			entry_ref parentRef;
			if (entry.GetParent(&parent) == B_OK
				&& parent.GetRef(&parentRef) == B_OK)
				_OpenWindow(parentRef, ref.name);
		}
	}

	virtual bool QuitRequested()
	{
		if (!TansuWindow::ConfirmStopOperations())
			return false;
		return BApplication::QuitRequested();
	}

	virtual void ReadyToRun()
	{
		if (fWindowCount == 0)
			_OpenWindow(_Home(), NULL);
	}

	virtual void AboutRequested()
	{
		BAboutWindow* about = new BAboutWindow(
			B_TRANSLATE_SYSTEM_NAME("Tansu"), APP_SIGNATURE);
		about->AddDescription(B_TRANSLATE("A file manager for RenkuOS. "
			"Browse and organize your files: a sidebar of places and "
			"volumes, tabs, breadcrumbs, search, icon and list views, and a "
			"preview of the selected file."));
		about->AddCopyright(2026, "RenkuOS contributors");
		about->Show();
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case MSG_NEW_WINDOW:
			{
				entry_ref ref;
				if (message->FindRef("refs", &ref) != B_OK)
					ref = _Home();
				_OpenWindow(ref, NULL);
				break;
			}

			case B_SILENT_RELAUNCH:
				// Launched again, from Deskbar perhaps: a new window
				_OpenWindow(_Home(), NULL);
				break;

			case MSG_WINDOW_CLOSED:
				if (--fWindowCount <= 0)
					PostMessage(B_QUIT_REQUESTED);
				break;

			case MSG_FAVORITES_CHANGED:
				for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
					if (dynamic_cast<TansuWindow*>(window) != NULL)
						window->PostMessage(MSG_FAVORITES_CHANGED);
				}
				break;

			default:
				BApplication::MessageReceived(message);
		}
	}

private:
	entry_ref _Home()
	{
		BPath path;
		entry_ref ref;
		if (find_directory(B_USER_DIRECTORY, &path) == B_OK)
			get_ref_for_path(path.Path(), &ref);
		return ref;
	}

	void _OpenWindow(const entry_ref& folder, const char* select)
	{
		float scale = Utils::Scale();
		BRect frame = Settings::Frame(BRect(100, 80, 100 + 960 * scale,
			80 + 600 * scale));

		// Each new window a little below and right of the last
		frame.OffsetBy(fWindowCount * 24 * scale, fWindowCount * 24 * scale);
		// Keep the title bar on screen
		BRect screen = BScreen().Frame();
		if (!screen.Contains(frame.LeftTop() + BPoint(50, 50))
			|| frame.top < screen.top + 30 * scale)
			frame.OffsetTo(60, 60);

		TansuWindow* window = new TansuWindow(frame, folder);
		if (select != NULL && window->Lock()) {
			window->SelectName(select);
			window->Unlock();
		}
		window->Show();
		fWindowCount++;
	}

	int32	fWindowCount;
};


int
main()
{
	TansuApp app;
	app.Run();
	return 0;
}
