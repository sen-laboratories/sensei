/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperSettings.h"

#include "../../../common/SettingsText.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace paperboy {

namespace {

std::string
Trim(const std::string& s)
{
	size_t begin = s.find_first_not_of(" \t\r");
	if (begin == std::string::npos)
		return "";
	return s.substr(begin, s.find_last_not_of(" \t\r") - begin + 1);
}

std::string
Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
	return s;
}

/** a key that goes into a header of a request: printable, no blanks */
bool
IsHeaderKey(const std::string& key)
{
	return std::all_of(key.begin(), key.end(), [](unsigned char c) { return c > ' ' && c < 0x7F; });
}

}	// namespace


bool
ParseBool(const std::string& value, bool fallback)
{
	std::string v = Lower(Trim(value));
	if (v == "yes" || v == "true" || v == "on" || v == "1")
		return true;
	if (v == "no" || v == "false" || v == "off" || v == "0")
		return false;
	return fallback;
}


bool
LooksLikeEmail(const std::string& text)
{
	size_t at = text.find('@');
	if (at == std::string::npos || at == 0 || text.find('@', at + 1) != std::string::npos)
		return false;
	size_t dot = text.find('.', at);
	return dot != std::string::npos && dot > at + 1 && dot + 1 < text.size()
		&& text.find_first_of(" \t") == std::string::npos;
}


bool
ValidateSetting(const std::string& key, const std::string& value, std::string* reason)
{
	auto fail = [reason](const char* text) {
		if (reason != nullptr)
			*reason = text;
		return false;
	};

	const std::string v = Trim(value);
	if (v.find_first_of("#\n\r") != std::string::npos)
		return fail("a # or a line break cannot be stored in the settings file");

	auto isBool = [&v]() { return ParseBool(v, true) == ParseBool(v, false); };
	auto number = [&v](int low, int high) {
		char* end = nullptr;
		long n = std::strtol(v.c_str(), &end, 10);
		return !v.empty() && *end == '\0' && n >= low && n <= high;
	};

	if (key == "email")
		return v.empty() || LooksLikeEmail(v) ? true : fail("that is not an e-mail address");
	if (key == "api_key")
		return v.find_first_of(" \t&?=") == std::string::npos ? true : fail("a key has no blanks, & ? or =");
	if (key == "context_dev_key" || key == "marginalia_key")
		return IsHeaderKey(v) ? true : fail("a key has no blanks or control characters");
	if (key == "rename_pattern")
		return v.empty() ? fail("the pattern is empty") : true;
	if (key == "download") {
		const std::string mode = Lower(v);
		return mode == "ask" || mode == "always" || mode == "never" ? true : fail("one of ask, always and never");
	}
	if (key == "authors") {
		const std::string mode = Lower(v);
		return mode == "all" || mode == "orcid" || mode == "no" ? true : fail("one of all, orcid and no");
	}
	if (key == "thumbnail_size") {
		const std::string size = Lower(v);
		return size == "small" || size == "medium" || size == "large" ? true : fail("one of small, medium and large");
	}
	if (key == "max_pages")
		return number(1, 20) ? true : fail("a number from 1 to 20");
	if (key == "unpaywall" || key == "rename" || key == "rename_underscores" || key == "overwrite" || key == "title_search"
			|| key == "semantic_scholar" || key == "dblp" || key == "arxiv" || key == "local_only" || key == "affiliations" || key == "thumbnail" || key == "intents" || key == "reference" || key == "title_match" || key == "topics"
			|| key == "context_dev" || key == "marginalia")
		return isBool() ? true : fail("yes or no");
	return fail("no such setting");
}


std::string
UpdateSettingsText(const std::string& text, const std::vector<std::pair<std::string, std::string>>& changes)
{
	return sensei::settingstext::Update(text, changes);
}


int
ThumbnailSide(const std::string& size)
{
	return size == "small" ? 320 : (size == "medium" ? 640 : 800);
}


int
StapleLayers(int pages)
{
	if (pages <= 1)
		return 0;
	if (pages <= 6)
		return 1;
	if (pages <= 20)
		return 2;
	return pages <= 60 ? 3 : 4;
}


void
ParseSettings(const std::string& text, Settings* settings)
{
	std::istringstream lines(text);
	std::string line;
	while (std::getline(lines, line)) {
		size_t hash = line.find('#');
		if (hash != std::string::npos)
			line.erase(hash);
		size_t equals = line.find('=');
		if (equals == std::string::npos)
			continue;
		std::string key = Lower(Trim(line.substr(0, equals)));
		std::string value = Trim(line.substr(equals + 1));

		if (key == "email") {
			if (LooksLikeEmail(value))
				settings->email = value;
		} else if (key == "unpaywall") {
			settings->unpaywall = ParseBool(value, settings->unpaywall);
		} else if (key == "reference") {
			settings->reference = ParseBool(value, settings->reference);
		} else if (key == "title_match") {
			settings->titleMatch = ParseBool(value, settings->titleMatch);
		} else if (key == "topics") {
			settings->topics = ParseBool(value, settings->topics);
		} else if (key == "intents") {
			settings->intents = ParseBool(value, settings->intents);
		} else if (key == "thumbnail") {
			settings->thumbnail = ParseBool(value, settings->thumbnail);
		} else if (key == "thumbnail_size") {
			const std::string size = Lower(value);
			if (size == "small" || size == "medium" || size == "large")
				settings->thumbnailSize = size;
		} else if (key == "rename") {
			settings->rename = ParseBool(value, settings->rename);
		} else if (key == "api_key") {
			if (value.find_first_of(" \t&?=") == std::string::npos)
				settings->apiKey = value;
		} else if (key == "context_dev") {
			settings->contextDev = ParseBool(value, settings->contextDev);
		} else if (key == "marginalia") {
			settings->marginalia = ParseBool(value, settings->marginalia);
		} else if (key == "context_dev_key") {
			if (IsHeaderKey(value))
				settings->contextDevKey = value;
		} else if (key == "marginalia_key") {
			if (IsHeaderKey(value))
				settings->marginaliaKey = value;
		} else if (key == "rename_underscores") {
			settings->renameUnderscores = ParseBool(value, settings->renameUnderscores);
		} else if (key == "rename_pattern") {
			if (!value.empty())
				settings->renamePattern = value;
		} else if (key == "overwrite") {
			settings->overwrite = ParseBool(value, settings->overwrite);
		} else if (key == "title_search") {
			settings->titleSearch = ParseBool(value, settings->titleSearch);
		} else if (key == "semantic_scholar") {
			settings->semanticScholar = ParseBool(value, settings->semanticScholar);
		} else if (key == "dblp") {
			settings->dblp = ParseBool(value, settings->dblp);
		} else if (key == "arxiv") {
			settings->arxiv = ParseBool(value, settings->arxiv);
		} else if (key == "download") {
			const std::string mode = Lower(value);
			if (mode == "ask" || mode == "always" || mode == "never")
				settings->download = mode;
		} else if (key == "authors") {
			const std::string mode = Lower(value);
			if (mode == "all" || mode == "orcid" || mode == "no")
				settings->authors = mode;
			else if (ParseBool(value, true) == false)
				settings->authors = "no";
		} else if (key == "affiliations") {
			settings->affiliations = ParseBool(value, settings->affiliations);
		} else if (key == "local_only") {
			settings->localOnly = ParseBool(value, settings->localOnly);
		} else if (key == "max_pages") {
			int pages = std::atoi(value.c_str());
			if (pages >= 1 && pages <= 20)
				settings->maxPages = pages;
		}
	}
}

}	// namespace paperboy
