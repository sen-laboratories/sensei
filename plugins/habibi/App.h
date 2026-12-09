/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Application.h>

/**
 * The plugin: identifies a BibTeX file as a bibliography and gives the SEN server the works that it lists, as items of the relation Contains of the kind "lists". The Reference of a
 * work that is opened is made by Paperboy, which each item names.
 */
class App : public BApplication {
public:
							App();
	virtual void			AboutRequested();
	virtual void			MessageReceived(BMessage* message);
	virtual void			RefsReceived(BMessage* message);
	virtual void			ArgvReceived(int32 argc, char** argv);
	int32					ExitCode() const { return fExitCode; }

private:
	void					_Handle(BMessage* message);
	status_t				_Identify(const entry_ref& file, BMessage* reply);
	status_t				_Extract(const entry_ref& file, BMessage* reply);

	int32					fExitCode;
	bool					fPrint;				///< a run from the command line: what the server would get is printed
};
