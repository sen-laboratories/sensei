/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <Alert.h>
#include <Bitmap.h>
#include <DataIO.h>
#include <Node.h>
#include <TranslationUtils.h>
#include <fs_attr.h>

#include <algorithm>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenChoice.h>
#include <sen/SenOntoPeople.h>
#include <sen/SenPluginSettings.h>
#include <sen/Sensei.h>
#include <sen/SenProvenance.h>

#include "../../common/Notice.h"
#include "PersonAccounts.h"
#include "PersonWriter.h"
#include "StatusStore.h"
#include "core/Hunt.h"
#include "core/NameMatch.h"
#include "core/PersonEnricher.h"
#include "../../common/AttrWriter.h"
#include "../../common/FileList.h"

static const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.person-enricher";
static const char* kUserAgent = "SEN-Robin/0.1 (Haiku; https://sen-labs.org)";


namespace robin {

App::App()
	:
	BApplication(kApplicationSignature),
	fHttp(kUserAgent),
	fDebug(false),
	fExitCode(0)
{
}


App::~App()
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
	// the settings window of SEN: the instance that is started for it ends with the session
	if (fSession.Handle(message, &fSettingsProvider, kApplicationSignature)) {
		if (fSession.IsEnded())
			Quit();
		else
			SetPulseRate(5000000);
		return;
	}
	BApplication::MessageReceived(message);
}


void
App::Pulse()
{
	if (fSession.Expired())
		Quit();
}


void
App::RefsReceived(BMessage* message)
{
	BMessage reply(sensei::cmd::kResult);
	status_t result = Enrich(message, &reply);
	if (result != B_OK && result != B_CANCELED)
		fExitCode = 1;
	reply.AddInt32(sensei::key::kResult, result);
	reply.AddString(sen::key::kDetail, strerror(result));
	sensei::AnswerIfWaiting(*message, reply);
	Quit();
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	bool wipe = false;
	std::string account, service;
	// (what all plugins share is set in the settings of SEN: ask the user if several people fit, unless --auto says not to)
	bool automatic = !sen::plugins::LoadSharedSettings().askIfSeveral;
	std::vector<std::string> files;

	for (int32 i = 1; i < argc; i++) {
		std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			std::cout << "Usage: SenPersonEnricher [options] <person or account file...>\n\n"
			          << "Robin - Enriching People: Enriches person entities with public photos,\n"
			          << "profile information, verified links, and live microfeeds.\n\n"
			          << "Options:\n"
			          << "  --auto, -a     Enrich without interactive prompts\n"
			          << "  --wipe, -w     Replace existing photo and cached data\n"
			          << "  --account <handle or address of a profile>\n"
			          << "                 Do not enrich: the person holds this account (an Account file beside the person)\n"
			          << "  --service <github|x|bluesky>\n"
			          << "                 The service of a plain account name (the others tell by their form)\n"
			          << "  --debug, -d    Print debug logs to stdout\n\n"
			          << "An Account file is not enriched: its profile page and icon follow its handle and service.\n"
			          << "  --help, -h     Show this help\n";
			Quit();
			return;
		} else if (arg == "--account" && i + 1 < argc) {
			account = argv[++i];
		} else if (arg == "--service" && i + 1 < argc) {
			service = argv[++i];
		} else if (arg == "--wipe" || arg == "-w") {
			wipe = true;
		} else if (arg == "--auto" || arg == "-a") {
			automatic = true;
		} else if (arg == "--debug" || arg == "-d") {
			fDebug = true;
		} else if (!arg.empty() && arg[0] != '-') {
			files.push_back(arg);
		}
	}

	for (const auto& file : files) {
		entry_ref ref;
		BEntry entry(file.c_str());
		if (entry.GetRef(&ref) != B_OK || !entry.Exists()) {
			std::cerr << file << ": no such file\n";
			fExitCode = 1;
			continue;
		}
		BString summary;
		if (IsAccountFile(ref)) {
			if (WireAccountFile(ref) != B_OK)
				fExitCode = 1;
		} else if (!account.empty()) {
			if (AddAccount(ref, account, service) != B_OK)
				fExitCode = 1;
		} else if (EnrichOne(ref, wipe, automatic, &summary) != B_OK) {
			fExitCode = 1;
		}
	}
	Quit();
}


/** The person holds the account that the user typed: a handle, a Matrix ID or the address of a profile (the service of a plain name is `service`). Says what is wrong (the person does not see a terminal). */
status_t
App::AddAccount(const entry_ref& person, const std::string& handle, const std::string& service)
{
	const AccountInfo account = DescribeAccount(handle, service);
	if (account.Empty() || account.service.empty()) {
		BString text("This is not an account that can be told: a handle of the Fediverse (@alice@mastodon.social), of Bluesky (alice.bsky.social), a Matrix ID (@alice:matrix.org), the address of a profile, or a name with its service (GitHub, X) chosen.");
		std::cerr << text.String() << "\n";
		(new BAlert("account", text.String(), "OK", NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go();
		return B_BAD_VALUE;
	}
	const status_t result = HoldAccount(person, account);
	if (result == B_NOT_INITIALIZED) {
		BString text("The SEN server is not running: the account is saved as a file, but the person holds it only when the server runs. Add it again then.");
		(new BAlert("account", text.String(), "OK", NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go();
	} else if (result != B_OK) {
		BString text("The account could not be added: %error%");
		text.ReplaceFirst("%error%", strerror(result));
		(new BAlert("account", text.String(), "OK", NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go();
	}
	return result;
}


status_t
App::Enrich(BMessage* message, BMessage* reply)
{
	bool wipe = message->GetBool("wipe", false);
	bool automatic = message->GetBool("auto", !sen::plugins::LoadSharedSettings().askIfSeveral);
	fDebug = message->GetBool("debug", fDebug);

	// the personal relation navigator asks for the posts only (`posts`): the status relation is opened and they are old; nothing else of the person is looked for, and nothing is said
	const bool postsOnly = message->GetBool("posts", false);

	entry_ref ref;
	status_t lastResult = B_OK;

	// Shoji asks for an account to be added (the text that the user typed, and the service if it is a plain name): nothing is enriched then
	const char* account = NULL;
	if (message->FindString("account", &account) == B_OK && account != NULL) {
		for (int32 index = 0; message->FindRef("refs", index, &ref) == B_OK; index++) {
			status_t res = AddAccount(ref, account, message->GetString("service", ""));
			if (res != B_OK)
				lastResult = res;
		}
		return lastResult;
	}

	return sensei::ForEachFile(*message, [this, wipe, automatic, postsOnly](BMessage& one) -> status_t {
		entry_ref file;
		if (one.FindRef("refs", &file) != B_OK)
			return B_OK;
		// an Account file (Shoji, after its handle or its service was changed): its page and its icon follow them, nothing is looked for on the net
		if (IsAccountFile(file)) {
			const status_t wired = WireAccountFile(file);
			return wired == B_BAD_VALUE ? B_OK : wired;
		}
		BString summary;
		return postsOnly ? RefreshPostsOf(file) : EnrichOne(file, wipe, one.GetBool("auto", automatic), &summary);
	});
}


status_t
App::RefreshPostsOf(const entry_ref& file)
{
	PersonProfile profile;
	status_t result = ReadPerson(file, &profile);
	if (result != B_OK)
		return result;
	fHttp.SetDebug(fDebug);
	fHuntNote.SetTo("");
	fSettings = Settings();
	LoadSettings(&fSettings);
	PersonEnricher enricher(fHttp.Function(), fSettings);
	// (force: the navigator knows that they are old)
	if (!RefreshStatus(file, &profile, &enricher, kFeedCacheSeconds, true))
		return B_ENTRY_NOT_FOUND;
	return WriteStatusAttributes(file, profile);
}


namespace {

const int32 kMaxChoices = 8;

BBitmap*
BitmapFromData(const std::string& data)
{
	if (data.empty())
		return NULL;
	BMemoryIO stream(data.data(), data.size());
	return BTranslationUtils::GetBitmap(&stream);
}

// the shorter side of a picture, in pixels (0 if no translator reads it): the larger one is the better photo
float
PictureSide(const std::string& data)
{
	BBitmap* bitmap = BitmapFromData(data);
	if (bitmap == NULL)
		return 0;
	const float side = std::min(bitmap->Bounds().Width(), bitmap->Bounds().Height()) + 1;
	delete bitmap;
	return side;
}

BString
Shorter(const std::string& text, size_t length)
{
	BString result(text.c_str());
	// (one line: line breaks of a bio are blanks here)
	result.ReplaceAll("\n", " ");
	if ((size_t)result.CountChars() > length) {
		result.TruncateChars((int32)length - 1);
		result << B_UTF8_ELLIPSIS;
	}
	return result;
}

/** One answer as it is shown in the dialog: the name, where it is and who it says it is, what else it says, where it comes from, the score; the photo comes later. */
sen::Candidate
DescribeHit(const HuntHit& hit)
{
	sen::Candidate candidate;
	candidate.title = hit.name.c_str();
	candidate.subtitle << ServiceName(hit.service) << " - " << (hit.service == "bluesky" || hit.service == "mastodon" ? "@" : "") << hit.id.c_str();
	BString detail;
	if (!hit.jobTitle.empty())
		detail << hit.jobTitle.c_str() << " - ";
	if (!hit.company.empty())
		detail << hit.company.c_str() << " - ";
	if (!hit.location.empty())
		detail << hit.location.c_str() << " - ";
	detail << Shorter(hit.description, 120);
	candidate.detail = detail;
	// (the name of the service without what is in brackets: "Mastodon (Fediverse)" is "Mastodon" above the bar, the subtitle has the rest)
	candidate.source = ServiceName(hit.service);
	const int32 bracket = candidate.source.FindFirst(" (");
	if (bracket > 0)
		candidate.source.Truncate(bracket);
	candidate.score = hit.score;
	candidate.imageUrl = hit.avatarUrl.c_str();
	return candidate;
}

// What the hit says about the person goes into the profile where it has nothing yet: what the file stored before wins, and so does the hit that is applied first. Several hits are merged
// from the top of the list to the bottom (later the user may reorder them to choose what wins); their pages go into the links (the next enrichment finds the accounts by them).
void
ApplyHit(PersonProfile* profile, const HuntHit& hit)
{
	auto addLink = [profile](const std::string& link) {
		if (!link.empty() && std::find(profile->sameAs.begin(), profile->sameAs.end(), link) == profile->sameAs.end())
			profile->sameAs.push_back(link);
	};
	addLink(hit.url);
	if (profile->origin.empty())
		profile->origin = hit.url;
	for (const std::string& link : hit.links)
		addLink(link);
	if (hit.service == "wikidata" && !hit.orcid.empty())
		addLink("https://orcid.org/" + hit.orcid);
	if (profile->homepage.empty())
		profile->homepage = hit.homepage;
	if (profile->bio.empty())
		profile->bio = hit.description;
	if (profile->location.empty())
		profile->location = hit.location;
	if (profile->company.empty())
		profile->company = hit.company;
	if (profile->jobTitle.empty())
		profile->jobTitle = hit.jobTitle;
	if (profile->orcid.empty())
		profile->orcid = hit.orcid;
	// the handle that the person is known by on the service becomes the handle of the file, if it has none
	if (profile->nick.empty()) {
		if (hit.service == "bluesky" || hit.service == "github") {
			profile->nick = hit.id;
			profile->nickService = hit.service;
		} else if (hit.service == "mastodon") {
			profile->nick = "@" + hit.id;
		}
	}
}


/** the words of a name */
std::vector<std::string>
Words(const std::string& name)
{
	std::vector<std::string> words;
	std::string word;
	for (char c : name) {
		if (c == ' ') {
			if (!word.empty())
				words.push_back(word);
			word.clear();
		} else {
			word += c;
		}
	}
	if (!word.empty())
		words.push_back(word);
	return words;
}


/**
 * The account of the person calls it by a variant of the name that the file has ("Scot Hacker" for "Scott Hacker": the file may have the typo). What the setting `name_correction` says: `never` leaves it;
 * `always` takes the name of the account and renames the file if that has the old name; `ask` (the default) asks the user (not with --auto: it is said in the summary instead), and Enrich (Overwrite) is the
 * user's word to take it, with the name of the file. A variant is meant, never another name (a nickname, a pseudonym). True if the profile has the name of the account now; @p renameFile: the file is to
 * be renamed, too.
 */
bool
CorrectName(PersonProfile* profile, const entry_ref& file, bool automatic, bool overwrite, const std::string& mode, bool* renameFile, std::string* note)
{
	*renameFile = false;
	if (mode == "never" || profile->accountName.empty())
		return false;
	// the name of the person is right already (an earlier run, or the user) and only the name of the file is the typo: the file is what is renamed
	if (CompareNames(profile->name, profile->accountName) == NameMatch::Same && profile->name != file.name && CompareNames(file.name, profile->name) == NameMatch::Variant) {
		if (mode == "always" || (mode == "ask" && overwrite)) {
			*renameFile = true;
		} else if (automatic) {
			*note = std::string("The file is called \"") + file.name + "\", the person \"" + profile->name + "\"";
		} else {
			BString text;
			text << "The file is called \"" << file.name << "\", but the name of the person is \"" << profile->name.c_str() << "\". Rename the file?";
			BString rename;
			rename << "Rename to \"" << profile->name.c_str() << "\"";
			BAlert* alert = new BAlert("name", text.String(), "Keep", rename.String(), NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			*renameFile = alert->Go() == 1;
		}
		return false;
	}
	if (CompareNames(profile->name, profile->accountName) != NameMatch::Variant)
		return false;
	const std::string stored = profile->name, account = profile->accountName;
	const bool nameOfFile = stored == file.name;
	bool take = false;
	if (mode == "always" || (mode == "ask" && overwrite)) {
		take = true;
		*renameFile = nameOfFile;
	} else if (automatic) {
		*note = "The account calls the person \"" + account + "\", the file says \"" + stored + "\"";
		return false;
	} else {
		BString text;
		text << "The account calls this person \"" << account.c_str() << "\". The file says \"" << stored.c_str() << "\". Is that a typo in the file?";
		BString use;
		use << "Use \"" << account.c_str() << "\"";
		BAlert* alert = new BAlert("name", text.String(), "Keep", use.String(), nameOfFile ? "Use and rename the file" : NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		const int32 answer = alert->Go();
		take = answer >= 1;
		*renameFile = answer == 2;
	}
	if (!take)
		return false;

	// (the parts of the name that were the words of the old one are the words of the new one)
	const std::vector<std::string> before = Words(stored), after = Words(account);
	if (!before.empty() && !after.empty()) {
		if (profile->givenName == before.front())
			profile->givenName = after.front();
		if (profile->familyName == before.back())
			profile->familyName = after.back();
	}
	profile->previousName = stored;
	profile->name = account;
	profile->replaceName = true;
	return true;
}

}	// namespace


// The people that fit the name and the handle of the file, on these services (the ones that are on and that the person has no account at yet): one that is clearly the one is taken, else the user chooses (with their photos, which come after the
// window) unless --auto says to take the best. Returns the hit; false if there is none or the user cancelled (`cancelled` says which).
bool
App::_Hunt(const PersonProfile& profile, bool automatic, const std::vector<std::string>& services, std::vector<HuntHit>* chosen, bool* cancelled)
{
	*cancelled = false;
	Hunter hunter(fHttp.Function(), fSettings);
	std::vector<HuntHit> hits = hunter.Search(profile, services);
	if (hits.empty())
		return false;

	if (Hunter::IsClearWinner(hits)) {
		chosen->push_back(hits[0]);
		return true;
	}
	// Nobody is there to ask (--auto): a name that fits is not enough to take a person. What the file says (a handle, a link, the ORCID iD, the place, the company) has to confirm it;
	// else nothing is taken rather than somebody else (two people share a name often).
	if (automatic) {
		fHuntNote.SetTo(hits.size() == 1 ? "Somebody of that name was found" : "Several people could be meant");
		fHuntNote << " (" << hits[0].name.c_str() << ", " << ServiceName(hits[0].service) << "), but nothing in the file confirms it: Enrich without --auto to choose";
		return false;
	}

	const size_t total = hits.size();
	if ((int32)hits.size() > kMaxChoices)
		hits.resize(kMaxChoices);
	std::vector<sen::Candidate> candidates;
	for (const HuntHit& hit : hits)
		candidates.push_back(DescribeHit(hit));

	// the heading says what was found, the line under it what to do with it
	BString prompt, explanation;
	if (total == 1) {
		prompt << "Found 1 result";
		explanation << "Is this the person?";
	} else if (total > hits.size()) {
		prompt << "Found " << (int32)total << " results, showing the best " << (int32)hits.size();
		explanation << "Select matches you want to keep to merge results. Add a handle or a link to narrow it down.";
	} else {
		prompt << "Found " << (int32)total << " results";
		explanation << "Select matches you want to keep to merge results.";
	}

	// (the photos are fetched after the window is shown, the best match first; the user can choose before they are there)
	const sen::ImageLoader loader = [this](const BString& url) -> BBitmap* {
		std::string data;
		int status = 0;
		if (!fHttp.Get(url.String(), "image/*, */*;q=0.5", kProfileCacheSeconds, &data, &status))
			return NULL;
		return BitmapFromData(data);
	};
	// (one or several: a person that is on GitHub and has an ORCID is two hits that are merged into one profile)
	sen::ChoiceOptions options;
	options.multiple = total > 1;
	options.reorderable = true;		// (the first hit wins where they differ: the user can put the one they trust most on top)
	options.loader = loader;
	options.explanation = explanation.String();
	const std::vector<int32> picked = sen::ChooseCandidates("Choose a person", prompt.String(), candidates, options);
	if (picked.empty()) {
		*cancelled = true;
		return false;
	}
	for (int32 index : picked)
		chosen->push_back(hits[index]);
	return true;
}


// the best photo of those that were found: the larger one (a photo that is only 80 pixels is a thumbnail that was made for a list); the one that the enrichment has stays if it is as large
void
App::_BestPhoto(PersonProfile* profile, const HuntHit& hit)
{
	if (!fSettings.photo || hit.avatarUrl.empty())
		return;
	std::string data;
	int status = 0;
	if (!fHttp.Get(hit.avatarUrl, "image/*, */*;q=0.5", kProfileCacheSeconds, &data, &status))
		return;
	const float theirs = PictureSide(data);
	if (theirs < 64)
		return;
	if (!profile->HasAvatar() || theirs > PictureSide(profile->avatarData)) {
		profile->avatarData = data;
		profile->avatarUrl = hit.avatarUrl;
		profile->avatarCredit = ServiceName(hit.service);
		profile->avatarLicense.clear();
	}
}


// A photo of Wikimedia Commons is used on the terms of its licence, which ask for the name of who made it: both are written beside the picture where the file does not say them yet.
// Returns true if something was written.
bool
App::_CompletePhotoCredit(const entry_ref& file)
{
	namespace attr = sen::onto::people::attr;
	BNode node(&file);
	BString image, license, credit;
	if (node.InitCheck() != B_OK || node.ReadAttrString(attr::kImage, &image) != B_OK)
		return false;
	const std::string name = Hunter::CommonsFileOf(image.String());
	if (name.empty() || (node.ReadAttrString(attr::kPhotoLicense, &license) == B_OK && !license.IsEmpty()))
		return false;
	std::string data, maker, terms;
	int status = 0;
	if (!fHttp.Get(Hunter::CommonsInfoUrl(name), "application/json", kProfileCacheSeconds, &data, &status)
		|| !Hunter::ParseCommonsCredit(data, &maker, &terms) || terms.empty())
		return false;
	// (a credit that the user wrote stays; the name of the service alone is no credit)
	sensei::AttrWriter writer(node);
	if (node.ReadAttrString(attr::kPhotoCredit, &credit) != B_OK || credit.IsEmpty() || credit == ServiceName("wikidata"))
		writer.String(attr::kPhotoCredit, maker);
	writer.String(attr::kPhotoLicense, terms);
	return writer.Finish() == B_OK;
}


status_t
App::EnrichOne(const entry_ref& file, bool wipe, bool automatic, BString* summary)
{
	sensei::NotifyStarted("SEN Robin", "Enriching person", file.name);

	PersonProfile profile;
	status_t result = ReadPerson(file, &profile);
	if (result != B_OK) {
		sensei::Notify("SEN Robin", "Person not enriched", "Could not read person file.", false);
		return result;
	}

	fHttp.SetDebug(fDebug);
	fHuntNote.SetTo("");
	fSettings = Settings();
	LoadSettings(&fSettings);
	const bool credited = _CompletePhotoCredit(file);		// (a photo that the file has from before)
	PersonEnricher enricher(fHttp.Function(), fSettings);
	enricher.SetPhotoJudge([](const std::string& image) { return PictureSide(image); });		// (the best photo is the largest)
	// the services of the list, in its order: for the accounts that the file names
	bool enriched = enricher.Enrich(&profile, wipe);

	// The services that are on and that the person has no account at yet are searched for it by its name and handle; what is found is what the file says now: its links, and the next enrichment
	// follows them.
	std::vector<HuntHit> found;
	bool hunted = false;
	std::vector<std::string> missing;
	for (const std::string& service : fSettings.HuntServices()) {
		if (!PersonEnricher::HasAccount(profile, service))
			missing.push_back(service);
	}
	if (!missing.empty() && (!profile.name.empty() || !profile.nick.empty())) {
		bool cancelled = false;
		if (_Hunt(profile, automatic, missing, &found, &cancelled)) {
			hunted = true;
			// (merged in the order of the list: what a hit says is not replaced by the ones below it, nor is anything the file had; the links of all of them are kept)
			for (const HuntHit& hit : found) {
				ApplyHit(&profile, hit);
				if (profile.accountName.empty() && !hit.name.empty())
					profile.accountName = hit.name;
			}
			enricher.Enrich(&profile, false);		// (the links that the hits brought: their accounts, photos, posts)
			enriched = true;
			for (const HuntHit& hit : found)
				_BestPhoto(&profile, hit);
		} else if (cancelled) {
			// Cancel ends the whole enrichment: nothing is written and nobody is asked about anything (a name that differs from the account's, say). What the accounts gave until now was
			// only in memory.
			return B_CANCELED;
		}
	}

	if (!enriched && !hunted) {
		if (credited) {
			sensei::Notify("SEN Robin", "Photo credit added", "Who made the photo and under which licence it is.", true, &file);
			return B_OK;
		}
		BString text(PersonEnricher::Explain(profile, fSettings).c_str());
		if (!hunted && !fSettings.HuntServices().empty() && (!profile.name.empty() || !profile.nick.empty())) {
			text.SetTo("Searched ");
			const std::vector<std::string> services = fSettings.HuntServices();
			for (size_t i = 0; i < services.size(); i++)
				text << (i == 0 ? "" : (i + 1 == services.size() ? " and " : ", ")) << ServiceName(services[i]);
			text << " for " << (profile.name.empty() ? profile.nick.c_str() : profile.name.c_str()) << ": nobody fits. A handle or a link of the person helps.";
		}
		sensei::Notify("SEN Robin", "Person not enriched", text.String(), false);
		return B_ENTRY_NOT_FOUND;
	}

	// a typo in the name that the account shows: the user is asked
	bool renameFile = false;
	std::string nameNote;
	const bool nameCorrected = CorrectName(&profile, file, automatic, wipe, fSettings.nameCorrection, &renameFile, &nameNote);

	result = WritePerson(file, profile, wipe, fSettings);
	if (result != B_OK) {
		sensei::Notify("SEN Robin", "Person not enriched", "Could not write attributes to person file.", false);
		return result;
	}

	_CompletePhotoCredit(file);		// (a photo that was found now)

	entry_ref current = file;
	if (renameFile) {
		BEntry entry(&file);
		if (entry.Rename(profile.name.c_str()) == B_OK)
			entry.GetRef(&current);
		else
			nameNote = "The file could not be renamed (there is one of that name already)";
	}

	BString detail;
	if (hunted) {
		detail << "Found ";
		for (size_t i = 0; i < found.size(); i++)
			detail << (i == 0 ? "" : " + ") << found[i].name.c_str() << " (" << ServiceName(found[i].service) << ")";
		detail << "; ";
	}
	if (!hunted && fHuntNote.Length() > 0)
		detail << fHuntNote << "; ";
	if (nameCorrected)
		detail << "Name: " << profile.name.c_str() << (renameFile && current != file ? " (file renamed)" : "") << "; ";
	else if (renameFile && current != file)
		detail << "File renamed to " << profile.name.c_str() << "; ";
	else if (!nameNote.empty())
		detail << nameNote.c_str() << "; ";
	if (profile.HasAvatar())
		detail << "Photo (" << profile.avatarCredit.c_str() << "); ";
	if (!profile.jobTitle.empty())
		detail << profile.jobTitle.c_str() << "; ";
	if (!profile.latestStatus.empty())
		detail << "Status: " << profile.latestStatus.c_str();

	if (summary != nullptr)
		*summary = detail;

	// the headline says where the data comes from: the accounts that were found, and the services that had something
	std::vector<std::string> sources = enricher.Answered();
	for (const HuntHit& hit : found) {
		if (std::find(sources.begin(), sources.end(), hit.service) == sources.end())
			sources.push_back(hit.service);
	}
	BString headline("Person enriched");
	for (size_t i = 0; i < sources.size(); i++) {
		BString name(ServiceName(sources[i]));
		name.ReplaceFirst(" (Fediverse)", "");
		headline << (i == 0 ? " (" : ", ") << name;
	}
	if (!sources.empty())
		headline << ")";
	sensei::Notify("SEN Robin", headline.String(), detail.String(), true, &current);
	return B_OK;
}


} // namespace robin


int
main()
{
	robin::App app;
	app.Run();
	return app.ExitCode();
}
