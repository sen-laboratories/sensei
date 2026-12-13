/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperUpdates.h"

#include <algorithm>
#include <cstdio>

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
