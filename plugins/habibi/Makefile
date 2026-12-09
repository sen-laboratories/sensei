# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.

NAME = SenHabibi
TARGET_DIR = bin
TYPE = APP
APP_MIME_SIG = application/x-vnd.sen-plugin.sen-labs.habibi
SRCS =  App.cpp core/BibTex.cpp core/BibWorks.cpp
RDEFS =
RSRCS =
LIBS =  be translation $(STDCPPLIBS)
LIBPATHS =
SYSTEM_INCLUDE_PATHS = $(shell findpaths -e B_FIND_PATH_HEADERS_DIRECTORY)
LOCAL_INCLUDE_PATHS = core
# (a bibliography of thousands of works: the reader is 4 times as fast with it)
OPTIMIZE := FULL
LOCALES =
DEFINES =
WARNINGS =
SYMBOLS :=
DEBUGGER :=
COMPILER_FLAGS = -fPIC -std=gnu++17
LINKER_FLAGS =
DRIVER_PATH =
DEVEL_DIRECTORY := \
	$(shell findpaths -r "makefile_engine" B_FIND_PATH_DEVELOP_DIRECTORY)
include $(DEVEL_DIRECTORY)/etc/makefile-engine
