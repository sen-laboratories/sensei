/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Application.h>
#include <Entry.h>
#include <String.h>

#include <string>

#include "NoteSettingsForm.h"
#include "NoteTemplate.h"

/**
 * The plugin of journal entries: opens the entry of a day, made from a template if there is none (sensei::cmd::kDailyNote, the Add Journal Entry item of the SEN menu), and keeps what
 * an entry says in step with its attributes when it is enriched (the relations of its tags; what the front matter of a note says is taken where the file has no attribute yet).
 * It also answers the settings window and an editor of an entry (sensei::cmd::kNoteTemplate, kNoteMoved).
 */
class App : public BApplication {
public:
							App();
	virtual void			AboutRequested();
	virtual void			MessageReceived(BMessage* message);
	virtual void			RefsReceived(BMessage* message);
	virtual void			ArgvReceived(int32 argc, char** argv);
	virtual void			ReadyToRun();
	virtual void			Pulse();
	int32					ExitCode() const { return fExitCode; }

private:
	/**
	 * Finds the entry of the day, or makes it, and opens it. With @p templateName the entry made with that template (its kind counts); without it the first template in
	 * use of @p kind; with neither the default template.
	 */
	status_t				_OpenNote(const char* kind, const char* templateName, time_t when, bool open);
	status_t				_FindNote(const entry_ref& folder, const notes::Values& values, entry_ref* found);
	status_t				_MakeNote(const entry_ref& folder, notes::Values values, entry_ref* made);
	status_t				_Sync(const entry_ref& file);
	void					_Open(const entry_ref& file);
	/** kNoteTemplate and kNoteMoved: the answer goes to the messenger in the request */
	void					_Answer(BMessage* message);
	status_t				_ChooseTemplate(const std::string& kind, std::string* name);
	/** an entry of the template as it would be made now, with sample text: what the preview of the settings shows */
	std::string				_Sample(const std::string& templateName);

	notes::SettingsProvider	fSettingsProvider;
	sensei::SettingsSession	fSession;
	int32					fExitCode;
	bool					fHandled;			///< something was asked of this run
	bool					fCommandLine;
};
