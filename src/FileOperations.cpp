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
#include <set>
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


// Errors of our own, for problems the system has no code for
static const status_t kErrorMountPoint = B_ERRORS_END + 1;
static const status_t kErrorSpecialFile = B_ERRORS_END + 2;
static const status_t kErrorReported = B_ERRORS_END + 3;
	// The failure was reported for the entries inside already


// The running operations, so quitting can wait for them
static int32 sRunning = 0;
static int32 sCancel = 0;
static BLocker sThreadsLock("file operation threads");
static std::set<thread_id> sThreads;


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
		if (status == kErrorReported || status == B_CANCELED)
			return;
		if (errorCount++ > 0)
			return;

		const char* reason;
		if (status == kErrorMountPoint)
			reason = B_TRANSLATE("A disk is mounted there, so it was left alone");
		else if (status == kErrorSpecialFile) {
			reason = B_TRANSLATE("It's a special file, like a pipe or a device, "
				"so it was left out");
		} else
			reason = strerror(status);
		firstError.SetToFormat(B_TRANSLATE("\"%s\": %s"), name, reason);
	}
};


bool
Canceled()
{
	return atomic_get(&sCancel) != 0;
}


// Whether the entry is another volume mounted in the folder on device
bool
IsMountPoint(BEntry& entry, dev_t device)
{
	struct stat st;
	return entry.GetStat(&st) == B_OK && st.st_dev != device;
}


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
		status = source.GetAttrInfo(name, &info);
		if (status == B_ENTRY_NOT_FOUND) {
			// Removed since it was listed
			status = B_OK;
			continue;
		}
		if (status != B_OK)
			break;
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
		if (read == B_ENTRY_NOT_FOUND)
			continue;
		if (read < 0) {
			status = read;
			break;
		}
		ssize_t written = destination.WriteAttr(name, info.type, 0, data,
			read);
		if (written == B_READ_ONLY_DEVICE || written == B_UNSUPPORTED
			|| written == B_NOT_SUPPORTED) {
			// The volume keeps no attributes, like FAT: as Tracker does,
			// copy the contents alone
			break;
		}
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


status_t CopyEntry(BEntry& source, BDirectory& destination, const char* name,
	Operation& operation, bool move);


status_t
CopyDirectory(BEntry& source, BDirectory& destination, const char* name,
	Operation& operation, bool move)
{
	BDirectory sourceDirectory(&source);
	status_t status = sourceDirectory.InitCheck();
	if (status != B_OK)
		return status;
	node_ref sourceNode;
	sourceDirectory.GetNodeRef(&sourceNode);

	BDirectory copy;
	status = destination.CreateDirectory(name, &copy);
	if (status != B_OK)
		return status;
	status = CopyAttributes(sourceDirectory, copy);
	if (status != B_OK) {
		copy.Unset();
		BEntry(&destination, name).Remove();
		return status;
	}

	// A move takes the entries out of the folder one by one, so it starts
	// over after each and skips those that failed. Entries that show up
	// meanwhile are moved too; whatever is left keeps the folder.
	std::set<BString> failed;
	bool childFailed = false;
	BEntry child;
	status_t next;
	while ((next = sourceDirectory.GetNextEntry(&child)) == B_OK) {
		if (Canceled())
			return B_CANCELED;
		char childName[B_FILE_NAME_LENGTH];
		if (child.GetName(childName) != B_OK)
			continue;
		if (failed.find(childName) != failed.end())
			continue;

		status_t childStatus;
		if (IsMountPoint(child, sourceNode.device))
			childStatus = kErrorMountPoint;
		else
			childStatus = CopyEntry(child, copy, childName, operation, move);
		if (childStatus == B_CANCELED)
			return B_CANCELED;
		if (childStatus != B_OK) {
			operation.Error(childName, childStatus);
			childFailed = true;
			if (move)
				failed.insert(childName);
		} else if (move)
			sourceDirectory.Rewind();
	}
	if (next != B_ENTRY_NOT_FOUND) {
		// The listing broke off: the copy is incomplete
		return next;
	}

	CopyStat(source, copy);
	if (childFailed)
		return kErrorReported;
	return move ? source.Remove() : B_OK;
}


status_t
CopyFile(BEntry& source, BDirectory& destination, const char* name,
	Operation& operation, bool move)
{
	BFile sourceFile(&source, B_READ_ONLY);
	status_t status = sourceFile.InitCheck();
	if (status != B_OK)
		return status;

	// Write under a name of its own, so a copy cut short never looks
	// complete, and give it its name once it is. Hidden by the leading dot;
	// the extension makes it a name FAT accepts too.
	BString partialName;
	BFile copy;
	for (int32 i = 0; i < 100; i++) {
		partialName.SetToFormat(".renkuos-tansu-partial-%" B_PRId32 "-%" B_PRId32
			".tmp", find_thread(NULL), i);
		status = destination.CreateFile(partialName.String(), &copy, true);
		if (status != B_FILE_EXISTS)
			break;
	}
	if (status != B_OK)
		return status;

	if (operation.buffer == NULL) {
		operation.buffer = (char*)malloc(kCopyBufferSize);
		if (operation.buffer == NULL)
			status = B_NO_MEMORY;
	}

	while (status == B_OK) {
		if (Canceled()) {
			status = B_CANCELED;
			break;
		}
		ssize_t read = sourceFile.Read(operation.buffer, kCopyBufferSize);
		if (read < 0) {
			status = read;
			break;
		}
		if (read == 0)
			break;
		ssize_t written = copy.Write(operation.buffer, read);
		if (written != read)
			status = written < 0 ? written : B_DEVICE_FULL;
	}

	if (status == B_OK)
		status = CopyAttributes(sourceFile, copy);
	if (status == B_OK)
		CopyStat(source, copy);
	copy.Unset();

	BEntry partial(&destination, partialName.String());
	if (status == B_OK)
		status = partial.Rename(name, false);
	if (status != B_OK) {
		partial.Remove();
		return status;
	}
	return move ? source.Remove() : B_OK;
}


status_t
CopyEntry(BEntry& source, BDirectory& destination, const char* name,
	Operation& operation, bool move)
{
	if (Canceled())
		return B_CANCELED;

	struct stat st;
	status_t status = source.GetStat(&st);
	if (status != B_OK)
		return status;

	if (S_ISDIR(st.st_mode))
		return CopyDirectory(source, destination, name, operation, move);
	if (S_ISREG(st.st_mode))
		return CopyFile(source, destination, name, operation, move);
	if (!S_ISLNK(st.st_mode)) {
		// A pipe would block reading, a device has no end
		return kErrorSpecialFile;
	}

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
	status = CopyAttributes(sourceNode, copy);
	if (status != B_OK) {
		copy.Unset();
		BEntry(&destination, name).Remove();
		return status;
	}
	return move ? source.Remove() : B_OK;
}


status_t
RemoveRecursively(BEntry& entry, Operation& operation)
{
	if (Canceled())
		return B_CANCELED;

	struct stat st;
	status_t status = entry.GetStat(&st);
	if (status != B_OK)
		return status;

	if (S_ISDIR(st.st_mode)) {
		BDirectory directory(&entry);
		status = directory.InitCheck();
		if (status != B_OK)
			return status;
		node_ref node;
		directory.GetNodeRef(&node);

		std::set<BString> failed;
		BEntry child;
		status_t next;
		while ((next = directory.GetNextEntry(&child)) == B_OK) {
			char childName[B_FILE_NAME_LENGTH];
			if (child.GetName(childName) != B_OK)
				continue;
			if (failed.find(childName) != failed.end())
				continue;

			status_t childStatus;
			if (IsMountPoint(child, node.device))
				childStatus = kErrorMountPoint;
			else
				childStatus = RemoveRecursively(child, operation);
			if (childStatus == B_CANCELED)
				return B_CANCELED;
			if (childStatus != B_OK) {
				operation.Error(childName, childStatus);
				failed.insert(childName);
				continue;
			}
			// The folder changed under the listing
			directory.Rewind();
		}
		if (next != B_ENTRY_NOT_FOUND)
			return next;
		if (!failed.empty())
			return kErrorReported;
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

	// The entry's own volume, and the target folder's: a volume root's
	// ref names the volume it is mounted on instead
	struct stat st;
	status = source.GetStat(&st);
	if (status != B_OK)
		return status;

	status = B_CROSS_DEVICE_LINK;
	if (move && st.st_dev == targetNode.device)
		status = source.MoveTo(&target, name.String());
	if (status == B_CROSS_DEVICE_LINK)
		status = CopyEntry(source, target, name.String(), operation, move);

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

		// Start over after each removal, skipping what can't be removed
		std::set<BString> failed;
		BEntry entry;
		while (trash.GetNextEntry(&entry) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) != B_OK)
				continue;
			if (failed.find(name) != failed.end())
				continue;
			status_t status = RemoveRecursively(entry, operation);
			if (status == B_CANCELED)
				return status;
			if (status != B_OK) {
				operation.Error(name, status);
				failed.insert(name);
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


void
RunOperationIn(Operation* operation)
{
	int32 count = 0;
	type_code type;
	operation->refs.GetInfo("refs", &type, &count);

	BMessage started(MSG_OPERATION_STARTED);
	started.AddString("text", StartText(*operation, count));
	Utils::SendUnlessStopped(operation->reply, &started, &sCancel);

	BDirectory target;
	if (operation->hasTarget) {
		target.SetTo(&operation->target);
		operation->done.AddRef("target", &operation->target);
	}

	if (operation->type == FileOperations::OP_EMPTY_TRASH)
		EmptyTrash(*operation);

	entry_ref ref;
	for (int32 i = 0; !Canceled()
			&& operation->refs.FindRef("refs", i, &ref) == B_OK; i++) {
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
					status = RemoveRecursively(entry, *operation);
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

	Utils::SendUnlessStopped(operation->reply, &operation->done, &sCancel);

	if (operation->errorCount > 0 && !Canceled()) {
		BString text(operation->errorCount == 1
			? B_TRANSLATE("An item couldn't be handled:")
			: B_TRANSLATE("Some items couldn't be handled. The first:"));
		text << "\n\n" << operation->firstError;
		BAlert* alert = new BAlert(B_TRANSLATE("RenkuOS Tansu"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go();
	}
}


status_t
RunOperation(void* data)
{
	Operation* operation = (Operation*)data;
	RunOperationIn(operation);
	delete operation;

	BAutolock _(sThreadsLock);
	sThreads.erase(find_thread(NULL));
	atomic_add(&sRunning, -1);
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

	BAutolock _(sThreadsLock);
	thread_id thread = spawn_thread(RunOperation, "file operation",
		B_NORMAL_PRIORITY, operation);
	if (thread < 0) {
		delete operation;
		return thread;
	}
	sThreads.insert(thread);
	atomic_add(&sRunning, 1);
	return resume_thread(thread);
}


int32
FileOperations::CountRunning()
{
	return atomic_get(&sRunning);
}


void
FileOperations::StopAll()
{
	atomic_set(&sCancel, 1);
	while (true) {
		thread_id thread;
		{
			BAutolock _(sThreadsLock);
			if (sThreads.empty())
				break;
			thread = *sThreads.begin();
		}
		status_t result;
		if (wait_for_thread(thread, &result) != B_OK) {
			// Gone already without taking itself off the list
			BAutolock _(sThreadsLock);
			sThreads.erase(thread);
		}
	}
	atomic_set(&sCancel, 0);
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
