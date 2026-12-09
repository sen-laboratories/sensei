/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <map>
#include <string>
#include <vector>

/**
 * @file BibTex.h
 * @brief Reads BibTeX (and the BibLaTeX fields that stand for the same): the entries of a file, with their fields as plain text.
 *
 * What a file may hold is read as BibTeX does: values in braces or quotes, `#` between parts, `@string` abbreviations and the months, `@comment` and `@preamble`, and any text
 * between the entries. The LaTeX of the values (accents, `\&`, braces that keep capitals) becomes plain text. An entry that is broken is left out and the reading goes on at the next one.
 * Plain C++, no BeAPI: tested on any system.
 */
namespace habibi {

struct Entry {
	std::string type;								///< in small letters: "inproceedings", "article", "book"
	std::string key;								///< the citation key
	std::map<std::string, std::string> fields;		///< the names in small letters; the values as they are in the file, abbreviations resolved

	/** The field as plain text, "" if the entry has none. */
	std::string Text(const char* name) const;
	/** The field as it is written (LaTeX and braces kept), "" if the entry has none. */
	std::string Raw(const char* name) const;
};

/** The entries of a BibTeX file, in its order. */
std::vector<Entry> Parse(const std::string& text);

/** Whether the start of a file looks like BibTeX: an `@type{key,` before anything that is not one or a comment. */
bool LooksLikeBibTex(const std::string& start);

/** LaTeX as the text that it prints: `{\'E}cole` is `École`, `A \& B` is `A & B`, `{DNA}` is `DNA`, `12--15` has a dash; blanks are single. */
std::string PlainText(const std::string& latex);

}	// namespace habibi
