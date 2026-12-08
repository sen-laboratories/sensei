/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Application.h>

#include <string>

#include "PaperSettings.h"
#include "PaperSettingsForm.h"

class Paperboy;

class App : public BApplication
{
public:
	virtual void	AboutRequested();
								App();
	virtual						~App();

	virtual void				ArgvReceived(int32 argc, char** argv);
	/** the server asks for the extraction (the default of a plugin) */
	virtual void				RefsReceived(BMessage* message);
	/** the server asks for identify or enrich */
	virtual void				MessageReceived(BMessage* message);
	/** a settings session that is over, or that the window has left, ends the application */
	virtual void				Pulse();

	/** 0 if everything that was asked was done, else 1 (for the command line) */
	int							ExitCode() const { return fExitCode; }

private:
	/** Does what the message asks (its `what`) with its first ref and sends the reply. */
	status_t					_Handle(BMessage* message);
	void						_OpenCited(const entry_ref& target, int32 page);
	void						_Notify(const entry_ref& file, status_t result, const std::string& headline, const std::string& text);
	/** Enrich() with its notifications: from the menu, and after the citations of a paper that was never looked up. @p ref follows a rename. */
	status_t					_Enrich(entry_ref* ref, BMessage* reply, bool wipe);
	Paperboy*					_Service();
	/** the settings as they are now: an instance that the server asks may have been started before the user changed them (not for a run from the command line) */
	void						_ReloadSettings();
	void						_PrintUsage(const char* error = NULL) const;

	paperboy::Settings			fSettings;
	bool						fCommandLine;
	paperboy::SettingsProvider	fSettingsProvider;
	sensei::SettingsSession		fSession;
	Paperboy*					fPaperboy;
	bool						fDebug;
	/** the answer to an enrichment is a notification: it was asked for in Tracker, which shows nothing else (the command line prints) */
	bool						fNotify;
	int							fExitCode;
};
