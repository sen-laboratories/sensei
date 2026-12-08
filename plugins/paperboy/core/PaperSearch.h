/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperWeb.h"

/**
 * Looking for the page of a cited work that no index knows and whose citation gives no address: a web search by title and first author at the providers that the user has a key for.
 * A hit counts only if it has the title that was cited; several are ordered, and who is asked which one is the business of the caller. Standard C++ and nlohmann/json only.
 */
namespace paperboy {

inline constexpr char kContextDev[] = "Context.dev";
inline constexpr char kMarginalia[] = "Marginalia";
inline constexpr char kContextDevSearchUrl[] = "https://api.context.dev/v1/web/search";

struct SearchHit {
	std::string url;
	std::string title;
	std::string snippet;
	std::string provider;
};

/** @brief The body of the search request of Context.dev (POST, JSON): the title in quotes and the family name of the first author. */
std::string ContextDevSearchBody(const std::string& title, const std::string& family);

/** @brief The search address of Marginalia: the words of the title and the family name (what its query language would read as syntax is left out). */
std::string MarginaliaSearchUrl(const std::string& title, const std::string& family);

/** @brief The hits of an answer (both answer with `results` of `url`, `title`, `description`); empty for anything else. */
std::vector<SearchHit> ParseSearchHits(const std::string& json, const char* provider);

/**
 * @brief Whether a hit has the title that was cited: the same words, with or without the name of the site after it ("An Alien Mind | OpenAI"), or the title before the cited subtitle.
 * A page about the work ("An Alien Mind: X warns us", "In 'An Alien Mind' ...") has not.
 */
bool HitHasTitle(const std::string& hitTitle, const std::string& cited);

/** @brief Whether one of the texts has the family name as a word of its own. */
bool NamesAuthor(const std::string& family, const std::vector<std::string>& texts);

/** @brief What two spellings of an address have in common: no scheme, `www.`, fragment or trailing slash. */
std::string AddressKey(const std::string& url);

/** @brief The Wayback Machine: when was the first copy of this address made. */
std::string WaybackFirstCaptureUrl(const std::string& address);

/** @brief The time of the first copy (`YYYYMMDDhhmmss`) in the answer, "" if there is none. */
std::string ParseFirstCapture(const std::string& json);

struct WebCandidate {
	WebPage page;				///< what the page says of itself
	std::string providers;		///< who found it
	bool namesAuthor = false;	///< the page or the hit names the first author
	std::string captured;		///< first copy of the Wayback Machine, "" if there is none or it was not asked
	int rank = 0;				///< place in the answers of the search
};

/**
 * @brief The best first: those that name the author; then by the first copy of the Wayback Machine, an earlier one first (the original is copied before what is written about it), those
 * without a copy after them and those with a copy from before the year of the citation last (something else of the same title); else the order of the search.
 */
void OrderCandidates(std::vector<WebCandidate>* candidates, int citedYear);

}	// namespace paperboy
