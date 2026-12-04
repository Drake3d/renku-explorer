## SPDX-License-Identifier: MIT
## Builds Renku Explorer on RenkuOS itself with the makefile-engine: run `make`.
## ./install.sh builds and installs it.

NAME = RenkuExplorer
TYPE = APP
APP_MIME_SIG = application/x-vnd.Renku-Explorer

SRCS = \
	src/ExplorerApp.cpp \
	src/ExplorerWindow.cpp \
	src/FileOperations.cpp \
	src/FileView.cpp \
	src/PathBar.cpp \
	src/PreviewView.cpp \
	src/Settings.cpp \
	src/Sidebar.cpp \
	src/TabBar.cpp \
	src/ToolButton.cpp \
	src/Utils.cpp
RDEFS = resources/RenkuExplorer.rdef

LOCAL_INCLUDE_PATHS = src

LIBS = be translation localestub $(STDCPPLIBS)

OPTIMIZE := FULL
WARNINGS = ALL

## Include the Makefile-Engine
DEVEL_DIRECTORY := \
	$(shell findpaths -r "makefile_engine" B_FIND_PATH_DEVELOP_DIRECTORY)
include $(DEVEL_DIRECTORY)/etc/makefile-engine
