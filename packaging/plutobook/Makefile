# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# PlutoBook without meson: the sources and flags of its meson.build. Run in the source folder (make -C <source> -f <this file>), see package.sh.
VERSION ?= 0.21.0
PKGS = expat icu-uc freetype2 fontconfig harfbuzz cairo libcurl libturbojpeg libwebp
CXXSRC := $(wildcard source/*.cpp source/*.cc source/graphics/*.cpp source/layout/*.cpp source/resource/*.cpp)
CSRC := source/layout/qrcodegen.c
OBJ := $(addprefix obj/,$(addsuffix .o,$(CXXSRC) $(CSRC)))
INC := -Iinclude -Isource -Isource/graphics -Isource/layout -Isource/resource $(shell pkg-config --cflags $(PKGS))
DEFS := -DPLUTOBOOK_BUILD -DPLUTOBOOK_HAS_CURL -DPLUTOBOOK_AUTODETECT_CA -DPLUTOBOOK_HAS_TURBOJPEG -DPLUTOBOOK_HAS_WEBP
FLAGS := -O2 -fPIC -fvisibility=hidden -Wno-sign-compare -Wno-unused-function -Wno-unused-variable
LIB := libplutobook.so.$(VERSION)
SONAME := libplutobook.so.0

$(LIB): $(OBJ)
	g++ -shared -Wl,-soname,$(SONAME) -o $@ $(OBJ) $(shell pkg-config --libs $(PKGS))

obj/%.c.o: %.c
	@mkdir -p $(dir $@)
	gcc $(FLAGS) $(DEFS) $(INC) -c $< -o $@

obj/%.o: %
	@mkdir -p $(dir $@)
	g++ -std=c++20 -fno-exceptions -fvisibility-inlines-hidden $(FLAGS) $(DEFS) $(INC) -c $< -o $@
