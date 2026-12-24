/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include "../../common/Myself.h"
#include "../../common/Notice.h"
#include "../../common/OpenTarget.h"
#include "../../common/RelationTarget.h"
#include <sen/SenAbout.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>

#include <Alert.h>
#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Url.h>

#include <sen/Sen.h>
#include <sen/SenOntoCore.h>
#include <sen/SenPluginSettings.h>
#include <sen/Sensei.h>
#include <spdlog/spdlog.h>

#include "PaperKeys.h"
#include "PaperSettings.h"
#include "PaperStore.h"
#include "PaperWork.h"
#include "Paperboy.h"
#include "../../common/FileList.h"

const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.paperboy";

namespace {

/** the longest that making the thumbnails of a file may take */
constexpr unsigned kThumbnailSeconds = 120;

/** the file with the settings, next to those of SEN */
const char* const kSettingsFile = "sen/paperboy.settings";
const char* const kEmailVariable = "SEN_PAPERBOY_EMAIL";
/** ask, always or never, for one run: so that a script gets no question */
const char* const kDownloadVariable = "SEN_PAPERBOY_DOWNLOAD";
const char* const kLogVariable = "SEN_LOG_LEVEL";
/** how long to wait for the server to be through with the request that asked for citations (it may make entities of them) */
const bigtime_t kServerPatience = 120000000;


void
ReadSettings(paperboy::Settings* settings)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK && path.Append(kSettingsFile) == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		off_t size = 0;
		if (file.InitCheck() == B_OK && file.GetSize(&size) == B_OK && size > 0 && size < 64 * 1024) {
			std::string text(size, '\0');
			if (file.Read(&text[0], size) == size)
				paperboy::ParseSettings(text, settings);
		}
	}

	const char* email = getenv(kEmailVariable);
	if (email != NULL && paperboy::LooksLikeEmail(email))
		settings->email = email;
	if (const char* download = getenv(kDownloadVariable)) {
		std::string error;
		if (paperboy::ValidateSetting("download", download, &error))
			settings->download = download;
	}
}

/** what a command line run of --resolve found: the items that the server would get */
void
PrintItems(const BMessage& reply)
{
	BMessage item;
	for (int32 i = 0; reply.FindMessage(sensei::key::kTargets, i, &item) == B_OK; i++) {
		entry_ref target;
		const bool local = item.FindRef(sen::key::kTargetRef, &target) == B_OK;
		printf("  %-28s %s", item.GetString(sen::key::kItemId, "?"), local ? target.name : item.GetString(sensei::key::kName, ""));
		if (item.HasString(paperboy::relation::kMarker))
			printf("  %s", item.GetString(paperboy::relation::kMarker, ""));
		int32 start = 0, end = 0;
		if (item.FindInt32(paperboy::relation::kPageStart, &start) == B_OK) {
			printf("  p. %d", (int) start);
			if (item.FindInt32(paperboy::relation::kPageEnd, &end) == B_OK)
				printf("-%d", (int) end);
		}
		if (item.HasString(paperboy::relation::kSection))
			printf("  %s", item.GetString(paperboy::relation::kSection, ""));
		if (item.HasString(paperboy::attr::kUrl))
			printf("  <%s>", item.GetString(paperboy::attr::kUrl, ""));
		printf("\n");
	}
}

}	// namespace


App::App()
	:
	BApplication(kApplicationSignature),
	fPaperboy(NULL),
	fCommandLine(false),
	fDebug(false),
	fNotify(true),
	fExitCode(0)
{
	if (const char* level = getenv(kLogVariable))
		spdlog::set_level(spdlog::level::from_str(level));

	_ReloadSettings();
}


void
App::_ReloadSettings()
{
	if (fCommandLine)
		return;
	delete fPaperboy;
	fPaperboy = NULL;
	fSettings = paperboy::Settings();
	ReadSettings(&fSettings);
	// (what all plugins share is set in the settings of SEN; `--auto` wins over it for one run)
	const sen::plugins::SharedSettings shared = sen::plugins::LoadSharedSettings();
	fSettings.choose = shared.askIfSeveral;
	fSettings.maxAuthors = shared.maxEntities;
	// without an address of its own: that of the user's own contact
	if (fSettings.email.empty()) {
		const std::string mine = sensei::EmailOf(shared.myself.String());
		if (paperboy::LooksLikeEmail(mine))
			fSettings.email = mine;
	}
}


App::~App()
{
	delete fPaperboy;
}


Paperboy*
App::_Service()
{
	// made when the settings are final: the command line may change them
	if (fPaperboy == NULL)
		fPaperboy = new Paperboy(fSettings);
	return fPaperboy;
}


void
App::_PrintUsage(const char* error) const
{
	if (error != NULL)
		std::cerr << "error: " << error << std::endl;
	std::cout <<
		"Usage: SenPaperboy [options] <file>...\n"
		"Finds the metadata of scientific papers (PDF, EPUB) by their DOI and the places where they can be read for free.\n"
		"\n"
		"  --identify        only find out whether the file is a paper and set its semantic type (no network)\n"
		"  --enrich          look the paper up and write its metadata, open access links and citations into the attributes\n"
		"  --extract         print the papers that it cites (the default)\n"
		"  --self            ask for the contained relations (a paper has none)\n"
		"  --citations       print the works that the paper cites (its reference list and where the text cites them), as the server gets them\n"
		"  --local           extract: only the cited papers that are on this computer\n"
		"  --rename          enrich: rename the file after its title (the default, see the settings rename and rename_pattern)\n"
		"  --no-rename       enrich: keep the name of the file\n"
		"  --overwrite       enrich: replace title, authors and so on that the file already has\n"
		"  --email <address> address for the polite pool of OpenAlex and Unpaywall (or " << kEmailVariable << ")\n"
		"  --auto            enrich: if several papers have the title, take the best without asking (see the setting choose)\n"
		"  --no-unpaywall    do not ask Unpaywall, use the open access data of OpenAlex\n"
		"  --text            print the text of all pages (a form feed between them), what the reference list is read from\n"
		"  --thumbnail       write the thumbnail of the file: the title page of a document, the page of a bookmark, of a Reference those of its publications (replaces what is there)\n"
		"  --missing         thumbnail: only where there is none\n"
		"  --open            open a cited work like a double click on the citation: a Reference in the file that is its publication, at the page of the cited work\n"
		"  --page <number>   open: the page of the cited work (a printed page number) when the file has none\n"
		"  --facts           print what is read from the beginning of the document (the fields, the title, the first page)\n"
		"  --move-abstracts  move the abstract that a Reference or paper holds as attribute (earlier versions) into a file of its own (no network)\n"
		"  --debug           print the reply\n"
		"\n"
		"Settings: ~/config/settings/" << kSettingsFile << " (key = value lines: email, unpaywall, rename, rename_pattern,\n"
		"overwrite, title_search, choose, download, reference, intents, title_match, topics, thumbnail, max_pages, local_only).\n";
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	fNotify = false;		// a person at the command line reads the output
	fCommandLine = true;
	uint32 what = sensei::cmd::kExtract;
	bool open = false;
	int32 openPage = 0;
	bool self = false, local = false, rename = false, noRename = false, overwrite = false, facts = false, text = false, thumbnail = false, missing = false, moveAbstracts = false;
	std::vector<std::string> files;

	for (int32 i = 1; i < argc; i++) {
		const char* arg = argv[i];
		if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			_PrintUsage();
			Quit();
			return;
		} else if (strcmp(arg, "--identify") == 0) {
			what = sensei::cmd::kIdentify;
		} else if (strcmp(arg, "--enrich") == 0) {
			what = sensei::cmd::kEnrich;
		} else if (strcmp(arg, "--extract") == 0) {
			what = sensei::cmd::kExtract;
		} else if (strcmp(arg, "--citations") == 0) {
			what = sensei::cmd::kResolve;
		} else if (strcmp(arg, sensei::kOptionSelf) == 0) {
			self = true;
		} else if (strcmp(arg, "--local") == 0) {
			local = true;
		} else if (strcmp(arg, "--rename") == 0) {
			rename = true;
		} else if (strcmp(arg, "--no-rename") == 0) {
			noRename = true;
		} else if (strcmp(arg, "--open") == 0) {
			open = true;
		} else if (strcmp(arg, "--page") == 0 && i + 1 < argc) {
			openPage = atoi(argv[++i]);
		} else if (strcmp(arg, "--move-abstracts") == 0) {
			moveAbstracts = true;
		} else if (strcmp(arg, "--facts") == 0) {
			facts = true;
		} else if (strcmp(arg, "--text") == 0) {
			text = true;
		} else if (strcmp(arg, "--thumbnail") == 0) {
			thumbnail = true;
		} else if (strcmp(arg, "--missing") == 0) {
			missing = true;
		} else if (strcmp(arg, "--overwrite") == 0) {
			overwrite = true;
		} else if (strcmp(arg, "--auto") == 0) {
			fSettings.choose = false;
		} else if (strcmp(arg, "--no-unpaywall") == 0) {
			fSettings.unpaywall = false;
		} else if (strcmp(arg, "--debug") == 0) {
			fDebug = true;
			spdlog::set_level(spdlog::level::debug);
		} else if (strcmp(arg, "--email") == 0 && i + 1 < argc) {
			if (!paperboy::LooksLikeEmail(argv[++i])) {
				_PrintUsage("that is not an e-mail address");
				Quit();
				return;
			}
			fSettings.email = argv[i];
		} else if (arg[0] == '-') {
			_PrintUsage((std::string("unknown option ") + arg).c_str());
			fExitCode = 1;
			Quit();
			return;
		} else {
			files.push_back(arg);
		}
	}
	if (files.empty()) {
		_PrintUsage("no file given");
		Quit();
		return;
	}

	// the options of the command line are those of the settings, too
	if (rename)
		fSettings.rename = true;
	if (noRename)
		fSettings.rename = false;
	if (overwrite)
		fSettings.overwrite = true;
	if (local)
		fSettings.localOnly = true;

	for (const std::string& file : files) {
		BEntry entry(file.c_str(), true);
		entry_ref ref;
		if (entry.GetRef(&ref) != B_OK || !entry.Exists()) {
			std::cerr << file << ": no such file" << std::endl;
			fExitCode = 1;
			continue;
		}
		if (open) {
			bool found = true;
			const entry_ref target = sensei::RelationTarget(ref, &found);
			int32 page = openPage;
			if (!(target == ref))
				BNode(&ref).ReadAttr(sen::onto::core::attr::kPageStart, B_INT32_TYPE, 0, &page, sizeof(page));
			if (found)
				_OpenCited(target, page);
			else
				fExitCode = 1;
			continue;
		}
		if (text) {
			_Service()->PrintText(ref);
			continue;
		}
		if (thumbnail) {
			// (a page that never finishes loading must not leave a process behind)
			alarm(kThumbnailSeconds);
			const status_t made = _Service()->MakeThumbnail(ref, !missing);
			alarm(0);
			std::cout << file << (made == B_OK ? ": has its thumbnail" : ": no thumbnail") << std::endl;
			if (made != B_OK)
				fExitCode = 1;
			continue;
		}
		if (facts) {
			_Service()->PrintFacts(ref);
			continue;
		}
		if (moveAbstracts) {
			const status_t moved = paperboy::work::MoveAbstract(ref);
			if (moved == B_OK)
				std::cout << file << ": abstract moved into a file" << std::endl;
			else if (moved != B_ENTRY_NOT_FOUND) {
				std::cerr << file << ": " << strerror(moved) << std::endl;
				fExitCode = 1;
			}
			continue;
		}
		BMessage message(what);
		message.AddRef("refs", &ref);
		message.AddBool(sen::conf::kSelf, self);
		message.AddBool("wipe", overwrite);
		if (what == sensei::cmd::kResolve)
			message.AddString(sen::key::kRelationType, paperboy::relation::kType);
		_Handle(&message);
	}
	Quit();
}


void
App::RefsReceived(BMessage* message)
{
	// B_REFS_RECEIVED is how the server asks for the extraction; a double click on the file of a citation (this plugin is the application of the type) opens the work that is cited
	_ReloadSettings();
	// (a quiet request asks nothing: the best match, FileList.h)
	if (message->GetBool(sen::key::kQuiet, false))
		fSettings.choose = false;
	entry_ref first;
	if (message->FindRef("refs", &first) == B_OK) {
		// an item of a menu is the target with the properties of the relation (the place in the cited work): it is opened, never enriched
		if (message->HasMessage(sen::key::kRelationProperties)) {
			BMessage properties;
			message->FindMessage(sen::key::kRelationProperties, &properties);
			_OpenCited(first, properties.GetInt32(sen::onto::core::attr::kPageStart, 0));
			Quit();
			return;
		}
		bool found = true;
		const entry_ref target = sensei::RelationTarget(first, &found);
		if (!(target == first)) {
			if (found) {
				// the file of the relation holds the place as its attributes
				int32 page = 0;
				BNode(&first).ReadAttr(sen::onto::core::attr::kPageStart, B_INT32_TYPE, 0, &page, sizeof(page));
				_OpenCited(target, page);
			} else
				std::cerr << first.name << ": nothing to open (the target of the relation is gone)." << std::endl;
			Quit();
			return;
		}
	}
	_Handle(message);
	Quit();
}


void
App::_OpenCited(const entry_ref& cited, int32 page)
{
	entry_ref target = cited;		// (a Reference gets a new name if it turns out to be retracted)
	// a Reference is opened in the publication of the work that is at hand, at the place that the citation names; without one an open access copy is fetched, and a work that is a page on the
	// web is opened there. Else, and for any other target, it is opened as a double click would
	if (paperboy::store::IsReference(target)) {
		if (paperboy::work::OpenCited(target, page) == B_OK)
			return;
		if (fNotify)
			sensei::NotifyStarted("SEN Paperboy", "Looking for the cited paper", target.name);
		entry_ref file;
		std::string address;
		const status_t status = _Service()->FetchPublication(&target, &file, &address);
		if (fNotify)
			_Notify(status == B_OK && address.empty() ? file : target, status, _Service()->SummaryTitle(), _Service()->Summary());
		else
			std::cout << _Service()->Summary() << std::endl;
		if (status == B_CANCELED)
			return;
		if (status == B_OK && !address.empty()) {
			// (not encoded again: the address is stored as it is written)
			BUrl(address.c_str(), false).OpenWithPreferredApplication();
			return;
		}
		if (status == B_OK && paperboy::work::OpenAt(file, page) == B_OK)
			return;
	}
	sensei::OpenTarget(target);
}


void
App::_Notify(const entry_ref& file, status_t result, const std::string& headline, const std::string& text)
{
	sensei::Notify("SEN Paperboy", headline.empty() ? "Paper not enriched" : headline.c_str(), text.empty() ? strerror(result) : text.c_str(), result == B_OK, &file);
}


void
App::MessageReceived(BMessage* message)
{
	// the settings window of SEN asks for the settings and sends the changes; the instance that is started for it ends with the session
	if (fSession.Handle(message, &fSettingsProvider, kApplicationSignature)) {
		if (fSession.IsEnded())
			Quit();
		else
			SetPulseRate(5000000);
		return;
	}

	switch (message->what) {
		case sensei::cmd::kIdentify:
		case sensei::cmd::kEnrich:
		case sensei::cmd::kExtract:
		case sensei::cmd::kResolve:
		case sensei::cmd::kMaterialise:
			_ReloadSettings();
			_Handle(message);
			Quit();
			break;
		default:
			BApplication::MessageReceived(message);
	}
}


void
App::Pulse()
{
	if (fSession.Expired())
		Quit();
}


status_t
App::_Enrich(entry_ref* ref, BMessage* reply, bool wipe)
{
	if (fNotify)		// (the lookup takes a while: say that it has begun)
		sensei::NotifyStarted("SEN Paperboy", "Enriching paper", ref->name);
	const status_t result = _Service()->Enrich(ref, reply, wipe);
	if (fNotify && result != B_CANCELED)	// (whoever cancelled knows)
		_Notify(*ref, result, _Service()->SummaryTitle(), _Service()->Summary());
	else if (!_Service()->Summary().empty())
		std::cout << _Service()->Summary() << std::endl;
	return result;
}


status_t
App::_Handle(BMessage* message)
{
	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK) {
		spdlog::error("no file to work with");
		BMessage reply(sensei::cmd::kResult);
		reply.AddInt32(sensei::key::kResult, B_BAD_VALUE);
		reply.AddString(sen::key::kDetail, strerror(B_BAD_VALUE));
		message->SendReply(&reply, this);
		return B_BAD_VALUE;
	}

	// What the server sends for an extraction is B_REFS_RECEIVED with SEN:self (true or false). Tracker asks for an enrichment with
	// B_REFS_RECEIVED, too, without it, and with "wipe" (the Shift key: replace what the file has).
	uint32 what = message->what;
	if (what == B_REFS_RECEIVED)
		what = message->HasBool(sen::conf::kSelf) ? sensei::cmd::kExtract : sensei::cmd::kEnrich;

	BMessage reply(sensei::cmd::kResult);
	status_t result;
	switch (what) {
		case sensei::cmd::kIdentify:
			result = _Service()->Identify(ref, &reply);
			break;
		case sensei::cmd::kEnrich:
			// (a list of files, one after the other)
			result = sensei::ForEachFile(*message, [this, &reply](BMessage& one) {
				entry_ref file;
				const status_t found = one.FindRef("refs", &file);
				return found == B_OK ? _Enrich(&file, &reply, one.GetBool("wipe", false)) : found;
			});
			break;
		case sensei::cmd::kResolve:
			result = _Service()->Resolve(ref, message->GetString(sen::key::kRelationType, ""), &reply);
			if (fCommandLine && result == B_OK)
				PrintItems(reply);
			break;
		case sensei::cmd::kMaterialise:
			result = _Service()->Materialise(ref, *message, &reply);
			break;
		default:
			result = _Service()->Extract(ref, message->GetBool(sen::conf::kSelf, false), &reply);
			break;
	}

	// the result of the plugin is an int32 status_t (the server reads it), with a text for people and logs
	reply.AddInt32(sensei::key::kResult, result);
	reply.AddString(sen::key::kDetail, ((what == sensei::cmd::kEnrich || what == sensei::cmd::kResolve) && !_Service()->Summary().empty()) ? _Service()->Summary().c_str()
		: (result == B_ENTRY_NOT_FOUND ? "no paper found" : strerror(result)));

	if (result != B_OK && result != B_CANCELED)
		fExitCode = 1;
	if (fDebug)
		reply.PrintToStream();

	// the command line has nobody to answer; the server waits for what it asked, but not for an enrichment
	if (what == sensei::cmd::kEnrich)
		sensei::AnswerIfWaiting(*message, reply);
	else
		message->SendReply(&reply, this);

	// The paper whose citations were just worked out is enriched, too, if nobody has done that yet: as with Enrich, with the same settings. After the answer, so that the
	// folder that waits for the citations is not held up.
	if (what == sensei::cmd::kResolve && result == B_OK && !fCommandLine && _Service()->NeedsEnrichment(ref)) {
		// The server still works with the file under its name (it stores the citations and may make their entities), and the enrichment may rename it: it waits.
		// The server does one request after the other, so it answers this one when it is through with that.
		BMessage ask(B_GET_SUPPORTED_SUITES), answer;
		BMessenger(sen::kServerSignature).SendMessage(&ask, &answer, kServerPatience, kServerPatience);
		BMessage enriched(sensei::cmd::kResult);
		_Enrich(&ref, &enriched, false);
	}
	return result;
}


int
main()
{
	App app;
	if (app.InitCheck() != B_OK)
		return 1;
	app.Run();
	return app.ExitCode();
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}
