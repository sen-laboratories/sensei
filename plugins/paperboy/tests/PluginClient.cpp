/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

// Talks to the plugin the way the SEN server does: launches it, sends the request with a reply target, waits for the answer.
// Build and run on Haiku: tests/plugin-client.sh. Usage: PluginClient <extract|identify|enrich|tracker-enrich> [--self] [--wipe] <file>
// tracker-enrich sends what Tracker sends for its Enrich menu item: B_REFS_RECEIVED with the ref and "wipe", without SEN:self.
// resolve sends sensei::cmd::kResolve for the relation Citation (what the server asks the first time the citations of a paper are opened); materialise does that, then asks (kMaterialise) for the
// References of the first MATERIALISE_COUNT (default 3) cited works that are no files yet, into the folder LIBRARY (default /Develop/test/citations/lib), as the server does for pending items.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include <Application.h>
#include <Entry.h>
#include <Looper.h>
#include <Messenger.h>
#include <OS.h>
#include <Roster.h>

#include <sen/Sen.h>
#include <sen/Sensei.h>

namespace {

const char* const kSignature = "application/x-vnd.sen-plugin.sen-labs.paperboy";

/** the reply collector of the server: a looper of its own, so that the answer does not wait for the thread that asks */
class Collector : public BLooper {
public:
	Collector() : BLooper("collector"), fSem(create_sem(0, "reply")), fGot(false) {}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == sensei::cmd::kResult) {
			fReply = *message;
			fGot = true;
			release_sem(fSem);
		} else {
			BLooper::MessageReceived(message);
		}
	}

	bool Wait(bigtime_t timeout) { return acquire_sem_etc(fSem, 1, B_RELATIVE_TIMEOUT, timeout) == B_OK && fGot; }
	BMessage fReply;

private:
	sem_id fSem;
	bool fGot;
};



/** Starts the plugin (PLUGIN_PATH starts a build instead of the installed plugin: the signature would find either), sends the request, waits for the answer. */
status_t
Ask(BMessage* request, BMessage* answer)
{
	team_id team;
	status_t status;
	if (const char* pluginPath = std::getenv("PLUGIN_PATH")) {
		entry_ref pluginRef;
		status = BEntry(pluginPath, true).GetRef(&pluginRef);
		if (status == B_OK)
			status = be_roster->Launch(&pluginRef, (BMessage*) NULL, &team);
	} else {
		status = be_roster->Launch(kSignature, (BMessage*) NULL, &team);
	}
	if (status != B_OK) {
		std::fprintf(stderr, "could not launch the plugin: %s\n", strerror(status));
		return status;
	}

	// (an enrichment is answered at its end only for a sender who waits: the others are told each file, if they name a messenger)
	if (request->what == sensei::cmd::kEnrich || (request->what == B_REFS_RECEIVED && !request->HasBool(sen::conf::kSelf))) {
		status = BMessenger((const char*) NULL, team).SendMessage(request, answer, 10 * 1000000LL, 120 * 1000000LL);
		if (status != B_OK)
			std::fprintf(stderr, "no answer: %s\n", strerror(status));
		return status;
	}

	Collector* collector = new Collector();
	collector->Run();
	status = BMessenger((const char*) NULL, team).SendMessage(request, BMessenger(collector));
	if (status != B_OK) {
		std::fprintf(stderr, "could not send the request: %s\n", strerror(status));
		return status;
	}
	if (!collector->Wait(120 * 1000000LL)) {
		std::fprintf(stderr, "no answer\n");
		return B_TIMED_OUT;
	}
	collector->Lock();
	*answer = collector->fReply;
	collector->Quit();
	return B_OK;
}


/** the items of a resolve that are no files, one for each key, as the server hands them to the plugin to make the entities of */
void
PendingItems(const BMessage& resolved, int32 limit, BMessage* items)
{
	std::set<std::string> seen;
	BMessage target;
	for (int32 i = 0; resolved.FindMessage(sensei::key::kTargets, i, &target) == B_OK && (int32) seen.size() < limit; i++) {
		entry_ref ref;
		const char* key = target.GetString(sen::key::kItemId, "");
		if (target.FindRef(sen::key::kTargetRef, &ref) == B_OK || key[0] == '\0' || !seen.insert(key).second)
			continue;
		items->AddMessage(sensei::key::kItems, &target);
	}
}


}	// namespace


int
main(int argc, char** argv)
{
	if (argc < 3) {
		std::fprintf(stderr, "usage: PluginClient <extract|identify|enrich|tracker-enrich|resolve|materialise> [--self] [--wipe] <file>\n");
		return 2;
	}
	BApplication app("application/x-vnd.sen-labs.test-plugin-client");

	uint32 what = B_REFS_RECEIVED;
	if (std::strcmp(argv[1], "identify") == 0)
		what = sensei::cmd::kIdentify;
	else if (std::strcmp(argv[1], "enrich") == 0)
		what = sensei::cmd::kEnrich;
	else if (std::strcmp(argv[1], "resolve") == 0 || std::strcmp(argv[1], "materialise") == 0)
		what = sensei::cmd::kResolve;

	const bool tracker = std::strcmp(argv[1], "tracker-enrich") == 0;
	const bool materialise = std::strcmp(argv[1], "materialise") == 0;
	bool self = false, wipe = false;
	const char* path = argv[argc - 1];
	for (int i = 2; i < argc - 1; i++) {
		self = self || std::strcmp(argv[i], sensei::kOptionSelf) == 0;
		wipe = wipe || std::strcmp(argv[i], "--wipe") == 0;
	}

	entry_ref ref;
	if (BEntry(path, true).GetRef(&ref) != B_OK) {
		std::fprintf(stderr, "no such file: %s\n", path);
		return 2;
	}

	BMessage request(what);
	request.AddRef("refs", &ref);
	if (what == sensei::cmd::kResolve)
		request.AddString(sen::key::kRelationType, "relation/x-vnd.sen-labs.relation.citation");
	else if (tracker)
		request.AddBool("wipe", wipe);
	else
		request.AddBool(sen::conf::kSelf, self);
	BMessage reply;
	if (Ask(&request, &reply) != B_OK)
		return 1;
	if (!materialise) {
		reply.PrintToStream();
		return reply.GetInt32(sensei::key::kResult, -1) == B_OK ? 0 : 1;
	}

	// what the server does with the pending items: asks for their entities, in the folder of the Library
	const char* library = std::getenv("LIBRARY") ? std::getenv("LIBRARY") : "/Develop/test/citations/lib";
	entry_ref folder;
	if (BEntry(library, true).GetRef(&folder) != B_OK) {
		std::fprintf(stderr, "no folder %s\n", library);
		return 2;
	}
	BMessage ask(sensei::cmd::kMaterialise);
	ask.AddRef("refs", &ref);
	ask.AddString(sen::key::kRelationType, "relation/x-vnd.sen-labs.relation.citation");
	PendingItems(reply, std::getenv("MATERIALISE_COUNT") ? std::atoi(std::getenv("MATERIALISE_COUNT")) : 3, &ask);
	BMessage libraries;
	libraries.AddRef("entity/x-vnd.sen-labs.entity.reference", &folder);
	ask.AddMessage(sensei::key::kLibraries, &libraries);
	BMessage made;
	if (Ask(&ask, &made) != B_OK)
		return 1;
	made.PrintToStream();
	return made.GetInt32(sensei::key::kResult, -1) == B_OK ? 0 : 1;
}
