/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "PaperSearch.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <tuple>

#include <nlohmann/json.hpp>

#include "PaperReferences.h"

namespace paperboy {

namespace {

constexpr size_t kMaxQueryTitle = 300;
constexpr int kHits = 10;


std::string
Encode(const std::string& text)
{
	std::string encoded;
	for (unsigned char c : text) {
		if (c < 0x80 && (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~')) {
			encoded += (char) c;
		} else {
			char hex[4];
			std::snprintf(hex, sizeof(hex), "%%%02X", c);
			encoded += hex;
		}
	}
	return encoded;
}


/** the start of a long title, cut between characters */
std::string
Shortened(std::string title)
{
	if (title.size() > kMaxQueryTitle) {
		size_t end = kMaxQueryTitle;
		while (end > 0 && ((unsigned char) title[end] & 0xC0) == 0x80)
			end--;
		title.resize(end);
	}
	return title;
}


std::string
StringOf(const nlohmann::json& object, const char* name)
{
	const auto found = object.find(name);
	return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

}	// namespace


std::string
ContextDevSearchBody(const std::string& title, const std::string& family)
{
	std::string words = Shortened(title);
	words.erase(std::remove(words.begin(), words.end(), '"'), words.end());
	nlohmann::json body;
	body["query"] = "\"" + words + "\"" + (family.empty() ? "" : " " + family);
	body["numResults"] = kHits;
	return body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}


std::string
MarginaliaSearchUrl(const std::string& title, const std::string& family)
{
	std::string words;
	for (unsigned char c : Shortened(title) + " " + family) {
		const bool letter = c >= 0x80 || std::isalnum(c);
		if (letter)
			words += (char) c;
		else if (!words.empty() && words.back() != ' ')
			words += ' ';
	}
	while (!words.empty() && words.back() == ' ')
		words.pop_back();
	return "https://api2.marginalia-search.com/search?query=" + Encode(words) + "&count=" + std::to_string(kHits);
}


std::vector<SearchHit>
ParseSearchHits(const std::string& json, const char* provider)
{
	std::vector<SearchHit> hits;
	const nlohmann::json answer = nlohmann::json::parse(json, nullptr, false);
	if (!answer.is_object() || !answer.contains("results") || !answer["results"].is_array())
		return hits;
	for (const nlohmann::json& result : answer["results"]) {
		if (!result.is_object())
			continue;
		SearchHit hit{StringOf(result, "url"), StringOf(result, "title"), StringOf(result, "description"), provider};
		if (IsWebAddress(hit.url))
			hits.push_back(hit);
	}
	return hits;
}


bool
HitHasTitle(const std::string& hitTitle, const std::string& cited)
{
	const std::string wanted = FoldName(cited);
	if (wanted.empty())
		return false;
	const std::string main = FoldName(cited.substr(0, cited.find(':')));

	// the title of the hit, and what is before each "| Site", "- Site"
	std::vector<std::string> forms{hitTitle};
	for (const char* separator : {" | ", " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 ", " \xC2\xB7 "}) {
		for (size_t at = hitTitle.find(separator); at != std::string::npos; at = hitTitle.find(separator, at + 1))
			forms.push_back(hitTitle.substr(0, at));
	}
	for (const std::string& form : forms) {
		const std::string found = FoldName(form);
		if (found == wanted || (found == main && main.size() >= 12))
			return true;
	}
	return false;
}


bool
NamesAuthor(const std::string& family, const std::vector<std::string>& texts)
{
	const std::string wanted = FoldName(family);
	if (wanted.size() < 2)
		return false;
	for (const std::string& text : texts) {
		if ((" " + FoldName(text) + " ").find(" " + wanted + " ") != std::string::npos)
			return true;
	}
	return false;
}


std::string
AddressKey(const std::string& url)
{
	std::string key = CleanAddress(url);
	const size_t scheme = key.find("://");
	if (scheme == std::string::npos)
		return key;
	key.erase(0, scheme + 3);
	const size_t path = key.find('/');
	std::string host = key.substr(0, path);
	std::transform(host.begin(), host.end(), host.begin(), [](unsigned char c) { return std::tolower(c); });
	if (host.compare(0, 4, "www.") == 0)
		host.erase(0, 4);
	std::string rest = path == std::string::npos ? "" : key.substr(path);
	while (!rest.empty() && rest.back() == '/')
		rest.pop_back();
	return host + rest;
}


std::string
WaybackFirstCaptureUrl(const std::string& address)
{
	return "https://web.archive.org/cdx/search/cdx?url=" + Encode(address) + "&output=json&filter=statuscode:200&fl=timestamp&limit=1";
}


std::string
ParseFirstCapture(const std::string& json)
{
	// [["timestamp"], ["20260906171630"]]: a row of names, then the copies; [] if there is none
	const nlohmann::json rows = nlohmann::json::parse(json, nullptr, false);
	if (!rows.is_array() || rows.size() < 2 || !rows[1].is_array() || rows[1].empty() || !rows[1][0].is_string())
		return "";
	const std::string time = rows[1][0].get<std::string>();
	const bool digits = time.size() == 14 && std::all_of(time.begin(), time.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
	return digits ? time : "";
}


void
OrderCandidates(std::vector<WebCandidate>* candidates, int citedYear)
{
	auto order = [citedYear](const WebCandidate& candidate) {
		int copy = 1;		// none
		std::string time;
		if (!candidate.captured.empty()) {
			if (citedYear > 0 && std::atoi(candidate.captured.substr(0, 4).c_str()) < citedYear) {
				copy = 2;
			} else {
				copy = 0;
				time = candidate.captured;
			}
		}
		return std::make_tuple(candidate.namesAuthor ? 0 : 1, copy, time, candidate.rank);
	};
	std::stable_sort(candidates->begin(), candidates->end(), [&order](const WebCandidate& a, const WebCandidate& b) { return order(a) < order(b); });
}

}	// namespace paperboy
