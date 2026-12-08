/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperCitations.h"

#include <cstdint>
#include <map>

namespace paperboy {

namespace {

/** FNV-1a: small, and the same everywhere (std::hash differs between libraries, and the key is stored) */
std::string
HashHex(const std::string& text)
{
	uint64_t hash = 1469598103934665603ull;
	for (unsigned char c : text) {
		hash ^= c;
		hash *= 1099511628211ull;
	}
	static const char digits[] = "0123456789abcdef";
	std::string out(16, '0');
	for (int i = 15; i >= 0; i--) {
		out[i] = digits[hash & 0xF];
		hash >>= 4;
	}
	return out;
}

}	// namespace


std::string
WorkKey(const ReferenceEntry& entry)
{
	if (!entry.doi.empty())
		return "doi:" + entry.doi;
	if (!entry.arxivId.empty())
		return "arxiv:" + entry.arxivId;
	std::string basis;
	if (!entry.title.empty()) {
		basis = FoldName(entry.authors.empty() ? "" : entry.authors[0]) + "|" + std::to_string(entry.year) + entry.yearSuffix + "|" + FoldName(entry.title);
	} else {
		basis = FoldName(entry.raw);
	}
	return "ref:" + HashHex(basis);
}


std::string
WorkLabel(const ReferenceEntry& entry)
{
	const std::string label = entry.Label();
	if (!entry.title.empty())
		return label.empty() ? entry.title : entry.title + " (" + label + ")";
	if (!label.empty())
		return label;
	return entry.raw.size() > 120 ? entry.raw.substr(0, 120) + "..." : entry.raw;
}


std::vector<CitedWork>
CitedWorks(const ParsedReferences& parsed, size_t maxWorks)
{
	std::vector<CitedWork> works;
	std::map<std::string, size_t> byKey;
	std::map<size_t, size_t> workOfEntry;		// entry index -> index in works

	for (size_t i = 0; i < parsed.entries.size(); i++) {
		const ReferenceEntry& entry = parsed.entries[i];
		// "ibid." that points at nothing is no work
		if (entry.backReference != BackReference::kNone && entry.title.empty())
			continue;
		const std::string key = WorkKey(entry);
		auto known = byKey.find(key);
		if (known != byKey.end()) {
			workOfEntry[i] = known->second;
			continue;
		}
		if (works.size() >= maxWorks)
			break;
		CitedWork work;
		work.key = key;
		work.entry = entry;
		byKey[key] = works.size();
		workOfEntry[i] = works.size();
		works.push_back(work);
	}

	for (const TextCitation& citation : parsed.citations) {
		if (citation.entry < 0 || (size_t) citation.entry >= parsed.entries.size())
			continue;
		auto work = workOfEntry.find((size_t) citation.entry);
		if (work == workOfEntry.end())
			continue;
		CitationPlace place;
		place.marker = citation.marker;
		place.page = citation.page;
		place.pinpoint = citation.pinpoint;
		// a work that is named again with the same pinpoint (or none) is the same citation: nothing would tell the two apart
		bool known = false;
		for (const CitationPlace& other : works[work->second].places) {
			known = known || (other.pinpoint.pageStart == place.pinpoint.pageStart && other.pinpoint.pageEnd == place.pinpoint.pageEnd
				&& other.pinpoint.section == place.pinpoint.section);
		}
		if (!known)
			works[work->second].places.push_back(place);
	}

	// a work that the text never names is still cited: one place, with the number of the list if it has one
	for (size_t i = 0; i < parsed.entries.size(); i++) {
		auto work = workOfEntry.find(i);
		if (work == workOfEntry.end() || !works[work->second].places.empty())
			continue;
		CitationPlace place;
		if (parsed.entries[i].number > 0)
			place.marker = "[" + std::to_string(parsed.entries[i].number) + "]";
		works[work->second].places.push_back(place);
	}
	return works;
}

}	// namespace paperboy
