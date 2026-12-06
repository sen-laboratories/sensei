/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperIntents.h"

#include <algorithm>
#include <cctype>
#include <map>

#include <nlohmann/json.hpp>

#include "PaperApi.h"
#include "PaperDoi.h"
#include "PaperReferences.h"
#include "PaperString.h"

namespace paperboy {

using nlohmann::json;

namespace {

const char* const kPrefixArxivDoi = "10.48550/arxiv.";

std::string
Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char) std::tolower(c); });
	return s;
}

std::string
Str(const json& object, const char* key)
{
	if (!object.is_object())
		return "";
	auto it = object.find(key);
	return (it != object.end() && it->is_string()) ? it->get<std::string>() : "";
}

const json&
Child(const json& object, const char* key)
{
	static const json kNull;
	if (!object.is_object())
		return kNull;
	auto it = object.find(key);
	return it != object.end() ? *it : kNull;
}

}	// namespace


std::string
SemanticScholarPaperId(const std::string& doi, const std::string& arxivId)
{
	std::string normalized = NormalizeDoi(doi);
	if (normalized.compare(0, 15, kPrefixArxivDoi) == 0)
		return "ARXIV:" + normalized.substr(15);
	if (!normalized.empty())
		return "DOI:" + normalized;
	if (!arxivId.empty())
		return "ARXIV:" + arxivId;
	return "";
}


std::string
SemanticScholarReferencesUrl(const std::string& paperId, int offset)
{
	// (the id has a colon and may have slashes and brackets: the DOI is part of the path, escaped as a path)
	return "https://api.semanticscholar.org/graph/v1/paper/" + UrlEncode(paperId) + "/references?fields="
		+ UrlEncode("intents,isInfluential,title,externalIds", ",") + "&limit=1000" + (offset > 0 ? "&offset=" + std::to_string(offset) : "");
}


std::string
CitoTermOfIntent(const std::string& intent)
{
	const std::string word = Lower(intent);
	if (word == "background")
		return "cito:obtainsBackgroundFrom";
	if (word == "methodology" || word == "method")
		return "cito:usesMethodIn";
	if (word == "result" || word == "results")
		return "cito:usesConclusionsFrom";
	return "";
}


bool
ParseSemanticScholarReferences(const std::string& body, std::vector<CitationFacts>* facts, int* next)
{
	json answer = json::parse(body, nullptr, false);
	const json& data = Child(answer, "data");
	if (!answer.is_object() || !data.is_array())
		return false;
	if (next != nullptr) {
		const json& following = Child(answer, "next");
		*next = following.is_number() ? (int) following.get<double>() : -1;
	}

	for (const json& each : data) {
		const json& cited = Child(each, "citedPaper");
		if (!cited.is_object())
			continue;
		CitationFacts fact;
		fact.title = SqueezeBlanks(Str(cited, "title"));
		const json& ids = Child(cited, "externalIds");
		fact.doi = NormalizeDoi(Str(ids, "DOI"));
		fact.arxivId = Str(ids, "ArXiv");
		const json& intents = Child(each, "intents");
		if (intents.is_array()) {
			for (const json& intent : intents) {
				const std::string term = intent.is_string() ? CitoTermOfIntent(intent.get<std::string>()) : "";
				if (!term.empty() && std::find(fact.intents.begin(), fact.intents.end(), term) == fact.intents.end())
					fact.intents.push_back(term);
			}
		}
		const json& influential = Child(each, "isInfluential");
		if (influential.is_boolean())
			fact.influential = influential.get<bool>() ? 1 : 0;
		if (fact.doi.empty() && fact.arxivId.empty() && fact.title.empty())
			continue;
		if (fact.intents.empty() && fact.influential < 0)
			continue;
		facts->push_back(fact);
	}
	return true;
}


size_t
ApplyCitationFacts(const std::vector<CitationFacts>& facts, std::vector<CitedWork>* works)
{
	std::map<std::string, size_t> byDoi, byArxiv, byTitle;
	std::map<std::string, int> titleCount;
	for (size_t i = 0; i < facts.size(); i++) {
		if (!facts[i].doi.empty())
			byDoi.emplace(facts[i].doi, i);
		if (!facts[i].arxivId.empty())
			byArxiv.emplace(facts[i].arxivId, i);
		const std::string title = FoldName(facts[i].title);
		if (!title.empty()) {
			byTitle.emplace(title, i);
			titleCount[title]++;
		}
	}

	size_t changed = 0;
	for (CitedWork& work : *works) {
		const CitationFacts* found = nullptr;
		auto doi = byDoi.find(work.entry.doi);
		auto arxiv = byArxiv.find(work.entry.arxivId);
		const std::string title = FoldName(work.entry.title);
		auto named = byTitle.find(title);
		if (!work.entry.doi.empty() && doi != byDoi.end())
			found = &facts[doi->second];
		else if (!work.entry.arxivId.empty() && arxiv != byArxiv.end())
			found = &facts[arxiv->second];
		else if (!title.empty() && named != byTitle.end() && titleCount[title] == 1)
			found = &facts[named->second];
		if (found == nullptr)
			continue;
		work.intents = found->intents;
		work.influential = found->influential;
		changed++;
	}
	return changed;
}

}	// namespace paperboy
