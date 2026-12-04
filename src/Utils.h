/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef UTILS_H
#define UTILS_H


#include <Entry.h>
#include <String.h>


class BDirectory;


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

bool		IsSameOrInside(const entry_ref& ref, const entry_ref& folder);
	// Whether ref is folder itself or anything below it

BString		RefPath(const entry_ref& ref);

}	// namespace Utils


#endif	// UTILS_H
