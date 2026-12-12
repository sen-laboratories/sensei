/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file NoteTemplate.h
 * @brief The templates of journal entries: the placeholders in them (as Obsidian has them), the date formats, the names of the files and the templates that come with the plugin.
 * Plain C++, no Haiku API.
 *
 * Placeholders: `{{date}}` (YYYY-MM-DD) or `{{date:FORMAT}}`, `{{time}}` (HH:mm) or `{{time:FORMAT}}`, `{{title}}`, `{{kind}}`, `{{weekday}}` (also `{{dayofweek}}`), `{{context}}`,
 * `{{context_id}}`, `{{template}}` and `{{longdate}}` (the date with the weekday, written as is usual in the language of the person). In a format: `YYYY` `YY` the year, `MMMM` `MMM` `MM` `M` the month, `DD` `D` the day, `dddd` `ddd` the weekday, `HH` `H` `mm` the time;
 * other characters stay as they are. A placeholder that is not known stays in the text.
 */

#include <string>

namespace notes {

/** a day and a time of day in the time of the person */
struct Day {
	int year = 1970;
	int month = 1;		///< 1 to 12
	int day = 1;
	int hour = 0;
	int minute = 0;
	int weekday = 0;	///< 0 Sunday to 6 Saturday
};

/** the names of weekdays (from Sunday) and months, in the language of the person */
struct Names {
	std::string weekdays[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
	std::string months[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
};

struct Values {
	Day day;
	Names names;
	std::string title;
	std::string kind = "log";
	std::string context;
	std::string contextId;
	std::string templateName;
	std::string longDate;	///< the date as the language of the person writes it in full (empty: `dddd, D MMMM YYYY`)
};

/** whether @p kind is one of `log`, `reflection`, `plan` */
bool IsKind(const std::string& kind);

std::string FormatDate(const Day& day, const std::string& format, const Names& names);

/** the text with its placeholders filled in */
std::string Expand(const std::string& text, const Values& values);

/** the name of the file of an entry: `2026-12-12.md` for a log, `2026-12-12 (plan).md` for the other kinds */
std::string FileName(const Values& values);

/** the name of the template of a kind: `daily.md`, `reflection.md`, `plan.md` */
std::string TemplateFileName(const std::string& kind);

/** the template of a kind that comes with the plugin */
std::string DefaultTemplate(const std::string& kind);

/** `2026-12-12`, at the start of a longer text too; false if it is no date */
bool ParseDate(const std::string& text, Day* day);

}	// namespace notes
