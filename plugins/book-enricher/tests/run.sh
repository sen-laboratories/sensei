#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
#
# Builds and runs the tests of the parts of BERT that need no Haiku (the filter for the subjects of a book, the form of the query, the answers of OpenAlex). JSON_INCLUDE: where nlohmann/json.hpp is, if the compiler does not find it..
set -e
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/bert-subjects-test
${CXX:-c++} -std=c++17 -Wall -Wextra -o "$out" ${JSON_INCLUDE:+-I"$JSON_INCLUDE"} tests/BookSubjectsTest.cpp BookSubjects.cpp BookQuery.cpp OpenAlexBooks.cpp
"$out"
