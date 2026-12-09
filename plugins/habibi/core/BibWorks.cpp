/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "BibWorks.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <strings.h>

namespace habibi {

namespace {

std::string
Lower(std::string text)
{
	for (char& c : text)
		c = (char) std::tolower((unsigned char) c);
	return text;
}

std::string
Trimmed(const std::string& text)
{
	size_t start = 0, end = text.size();
	while (start < end && std::isspace((unsigned char) text[start]))
		start++;
	while (end > start && std::isspace((unsigned char) text[end - 1]))
		end--;
	return text.substr(start, end - start);
}

/** the parts of a text at a separator that is not inside braces; "and" is taken as a word, in any case */
std::vector<std::string>
SplitOutsideBraces(const std::string& text, const std::string& separator)
{
	std::vector<std::string> parts(1);
	int depth = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '{')
			depth++;
		else if (text[i] == '}' && depth > 0)
			depth--;
		if (depth == 0 && i + separator.size() <= text.size() && strncasecmp(text.c_str() + i, separator.c_str(), separator.size()) == 0) {
			parts.push_back("");
			i += separator.size() - 1;
			continue;
		}
		parts.back() += text[i];
	}
	return parts;
}

/** the words of a name: a part in braces is one */
std::vector<std::string>
Words(const std::string& text)
{
	std::vector<std::string> words;
	std::string word;
	int depth = 0;
	for (char c : text) {
		if (c == '{')
			depth++;
		else if (c == '}' && depth > 0)
			depth--;
		if (depth == 0 && (std::isspace((unsigned char) c) || c == '~')) {
			if (!word.empty())
				words.push_back(word);
			word.clear();
			continue;
		}
		word += c;
	}
	if (!word.empty())
		words.push_back(word);
	return words;
}

/** a field that is an address as it is: no LaTeX but for the backslashes before signs, and braces */
std::string
Address(const std::string& raw)
{
	std::string text = raw;
	const size_t command = text.find("\\url");
	if (command != std::string::npos)
		text.erase(command, 4);
	std::string out;
	for (char c : text) {
		if (c != '\\' && c != '{' && c != '}')
			out += c;
	}
	return Trimmed(out);
}

std::string
BareDoi(const std::string& field)
{
	const std::string text = Lower(Address(field));
	const size_t at = text.find("10.");
	if (at == std::string::npos || text.find('/', at) == std::string::npos)
		return "";
	size_t end = at;
	while (end < text.size() && !std::isspace((unsigned char) text[end]) && text[end] != ',')
		end++;
	std::string doi = text.substr(at, end - at);
	while (!doi.empty() && (doi.back() == '.' || doi.back() == ';'))
		doi.pop_back();
	return doi.back() == '/' ? "" : doi;
}

/** "1706.03762v5" or "hep-th/9901001" at @p at, without the version; "" if it is neither */
std::string
ArxivIdAt(const std::string& text, size_t at)
{
	while (at < text.size() && (text[at] == ' ' || text[at] == ':' || text[at] == '/'))
		at++;
	size_t end = at;
	while (end < text.size() && (std::isalnum((unsigned char) text[end]) || text[end] == '.' || text[end] == '-' || text[end] == '/'))
		end++;
	std::string id = text.substr(at, end - at);
	while (!id.empty() && id.back() == '.')
		id.pop_back();
	// (the version)
	const size_t v = id.rfind('v');
	if (v != std::string::npos && v > 0 && v + 1 < id.size() && id.find_first_not_of("0123456789", v + 1) == std::string::npos
			&& std::isdigit((unsigned char) id[v - 1]))
		id.resize(v);
	int digits = 0;
	for (char c : id)
		digits += std::isdigit((unsigned char) c) ? 1 : 0;
	const bool modern = id.size() >= 9 && id.find('.') == 4 && digits >= 8;
	const bool old = id.find('/') != std::string::npos && digits >= 7;
	return modern || old ? id : "";
}

std::string
ArxivOf(const Entry& entry, const std::string& doi)
{
	const std::string archive = Lower(entry.Text("archiveprefix") + entry.Text("eprinttype"));
	if (archive.find("arxiv") != std::string::npos) {
		const std::string id = ArxivIdAt(Address(entry.Raw("eprint")), 0);
		if (!id.empty())
			return id;
	}
	if (doi.compare(0, 15, "10.48550/arxiv.") == 0)
		return doi.substr(15);
	for (const char* name : {"journal", "eprint", "url", "note", "howpublished"}) {
		const std::string text = Lower(Address(entry.Raw(name)));
		for (const char* marker : {"arxiv.org/abs/", "arxiv.org/pdf/", "arxiv:"}) {
			const size_t at = text.find(marker);
			if (at != std::string::npos) {
				const std::string id = ArxivIdAt(text, at + std::string(marker).size());
				if (!id.empty())
					return id;
			}
		}
	}
	return "";
}

int
YearOf(const Entry& entry)
{
	for (const char* name : {"year", "date"}) {
		const std::string text = entry.Text(name);
		for (size_t i = 0; i + 4 <= text.size(); i++) {
			if (std::isdigit((unsigned char) text[i]) && std::isdigit((unsigned char) text[i + 1]) && std::isdigit((unsigned char) text[i + 2])
					&& std::isdigit((unsigned char) text[i + 3])) {
				const int year = std::atoi(text.substr(i, 4).c_str());
				if (year >= 1000 && year < 2200)
					return year;
			}
		}
	}
	return 0;
}

bool
HasDigit(const std::string& text)
{
	return std::any_of(text.begin(), text.end(), [](char c) { return std::isdigit((unsigned char) c) != 0; });
}

/** where a work appeared, as the name of a group: the conference of a year ("HYPERTEXT '87"), else the journal; "" if the entry says neither */
std::string
VenueGroup(const Work& work)
{
	const bool inConference = work.type == "inproceedings" || work.type == "conference" || work.type == "incollection" || work.type == "inbook";
	if (inConference) {
		const std::string name = !work.series.empty() && HasDigit(work.series) ? work.series : (!work.venue.empty() ? work.venue : work.series);
		if (name.empty() || HasDigit(name) || work.year == 0)
			return name;
		return name + " " + std::to_string(work.year);
	}
	return work.type == "article" ? work.venue : "";
}

}	// namespace


std::string
Work::Label() const
{
	if (title.empty())
		return citationKey;
	std::string who = firstFamily;
	if (!who.empty() && (etAl || authors.size() > 2))
		who += " et al.";
	else if (!who.empty() && authors.size() == 2) {
		std::string second;
		bool ignored = false;
		SplitNames(authors[1], &second, &ignored);
		if (!second.empty())
			who += " and " + second;
	}
	if (year > 0)
		who += (who.empty() ? "" : " ") + std::to_string(year);
	return who.empty() ? title : title + " (" + who + ")";
}


std::vector<std::string>
SplitNames(const std::string& field, std::string* firstFamily, bool* etAl)
{
	std::vector<std::string> names;
	if (firstFamily != nullptr)
		firstFamily->clear();
	for (const std::string& part : SplitOutsideBraces(field, " and ")) {
		const std::string name = Trimmed(part);
		if (name.empty())
			continue;
		if (Lower(name) == "others") {
			if (etAl != nullptr)
				*etAl = true;
			continue;
		}
		std::string given, family, suffix;
		const std::vector<std::string> pieces = SplitOutsideBraces(name, ",");
		if (pieces.size() >= 2) {
			// "Family, Given" or "Family, Jr., Given"
			family = PlainText(pieces.front());
			given = PlainText(pieces.back());
			if (pieces.size() > 2)
				suffix = PlainText(pieces[1]);
		} else {
			const std::vector<std::string> words = Words(name);
			// the family name starts at a particle ("van"), else it is the last word
			size_t start = words.size() - 1;
			for (size_t i = 1; i + 1 < words.size(); i++) {
				if (std::islower((unsigned char) words[i][0])) {
					start = i;
					break;
				}
			}
			for (size_t i = 0; i < words.size(); i++) {
				std::string& into = i < start ? given : family;
				into += (into.empty() ? "" : " ") + PlainText(words[i]);
			}
		}
		std::string full = given.empty() ? family : given + " " + family;
		if (!suffix.empty())
			full += " " + suffix;
		if (full.empty())
			continue;
		if (names.empty() && firstFamily != nullptr)
			*firstFamily = family;
		names.push_back(full);
	}
	return names;
}


Work
WorkOf(const Entry& entry)
{
	Work work;
	work.citationKey = entry.key;
	work.type = entry.type;
	work.title = entry.Text("title");
	const std::string subtitle = entry.Text("subtitle");
	if (!subtitle.empty() && !work.title.empty())
		work.title += ": " + subtitle;
	work.authors = SplitNames(entry.Raw("author"), &work.firstFamily, &work.etAl);
	work.year = YearOf(entry);
	work.doi = BareDoi(entry.Raw("doi"));
	work.arxivId = ArxivOf(entry, work.doi);
	std::string url = Address(entry.Raw("url"));
	if (url.empty() && Lower(entry.Raw("howpublished")).find("http") != std::string::npos)
		url = Address(entry.Raw("howpublished"));
	const std::string lower = Lower(url);
	if ((lower.compare(0, 7, "http://") == 0 || lower.compare(0, 8, "https://") == 0) && lower.find("doi.org/") == std::string::npos
			&& url.find(' ') == std::string::npos)
		work.url = url;
	if (work.doi.empty() && lower.find("doi.org/") != std::string::npos)
		work.doi = BareDoi(url);
	for (const char* name : {"journal", "journaltitle", "booktitle"}) {
		work.venue = entry.Text(name);
		if (!work.venue.empty())
			break;
	}
	work.series = entry.Text("series");

	std::string who;
	for (const std::string& author : work.authors)
		who += (who.empty() ? "" : ", ") + author;
	std::string where = work.venue;
	if (where.empty())
		where = entry.Text("publisher");
	for (const std::string& part : {who, work.title, where, work.year > 0 ? std::to_string(work.year) : std::string()}) {
		if (part.empty())
			continue;
		if (!work.citation.empty())
			work.citation += work.citation.back() == '.' || work.citation.back() == '?' ? " " : ". ";
		work.citation += part;
	}
	return work;
}


std::vector<Group>
Grouped(const std::vector<Entry>& entries, size_t flatLimit)
{
	std::vector<Work> works;
	for (const Entry& entry : entries)
		works.push_back(WorkOf(entry));
	if (works.size() <= flatLimit)
		return works.empty() ? std::vector<Group>() : std::vector<Group>{Group{"", works}};

	// the group of each work: where it appeared. The volumes of proceedings come after, to the group of their papers
	std::vector<std::string> keys(works.size());
	for (size_t i = 0; i < works.size(); i++) {
		if (works[i].type != "proceedings")
			keys[i] = VenueGroup(works[i]);
	}
	for (size_t i = 0; i < works.size(); i++) {
		const Work& volume = works[i];
		if (volume.type != "proceedings")
			continue;
		// (the DOI of a paper of ACM and others starts with that of its volume; else the year and the title tell)
		for (size_t j = 0; keys[i].empty() && j < works.size(); j++) {
			if (!keys[j].empty() && !volume.doi.empty() && works[j].doi.compare(0, volume.doi.size() + 1, volume.doi + ".") == 0)
				keys[i] = keys[j];
		}
		// ("ECHT '90: Proceedings of ...")
		for (size_t j = 0; keys[i].empty() && j < works.size(); j++) {
			if (!keys[j].empty() && works[j].year == volume.year && Lower(volume.title).compare(0, keys[j].size() + 1, Lower(keys[j]) + ":") == 0)
				keys[i] = keys[j];
		}
		for (size_t j = 0; keys[i].empty() && j < works.size(); j++) {
			if (!keys[j].empty() && works[j].year == volume.year && !works[j].venue.empty() && Lower(volume.title).find(Lower(works[j].venue)) != std::string::npos)
				keys[i] = keys[j];
		}
	}

	std::map<std::string, size_t> sizes;
	size_t grouped = 0;
	for (const std::string& key : keys) {
		if (!key.empty())
			sizes[key]++;
	}
	size_t useful = 0;
	for (const auto& each : sizes) {
		if (each.second >= 3) {
			useful++;
			grouped += each.second;
		}
	}
	// by venue only if that sorts most of the list into groups of some size
	const bool byVenue = useful >= 2 && grouped * 3 >= works.size() * 2;
	if (!byVenue) {
		for (size_t i = 0; i < works.size(); i++)
			keys[i] = works[i].year > 0 ? std::to_string(works[i].year) : "";
	}

	struct Collected {
		std::vector<size_t> members;
		int year = 0;
	};
	std::map<std::string, Collected> collected;
	std::vector<size_t> others;
	for (size_t i = 0; i < works.size(); i++) {
		if (keys[i].empty() || (byVenue && sizes[keys[i]] < 3)) {
			others.push_back(i);
			continue;
		}
		Collected& group = collected[keys[i]];
		// (the volume leads its papers)
		if (works[i].type == "proceedings")
			group.members.insert(group.members.begin(), i);
		else
			group.members.push_back(i);
		if (works[i].year > 0 && (group.year == 0 || works[i].year < group.year))
			group.year = works[i].year;
	}
	if (collected.size() < 2 && others.empty())
		return {Group{"", works}};

	std::vector<std::pair<std::string, Collected>> ordered(collected.begin(), collected.end());
	std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.second.year < b.second.year; });
	std::vector<Group> groups;
	for (const auto& each : ordered) {
		Group group{each.first, {}};
		for (size_t i : each.second.members)
			group.works.push_back(works[i]);
		groups.push_back(group);
	}
	if (!others.empty()) {
		Group group{byVenue ? "Other" : "Without a year", {}};
		for (size_t i : others)
			group.works.push_back(works[i]);
		groups.push_back(group);
	}
	return groups;
}

}	// namespace habibi
