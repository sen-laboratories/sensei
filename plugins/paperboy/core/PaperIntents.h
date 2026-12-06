/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperCitations.h"

/**
 * @file PaperIntents.h
 * @brief Why a paper cites a work, and whether the citation is an influential one, as Semantic Scholar says it (`/paper/{id}/references`): the intents background, methodology and
 * result become CiTO terms (cito:obtainsBackgroundFrom, cito:usesMethodIn, cito:usesConclusionsFrom), merged into the cited works that the reference list gave, by DOI, arXiv id or title.
 *
 * No network and no BeAPI here. The places of a work (where the text cites it) all get the intents of the work: Semantic Scholar says them for the pair of papers, not for each place.
 */
namespace paperboy {

/** What Semantic Scholar says of one cited work. */
struct CitationFacts {
	std::string doi;							///< bare, lower case, "" if none
	std::string arxivId;						///< without version
	std::string title;
	std::vector<std::string> intents;			///< CiTO terms, in the order of Semantic Scholar, without duplicates (an intent that has no term is left out)
	int influential = -1;						///< 1 influential, 0 not, -1 not said
};

/** @brief How Semantic Scholar is asked for a paper: `DOI:10.1038/nature14539` or `ARXIV:1706.03762`; "" if neither is given. A DOI of arXiv (10.48550/arxiv.*) is asked as the arXiv id. */
std::string SemanticScholarPaperId(const std::string& doi, const std::string& arxivId);

/** @brief The references of a paper (intents, influential, title and the ids of the cited paper), @p offset is where the list goes on (`next` of the previous answer). */
std::string SemanticScholarReferencesUrl(const std::string& paperId, int offset = 0);

/**
 * @brief Reads an answer of `/references`. @param next gets the offset of the next page, -1 if the list is complete.
 * @return false if the body is no such answer (an error answer, a page that is no JSON)
 */
bool ParseSemanticScholarReferences(const std::string& json, std::vector<CitationFacts>* facts, int* next = nullptr);

/** @brief The CiTO term of an intent of Semantic Scholar ("methodology" is `cito:usesMethodIn`); "" for an intent that is not known. */
std::string CitoTermOfIntent(const std::string& intent);

/**
 * @brief Puts the intents and the influence into the works: a fact belongs to the work with the same DOI, else the same arXiv id, else the same title (folded: case, accents and
 * punctuation do not count; a title that two facts have is ambiguous and is not used). A work that gets nothing stays as it is.
 * @return how many works got something
 */
size_t ApplyCitationFacts(const std::vector<CitationFacts>& facts, std::vector<CitedWork>* works);

}	// namespace paperboy
