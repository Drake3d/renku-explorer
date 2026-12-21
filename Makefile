## SPDX-License-Identifier: MIT
## Builds Renku Kura on RenkuOS itself with the makefile-engine: run `make`.
## ./install.sh builds and installs it.

NAME = RenkuKura
TYPE = APP
APP_MIME_SIG = application/x-vnd.Renku-Kura

SRCS = \
	src/KuraApp.cpp \
	src/KuraWindow.cpp \
	src/FileOperations.cpp \
	src/FileView.cpp \
	src/PathBar.cpp \
	src/PreviewView.cpp \
	src/Settings.cpp \
	src/Sidebar.cpp \
	src/TabBar.cpp \
	src/ToolButton.cpp \
	src/Utils.cpp
RDEFS = resources/RenkuKura.rdef

LOCAL_INCLUDE_PATHS = src

LIBS = be translation localestub $(STDCPPLIBS)

OPTIMIZE := FULL
WARNINGS = ALL

## Include the Makefile-Engine
DEVEL_DIRECTORY := \
	$(shell findpaths -r "makefile_engine" B_FIND_PATH_DEVELOP_DIRECTORY)
include $(DEVEL_DIRECTORY)/etc/makefile-engine
