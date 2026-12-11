/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Application.h>

/**
 * @brief Hashi, the navigator of the relation Adaptation: what a movie, a book or a play is based on, found in Wikidata by the ids that the file has.
 *
 * The server asks it (sensei::cmd::kResolve) for the items of the relation of a file, once (the relation is lazy: what is found is stored at the file), and (sensei::cmd::kMaterialise)
 * for the entity of a work that is not on the computer, when the user opens it. From the command line: `SenWorkNavigator <file>` prints what the file is based on.
 */
class App : public BApplication {
public:
					App();

	virtual void	AboutRequested();
	virtual void	MessageReceived(BMessage* message);
	virtual void	ArgvReceived(int32 argc, char** argv);

	int32			ExitCode() const { return fExitCode; }

private:
	int32			fExitCode;
};
