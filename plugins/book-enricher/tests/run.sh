#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# Builds and runs the tests of the parts of BERT that need no Haiku (the filter for the subjects of a book).
set -e
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/bert-subjects-test
${CXX:-c++} -std=c++17 -Wall -Wextra -o "$out" tests/BookSubjectsTest.cpp BookSubjects.cpp
"$out"
