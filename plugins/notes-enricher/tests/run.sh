#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# Builds and runs the tests of core/ (plain C++, no Haiku needed): the templates of journal entries.
set -e
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/notes-core-test
${CXX:-c++} -std=c++17 -Wall -Wextra -Icore -o "$out" tests/NoteTest.cpp core/*.cpp
"$out"
