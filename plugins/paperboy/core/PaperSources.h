/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperModel.h"

/**
 * @file PaperSources.h
 * @brief The other scientific sources, for papers that OpenAlex does not know: arXiv, Semantic Scholar and DBLP.
 *
 * All three answer without a key or a login (Semantic Scholar shares a small pool among all clients without a key, and then answers 429; DBLP
 * can put a challenge for bots in front of its interface, which is no answer for a program). No network and no BeAPI here: the functions make the addresses
 * and read the bodies of the answers into the model of paperboy (the field `service` of the paper says where it came from).
 */
namespace paperboy {

namespace service {
inline constexpr char kOpenAlex[]        = "openalex";
inline constexpr char kArxiv[]           = "arxiv";
inline constexpr char kSemanticScholar[] = "semanticscholar";
inline constexpr char kDblp[]            = "dblp";
}

/** @brief `https://export.arxiv.org/api/query?id_list=<id>`, the id without version (`1706.03762`, `hep-th/9901001`) */
std::string ArxivIdUrl(const std::string& arxivId);

/** @brief The papers of arXiv whose title has these words (the five best). */
std::string ArxivSearchUrl(const std::string& title);

/** @brief The papers of Semantic Scholar for a title (the five best, with abstract, open access PDF, authors, venue, external ids and citation count). */
std::string SemanticScholarSearchUrl(const std::string& title);

/** @brief The papers of DBLP for a title (the five best, as JSON). */
std::string DblpSearchUrl(const std::string& title);

/**
 * @brief The entries of an Atom feed of the arXiv API: title, authors, abstract, date, categories (topics, by name), the DOI (that of the journal if the authors gave
 * one, else the one that DataCite registers for the preprint), the journal reference, and the PDF as the open access location.
 * @return false if the body is not a feed of the arXiv API
 */
bool ParseArxivFeed(const std::string& xml, std::vector<Paper>* papers);

/** @brief The papers of a search of Semantic Scholar (`/graph/v1/paper/search`); false if the body is not its JSON (an error answer has no `data`). */
bool ParseSemanticScholarSearch(const std::string& json, std::vector<Paper>* papers);

/** @brief The hits of a search of DBLP (`/search/publ/api?format=json`); false if the body is not its JSON (a page that asks for proof of being no bot is HTML). */
bool ParseDblpSearch(const std::string& json, std::vector<Paper>* papers);

/** @brief One work of a Crossref search by a bibliographic citation. */
struct CrossrefWork {
	std::string doi;							///< bare, lower case
	std::string title;
	int year = 0;
	std::vector<std::string> families;			///< the family names of the authors, in order
};

/** @brief `https://api.crossref.org/works?query.bibliographic=...`: the best five works for a citation as a reference list gives it (title, authors, year, journal). */
std::string CrossrefBibliographicUrl(const std::string& citation);

/** @brief The works of an answer of Crossref (`message.items`); false if the body is not such an answer. */
bool ParseCrossrefWorks(const std::string& json, std::vector<CrossrefWork>* works);

/**
 * @brief The work among @p works that IS the cited work, or -1. Nothing is guessed: the title must be (nearly) the same (@p minTitleSimilarity), the year must be the same or one off
 * (a preprint and the published paper) if the entry has one, and the family name of the first author of the entry must be one of the work's authors if the entry has authors. The
 * best title wins; two that are equally good are no answer.
 */
int BestCrossrefMatch(const std::vector<CrossrefWork>& works, const std::string& title, const std::vector<std::string>& families, int year, double minTitleSimilarity = 0.85);

/**
 * @brief The page that says what a paper is (its abstract and other data), not the file itself: the page of the DOI, else the abstract at arXiv, else a landing page that is not the
 * PDF, else the page of the work at OpenAlex. "" if there is none.
 */
std::string SourcePage(const Paper& paper);

/**
 * @brief The address of the record at the service that the data of a paper was taken from (its origin): the work at OpenAlex, the abstract at arXiv, else SourcePage().
 * "" for a paper that no service told of.
 */
std::string RecordPage(const Paper& paper);

}	// namespace paperboy
