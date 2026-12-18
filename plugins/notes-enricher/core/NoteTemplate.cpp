/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "NoteTemplate.h"

#include <stdio.h>
#include <string.h>

#include <vector>

#include <sen/SenNote.h>
#include <sen/SenNoteStyle.h>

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

/** without the blank lines at the start and the blanks at the end (the indent of the first line stays) */
std::string
Framed(const std::string& text)
{
	size_t start = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\n')
			start = i + 1;
		else if (text[i] != ' ' && text[i] != '\t' && text[i] != '\r')
			break;
	}
	const size_t end = text.find_last_not_of(" \t\r\n");
	return end == std::string::npos || end < start ? std::string() : text.substr(start, end + 1 - start);
}

std::string
Tidied(std::string text)
{
	while (text.size() > 2 && text.compare(text.size() - 3, 3, "\n\n\n") == 0)
		text.pop_back();
	return text;
}

/** the lines of a text, without the blanks at their ends */
std::vector<std::string>
Lines(const std::string& text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		const std::string line = text.substr(start, end - start);
		const size_t last = line.find_last_not_of(" \t\r");
		lines.push_back(last == std::string::npos ? std::string() : line.substr(0, last + 1));
		start = end + 1;
	}
	return lines;
}

bool
IsSection(const std::string& line)
{
	return line.compare(0, 2, "##") == 0;
}

/** the keys of the front matter of a template that are about the template */
const char* const kAboutKeys[] = {"description", "prov:used", "file_name"};

std::string
Field(const std::string& templateText, const char* key)
{
	const auto fields = sen::note::Fields(sen::note::Split(templateText).front);
	const auto hit = fields.find(key);
	if (hit == fields.end())
		return std::string();
	std::string value;
	for (const std::string& each : hit->second)
		value += value.empty() ? each : ", " + each;
	return value;
}

/** the front matter of a template as a note gets it */
std::string
NoteFront(std::string front, const Values& values)
{
	for (const char* key : kAboutKeys)
		front = sen::note::RemoveProperty(front, key);
	if (sen::note::HasProperty(front, "kind"))
		front = sen::note::SetProperty(front, "kind", values.kind);
	return front;
}

/** the value of @p key in front matter, as one text */
std::string
PropertyValue(const std::string& front, const std::string& key)
{
	for (const sen::note::Property& property : sen::note::Properties(front)) {
		if (property.key == key)
			return property.value;
	}
	return std::string();
}

/** whether the section whose heading is line @p at has only what the template (from line @p in) has in it */
bool
IsUntouched(const std::vector<std::string>& lines, size_t at, const std::vector<std::string>& of, size_t in)
{
	size_t next = in + 1;
	for (size_t i = at + 1; i < lines.size() && (lines[i].empty() || lines[i][0] != '#'); i++) {
		if (lines[i].empty())
			continue;
		if (next >= of.size() || lines[i] != of[next])
			return false;
		next++;
	}
	return true;
}

}	// namespace


bool
IsKind(const std::string& kind)
{
	return kind == "log" || kind == "reflection" || kind == "plan" || kind == "spark";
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


namespace {

/** the word that names an entry of a kind in its title and its file name */
const char*
KindWord(const std::string& kind)
{
	if (kind == "reflection")
		return "Reflection";
	if (kind == "plan")
		return "Plan";
	return kind == "spark" ? "Thought" : "Log";
}

}	// namespace


std::string
DefaultNaming(const std::string& kind)
{
	return std::string(KindWord(kind)) + " {{date}}";
}


std::string
DefaultTitle(const std::string& kind)
{
	return DefaultNaming(kind);
}


bool
ValidateTitle(const std::string& pattern, std::string* reason)
{
	if (pattern.find_first_of("\n\r\"") == std::string::npos)
		return true;
	if (reason != nullptr)
		*reason = "a quote or a line break cannot be in a title";
	return false;
}


std::string
TitlePatternOf(const std::string& templateText)
{
	const std::string own = Field(templateText, "title");
	return own.empty() ? DefaultTitle(InfoOf(templateText).kind) : own;
}


bool
ValidateNaming(const std::string& pattern, std::string* reason)
{
	const auto fail = [reason](const char* text) {
		if (reason != nullptr)
			*reason = text;
		return false;
	};
	if (pattern.find_first_of("\n\r\"") != std::string::npos)
		return fail("a quote or a line break cannot be in a name");
	if (pattern.find('/') != std::string::npos || (!pattern.empty() && pattern[0] == '.'))
		return fail("a name, not a path");
	// (each day has its own entry)
	return pattern.find("{{date") != std::string::npos ? true : fail("the name needs {{date}}");
}


std::string
NamingOf(const std::string& templateText, const std::string& kind)
{
	const std::string own = Field(templateText, "file_name");
	return !own.empty() && InfoOf(templateText).kind == kind && ValidateNaming(own, nullptr) ? own : DefaultNaming(kind);
}


std::string
FileName(const Values& values, const std::string& pattern)
{
	std::string name = Expand(pattern.empty() ? DefaultNaming(values.kind) : pattern, values);
	for (char& c : name) {
		if (c == '/' || c == '\n')
			c = '-';
	}
	return name + ".md";
}


std::string
AutoTitle(const Values& values)
{
	return std::string(KindWord(values.kind)) + " " + FormatDate(values.day, "YYYY-MM-DD", values.names);
}


TemplateInfo
InfoOf(const std::string& templateText)
{
	TemplateInfo info;
	info.description = Field(templateText, "description");
	info.source = Field(templateText, "prov:used");
	const std::string kind = Field(templateText, "kind");
	if (IsKind(kind))
		info.kind = kind;
	return info;
}


std::string
TitleFor(const std::string& templateText, const Values& values)
{
	// (a title that asks for the title is filled with the automatic one)
	Values with = values;
	with.title = AutoTitle(values);
	const std::string title = Expand(Field(templateText, "title"), with);
	return title.empty() ? with.title : title;
}


std::string
TemplateFileName(const std::string& kind)
{
	if (kind == "reflection")
		return "reflection-evening.md";
	if (kind == "plan")
		return "plan-day.md";
	return kind == "spark" ? "creative-thought.md" : "log-productivity.md";
}


std::string
DefaultTemplate(const std::string& kind)
{
	if (kind == "reflection")
		return "# Looking back: {{longdate}}\n\n## What happened\n\n## What I learned\n\n";
	if (kind == "plan")
		return "# Plan: {{longdate}}\n\n## Goals\n\n- \n\n## Notes\n\n";
	if (kind == "spark")
		return "# Open thought: {{longdate}}\n\n## Spark\n\n- \n\n## Connections to explore\n\n";
	return "# {{longdate}}\n\n";
}


std::string
Render(const std::string& templateText, const Values& values)
{
	sen::note::Document document = sen::note::Split(templateText);
	if (!document.front.empty())
		document.front = NoteFront(document.front, values);
	return Tidied(Expand(sen::note::Join(document), values));
}


std::string
WrittenText(const std::string& body, const std::string& templateText, const Values& values)
{
	const std::vector<std::string> lines = Lines(body);
	std::vector<std::string> of;
	for (const std::string& line : Lines(Expand(sen::note::Split(templateText).body, values))) {
		if (!line.empty())
			of.push_back(line);
	}

	// the lines of the template at the start, as far as they are unchanged
	size_t start = 0, matched = 0;
	for (; start < lines.size(); start++) {
		if (lines[start].empty())
			continue;
		if (matched >= of.size() || lines[start] != of[matched] || (IsSection(lines[start]) && !IsUntouched(lines, start, of, matched)))
			break;
		matched++;
	}
	// and at the end
	size_t end = lines.size(), left = of.size();
	for (; end > start; end--) {
		if (lines[end - 1].empty())
			continue;
		if (left == 0 || lines[end - 1] != of[left - 1])
			break;
		left--;
	}

	std::string written;
	for (size_t i = start; i < end; i++)
		written += lines[i] + "\n";
	return Framed(written);
}


std::string
ApplyTemplate(const std::string& note, const std::string& oldTemplate, const Values& from, const std::string& newTemplate, const Values& to)
{
	const sen::note::Document document = sen::note::Split(note);
	const sen::note::Document wanted = sen::note::Split(newTemplate);
	const std::string written = WrittenText(document.body, oldTemplate, from);

	sen::note::Document result;
	result.body = Render(wanted.body, to);
	if (!written.empty())
		result.body = Framed(result.body) + (Framed(result.body).empty() ? "" : "\n\n") + written + "\n";

	result.front = document.front;
	const std::string added = wanted.front.empty() ? std::string() : Expand(NoteFront(wanted.front, to), to);
	// (what is still as the old template made it follows the new one: a title or tags that nobody changed)
	const sen::note::Document before = sen::note::Split(oldTemplate);
	const std::string made = before.front.empty() ? std::string() : Expand(NoteFront(before.front, from), from);
	for (const sen::note::Property& property : sen::note::Properties(added)) {
		// (the style is not a plain value: below)
		if (!property.editable || property.key == "style")
			continue;
		if (sen::note::HasProperty(result.front, property.key)) {
			const std::string now = PropertyValue(result.front, property.key);
			const bool untouched = (sen::note::HasProperty(made, property.key) && now == PropertyValue(made, property.key))
				|| (property.key == "title" && now == AutoTitle(from));
			if (!untouched || now == property.value)
				continue;
		}
		result.front = sen::note::SetProperty(result.front, property.key, property.value);
	}
	// (the style follows the new template too, unless it was made the note's own)
	if (sen::note::StyleOf(result.front) == sen::note::StyleOf(made))
		result.front = sen::note::SetStyle(result.front, sen::note::StyleOf(added));
	if (sen::note::HasProperty(result.front, "kind"))
		result.front = sen::note::SetProperty(result.front, "kind", to.kind);
	return sen::note::Join(result);
}


std::string
MoveHeading(const std::string& note, const Values& from, const Values& to)
{
	sen::note::Document document = sen::note::Split(note);
	std::string& body = document.body;
	size_t line = 0;
	while (line < body.size()) {
		size_t end = body.find('\n', line);
		if (end == std::string::npos)
			end = body.size();
		if (body[line] == '#') {
			// (the date as it is written in full, else as a number)
			const std::string olds[] = {Expand("{{longdate}}", from), FormatDate(from.day, "YYYY-MM-DD", from.names)};
			const std::string news[] = {Expand("{{longdate}}", to), FormatDate(to.day, "YYYY-MM-DD", to.names)};
			for (int i = 0; i < 2; i++) {
				const size_t hit = body.find(olds[i], line);
				if (hit != std::string::npos && hit + olds[i].size() <= end) {
					body.replace(hit, olds[i].size(), news[i]);
					return sen::note::Join(document);
				}
			}
		}
		line = end + 1;
	}
	return note;
}


std::string
WithSample(const std::string& note, const std::string& sample)
{
	sen::note::Document document = sen::note::Split(note);
	std::string& body = document.body;
	size_t at = 0;
	// (below the first heading, so that it is seen at once; at the top without one)
	for (size_t line = 0; line < body.size();) {
		size_t end = body.find('\n', line);
		end = end == std::string::npos ? body.size() : end + 1;
		if (body[line] == '#') {
			at = end;
			break;
		}
		line = end;
	}
	std::string text = body.substr(0, at);
	if (!text.empty() && text.back() != '\n')
		text += '\n';
	if (!text.empty())
		text += '\n';
	body = text + Framed(sample) + "\n\n" + body.substr(at);
	return sen::note::Join(document);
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
