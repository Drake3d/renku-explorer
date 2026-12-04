/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */


#include "FileOperations.h"

#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <File.h>
#include <Locker.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
#include <SymLink.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>

#include <new>
#include <stdlib.h>
#include <string.h>

#include "Messages.h"
#include "Utils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileOperations"


// Tracker reads this attribute to put an entry back from the Trash, so
// entries trashed here can be restored by Tracker and the other way round.
static const char* kOriginalPathAttribute = "_trk/original_path";

static const size_t kCopyBufferSize = 256 * 1024;


namespace {

struct Operation {
	FileOperations::operation_type	type;
	BMessage						refs;
	entry_ref						target;
	bool							hasTarget;
	BMessenger						reply;
	BString							firstError;
	int32							errorCount;
	BMessage						done;
	char*							buffer;

	Operation()
		:
		hasTarget(false),
		errorCount(0),
		done(MSG_OPERATION_DONE),
		buffer(NULL)
	{
	}

	~Operation()
	{
		free(buffer);
	}

	void Error(const char* name, status_t status)
	{
		if (errorCount++ == 0) {
			firstError.SetToFormat(B_TRANSLATE("\"%s\": %s"), name,
				strerror(status));
		}
	}
};


status_t
CopyAttributes(BNode& source, BNode& destination)
{
	char name[B_ATTR_NAME_LENGTH];
	void* data = NULL;
	size_t dataSize = 0;
	status_t status = B_OK;

	source.RewindAttrs();
	while (source.GetNextAttrName(name) == B_OK) {
		attr_info info;
		if (source.GetAttrInfo(name, &info) != B_OK)
			continue;
		if ((size_t)info.size > dataSize) {
			void* bigger = realloc(data, info.size);
			if (bigger == NULL) {
				status = B_NO_MEMORY;
				break;
			}
			data = bigger;
			dataSize = info.size;
		}
		ssize_t read = source.ReadAttr(name, info.type, 0, data, info.size);
		if (read < 0)
			continue;
		ssize_t written = destination.WriteAttr(name, info.type, 0, data,
			read);
		if (written < 0) {
			status = written;
			break;
		}
	}
	free(data);
	return status;
}


void
CopyStat(BEntry& source, BStatable& destination)
{
	struct stat st;
	if (source.GetStat(&st) != B_OK)
		return;
	destination.SetPermissions(st.st_mode);
	destination.SetModificationTime(st.st_mtime);
	destination.SetCreationTime(st.st_crtime);
}


status_t
CopyEntry(BEntry& source, BDirectory& destination, const char* name,
	Operation& operation)
{
	struct stat st;
	status_t status = source.GetStat(&st);
	if (status != B_OK)
		return status;

	if (S_ISLNK(st.st_mode)) {
		BSymLink link(&source);
		char target[B_PATH_NAME_LENGTH];
		ssize_t length = link.ReadLink(target, sizeof(target));
		if (length < 0)
			return length;
		BSymLink copy;
		status = destination.CreateSymLink(name, target, &copy);
		if (status != B_OK)
			return status;
		BNode sourceNode(&source);
		BNode copyNode;
		BEntry copyEntry(&destination, name);
		copyNode.SetTo(&copyEntry);
		CopyAttributes(sourceNode, copyNode);
		return B_OK;
	}

	if (S_ISDIR(st.st_mode)) {
		BDirectory copy;
		status = destination.CreateDirectory(name, &copy);
		if (status != B_OK)
			return status;

		BDirectory sourceDirectory(&source);
		status = sourceDirectory.InitCheck();
		if (status != B_OK)
			return status;
		CopyAttributes(sourceDirectory, copy);

		BEntry child;
		while (sourceDirectory.GetNextEntry(&child) == B_OK) {
			char childName[B_FILE_NAME_LENGTH];
			child.GetName(childName);
			status_t childStatus = CopyEntry(child, copy, childName,
				operation);
			if (childStatus != B_OK) {
				operation.Error(childName, childStatus);
				status = childStatus;
			}
		}
		CopyStat(source, copy);
		return status;
	}

	BFile sourceFile(&source, B_READ_ONLY);
	status = sourceFile.InitCheck();
	if (status != B_OK)
		return status;

	BFile copy;
	status = destination.CreateFile(name, &copy, true);
	if (status != B_OK)
		return status;

	if (operation.buffer == NULL) {
		operation.buffer = (char*)malloc(kCopyBufferSize);
		if (operation.buffer == NULL)
			return B_NO_MEMORY;
	}

	while (true) {
		ssize_t read = sourceFile.Read(operation.buffer, kCopyBufferSize);
		if (read < 0) {
			status = read;
			break;
		}
		if (read == 0)
			break;
		ssize_t written = copy.Write(operation.buffer, read);
		if (written != read) {
			status = written < 0 ? written : B_DEVICE_FULL;
			break;
		}
	}

	if (status == B_OK)
		status = CopyAttributes(sourceFile, copy);
	if (status == B_OK)
		CopyStat(source, copy);
	else {
		// Leave no half-copied file behind
		copy.Unset();
		BEntry partial(&destination, name);
		partial.Remove();
	}
	return status;
}


status_t
RemoveRecursively(BEntry& entry)
{
	if (entry.IsDirectory()) {
		BDirectory directory(&entry);
		status_t status = directory.InitCheck();
		if (status != B_OK)
			return status;
		BEntry child;
		while (directory.GetNextEntry(&child) == B_OK) {
			status = RemoveRecursively(child);
			if (status != B_OK)
				return status;
			// The directory changed under the iteration
			directory.Rewind();
		}
	}
	return entry.Remove();
}


bool
IsVolumeRoot(BEntry& entry)
{
	if (!entry.IsDirectory())
		return false;
	BDirectory directory(&entry);
	return directory.InitCheck() == B_OK && directory.IsRootDirectory();
}


status_t
CopyOrMove(Operation& operation, BEntry& source, const entry_ref& sourceRef,
	BDirectory& target, const entry_ref& targetRef, bool move)
{
	if (source.IsDirectory() && Utils::IsSameOrInside(targetRef, sourceRef))
		return B_BAD_VALUE;

	BEntry parent;
	node_ref parentNode;
	node_ref targetNode;
	target.GetNodeRef(&targetNode);
	if (move && source.GetParent(&parent) == B_OK
		&& parent.GetNodeRef(&parentNode) == B_OK
		&& parentNode == targetNode) {
		// Moving into the folder it's in already
		operation.done.AddString("select", sourceRef.name);
		return B_OK;
	}

	BString name;
	status_t status = Utils::UniqueName(target, sourceRef.name,
		source.IsDirectory(), name);
	if (status != B_OK)
		return status;

	if (move && sourceRef.device == targetRef.device) {
		status = source.MoveTo(&target, name.String());
	} else {
		status = CopyEntry(source, target, name.String(), operation);
		if (status == B_OK && move)
			status = RemoveRecursively(source);
	}

	if (status == B_OK)
		operation.done.AddString("select", name);
	return status;
}


status_t
MoveToTrash(BEntry& entry, const entry_ref& ref)
{
	if (Utils::IsInTrash(ref))
		return B_OK;

	BDirectory trash;
	status_t status = Utils::TrashDirectory(ref.device, trash, true);
	if (status != B_OK)
		return status;

	BString name;
	status = Utils::UniqueName(trash, ref.name, entry.IsDirectory(), name);
	if (status != B_OK)
		return status;

	BPath path(&ref);
	BNode node(&entry);
	if (path.InitCheck() == B_OK && node.InitCheck() == B_OK) {
		node.WriteAttr(kOriginalPathAttribute, B_STRING_TYPE, 0, path.Path(),
			strlen(path.Path()) + 1);
	}
	node.Unset();

	return entry.MoveTo(&trash, name.String());
}


status_t
Restore(BEntry& entry)
{
	BNode node(&entry);
	char originalPath[B_PATH_NAME_LENGTH];
	ssize_t length = node.ReadAttr(kOriginalPathAttribute, B_STRING_TYPE, 0,
		originalPath, sizeof(originalPath) - 1);
	if (length <= 0)
		return B_ENTRY_NOT_FOUND;
	originalPath[length] = '\0';

	BPath path(originalPath);
	BPath parentPath;
	if (path.InitCheck() != B_OK || path.GetParent(&parentPath) != B_OK)
		return B_BAD_VALUE;

	status_t status = create_directory(parentPath.Path(), 0755);
	if (status != B_OK)
		return status;

	BDirectory parent(parentPath.Path());
	BString name;
	status = Utils::UniqueName(parent, path.Leaf(), entry.IsDirectory(),
		name);
	if (status != B_OK)
		return status;

	status = entry.MoveTo(&parent, name.String());
	if (status == B_OK)
		node.RemoveAttr(kOriginalPathAttribute);
	return status;
}


status_t
EmptyTrash(Operation& operation)
{
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.IsReadOnly() || !volume.IsPersistent())
			continue;
		BDirectory trash;
		if (Utils::TrashDirectory(volume.Device(), trash, false) != B_OK)
			continue;

		BEntry entry;
		while (trash.GetNextEntry(&entry) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			entry.GetName(name);
			status_t status = RemoveRecursively(entry);
			if (status != B_OK) {
				operation.Error(name, status);
				// Don't loop on an entry that can't be removed
				if (operation.errorCount > 100)
					return status;
			} else
				trash.Rewind();
		}
	}
	return B_OK;
}


BString
StartText(const Operation& operation, int32 count)
{
	BString text;
	switch (operation.type) {
		case FileOperations::OP_COPY:
			text.SetToFormat(count == 1 ? B_TRANSLATE("Copying 1 item" B_UTF8_ELLIPSIS)
				: B_TRANSLATE("Copying %" B_PRId32 " items" B_UTF8_ELLIPSIS),
				count);
			break;
		case FileOperations::OP_MOVE:
			text.SetToFormat(count == 1 ? B_TRANSLATE("Moving 1 item" B_UTF8_ELLIPSIS)
				: B_TRANSLATE("Moving %" B_PRId32 " items" B_UTF8_ELLIPSIS),
				count);
			break;
		case FileOperations::OP_TRASH:
			text = B_TRANSLATE("Moving to Trash" B_UTF8_ELLIPSIS);
			break;
		case FileOperations::OP_DELETE:
			text = B_TRANSLATE("Deleting" B_UTF8_ELLIPSIS);
			break;
		case FileOperations::OP_RESTORE:
			text = B_TRANSLATE("Restoring" B_UTF8_ELLIPSIS);
			break;
		case FileOperations::OP_EMPTY_TRASH:
			text = B_TRANSLATE("Emptying Trash" B_UTF8_ELLIPSIS);
			break;
	}
	return text;
}


status_t
RunOperation(void* data)
{
	Operation* operation = (Operation*)data;

	int32 count = 0;
	type_code type;
	operation->refs.GetInfo("refs", &type, &count);

	BMessage started(MSG_OPERATION_STARTED);
	started.AddString("text", StartText(*operation, count));
	operation->reply.SendMessage(&started);

	BDirectory target;
	if (operation->hasTarget) {
		target.SetTo(&operation->target);
		operation->done.AddRef("target", &operation->target);
	}

	if (operation->type == FileOperations::OP_EMPTY_TRASH)
		EmptyTrash(*operation);

	entry_ref ref;
	for (int32 i = 0; operation->refs.FindRef("refs", i, &ref) == B_OK;
			i++) {
		BEntry entry(&ref);
		status_t status = entry.InitCheck();
		if (status == B_OK && !entry.Exists())
			status = B_ENTRY_NOT_FOUND;
		if (status == B_OK && IsVolumeRoot(entry))
			status = B_NOT_ALLOWED;

		if (status == B_OK) {
			switch (operation->type) {
				case FileOperations::OP_COPY:
				case FileOperations::OP_MOVE:
					status = target.InitCheck();
					if (status == B_OK) {
						status = CopyOrMove(*operation, entry, ref, target,
							operation->target,
							operation->type == FileOperations::OP_MOVE);
					}
					break;
				case FileOperations::OP_TRASH:
					status = MoveToTrash(entry, ref);
					break;
				case FileOperations::OP_DELETE:
					status = RemoveRecursively(entry);
					break;
				case FileOperations::OP_RESTORE:
					status = Restore(entry);
					break;
				case FileOperations::OP_EMPTY_TRASH:
					break;
			}
		}
		if (status != B_OK)
			operation->Error(ref.name, status);
	}

	operation->reply.SendMessage(&operation->done);

	if (operation->errorCount > 0) {
		BString text(operation->errorCount == 1
			? B_TRANSLATE("An item couldn't be handled:")
			: B_TRANSLATE("Some items couldn't be handled. The first:"));
		text << "\n\n" << operation->firstError;
		BAlert* alert = new BAlert(B_TRANSLATE("Renku Explorer"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go();
	}

	delete operation;
	return B_OK;
}

}	// namespace


status_t
FileOperations::Start(operation_type type, const BMessage& refs,
	const entry_ref* target, BMessenger reply)
{
	Operation* operation = new(std::nothrow) Operation;
	if (operation == NULL)
		return B_NO_MEMORY;

	operation->type = type;
	operation->refs = refs;
	operation->reply = reply;
	if (target != NULL) {
		operation->target = *target;
		operation->hasTarget = true;
	}

	thread_id thread = spawn_thread(RunOperation, "file operation",
		B_NORMAL_PRIORITY, operation);
	if (thread < 0) {
		delete operation;
		return thread;
	}
	return resume_thread(thread);
}


status_t
FileOperations::CreateFolder(const entry_ref& parent, BString& _name)
{
	BDirectory directory(&parent);
	status_t status = directory.InitCheck();
	if (status != B_OK)
		return status;

	BString name(B_TRANSLATE("New folder"));
	for (int32 i = 2; directory.Contains(name.String()); i++) {
		name = B_TRANSLATE("New folder");
		name << " " << i;
	}

	status = directory.CreateDirectory(name.String(), NULL);
	if (status == B_OK)
		_name = name;
	return status;
}


status_t
FileOperations::Rename(const entry_ref& ref, const char* name)
{
	if (name == NULL || name[0] == '\0' || strchr(name, '/') != NULL)
		return B_BAD_VALUE;
	if (strcmp(name, ref.name) == 0)
		return B_OK;

	BEntry entry(&ref);
	status_t status = entry.InitCheck();
	if (status != B_OK)
		return status;

	BDirectory parent;
	status = entry.GetParent(&parent);
	if (status != B_OK)
		return status;
	// Allow changing only the case of a name
	if (strcasecmp(name, ref.name) != 0 && parent.Contains(name))
		return B_FILE_EXISTS;

	return entry.Rename(name, false);
}


// #pragma mark - FileClipboard


static BLocker sClipboardLock("file clipboard");
static BMessage sClipboardRefs;
static bool sClipboardCut = false;


void
FileClipboard::Set(const BMessage& refs, bool cut)
{
	BAutolock _(sClipboardLock);
	sClipboardRefs = refs;
	sClipboardCut = cut;
}


bool
FileClipboard::Get(BMessage& _refs, bool& _cut)
{
	BAutolock _(sClipboardLock);
	if (sClipboardRefs.IsEmpty())
		return false;
	_refs = sClipboardRefs;
	_cut = sClipboardCut;
	return true;
}


void
FileClipboard::Clear()
{
	BAutolock _(sClipboardLock);
	sClipboardRefs.MakeEmpty();
	sClipboardCut = false;
}


bool
FileClipboard::IsEmpty()
{
	BAutolock _(sClipboardLock);
	return sClipboardRefs.IsEmpty();
}
