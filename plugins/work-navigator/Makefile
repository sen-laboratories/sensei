## SPDX-License-Identifier: MIT
## SPDX-FileCopyrightText: 2026 SEN Labs e.U.
## Haiku Generic Makefile v2.6 ##

NAME = SenWorkNavigator
TARGET_DIR = bin
TYPE = APP
APP_MIME_SIG = application/x-vnd.sen-plugin.sen-labs.work-navigator

SRCS =  App.cpp WorkResolver.cpp core/WikidataWork.cpp
RDEFS =
RSRCS =
LIBS =  be bnetapi shared translation $(STDCPPLIBS)
LIBPATHS =
SYSTEM_INCLUDE_PATHS = $(shell findpaths -e B_FIND_PATH_HEADERS_DIRECTORY)
LOCAL_INCLUDE_PATHS =
OPTIMIZE :=
LOCALES =
DEFINES =
WARNINGS =
SYMBOLS :=
DEBUGGER :=
COMPILER_FLAGS = -fPIC
LINKER_FLAGS =
DRIVER_PATH =

## Include the Makefile-Engine
DEVEL_DIRECTORY := \
	$(shell findpaths -r "makefile_engine" B_FIND_PATH_DEVELOP_DIRECTORY)
include $(DEVEL_DIRECTORY)/etc/makefile-engine
