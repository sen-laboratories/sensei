#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# Builds and runs the tests of core/ (plain C++, no Haiku needed): the reader of BibTeX, the works of its entries and the groups of a long list.
set -e
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/habibi-core-test
${CXX:-c++} -std=c++17 -Wall -Wextra -Icore -o "$out" tests/HabibiTest.cpp core/*.cpp
"$out"
