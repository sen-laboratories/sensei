/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file PaperUpdates.h
 * @brief What later notices say of a work (retraction, correction, new version), as the record that Crossref has of a DOI tells it (`updated-by`, with the findings of
 * Retraction Watch, and `update-to` for a work that is itself a notice). Plain C++, no Haiku API.
 */

#include <string>
#include <vector>

#include "PaperCitations.h"

namespace paperboy {

/** what a notice does to a work */
enum class UpdateKind {
	kRetraction,		///< the work is withdrawn
	kRevision,			///< corrected, added to, or doubted
	kSupersession,		///< replaced by a newer version or edition
	kOther				///< nothing that is said of a work (a new update type that is not known here)
};

struct Notice {
	std::string doi;		///< of the notice (`updated-by`), or of the work that is updated (`update-to`)
	std::string type;		///< as Crossref has it: retraction, correction, erratum, expression_of_concern, new_version...
	std::string label;		///< as it is shown: "Retraction", "Expression of concern"
	std::string date;		///< YYYY-MM-DD, "" if not said
};

struct UpdateRecord {
	std::string doi;
	std::string title;
	std::string date;		///< of publication: YYYY-MM-DD, YYYY-MM or YYYY
	std::string venue;
	int year = 0;
	std::vector<Notice> updatedBy;	///< what was published about this work
	std::vector<Notice> updates;	///< the works that this one is a notice about
};

/** `https://api.crossref.org/works/<doi>` */
std::string CrossrefWorkUrl(const std::string& doi);

/** Reads the answer for one work. A notice that is named twice (by the publisher and by Retraction Watch) is there once. @return false if the body is not such an answer */
bool ParseCrossrefUpdates(const std::string& json, UpdateRecord* record);

UpdateKind KindOf(const std::string& type);

/** The state that a notice of this type leaves a work in: "retracted", "expression of concern", "superseded", "corrected", or "" (kOther). */
std::string StatusOf(const std::string& type);

/** How much a state says, for the one that a work shows if several notices are about it: retracted before a concern before superseded before corrected; 0 for none. */
int StatusRank(const std::string& status);

/** The DOIs that the cited works can be asked about: their own, else the one of arXiv; each once, none that a filter of OpenAlex cannot take. */
std::vector<std::string> DoisToCheck(const std::vector<CitedWork>& works);

/** Marks the works whose DOI is one of @p retracted. @return how many of the works are retracted (also those that were marked before) */
size_t MarkRetracted(const std::vector<std::string>& retracted, std::vector<CitedWork>* works);

/**
 * Whether the publisher marks the title as that of a retracted work: "RETRACTED:", "RETRACTED ARTICLE:" (also with a dash), "[Retracted]", "(Retracted)" before or after it.
 * "Retracted: …" alone is not such a mark: publishers name their notices so as well.
 */
bool SaysRetracted(const std::string& title);

/** The title without any mark of a retraction: those above, a "Retracted:" before it, and the "(retracted)" of RetractedName(). For works that are known to be retracted. */
std::string PlainTitle(const std::string& title);

/** What a retracted work is called where its title names it (file, menu): "<title> (retracted)". The title itself (dc:title) is kept without: bibo:status says it. */
std::string RetractedName(const std::string& title);

/**
 * What the file of a retraction notice is called: its title without the words that announce the retraction ("Retraction:", "Retraction Note:", "Notice of Retraction:",
 * "Retraction notice to", "Retracted:"), as the relation to the work says that already. A title that only begins with the word ("Retraction of an interpretation") stays.
 */
std::string PlainNoticeTitle(const std::string& title);

/** A paper that is retracted (as a source says, or the mark in its title) gets `retracted` and the title without the mark. */
void UnmarkTitle(Paper* paper);

}	// namespace paperboy
