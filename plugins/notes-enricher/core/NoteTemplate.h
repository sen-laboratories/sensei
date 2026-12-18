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
 *
 * A template is front matter and text. Of its front matter `description` (what the template is for) and `prov:used` (where it comes from) are about the template and are
 * not written into notes; `title` is the title of the note.
 *
 * In a note, all that is not front matter is its content: there is no place in a template that marks where text goes.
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

/** whether @p kind is one of `log`, `reflection`, `plan`, `spark` */
bool IsKind(const std::string& kind);

std::string FormatDate(const Day& day, const std::string& format, const Names& names);

/** the text with its placeholders filled in */
std::string Expand(const std::string& text, const Values& values);

/** the pattern of the file names of entries of a kind where the template says none: the word of the kind and the date, `Reflection {{date}}`: the same text as the title */
std::string DefaultNaming(const std::string& kind);

/** the pattern of the titles of entries of a kind where the template says none: the same as DefaultNaming() */
std::string DefaultTitle(const std::string& kind);

/** whether @p pattern can name entries; else @p reason says why */
bool ValidateNaming(const std::string& pattern, std::string* reason);

/** whether @p pattern can be the title of entries (a text without quotes and line breaks); else @p reason says why */
bool ValidateTitle(const std::string& pattern, std::string* reason);

/** the pattern of the titles that a template makes: its `title`, else DefaultTitle() of its kind */
std::string TitlePatternOf(const std::string& templateText);

/** the pattern of an entry of @p kind made with @p templateText: its `file_name`, if the template is for that kind, else DefaultNaming() */
std::string NamingOf(const std::string& templateText, const std::string& kind);

/** the name of the file of an entry from @p pattern (placeholders, `.md` is added); empty: DefaultNaming() of its kind */
std::string FileName(const Values& values, const std::string& pattern = std::string());

/** the title that an entry gets by itself: the word of its kind and the date, `Log 2026-12-12`, `Plan 2026-12-12`, `Reflection 2026-12-12`, `Thought 2026-12-12` */
std::string AutoTitle(const Values& values);

/** what a template says about itself in its front matter */
struct TemplateInfo {
	std::string description;	///< `description`: what it is for
	std::string source;			///< `prov:used`: where it comes from
	std::string kind = "log";	///< `kind`: the kind of entry that it is for
};

TemplateInfo InfoOf(const std::string& templateText);

/** the title of a note made with @p templateText: the `title` of its front matter filled in, else AutoTitle() */
std::string TitleFor(const std::string& templateText, const Values& values);

/** the name of the template of a kind that comes with the journal: `log-productivity.md`, `reflection-evening.md`, `plan-day.md`,
 * `creative-thought.md` */
std::string TemplateFileName(const std::string& kind);

/** the template of a kind that the plugin falls back to where the templates of the journal are not installed */
std::string DefaultTemplate(const std::string& kind);

/** a template filled in for a new note */
std::string Render(const std::string& templateText, const Values& values);

/**
 * What a person wrote in the text of a note that was made with @p templateText: without the lines of the template at its start and at its end, when they are unchanged. The
 * heading of a section that has something written in it stays with it (the title, a heading of the first level, does not).
 */
std::string WrittenText(const std::string& body, const std::string& templateText, const Values& values);

/**
 * The note (front matter and text) with a template applied: @p newTemplate filled in, followed by what was written (nothing of it is lost). The front matter of the note
 * stays; the keys that only the template has are added and `kind` says the new one. @p from: the day and kind that the note was made with @p oldTemplate for.
 */
std::string ApplyTemplate(const std::string& note, const std::string& oldTemplate, const Values& from, const std::string& newTemplate, const Values& to);

/** the note with the first heading that says the day of @p from saying the day of @p to */
std::string MoveHeading(const std::string& note, const Values& from, const Values& to);

/** @p note with @p sample as text below its first heading: what a preview of a template shows */
std::string WithSample(const std::string& note, const std::string& sample);

/** `2026-12-12`, at the start of a longer text too; false if it is no date */
bool ParseDate(const std::string& text, Day* day);

}	// namespace notes
