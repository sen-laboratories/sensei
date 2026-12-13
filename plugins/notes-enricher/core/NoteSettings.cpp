/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "NoteSettings.h"

#include <algorithm>

#include "../../../common/SettingsText.h"
#include "NoteTemplate.h"

namespace notes {

namespace st = sensei::settingstext;

void
ParseSettings(const std::string& text, Settings* settings)
{
	for (const auto& pair : st::Pairs(text)) {
		const std::string& key = pair.first;
		const std::string value = st::Trim(pair.second);
		std::string reason;
		if (!ValidateSetting(key, value, &reason))
			continue;
		if (key == "templates") {
			settings->templates.clear();
			for (size_t from = 0; from <= value.size();) {
				size_t to = value.find(',', from);
				if (to == std::string::npos)
					to = value.size();
				std::string name = st::Trim(value.substr(from, to - from));
				from = to + 1;
				const bool use = name.empty() || name[0] != '-';
				if (!use)
					name = st::Trim(name.substr(1));
				if (!name.empty() && name.find('/') == std::string::npos && name[0] != '.')
					settings->templates.push_back({name, use});
			}
		} else if (key == "file_name")
			settings->fileName = value;
		else if (key == "front_matter")
			settings->frontMatter = st::ParseBool(value, settings->frontMatter);
		else if (key == "tag_labels")
			settings->tagLabels = st::ParseBool(value, settings->tagLabels);
		else if (key == "lowercase")
			settings->lowercase = st::ParseBool(value, settings->lowercase);
	}
}


bool
ValidateSetting(const std::string& key, const std::string& value, std::string* reason)
{
	auto fail = [reason](const char* text) {
		if (reason != nullptr)
			*reason = text;
		return false;
	};
	const std::string v = st::Trim(value);
	if (v.find_first_of("#\n\r") != std::string::npos)
		return fail("a # or a line break cannot be stored in the settings file");
	// (each name of the list is checked when it is read: one that is none does not take the others with it)
	if (key == "templates")
		return true;
	if (key == "file_name") {
		if (v.find('/') != std::string::npos || (!v.empty() && v[0] == '.'))
			return fail("a name, not a path");
		// (each day has its own entry)
		return v.find("{{date") != std::string::npos ? true : fail("the name needs {{date}}");
	}
	if (key == "front_matter" || key == "tag_labels" || key == "lowercase")
		return st::IsBool(v) ? true : fail("yes or no");
	return fail("no such setting");
}

std::vector<TemplateChoice>
Arrange(const std::vector<TemplateChoice>& stored, const std::vector<std::string>& available)
{
	std::vector<TemplateChoice> list;
	const auto there = [&available](const std::string& name) { return std::find(available.begin(), available.end(), name) != available.end(); };
	const auto listed = [&list](const std::string& name) {
		return std::any_of(list.begin(), list.end(), [&name](const TemplateChoice& each) { return each.name == name; });
	};
	for (const TemplateChoice& each : stored) {
		if (there(each.name) && !listed(each.name))
			list.push_back(each);
	}
	for (const char* kind : {"log", "reflection", "plan"}) {
		const std::string name = TemplateFileName(kind);
		if (there(name) && !listed(name))
			list.push_back({name, true});
	}
	std::vector<std::string> others(available);
	std::sort(others.begin(), others.end());
	for (const std::string& name : others) {
		if (!listed(name))
			list.push_back({name, false});
	}
	return list;
}


std::string
TemplatesLine(const std::vector<TemplateChoice>& templates)
{
	std::string line;
	for (const TemplateChoice& each : templates)
		line += (line.empty() ? "" : ", ") + std::string(each.use ? "" : "-") + each.name;
	return line;
}

}	// namespace notes
