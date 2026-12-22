/*
 * Copyright 2026, RenkuOS contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef MESSAGES_H
#define MESSAGES_H


#include <SupportDefs.h>


#define APP_SIGNATURE "application/x-vnd.RenkuOS-Tansu"


enum {
	// Navigation, handled by TansuWindow
	MSG_GO_BACK				= 'gbck',
	MSG_GO_FORWARD			= 'gfwd',
	MSG_GO_PARENT			= 'gpar',
	MSG_GO_TO				= 'goto',	// "refs": folder, "tab": bool
	MSG_GO_TO_PATH			= 'gpth',	// "path": string
	MSG_EDIT_PATH			= 'edpt',

	// Tabs
	MSG_NEW_TAB				= 'ntab',
	MSG_CLOSE_TAB			= 'ctab',	// "index": int32
	MSG_SELECT_TAB			= 'stab',	// "index": int32
	MSG_NEXT_TAB			= 'nxtb',
	MSG_PREVIOUS_TAB		= 'pvtb',

	// Window and view
	MSG_NEW_WINDOW			= 'nwin',	// "refs": folder (optional)
	MSG_WINDOW_CLOSED		= 'wcls',
	MSG_VIEW_GRID			= 'vgrd',
	MSG_VIEW_LIST			= 'vlst',
	MSG_TOGGLE_PREVIEW		= 'tprv',
	MSG_TOGGLE_HIDDEN		= 'thid',
	MSG_SORT_BY				= 'sort',	// "column": int32
	MSG_SEARCH_CHANGED		= 'srch',
	MSG_FOCUS_SEARCH		= 'fsrc',
	MSG_SHOW_MENU			= 'menu',
	MSG_ABOUT				= 'abut',

	// From FileView to its window
	MSG_SELECTION_CHANGED	= 'slch',
	MSG_FOLDER_LOADED		= 'fldl',
	MSG_FOLDER_CHANGED		= 'fldc',	// entries came, went or changed
	MSG_OPEN_SELECTION		= 'opsl',	// "tab": bool
	MSG_FOLDER_GONE			= 'fgon',

	// File operations
	MSG_CUT					= 'fcut',
	MSG_COPY				= 'fcpy',
	MSG_PASTE				= 'fpst',
	MSG_RENAME				= 'frnm',
	MSG_MOVE_TO_TRASH		= 'ftrs',
	MSG_DELETE				= 'fdel',
	MSG_RESTORE				= 'frst',
	MSG_EMPTY_TRASH			= 'etrs',
	MSG_NEW_FOLDER			= 'nfld',
	MSG_COPY_PATH			= 'cpth',
	MSG_SELECT_ALL			= 'sall',
	MSG_ADD_FAVORITE		= 'afav',	// "refs": folder
	MSG_REMOVE_FAVORITE		= 'rfav',	// "refs": folder
	MSG_UNMOUNT				= 'umnt',	// "device": int32
	MSG_DROP_REFS			= 'drpr',	// "refs", "target": entry_ref,
										// "copy": bool

	// From the operation threads
	MSG_OPERATION_STARTED	= 'opst',	// "text": string
	MSG_OPERATION_DONE		= 'opdn',	// "select": string (new name)

	// Preview loader thread
	MSG_THUMBNAIL_LOADED	= 'thmb',	// "bitmap": pointer, "generation"

	// Sidebar
	MSG_SIDEBAR_INVOKED		= 'sbiv',
	MSG_FAVORITES_CHANGED	= 'fvch'
};


#endif	// MESSAGES_H
