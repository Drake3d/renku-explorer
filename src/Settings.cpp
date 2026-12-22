/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "Settings.h"

#include <Autolock.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Message.h>
#include <Path.h>
#include <String.h>

#include <string.h>


static const char* kSettingsName = "Tansu";
static const char* kOldSettingsNames[] = { "RenkuOS Tansu", "Renku Tansu",
	"Renku Kura", "Renku Explorer" };
	// The app's earlier names, newest first
	// The name up to 0.1.0 alpha 2, read if there are no settings yet

static BLocker sLock("settings");
static BMessage sSettings;


static status_t
settings_path(BPath& path, const char* name = kSettingsName)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append(name);
}


void
Settings::Load()
{
	BAutolock _(sLock);
	BPath path;
	if (settings_path(path) != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	for (size_t i = 0; file.InitCheck() != B_OK
			&& i < sizeof(kOldSettingsNames) / sizeof(kOldSettingsNames[0]);
			i++) {
		if (settings_path(path, kOldSettingsNames[i]) == B_OK)
			file.SetTo(path.Path(), B_READ_ONLY);
	}
	if (file.InitCheck() != B_OK || sSettings.Unflatten(&file) != B_OK)
		sSettings.MakeEmpty();
}


void
Settings::Save()
{
	BAutolock _(sLock);
	BPath path;
	if (settings_path(path) != B_OK)
		return;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() == B_OK)
		sSettings.Flatten(&file);
}


BRect
Settings::Frame(BRect fallback)
{
	BAutolock _(sLock);
	BRect frame;
	if (sSettings.FindRect("frame", &frame) != B_OK || !frame.IsValid())
		return fallback;
	return frame;
}


void
Settings::SetFrame(BRect frame)
{
	BAutolock _(sLock);
	sSettings.RemoveName("frame");
	sSettings.AddRect("frame", frame);
}


int32
Settings::Int(const char* name, int32 fallback)
{
	BAutolock _(sLock);
	return sSettings.GetInt32(name, fallback);
}


void
Settings::SetInt(const char* name, int32 value)
{
	BAutolock _(sLock);
	sSettings.SetInt32(name, value);
}


bool
Settings::Bool(const char* name, bool fallback)
{
	BAutolock _(sLock);
	return sSettings.GetBool(name, fallback);
}


void
Settings::SetBool(const char* name, bool value)
{
	BAutolock _(sLock);
	sSettings.SetBool(name, value);
}


float
Settings::Float(const char* name, float fallback)
{
	BAutolock _(sLock);
	return sSettings.GetFloat(name, fallback);
}


void
Settings::SetFloat(const char* name, float value)
{
	BAutolock _(sLock);
	sSettings.SetFloat(name, value);
}


std::vector<entry_ref>
Settings::Favorites()
{
	BAutolock _(sLock);
	std::vector<entry_ref> favorites;
	const char* path;
	for (int32 i = 0; sSettings.FindString("favorite", i, &path) == B_OK;
			i++) {
		entry_ref ref;
		BEntry entry(path);
		if (entry.Exists() && entry.GetRef(&ref) == B_OK)
			favorites.push_back(ref);
	}
	return favorites;
}


void
Settings::AddFavorite(const entry_ref& ref)
{
	BPath path(&ref);
	if (path.InitCheck() != B_OK)
		return;

	BAutolock _(sLock);
	const char* existing;
	for (int32 i = 0; sSettings.FindString("favorite", i, &existing) == B_OK;
			i++) {
		if (strcmp(existing, path.Path()) == 0)
			return;
	}
	sSettings.AddString("favorite", path.Path());
}


void
Settings::RemoveFavorite(const entry_ref& ref)
{
	BPath path(&ref);
	if (path.InitCheck() != B_OK)
		return;

	BAutolock _(sLock);
	const char* existing;
	for (int32 i = 0; sSettings.FindString("favorite", i, &existing) == B_OK;
			i++) {
		if (strcmp(existing, path.Path()) == 0) {
			sSettings.RemoveData("favorite", i);
			return;
		}
	}
}
