/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperUpdates.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "PaperApi.h"
#include "PaperDoi.h"
#include "PaperString.h"

namespace paperboy {

namespace {

using nlohmann::json;

std::string
Text(const json& object, const char* key)
{
	const auto found = object.find(key);
	return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/** the first text of a list, as Crossref gives titles */
std::string
First(const json& object, const char* key)
{
	const auto found = object.find(key);
	if (found == object.end() || !found->is_array() || found->empty() || !(*found)[0].is_string())
		return std::string();
	return SqueezeBlanks((*found)[0].get<std::string>());
}

/** `{"date-parts": [[2010, 2, 6]]}` as 2010-02-06 (shorter if parts are missing) */
std::string
DateOf(const json& object, const char* key)
{
	const auto found = object.find(key);
	if (found == object.end() || !found->is_object())
		return std::string();
	const auto parts = found->find("date-parts");
	if (parts == found->end() || !parts->is_array() || parts->empty() || !(*parts)[0].is_array())
		return std::string();
	std::string date;
	for (const json& part : (*parts)[0]) {
		if (!part.is_number())
			break;
		const int value = static_cast<int>(part.get<double>());
		if (date.empty() ? value < 1 || value > 9999 : value < 1 || value > 31)
			break;
		char text[16];
		snprintf(text, sizeof(text), date.empty() ? "%04d" : "-%02d", value);
		date += text;
		if (date.size() >= 10)
			break;
	}
	return date;
}

std::vector<Notice>
Notices(const json& message, const char* key)
{
	std::vector<Notice> notices;
	const auto list = message.find(key);
	if (list == message.end() || !list->is_array())
		return notices;
	for (const json& each : *list) {
		if (!each.is_object())
			continue;
		Notice notice;
		notice.doi = NormalizeDoi(Text(each, "DOI"));
		notice.type = Text(each, "type");
		std::replace(notice.type.begin(), notice.type.end(), '-', '_');
		notice.label = SqueezeBlanks(Text(each, "label"));
		notice.date = DateOf(each, "updated");
		if (notice.doi.empty() || notice.type.empty())
			continue;
		const bool known = std::any_of(notices.begin(), notices.end(),
			[&notice](const Notice& other) { return other.doi == notice.doi && other.type == notice.type; });
		if (!known)
			notices.push_back(notice);
	}
	return notices;
}

std::string
Lowered(std::string text)
{
	for (char& c : text)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return text;
}

/** what can follow "retracted" in a mark, longest first */
const char* const kMarkedKinds[] = {" book chapter", " article", " chapter", " paper", " publication", " review"};

/** the length of "retracted[ article]" at @p at of the lowered text, 0 if it is not there */
size_t
MarkWords(const std::string& lower, size_t at)
{
	if (lower.compare(at, 9, "retracted") != 0)
		return 0;
	for (const char* kind : kMarkedKinds) {
		const size_t length = std::char_traits<char>::length(kind);
		if (lower.compare(at + 9, length, kind) == 0)
			return 9 + length;
	}
	return 9;
}

size_t
SkipBlanks(const std::string& text, size_t at)
{
	while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at])))
		at++;
	return at;
}

/**
 * The mark before a title: how many bytes it takes (0 without one), @p certain whether it can only mean that the work is retracted (brackets, or capitals).
 */
size_t
LeadingMark(const std::string& title, bool* certain)
{
	const std::string lower = Lowered(title);
	const size_t start = SkipBlanks(title, 0);
	const bool bracketed = start < title.size() && (title[start] == '[' || title[start] == '(');
	const size_t word = bracketed ? start + 1 : start;
	const size_t length = MarkWords(lower, word);
	if (length == 0)
		return 0;
	size_t at = SkipBlanks(title, word + length);
	if (bracketed) {
		if (at >= title.size() || title[at] != (title[start] == '[' ? ']' : ')'))
			return 0;
		at = SkipBlanks(title, at + 1);
		// ("[Retracted]: title", "[Retracted] - title")
		if (at < title.size() && (title[at] == ':' || title[at] == '-'))
			at++;
		*certain = true;
	} else {
		// a colon, a dash with blanks or a long dash: without one the word begins the title ("Retracted science and its citations")
		if (at < title.size() && title[at] == ':')
			at++;
		else if (at > word + length && at + 1 < title.size() && title[at] == '-' && std::isspace(static_cast<unsigned char>(title[at + 1])))
			at++;
		else if (title.compare(at, 3, "\xE2\x80\x93") == 0 || title.compare(at, 3, "\xE2\x80\x94") == 0)
			at += 3;
		else
			return 0;
		*certain = title.compare(word, 9, "RETRACTED") == 0;
	}
	at = SkipBlanks(title, at);
	return at < title.size() ? at : 0;
}

/** The mark after a title, "(retracted)" or "[retracted article]": where it begins, npos without one. */
size_t
TrailingMark(const std::string& title)
{
	size_t end = title.size();
	while (end > 0 && (std::isspace(static_cast<unsigned char>(title[end - 1])) || title[end - 1] == '.'))
		end--;
	if (end == 0 || (title[end - 1] != ')' && title[end - 1] != ']'))
		return std::string::npos;
	const size_t open = title.rfind(title[end - 1] == ')' ? '(' : '[', end - 1);
	if (open == std::string::npos || open == 0)
		return std::string::npos;
	const size_t length = MarkWords(Lowered(title), open + 1);
	if (length == 0 || open + 1 + length != end - 1)
		return std::string::npos;
	size_t at = open;
	while (at > 0 && std::isspace(static_cast<unsigned char>(title[at - 1])))
		at--;
	return at > 0 ? at : std::string::npos;
}

/** the DOI that a cited work is asked about, "" without one */
std::string
DoiOf(const CitedWork& work)
{
	if (!work.entry.doi.empty())
		return NormalizeDoi(work.entry.doi);
	return work.entry.arxivId.empty() ? std::string() : NormalizeDoi(ArxivDoi(work.entry.arxivId));
}

}	// namespace


std::string
CrossrefWorkUrl(const std::string& doi)
{
	return "https://api.crossref.org/works/" + UrlEncode(doi, "/");
}


bool
ParseCrossrefUpdates(const std::string& body, UpdateRecord* record)
{
	const json answer = json::parse(body, nullptr, false);
	if (!answer.is_object())
		return false;
	const auto message = answer.find("message");
	if (message == answer.end() || !message->is_object() || Text(*message, "DOI").empty())
		return false;
	*record = UpdateRecord();
	record->doi = NormalizeDoi(Text(*message, "DOI"));
	record->title = First(*message, "title");
	record->venue = First(*message, "container-title");
	record->date = DateOf(*message, "issued");
	if (record->date.size() >= 4)
		record->year = std::stoi(record->date.substr(0, 4));
	record->updatedBy = Notices(*message, "updated-by");
	record->updates = Notices(*message, "update-to");
	return true;
}


UpdateKind
KindOf(const std::string& type)
{
	if (type == "retraction" || type == "withdrawal" || type == "removal")
		return UpdateKind::kRetraction;
	if (type == "correction" || type == "corrigendum" || type == "erratum" || type == "addendum" || type == "clarification" || type == "expression_of_concern"
			|| type == "partial_retraction")
		return UpdateKind::kRevision;
	if (type == "new_version" || type == "new_edition")
		return UpdateKind::kSupersession;
	return UpdateKind::kOther;
}


std::string
StatusOf(const std::string& type)
{
	switch (KindOf(type)) {
		case UpdateKind::kRetraction:
			return "retracted";
		case UpdateKind::kRevision:
			return type == "expression_of_concern" ? "expression of concern" : "corrected";
		case UpdateKind::kSupersession:
			return "superseded";
		default:
			return std::string();
	}
}


int
StatusRank(const std::string& status)
{
	if (status == "retracted")
		return 4;
	if (status == "expression of concern")
		return 3;
	if (status == "superseded")
		return 2;
	return status == "corrected" ? 1 : 0;
}

}	// namespace paperboy

namespace paperboy {

std::vector<std::string>
DoisToCheck(const std::vector<CitedWork>& works)
{
	std::vector<std::string> dois;
	std::set<std::string> seen;
	for (const CitedWork& work : works) {
		const std::string doi = DoiOf(work);
		// (a comma or a bar separates the values of a filter)
		if (!doi.empty() && doi.find_first_of(",|") == std::string::npos && seen.insert(doi).second)
			dois.push_back(doi);
	}
	return dois;
}


size_t
MarkRetracted(const std::vector<std::string>& retracted, std::vector<CitedWork>* works)
{
	const std::set<std::string> dois(retracted.begin(), retracted.end());
	size_t count = 0;
	for (CitedWork& work : *works) {
		if (!work.retracted && dois.count(DoiOf(work)) > 0 && !DoiOf(work).empty())
			work.retracted = true;
		if (work.retracted)
			count++;
	}
	return count;
}


bool
SaysRetracted(const std::string& title)
{
	bool certain = false;
	if (LeadingMark(title, &certain) > 0 && certain)
		return true;
	return TrailingMark(title) != std::string::npos;
}


std::string
PlainTitle(const std::string& title)
{
	std::string plain = title;
	for (;;) {
		bool certain = false;
		const size_t lead = LeadingMark(plain, &certain);
		if (lead > 0) {
			plain.erase(0, lead);
			continue;
		}
		const size_t trail = TrailingMark(plain);
		if (trail == std::string::npos)
			return plain;
		plain.erase(trail);
	}
}


std::string
RetractedName(const std::string& title)
{
	const std::string plain = PlainTitle(title);
	return plain.empty() ? plain : plain + " (retracted)";
}


std::string
PlainNoticeTitle(const std::string& title)
{
	// longest first; "notice to" needs no colon, the others do (or a dash)
	static const char* const kHeads[] = {"notice of retraction", "retraction notice to", "retraction note to", "retraction statement", "retraction notice",
		"retraction note", "retraction to", "retraction of", "retraction", "retracted article", "retracted"};
	const std::string lower = Lowered(title);
	const size_t start = SkipBlanks(title, 0);
	for (const char* head : kHeads) {
		const size_t length = std::char_traits<char>::length(head);
		if (lower.compare(start, length, head) != 0)
			continue;
		size_t at = SkipBlanks(title, start + length);
		const bool blank = at > start + length;
		if (at < title.size() && title[at] == ':')
			at++;
		else if (blank && at + 1 < title.size() && title[at] == '-' && std::isspace(static_cast<unsigned char>(title[at + 1])))
			at++;
		else if (title.compare(at, 3, "\xE2\x80\x93") == 0 || title.compare(at, 3, "\xE2\x80\x94") == 0)
			at += 3;
		else if (!(blank && std::string(head) == "retraction notice to"))
			continue;
		std::string rest = title.substr(SkipBlanks(title, at));
		// ("Retraction notice to “A study” [Journal 5 (2010) 1-2]": the quoted title)
		for (const auto& quote : {std::pair<const char*, const char*>{"\"", "\""}, {"\xE2\x80\x9C", "\xE2\x80\x9D"}}) {
			const size_t open = std::char_traits<char>::length(quote.first);
			const size_t close = rest.rfind(quote.second);
			if (rest.compare(0, open, quote.first) == 0 && close != std::string::npos && close >= open) {
				rest = rest.substr(open, close - open);
				break;
			}
		}
		return rest.empty() ? title : PlainTitle(rest);
	}
	return title;
}


void
UnmarkTitle(Paper* paper)
{
	if (!paper->retracted && !SaysRetracted(paper->title))
		return;
	paper->retracted = true;
	paper->title = PlainTitle(paper->title);
}

}	// namespace paperboy
