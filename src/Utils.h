/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef UTILS_H
#define UTILS_H


#include <Entry.h>
#include <Mime.h>
#include <Node.h>
#include <String.h>


class BBitmap;
class BDirectory;
class BMessage;
class BMessenger;


namespace Utils {

float		Scale();
	// The UI scale: 1.0 at the default 12 point font

BString		FormatSize(off_t size);
BString		FormatDate(time_t time);

status_t	UniqueName(const BDirectory& directory, const char* name,
				bool isDirectory, BString& _name);
	// The name if no entry in the directory has it, else "name copy",
	// "name copy 2"..., keeping a file's extension at the end

status_t	TrashDirectory(dev_t device, BDirectory& _directory,
				bool create);
bool		IsTrash(const entry_ref& ref);
bool		IsInTrash(const entry_ref& ref);
	// Whether the entry is directly in a trash folder

bool		IsVolumeRoot(const node_ref& node);
int32		CountItems(const entry_ref& folder, bool showHidden);
	// The entries the file list shows: without names starting with a dot
	// and, at a volume's root, its trash folder, unless hidden ones show

bool		IsSameOrInside(const entry_ref& ref, const entry_ref& folder);
	// Whether ref is folder itself or anything below it

BString		RefPath(const entry_ref& ref);

status_t	SendUnlessStopped(const BMessenger& target, BMessage* message,
				int32* stop);
	// Sends from a worker thread, giving up once *stop is set: whoever
	// sets it may be waiting for the worker while the target's queue is
	// full, and nobody would then empty it

status_t	GetIcon(const entry_ref& ref, const char* type, bool typeGuessed,
				BBitmap* icon, icon_size size);
	// The entry's own icon, or one for its type; an entry whose type was
	// only guessed from its name or contents gets the type's icon first

}	// namespace Utils


#endif	// UTILS_H
