/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "PaperName.h"

namespace paperboy {

/**
 * The settings of paperboy. A plugin has no window, so they are a text file of `key = value` lines
 * (`~/config/settings/sen/paperboy.settings`, `#` starts a comment); the command line and the environment override them.
 */
struct Settings {
	/** Unpaywall and OpenAlex ask for an address in their "polite pool"; Unpaywall refuses requests without one. */
	std::string email;
	/** ask Unpaywall for the open access status (needs an address), else the data of OpenAlex is used */
	bool unpaywall = true;
	/** The key of OpenAlex (free, https://openalex.org/settings/api): without one all requests of an address share a small daily budget. */
	std::string apiKey;
	/**
	 * The web search for a cited work that no index knows and whose citation gives no address (Context.dev, Marginalia): each provider has a switch and a key, and with both off nothing is
	 * searched. The title and the family name of the first author are sent to it. Context.dev answers without a key (limited); Marginalia requires one (`public` is its shared key).
	 */
	bool contextDev = false;
	std::string contextDevKey;
	bool marginalia = false;
	std::string marginaliaKey;
	/** whether a provider is asked: switched on, and with a key if it requires one */
	bool AsksContextDev() const { return contextDev; }
	bool AsksMarginalia() const { return marginalia && !marginaliaKey.empty(); }
	/** rename the file after the title once it was enriched: papers come with names that say nothing (the numbers of a conference) */
	bool rename = true;
	std::string renamePattern = kDefaultNamePattern;
	/** blanks in the new name become `_` (`Deep_learning.pdf`) */
	bool renameUnderscores = false;
	/** replace bibliographic attributes that already have a value (title, authors, ...); off: only fill the missing ones */
	bool overwrite = false;
	/** look a paper up by its title when no DOI is found */
	bool titleSearch = true;
	/** if the title search finds several papers (a preprint and the published one, ...): ask which one; off: take the best (`--auto`). Not a setting of the file: the settings of SEN that
	 *  all plugins share say it (sen::plugins::LoadSharedSettings()), the application puts it here. */
	bool choose = true;
	/**
	 * The other sources, asked in this order when OpenAlex does not know a paper: Semantic Scholar, DBLP and arXiv (none of them needs a key). A paper whose document
	 * names an arXiv identifier is looked up at arXiv first, whatever the settings say about the title search.
	 */
	bool semanticScholar = true;
	bool dblp = true;
	bool arxiv = true;
	/**
	 * The authors of an enriched paper become people (files next to the paper, with the Authorship relation): "all" of the first `maxAuthors`, "orcid" only those that
	 * OpenAlex gives an ORCID iD (they are then looked up at ORCID and Wikidata: biography, homepage, employer and a photo), "no" none.
	 */
	std::string download = "ask";	///< a free copy of a cited paper that is opened: ask, always or never (never: only its link is kept with the Reference)
	std::string authors = "all";
	/**
	 * The institutions of the authors become institutions (files, with the ROR id), and the person is affiliated with them: those that the paper names for the author and the current
	 * employment that ORCID lists; the dates and the role are the ones of ORCID. Only an institution with a ROR id is made: a name is not guessed into an institution.
	 */
	bool affiliations = true;
	/** the most authors that are made; as `choose`, from the settings that all plugins share (Max. number of entities to extract) */
	int maxAuthors = 10;
	/** an enriched paper gets its work: the Reference that the file is a publication of (found by DOI, arXiv id or OpenAlex id, else made in the Library); the institutions that the paper comes from are then related to the Reference */
	bool reference = true;
	/** the citations of a paper get the intents and the influence that Semantic Scholar says of them (one request when the citations are worked out; no key needed) */
	bool intents = true;
	/** a cited work that gives no DOI or arXiv id is looked for among the files on this computer by its title, year and first author */
	bool titleMatch = true;
	/** the title page of the document becomes its thumbnail (`Media:Thumbnail`), which the file manager shows in its icon views; a thumbnail that is already there stays */
	bool thumbnail = true;
	/** the size of that thumbnail: small, medium or large (see ThumbnailSide()); large is what it always was */
	std::string thumbnailSize = "large";
	/** the topics of the classification that a paper has (OpenAlex topics, arXiv categories) and its keywords become Topic and Label entities, and the paper (and its Reference) is associated with them; the most of each is `maxAuthors` */
	bool topics = true;
	/** the pages (of the beginning) that are searched for a DOI */
	int maxPages = 3;
	/** extraction: report only the citations whose paper is on this computer */
	bool localOnly = false;
};

/** @brief The longer side in pixels of a thumbnail of the size `small` (320), `medium` (640) or `large` (800; also for anything else). */
int ThumbnailSide(const std::string& size);

/**
 * @brief How many sheets show under the title page in the thumbnail of a document of @p pages pages (0 to 4): a sign for the thickness, not the count (1 page: none, 2 to 6: one,
 * to 20: two, to 60: three, more: four).
 */
int StapleLayers(int pages);

/** @brief Reads `key = value` lines into the settings; unknown keys and bad values are ignored (the defaults stay). */
void ParseSettings(const std::string& text, Settings* settings);

/**
 * @brief Whether a value can be the value of a setting, by the rules that ParseSettings() applies silently (an address that looks like one, a key without blanks or `&?=`,
 * numbers in their range, `authors` one of all, orcid and no), so that the settings window can say what is wrong. An empty address or key is fine (it clears the setting).
 * A value that has a `#` or a line break cannot be stored in the file. @p reason (if given) gets what is wrong.
 */
bool ValidateSetting(const std::string& key, const std::string& value, std::string* reason = nullptr);

/**
 * @brief The text of a settings file with the changed values put in: the line of a key is changed (a comment after the value stays), a key that has no line is added at the end;
 * everything else (comments, other lines, the order) is kept. @p changes are key and value pairs.
 */
std::string UpdateSettingsText(const std::string& text, const std::vector<std::pair<std::string, std::string>>& changes);

/** @brief true for "yes", "true", "on" and "1" (any case), false for "no", "false", "off", "0"; else @p fallback. */
bool ParseBool(const std::string& value, bool fallback);

/** @brief Whether a string can be an address of e-mail (an @ between two parts, a dot in the domain). */
bool LooksLikeEmail(const std::string& text);

}	// namespace paperboy
