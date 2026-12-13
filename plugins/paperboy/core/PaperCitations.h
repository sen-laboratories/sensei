/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperReferences.h"

/**
 * @file PaperCitations.h
 * @brief The works that a paper cites, ready to be stored as the items of the relation Citation: one per entry of the reference list, with one place for each time that the text cites it.
 *
 * Each place is its own set of properties of the relation (the marker, the page of the citing paper, the pinpoint into the cited work), so that a work that is cited ten times is one target
 * with ten places. The key names the work for the pending items of the server (`doi:...`, `arxiv:...`, else a hash of what the entry says): the same entry gets the same key on every run.
 */
namespace paperboy {

/** One way in which the citing paper cites the work: places that name it with the same pinpoint (or none) are one. */
struct CitationPlace {
	std::string marker;							///< "[12]", "Vaswani et al. 2017"; "" if the list is not numbered and the text never names the entry
	int page = 0;								///< the page of the citing paper (1-based), 0 if unknown
	Pinpoint pinpoint;
};

struct CitedWork {
	std::string key;							///< see WorkKey()
	ReferenceEntry entry;
	std::vector<CitationPlace> places;			///< at least one (an entry that the text does not name has one with no marker)
	std::vector<std::string> intents;			///< why it is cited, CiTO terms (cito:usesMethodIn), from Semantic Scholar (see PaperIntents.h); empty if not known
	int influential = -1;						///< Semantic Scholar's influential citation: 1 yes, 0 no, -1 not known
	bool retracted = false;						///< the cited work was retracted
};

/**
 * @brief The key of a cited work: `doi:10.1038/nature14539`, `arxiv:1706.03762`, else `ref:` and a hash of the first author, the year and the title (or the text of the entry if it
 * has no title), which is the same for the same entry on every run.
 */
std::string WorkKey(const ReferenceEntry& entry);

/** @brief What the menus show for the work: the title if there is one, with the authors and the year ("Attention is all you need (Vaswani et al. 2017)"), else the entry as it is. */
std::string WorkLabel(const ReferenceEntry& entry);

/**
 * @brief The cited works of a document: the entries in the order of the list, each with its places. Two entries with the same key (a list that has a work twice) are one work.
 * @param maxWorks the cap (a survey with thousands of entries would make a huge attribute): later entries are left out
 */
std::vector<CitedWork> CitedWorks(const ParsedReferences& parsed, size_t maxWorks = 1000);

}	// namespace paperboy
