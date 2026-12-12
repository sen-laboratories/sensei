/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "NoteTemplate.h"

#include <stdio.h>
#include <string.h>

namespace notes {

namespace {

std::string
Number(int value, int digits)
{
	char text[16];
	snprintf(text, sizeof(text), "%0*d", digits, value);
	return text;
}

std::string
Value(const std::string& name, const std::string& format, const Values& values, bool* known)
{
	*known = true;
	if (name == "date")
		return FormatDate(values.day, format.empty() ? "YYYY-MM-DD" : format, values.names);
	if (name == "time")
		return FormatDate(values.day, format.empty() ? "HH:mm" : format, values.names);
	if (name == "longdate")
		return values.longDate.empty() ? FormatDate(values.day, "dddd, D MMMM YYYY", values.names) : values.longDate;
	if (name == "title")
		return values.title;
	if (name == "kind")
		return values.kind;
	if (name == "weekday" || name == "dayofweek")
		return FormatDate(values.day, "dddd", values.names);
	if (name == "context")
		return values.context;
	if (name == "context_id")
		return values.contextId;
	if (name == "template")
		return values.templateName;
	*known = false;
	return std::string();
}

}	// namespace


bool
IsKind(const std::string& kind)
{
	return kind == "log" || kind == "reflection" || kind == "plan";
}


std::string
FormatDate(const Day& day, const std::string& format, const Names& names)
{
	// (the longer token before the shorter one that starts it)
	static const char* const kTokens[] = {"YYYY", "YY", "MMMM", "MMM", "MM", "M", "dddd", "ddd", "DD", "D", "HH", "H", "mm"};
	const int month = day.month >= 1 && day.month <= 12 ? day.month : 1;
	const int weekday = day.weekday >= 0 && day.weekday <= 6 ? day.weekday : 0;
	std::string result;
	size_t i = 0;
	while (i < format.size()) {
		const char* token = NULL;
		for (const char* each : kTokens) {
			if (format.compare(i, strlen(each), each) == 0) {
				token = each;
				break;
			}
		}
		if (token == NULL) {
			result += format[i++];
			continue;
		}
		const std::string name = token;
		if (name == "YYYY")
			result += Number(day.year, 4);
		else if (name == "YY")
			result += Number(day.year % 100, 2);
		else if (name == "MMMM")
			result += names.months[month - 1];
		else if (name == "MMM")
			result += names.months[month - 1].substr(0, 3);
		else if (name == "MM")
			result += Number(month, 2);
		else if (name == "M")
			result += Number(month, 1);
		else if (name == "dddd")
			result += names.weekdays[weekday];
		else if (name == "ddd")
			result += names.weekdays[weekday].substr(0, 3);
		else if (name == "DD")
			result += Number(day.day, 2);
		else if (name == "D")
			result += Number(day.day, 1);
		else if (name == "HH")
			result += Number(day.hour, 2);
		else if (name == "H")
			result += Number(day.hour, 1);
		else
			result += Number(day.minute, 2);
		i += name.size();
	}
	return result;
}


std::string
Expand(const std::string& text, const Values& values)
{
	std::string result;
	size_t from = 0;
	while (from < text.size()) {
		const size_t open = text.find("{{", from);
		const size_t close = open == std::string::npos ? std::string::npos : text.find("}}", open + 2);
		if (close == std::string::npos) {
			result += text.substr(from);
			break;
		}
		result += text.substr(from, open - from);
		const std::string inside = text.substr(open + 2, close - open - 2);
		const size_t colon = inside.find(':');
		bool known = false;
		const std::string value = Value(inside.substr(0, colon), colon == std::string::npos ? "" : inside.substr(colon + 1), values, &known);
		result += known ? value : text.substr(open, close + 2 - open);
		from = close + 2;
	}
	return result;
}


std::string
FileName(const Values& values)
{
	const std::string pattern = values.kind == "log" || !IsKind(values.kind) ? "{{date}}" : "{{date}} ({{kind}})";
	return Expand(pattern, values) + ".md";
}


std::string
TemplateFileName(const std::string& kind)
{
	return kind == "reflection" ? "reflection.md" : (kind == "plan" ? "plan.md" : "daily.md");
}


std::string
DefaultTemplate(const std::string& kind)
{
	if (kind == "reflection")
		return "# Looking back: {{longdate}}\n\n## What happened\n\n\n## What I learned\n\n";
	if (kind == "plan")
		return "# Plan: {{longdate}}\n\n## Goals\n\n- \n";
	return "# {{longdate}}\n\n";
}


bool
ParseDate(const std::string& text, Day* day)
{
	int year = 0, month = 0, date = 0;
	if (sscanf(text.c_str(), "%4d-%2d-%2d", &year, &month, &date) != 3 || year < 1 || month < 1 || month > 12 || date < 1 || date > 31)
		return false;
	day->year = year;
	day->month = month;
	day->day = date;
	// (Sakamoto's method)
	static const int kOffsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
	const int y = month < 3 ? year - 1 : year;
	day->weekday = (y + y / 4 - y / 100 + y / 400 + kOffsets[month - 1] + date) % 7;
	return true;
}

}	// namespace notes
