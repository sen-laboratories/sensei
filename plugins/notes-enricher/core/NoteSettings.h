/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file NoteSettings.h
 * @brief The settings of the journal (`sen/notes/notes.settings`: lines of `key = value`). Plain C++, no Haiku API.
 */

#include <string>
#include <vector>

#include <sen/SenNoteTemplates.h>

namespace notes {

/** a template of the list: the name of its file and whether it is in use */
using TemplateChoice = sen::note::TemplateChoice;

struct Settings {
	std::vector<TemplateChoice> templates;			///< the order of the list and what is checked, as it was stored (see Arrange())
	std::string defaultTemplate;					///< the file name of the template of a new entry when none is named (empty: the first log in use)
	std::vector<sen::note::TemplateRule> rules = sen::note::DefaultTemplateRules();	///< which template an entry gets when none is named; without one that fits, the default one
	bool frontMatter = true;						///< attributes that the file does not have are taken from the front matter
	bool tagLabels = true;							///< the tags of an entry are made into labels
	bool lowercase = true;							///< and written in lower case
	std::string metaBlock;							///< the front matter in the journal window: empty (none), `folded` or `open`
};

/**
 * The list of the templates: those of @p stored that there are, in their order; then those of @p available that it does not name: the ones that the journal brings for the
 * three kinds are checked (and come first), the others are not. For a kind the first checked template of it is used.
 */
std::vector<TemplateChoice> Arrange(const std::vector<TemplateChoice>& stored, const std::vector<std::string>& available);

/** the list as the settings file has it: `a.md, -b.md` (a `-`: not checked) */
std::string TemplatesLine(const std::vector<TemplateChoice>& templates);

/** reads the text of a settings file into @p settings; what is not valid is left as it is */
void ParseSettings(const std::string& text, Settings* settings);

/** whether @p value can be stored for @p key; else @p reason says why */
bool ValidateSetting(const std::string& key, const std::string& value, std::string* reason);

}	// namespace notes
