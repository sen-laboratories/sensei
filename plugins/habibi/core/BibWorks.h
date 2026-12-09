/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "BibTex.h"

/**
 * @file BibWorks.h
 * @brief The works that the entries of a bibliography name, ready to be the items of its list, and the groups that a long list is shown in.
 */
namespace habibi {

struct Work {
	std::string citationKey;
	std::string type;						///< the type of the entry
	std::string title;
	std::vector<std::string> authors;		///< as they are read: "Theodore H. Nelson", "ACM SIGWeb"
	std::string firstFamily;				///< "Nelson", "van der Maaten"
	bool etAl = false;						///< the entry says "and others"
	int year = 0;
	std::string doi;						///< bare, lower case
	std::string arxivId;					///< without the version
	std::string url;						///< a web address that is not the one of the DOI
	std::string venue;						///< the journal or the proceedings
	std::string series;
	std::string citation;					///< the entry as a line of a reference list: what a Reference keeps, and what Crossref can be asked with

	/** "All for One and One for All (Nelson 1987)"; the citation key if there is no title */
	std::string Label() const;
};

/** The names of an `author` or `editor` field: separated by "and", each "Family, Given" or "Given Family"; @p etAl is set for "and others". */
std::vector<std::string> SplitNames(const std::string& field, std::string* firstFamily, bool* etAl);

Work WorkOf(const Entry& entry);

struct Group {
	std::string label;						///< "" for a list that needs no groups
	std::vector<Work> works;
};

/**
 * The works of a bibliography in the groups that it is shown in. A short list (up to @p flatLimit) is one group with no label. A long one is grouped by where the works appeared
 * (the conference of a year, the journal), if that gives groups of some size, else by year; what fits no group is in a last one.
 */
std::vector<Group> Grouped(const std::vector<Entry>& entries, size_t flatLimit = 30);

}	// namespace habibi
