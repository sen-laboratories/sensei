/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <functional>
#include <string>

#include "../../common/SettingsSession.h"
#include "core/NoteSettings.h"

namespace notes {

/** the settings as they are stored (`sen/notes/notes.settings` in the settings folder); the defaults without a file */
void LoadSettings(Settings* settings);

/**
 * The text of the template of a kind: the file that the settings name, in the folder of the templates (`sen/notes/templates`). A template that comes with the plugin is written
 * there when it is first needed, so that it can be changed. @p name: the name of the file, if asked for.
 */
std::string TemplateText(const std::string& kind, const Settings& settings, std::string* name = nullptr);

/**
 * The settings of the journal for the settings window of SEN and for Shoji (see common/SettingsSession.h): the templates, which one an entry gets (the default one, and rules of
 * time, context and place), the look of the text of each template and the pattern of the names of its entries (both kept in its front matter), and what is made of the front
 * matter and the tags.
 */
class SettingsProvider : public sensei::SettingsProvider {
public:
	virtual void		Describe(BMessage* settings, BMessage* schema, BMessage* defaults);
	virtual status_t	Apply(const BMessage& changes, std::vector<std::string>* refused);
	/** an entry of the template of that name with sample text: what the preview shows */
	std::function<std::string(const std::string&)> sample;

private:
	/** where the machine is, asked for once (the choices of the places of the rules) */
	bool				fPlaceAsked = false;
	std::string			fCity;
	std::string			fCountry;
};

}	// namespace notes
