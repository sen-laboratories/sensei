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
			settings->templates = sen::note::ParseTemplateList(value);
		} else if (key == "default_template") {
			settings->defaultTemplate = value;
		} else if (key == "rules") {
			settings->rules = sen::note::ParseTemplateRules(value);
		} else if (key == "front_matter")
			settings->frontMatter = st::ParseBool(value, settings->frontMatter);
		else if (key == "tag_labels")
			settings->tagLabels = st::ParseBool(value, settings->tagLabels);
		else if (key == "lowercase")
			settings->lowercase = st::ParseBool(value, settings->lowercase);
		else if (key == "meta_block")
			settings->metaBlock = value == "folded" || value == "open" ? value : "";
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
	if (key == "templates" || key == "rules")
		return true;
	if (key == "default_template")
		return v.find('/') == std::string::npos && (v.empty() || v[0] != '.') ? true : fail("the name of a template");
	if (key == "meta_block") {
		if (value == "none" || value == "folded" || value == "open" || value.empty())
			return true;
		if (reason != nullptr)
			*reason = "none, folded or open";
		return false;
	}
	if (key == "front_matter" || key == "tag_labels" || key == "lowercase")
		return st::IsBool(v) ? true : fail("yes or no");
	return fail("no such setting");
}

std::vector<TemplateChoice>
Arrange(const std::vector<TemplateChoice>& stored, const std::vector<std::string>& available)
{
	return sen::note::ArrangeTemplates(stored, available);
}


std::string
TemplatesLine(const std::vector<TemplateChoice>& templates)
{
	return sen::note::TemplateListLine(templates);
}

}	// namespace notes
