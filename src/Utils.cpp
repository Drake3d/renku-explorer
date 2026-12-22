/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "Utils.h"

#include <Catalog.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <Font.h>
#include <Messenger.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Volume.h>

#include <stdio.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Utils"


float
Utils::Scale()
{
	float scale = be_plain_font->Size() / 12.0f;
	return scale < 1.0f ? 1.0f : scale;
}


BString
Utils::FormatSize(off_t size)
{
	static const char* const kUnits[] = {
		B_TRANSLATE_MARK("%.1f KiB"),
		B_TRANSLATE_MARK("%.1f MiB"),
		B_TRANSLATE_MARK("%.1f GiB"),
		B_TRANSLATE_MARK("%.1f TiB")
	};

	BString text;
	if (size < 1024) {
		text.SetToFormat(size == 1 ? B_TRANSLATE("1 byte")
			: B_TRANSLATE("%" B_PRIdOFF " bytes"), size);
		return text;
	}

	double value = size / 1024.0;
	size_t unit = 0;
	while (value >= 1024.0 && unit < sizeof(kUnits) / sizeof(kUnits[0]) - 1) {
		value /= 1024.0;
		unit++;
	}
	text.SetToFormat(B_TRANSLATE_NOCOLLECT(kUnits[unit]), value);
	return text;
}


BString
Utils::FormatDate(time_t time)
{
	BString text;
	BDateTimeFormat format;
	if (format.Format(text, time, B_SHORT_DATE_FORMAT, B_SHORT_TIME_FORMAT)
			!= B_OK) {
		char buffer[64];
		struct tm tm;
		localtime_r(&time, &tm);
		strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &tm);
		text = buffer;
	}
	return text;
}


status_t
Utils::UniqueName(const BDirectory& directory, const char* name,
	bool isDirectory, BString& _name)
{
	if (!directory.Contains(name)) {
		_name = name;
		return B_OK;
	}

	BString base(name);
	BString extension;
	if (!isDirectory) {
		int32 dot = base.FindLast('.');
		if (dot > 0) {
			base.CopyInto(extension, dot, base.Length() - dot);
			base.Truncate(dot);
		}
	}

	for (int32 i = 1; i < 10000; i++) {
		BString candidate(base);
		if (i == 1)
			candidate << " " << B_TRANSLATE("copy");
		else
			candidate << " " << B_TRANSLATE("copy") << " " << i;
		candidate << extension;
		if (candidate.Length() >= B_FILE_NAME_LENGTH)
			return B_NAME_TOO_LONG;
		if (!directory.Contains(candidate.String())) {
			_name = candidate;
			return B_OK;
		}
	}
	return B_FILE_EXISTS;
}


status_t
Utils::TrashDirectory(dev_t device, BDirectory& _directory, bool create)
{
	BVolume volume(device);
	status_t status = volume.InitCheck();
	if (status != B_OK)
		return status;

	BPath path;
	status = find_directory(B_TRASH_DIRECTORY, &path, create, &volume);
	if (status != B_OK)
		return status;
	return _directory.SetTo(path.Path());
}


bool
Utils::IsTrash(const entry_ref& ref)
{
	BDirectory trash;
	if (TrashDirectory(ref.device, trash, false) != B_OK)
		return false;

	node_ref trashNode;
	trash.GetNodeRef(&trashNode);

	BEntry entry(&ref);
	node_ref node;
	return entry.GetNodeRef(&node) == B_OK && node == trashNode;
}


bool
Utils::IsInTrash(const entry_ref& ref)
{
	entry_ref parent;
	parent.device = ref.device;
	parent.directory = ref.directory;
	BEntry parentEntry;
	BEntry entry(&ref);
	if (entry.GetParent(&parentEntry) != B_OK
		|| parentEntry.GetRef(&parent) != B_OK)
		return false;
	return IsTrash(parent);
}


bool
Utils::IsVolumeRoot(const node_ref& node)
{
	BVolume volume(node.device);
	BDirectory root;
	node_ref rootNode;
	return volume.InitCheck() == B_OK && volume.GetRootDirectory(&root) == B_OK
		&& root.GetNodeRef(&rootNode) == B_OK && rootNode == node;
}


int32
Utils::CountItems(const entry_ref& folder, bool showHidden)
{
	BDirectory directory(&folder);
	if (directory.InitCheck() != B_OK)
		return 0;
	if (showHidden)
		return directory.CountEntries();

	node_ref node;
	bool isVolumeRoot = directory.GetNodeRef(&node) == B_OK
		&& IsVolumeRoot(node);

	int32 count = 0;
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		if (ref.name[0] == '.' || (isVolumeRoot && IsTrash(ref)))
			continue;
		count++;
	}
	return count;
}


bool
Utils::IsSameOrInside(const entry_ref& ref, const entry_ref& folder)
{
	// By path, not device: a volume can be mounted inside the folder
	BPath refPath(&ref);
	BPath folderPath(&folder);
	if (refPath.InitCheck() != B_OK || folderPath.InitCheck() != B_OK)
		return false;

	size_t length = strlen(folderPath.Path());
	return strncmp(refPath.Path(), folderPath.Path(), length) == 0
		&& (refPath.Path()[length] == '\0' || refPath.Path()[length] == '/'
			|| length == 1);
}


BString
Utils::RefPath(const entry_ref& ref)
{
	BPath path(&ref);
	return BString(path.InitCheck() == B_OK ? path.Path() : ref.name);
}


status_t
Utils::GetIcon(const entry_ref& ref, const char* type, bool typeGuessed,
	BBitmap* icon, icon_size size)
{
	if (!typeGuessed && BNodeInfo::GetTrackerIcon(&ref, icon, size) == B_OK)
		return B_OK;

	BMimeType mimeType(type != NULL && type[0] != '\0' ? type
		: B_FILE_MIME_TYPE);
	if (mimeType.GetIcon(icon, size) == B_OK)
		return B_OK;

	char signature[B_MIME_TYPE_LENGTH];
	if (mimeType.GetPreferredApp(signature) == B_OK) {
		BMimeType app(signature);
		if (app.GetIconForType(mimeType.Type(), icon, size) == B_OK)
			return B_OK;
	}

	BMimeType superType;
	if (mimeType.GetSupertype(&superType) == B_OK
		&& superType.GetIcon(icon, size) == B_OK)
		return B_OK;

	if (typeGuessed)
		return BNodeInfo::GetTrackerIcon(&ref, icon, size);
	return B_ENTRY_NOT_FOUND;
}


status_t
Utils::SendUnlessStopped(const BMessenger& target, BMessage* message,
	int32* stop)
{
	while (true) {
		status_t status = target.SendMessage(message, (BHandler*)NULL,
			100000);
		if ((status != B_WOULD_BLOCK && status != B_TIMED_OUT)
			|| atomic_get(stop) != 0)
			return status;
	}
}
