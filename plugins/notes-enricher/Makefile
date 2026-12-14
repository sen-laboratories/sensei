NAME = SenNotes
TARGET_DIR = bin
TYPE = APP
APP_MIME_SIG = application/x-vnd.sen-plugin.sen-labs.notes-enricher
SRCS =  App.cpp NoteSettingsForm.cpp core/NoteTemplate.cpp core/NoteSettings.cpp ../../common/Classification.cpp
RDEFS =
RSRCS =
LIBS =  be localestub translation location $(STDCPPLIBS)
LIBPATHS =
SYSTEM_INCLUDE_PATHS = $(shell findpaths -e B_FIND_PATH_HEADERS_DIRECTORY)
LOCAL_INCLUDE_PATHS = core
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
