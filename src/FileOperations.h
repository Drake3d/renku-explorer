/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef FILE_OPERATIONS_H
#define FILE_OPERATIONS_H


#include <Entry.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>


namespace FileOperations {

enum operation_type {
	OP_COPY,
	OP_MOVE,
	OP_TRASH,
	OP_DELETE,
	OP_RESTORE,
	OP_EMPTY_TRASH
};

status_t	Start(operation_type type, const BMessage& refs,
				const entry_ref* target, BMessenger reply);
	// Runs the operation on the "refs" of the message in a thread of its
	// own. reply gets MSG_OPERATION_STARTED, then MSG_OPERATION_DONE with
	// the names the copied or moved entries got in "select". Entries are
	// never overwritten: a name already taken gets " copy" added.

int32		CountRunning();
	// The operations still running
void		StopAll();
	// Stops the running operations, each after the file it's on, and waits
	// for them. A file cut short is removed, never left looking complete.

status_t	CreateFolder(const entry_ref& parent, BString& _name);
status_t	Rename(const entry_ref& ref, const char* name);

}	// namespace FileOperations


// The files cut or copied, shared by all windows
class FileClipboard {
public:
	static	void				Set(const BMessage& refs, bool cut);
	static	bool				Get(BMessage& _refs, bool& _cut);
	static	void				Clear();
	static	bool				IsEmpty();
};


#endif	// FILE_OPERATIONS_H
