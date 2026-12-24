/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

#include <Entry.h>
#include <Message.h>

#include "core/IcsText.h"

/**
 * What the plugin does: finds out that a calendar file is an event (identify), writes what the file says into its attributes, names the file after the event and keeps its description
 * in a Markdown file beside it that describes it (enrich), and works out the relations of an event when they are opened (resolve): its attendees, its place and the instances of its series.
 */
/** the names that the plugin gives the properties of its contained items, which the server maps to the attributes (`SEN:attrMapping` in Resources.rdef) */
inline constexpr char kStartAlias[] = "start";
inline constexpr char kEndAlias[] = "end";
inline constexpr char kUidAlias[] = "uid";

class CalendarService {
public:
	struct Options {
		bool	rename = true;			///< name the file after the event (2026-11-12_0930_Title.ics)
		std::string	namePattern = ics::kDefaultNamePattern;	///< the pattern of that name (rename_pattern in the settings)
		bool	description = true;		///< keep the description in a Markdown file beside it
		std::string	myself;				///< who the user is (`Name <address>`): the attendee that is the user is told in the relation Attendee
	};

							CalendarService() {}
	explicit				CalendarService(const Options& options) : fOptions(options) {}

	/** Whether the file is a calendar with one event: sets its semantic type (the reply has it). B_ENTRY_NOT_FOUND if it is not. */
	status_t				Identify(const entry_ref& file, BMessage* reply);

	/** Writes the attributes; @p file is the new ref if the file was renamed. */
	status_t				Enrich(entry_ref* file, BMessage* reply);

	/**
	 * The contained relations of a calendar file with several events: one item for each event, in the order of their start, as the format of the server wants it (the outline of a PDF is
	 * the model). The items are places in the same file; each has the title as its label and the start, the end and the UID as properties (the aliases of the plugin, see Resources.rdef).
	 */
	status_t				Extract(const entry_ref& file, BMessage* reply);

	/**
	 * The targets of a relation of the event of the file (`relation/x-vnd.sen-labs.relation.event.attendee`, `.location`, `.series`), added to @p reply as sensei::key::kTargets.
	 * @param libraries the Library folders that the server gave (sensei::key::kLibraries), which the entities are made in
	 */
	status_t				Resolve(const entry_ref& file, const char* relationType, const BMessage& libraries, BMessage* reply);

	/**
	 * The entities of the items of the relation Events (sensei::cmd::kMaterialise): for each item the event as a file of its own in @p library, a calendar file with that event, enriched as an
	 * event that was received alone. An event that is kept already (found by its identifier) is found again; its file is written again if the calendar says it differently now.
	 * @param request what the server sent: sensei::key::kItems, sensei::key::kLibraries
	 * @param reply gets a sensei::key::kTargets message for each item (the ref of the event, the id of the item)
	 */
	status_t				Materialise(const entry_ref& file, const BMessage& request, BMessage* reply);

	/** Prints what would be written for the event of the file, and the relations that it would give (for the command line). */
	status_t				Describe(const entry_ref& file);

	/**
	 * Links the Markdown file beside the event, with its name, to it as its description (the relation Description), nothing else: for events that were enriched by an earlier version,
	 * which found the file by its name only.
	 * @return B_ENTRY_NOT_FOUND if there is no such file
	 */
	status_t				LinkDescription(const entry_ref& event);

	/** A short title and text for the notification that tells what was done. */
	const std::string&		SummaryTitle() const { return fSummaryTitle; }
	const std::string&		Summary() const { return fSummary; }

private:
	/** a step failed to write the file: says it in the summary; @return @p status */
	status_t				_NotWritten(const entry_ref& file, const char* title, status_t status);

	Options					fOptions;
	std::string				fSummaryTitle, fSummary;
};
