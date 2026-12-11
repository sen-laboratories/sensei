/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <Entry.h>
#include <Message.h>

#include <stdio.h>
#include <string.h>

#include <iostream>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenAttributes.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoCreativeWork.h>
#include <sen/Sensei.h>

#include "WorkResolver.h"

static const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.work-navigator";


App::App()
	:
	BApplication(kApplicationSignature),
	fExitCode(0)
{
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}


void
App::MessageReceived(BMessage* message)
{
	if (message->what != sensei::cmd::kResolve && message->what != sensei::cmd::kMaterialise) {
		BApplication::MessageReceived(message);
		return;
	}

	BMessage reply(sensei::cmd::kResult);
	entry_ref file;
	status_t result = B_OK;
	if (message->FindRef("refs", &file) != B_OK) {
		result = B_BAD_VALUE;
	} else {
		hashi::Resolver resolver;
		if (message->what == sensei::cmd::kResolve)
			result = resolver.Resolve(file, message->GetString(sen::key::kRelationType, ""), &reply);
		else
			result = resolver.Materialise(file, *message, &reply);
	}
	reply.AddInt32(sensei::key::kResult, result);
	message->SendReply(&reply, this);
	Quit();		// (a plugin is a multiple launch application that ends when it has answered)
}


/** for a test from the command line: `SenWorkNavigator <file>` prints the works that the file is based on (and which of them are on this computer) */
void
App::ArgvReceived(int32 argc, char** argv)
{
	if (argc < 2)
		return;
	if (argc != 2 || strcmp(argv[1], "--help") == 0) {
		std::cout << "Usage: SenWorkNavigator <file>\nPrints the works that a movie, book or play is based on (Wikidata, by the ids that the file has).\n";
		Quit();
		return;
	}
	entry_ref file;
	if (get_ref_for_path(argv[1], &file) != B_OK) {
		std::cerr << argv[1] << ": no such file" << std::endl;
		fExitCode = 1;
		Quit();
		return;
	}
	hashi::Resolver resolver(true);
	BMessage reply(sensei::cmd::kResult);
	const status_t result = resolver.Resolve(file, sen::onto::creative_work::mime::kAdaptation, &reply);
	BMessage item;
	for (int32 index = 0; reply.FindMessage(sensei::key::kTargets, index, &item) == B_OK; index++) {
		entry_ref target;
		const bool local = item.FindRef(sen::key::kTargetRef, &target) == B_OK;
		const char* type = item.GetString(sen::conf::kMaterialiseAs, "");
		printf("  %-50s %-14s %-16s %s\n", item.GetString(sensei::key::kName, ""), local ? target.name : "(pending)", strrchr(type, '.') != NULL ? strrchr(type, '.') + 1 : "",
			item.GetString(sen::attr::kRelationKind, ""));
	}
	if (result != B_OK)
		fExitCode = 1;
	Quit();
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	App* app = new App();
	if (app->InitCheck() != B_OK) {
		delete app;
		return 1;
	}
	app->Run();
	const int32 code = app->ExitCode();
	delete app;
	return code;
}
