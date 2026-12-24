/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <Entry.h>
#include <FindDirectory.h>
#include <LocaleRoster.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <String.h>
#include <Url.h>
#include <fs_attr.h>

#include <location/LocationClient.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <iostream>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenChoice.h>
#include <sen/SenRelationViews.h>
#include <sen/SenOntoSpatial.h>
#include <sen/SenPluginSettings.h>
#include <sen/Sensei.h>

#include "../../common/EntityFile.h"
#include "../../common/MappingUtil.h"
#include "../../common/Notice.h"
#include "../../common/ThumbnailUtil.h"
#include "PlaceWriter.h"
#include "../../common/FileList.h"

static const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.place-enricher";
// what the services are told that we are (Nominatim and Wikimedia want a program that says what it is and where to find it)
static const char* kUserAgent = "SEN-Spaces/0.1 (Haiku; https://sen-labs.org)";
// the answers are kept for a week; a thumbnail of 256 pixels is enough for the icon sizes of the file manager
static const long kCacheSeconds = 7 * 24 * 3600;
static const int kThumbnailWidth = 256;
// Nominatim: at most one request per second (a little more, for the jitter of the clocks)
static const long kNominatimGapMilliseconds = 1100;


App::App()
	:
	BApplication(kApplicationSignature),
	fMapper(new MappingUtil()),
	fHttp(NULL),
	fCache(NULL),
	fLimiter(NULL),
	fDebug(false),
	fLanguageGiven(false),
	fPositionGiven(false),
	fNeedsConsent(false),
	fOverwrite(true),
	fStreetOnly(false),
	fAreaOnly(false),
	fHasAreaHit(false),
	fNearTried(false),
	fHasNear(false),
	fNearRadius(0),
	fAuto(false),
	fExitCode(0)
{
	BPath folder;
	if (find_directory(B_USER_CACHE_DIRECTORY, &folder, true) == B_OK && folder.Append("sen/place-enricher") == B_OK) {
		fCache = new sensei::DiskCache(folder.Path());
		fLimiter = new sensei::RateLimiter(std::string(folder.Path()) + "/nominatim.last", kNominatimGapMilliseconds);
	}
	_ReloadSettings();
}


/** the language of the system as the code that the services take (`de`): the first of the preferred languages of the user */
static std::string
SystemLanguage()
{
	BMessage languages;
	const char* code = NULL;
	if (BLocaleRoster::Default()->GetPreferredLanguages(&languages) == B_OK && languages.FindString("language", 0, &code) == B_OK && code != NULL && strlen(code) >= 2) {
		std::string language(code, 2);
		for (char& c : language)
			c = (char)tolower((unsigned char)c);
		return language;
	}
	return std::string();
}


void
App::_ReloadSettings()
{
	const std::string language = fSettings.language;
	const bool position = fSettings.lookupByPosition;
	fSettings = place::Settings();
	place::LoadSettings(&fSettings);
	// (what all plugins share is set in the settings of SEN; `--auto` wins over it for one run)
	const sen::plugins::SharedSettings shared = sen::plugins::LoadSharedSettings();
	fSettings.choose = shared.askIfSeveral;
	if (fLanguageGiven)
		fSettings.language = language;
	if (fPositionGiven)
		fSettings.lookupByPosition = position;
	fLanguage = fSettings.language.empty() ? SystemLanguage() : fSettings.language;
}


App::~App()
{
	delete fHttp;
	delete fMapper;
	delete fCache;
	delete fLimiter;
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);		// (a log that ends with a crash is whole)
	App* app = new App();
	if (app->InitCheck() != B_OK) {
		delete app;
		return 1;
	}
	app->Run();
	int32 exitCode = app->ExitCode();
	delete app;
	return exitCode;
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}


void
App::PrintUsage(const char* error)
{
	if (error != NULL)
		std::cerr << "error: " << error << std::endl;
	std::cout
		<< "Usage: SenPlaceEnricher [options] <file>...\n"
		<< "Looks a place up at OpenStreetMap Nominatim: writes its name, kind, position, bounding box, outline and address to the file, and a picture from Wikidata as its thumbnail.\n"
		<< "Data (c) OpenStreetMap contributors, Open Database License (https://www.openstreetmap.org/copyright).\n"
<< "\n"
		<< "A file is searched for by its title (dc:title), else by its name; a position (schema:latitude, schema:longitude) ranks the answers by distance (nothing is sent for that). A file that has\n"
		<< "a position and no title and no name of a place (IMG_0001.jpg) is looked up by its position alone: always for a Place or Location file; for any other file, such as a photo, only with --position\n"
		<< "or the setting, because the position is then sent to OpenStreetMap.\n\n"
		<< "  -a, --auto         if several places are found, take the best without asking\n"
		<< "  -w, --wipe         replace attributes that the file has (the default for a request of the menu)\n"
		<< "  -p, --position     look up a file that is no place and has a position and no name by that position (sends the position to OpenStreetMap)\n"
		<< "  -l, --language <l> the language of the names (de, en, ...); the default is the language of the system\n"
		<< "      --debug        print what is done\n\n"
		<< "Settings: the Settings window of SEN (Plugins, Enrich), kept in ~/config/settings/sen/spaces.settings.\n";
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	// (started with no arguments: by the roster for a message, the settings window of SEN asks for the settings; nothing to do here)
	if (argc < 2)
		return;

	bool automatic = false, wipe = false;
	std::vector<std::string> files;
	for (int32 i = 1; i < argc; i++) {
		const char* arg = argv[i];
		if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			PrintUsage();
			Quit();
			return;
		} else if (strcmp(arg, "-a") == 0 || strcmp(arg, "--auto") == 0) {
			automatic = true;
		} else if (strcmp(arg, "-w") == 0 || strcmp(arg, "--wipe") == 0) {
			wipe = true;
		} else if (strcmp(arg, "-p") == 0 || strcmp(arg, "--position") == 0) {
			fSettings.lookupByPosition = true;
			fPositionGiven = true;
		} else if (strcmp(arg, "--debug") == 0) {
			fDebug = true;
		} else if ((strcmp(arg, "-l") == 0 || strcmp(arg, "--language") == 0) && i + 1 < argc) {
			fSettings.language = argv[++i];
			fLanguage = fSettings.language;
			fLanguageGiven = true;
		} else if (arg[0] == '-') {
			PrintUsage((std::string("unknown option ") + arg).c_str());
			fExitCode = 1;
			Quit();
			return;
		} else {
			files.push_back(arg);
		}
	}
	if (files.empty()) {
		PrintUsage("no file given");
		fExitCode = 1;
		Quit();
		return;
	}

	for (const std::string& file : files) {
		BEntry entry(file.c_str(), true);
		entry_ref ref;
		if (entry.GetRef(&ref) != B_OK || !entry.Exists()) {
			std::cerr << file << ": no such file" << std::endl;
			fExitCode = 1;
			continue;
		}
		BMessage message(B_REFS_RECEIVED);
		message.AddRef("refs", &ref);
		message.AddBool("wipe", wipe);
		message.AddBool("auto", automatic);
		message.AddBool("debug", fDebug);
		BMessage reply;
		if (Enrich(&message, &reply) != B_OK && reply.GetInt32(sensei::key::kResult, B_OK) != B_CANCELED)
			fExitCode = 1;
	}
	Quit();
}


void
App::RefsReceived(BMessage* message)
{
	_ReloadSettings();		// (this instance may have been started before the user changed the settings)
	// (a list of files, as one request: each as if it had been asked for alone, FileList.h)
	BMessage reply(sensei::cmd::kResult);
	const status_t result = sensei::ForEachFile(*message, [this, &reply](BMessage& one) {
		BMessage found(sensei::cmd::kResult);
		const status_t status = Enrich(&one, &found);
		reply = found;
		return status;
	});
	if (result != B_OK && result != B_CANCELED)
		fExitCode = 1;
	reply.AddInt32(sensei::key::kResult, result);
	reply.AddString(sen::key::kDetail, strerror(result));
	sensei::AnswerIfWaiting(*message, reply);
	Quit();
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


// (a notification, not a dialog: the plugin is not held up and nothing stays on the screen)
void
App::ShowError(const char* message)
{
	sensei::Notify("SEN Spaces", "Place not enriched", message, false);
	printf("%s\n", message);
}


status_t
App::Get(const std::string& url, Service service, std::string* body)
{
	if (fCache != NULL && fCache->Get(url, body, kCacheSeconds)) {
		if (fDebug)
			printf("kept answer for %s\n", url.c_str());
		return B_OK;
	}
	if (service == kNominatim && fLimiter != NULL) {
		const long waited = fLimiter->Wait();
		if (fDebug && waited > 0)
			printf("waited %ld ms for Nominatim\n", waited);
	}
	BUrl address(url.c_str(), false);
	status_t result = fHttp->FetchRemoteContent(address, body);
	if (result != B_OK) {
		const int status = fHttp->LastHttpStatus();
		if (status == 429)
			return B_BUSY;
		return status == 403 ? B_NOT_ALLOWED : B_ERROR;
	}
	if (fCache != NULL)
		fCache->Put(url, *body);
	return B_OK;
}


status_t
App::GetImage(const std::string& url, std::string* data)
{
	BUrl address(url.c_str(), false);
	return fHttp->FetchRemoteContent(address, data);
}


static std::string
KindOf(const place::Hit& hit)
{
	return place::PlaceTypeName(hit);
}


/** One answer as it is shown in the list of sen::ChooseCandidate(): the name, what it is and where, the whole line of Nominatim, the source. */
static sen::Candidate
Describe(const place::Hit& hit, float score, const std::string& distance)
{
	sen::Candidate candidate;
	candidate.title = hit.name.c_str();
	candidate.subtitle << KindOf(hit).c_str();
	// (what tells a metro station from the train station of the same name: the line and who runs it)
	const std::string note = place::PlaceTypeNote(hit);
	if (!note.empty())
		candidate.subtitle << " (" << note.c_str() << ")";
	BString where;
	if (!hit.locality.empty() && hit.locality != hit.name)
		where << hit.locality.c_str();
	if (!hit.country.empty()) {
		if (!where.IsEmpty())
			where << ", ";
		where << hit.country.c_str();
	}
	if (!where.IsEmpty()) {
		if (!candidate.subtitle.IsEmpty())
			candidate.subtitle << " - ";
		candidate.subtitle << where;
	}
	if (!distance.empty()) {
		if (!candidate.subtitle.IsEmpty())
			candidate.subtitle << " - ";
		candidate.subtitle << distance.c_str();
	}
	BString line(hit.displayName.c_str());
	if (line.CountChars() > 110) {
		line.TruncateChars(110);
		line << B_UTF8_ELLIPSIS;
	}
	candidate.detail = line;
	candidate.source = "OpenStreetMap";
	candidate.score = score;
	return candidate;
}


bool
App::FindNearUser(place::Position* position, double* radiusKilometres)
{
	if (!fNearTried) {
		fNearTried = true;
		fHasNear = false;
		// (the client starts the server if it does not run, as it is made to; the settings of the server and the permission of this program say how much it tells, and if Basho is not
		// installed there is no position: nothing is looked for near the user then)
		if (fSettings.nearMe) {
			LocationClient client;
			BMessage fix;
			double latitude = 0, longitude = 0;
			const status_t got = client.GetCurrent(&fix, 2000000, false, "city");
			if (got != B_OK)
				printf("Basho tells nothing of where the user is: %s%s%s.\n", strerror(got), fix.HasString("error") ? " - " : "", fix.GetString("error", ""));
			else if (fix.FindDouble("latitude", &latitude) != B_OK || fix.FindDouble("longitude", &longitude) != B_OK)
				printf("Basho tells no position (level %s).\n", fix.GetString("granularity", "?"));
			if (got == B_OK && fix.FindDouble("latitude", &latitude) == B_OK && fix.FindDouble("longitude", &longitude) == B_OK) {
				// (an address of the internet is placed to a city: the radius says how far off it may be; the area to search is twice that, at least 30 km)
				float accuracy = 0;
				fix.FindFloat("accuracy", &accuracy);
				fNear.latitude = latitude;
				fNear.longitude = longitude;
				fNearRadius = std::min(150.0, std::max(30.0, 2.0 * accuracy / 1000.0));
				fHasNear = true;
				printf("the user is near %s (%.2f, %.2f), looking within %.0f km first.\n", fix.GetString("city", "?"), latitude, longitude, fNearRadius);
			}
		}
	}
	if (fHasNear) {
		*position = fNear;
		*radiusKilometres = fNearRadius;
	}
	return fHasNear;
}


status_t
App::ChoosePlace(const std::vector<place::Hit>& hits, const std::string& wanted, const place::Position* near, double maxKilometres, place::Hit* chosen, double nearKilometres)
{
	struct Entry {
		size_t	index;
		float	score;
		double	kilometres;
		bool	fits;			///< the name is the one that was asked for
	};
	std::vector<Entry> pool;
	const size_t count = std::min<size_t>(hits.size(), 10);
	for (size_t i = 0; i < count; i++) {
		Entry entry;
		entry.index = i;
		entry.kilometres = near != NULL ? place::DistanceKm(hits[i], *near) : 0;
		if (near != NULL && maxKilometres > 0 && entry.kilometres > maxKilometres)
			continue;		// (a place of that name, but far from where the file says it is)
		entry.score = near != NULL ? place::ScoreHitNear(hits[i], (int)i, (int)hits.size(), wanted, *near) : place::ScoreHit(hits[i], (int)i, (int)hits.size(), wanted);
		entry.fits = place::TitleMatches(hits[i], wanted);
		pool.push_back(entry);
	}
	if (pool.empty())
		return B_ENTRY_NOT_FOUND;
	// the best first (and so in the list that the user sees)
	std::stable_sort(pool.begin(), pool.end(), [](const Entry& a, const Entry& b) { return a.score > b.score; });

	size_t matching = 0, nearMatching = 0, nearest = pool.size();
	for (size_t i = 0; i < pool.size(); i++) {
		if (!pool[i].fits)
			continue;
		matching++;
		if (near != NULL && pool[i].kilometres <= nearKilometres) {
			nearMatching++;
			nearest = i;
		}
	}

	if (fAuto) {
		// (a place that is not the one that was asked for is no help, however well Nominatim ranks it: the best of those that fit)
		for (size_t i = 0; i < pool.size(); i++) {
			if (pool[i].fits) {
				printf("got %zu places, taking the best: '%s'.\n", hits.size(), hits[pool[i].index].name.c_str());
				*chosen = hits[pool[i].index];
				return B_OK;
			}
		}
		printf("got %zu places, none of them called '%s'%s.\n", hits.size(), wanted.c_str(), near != NULL ? " that is near the position" : "");
		return B_ENTRY_NOT_FOUND;
	}
	// one answer and it is the place that was asked for: nothing to ask; the same for the one place of that name that is near the position of the file
	if (pool.size() == 1 && matching == 1) {
		*chosen = hits[pool[0].index];
		return B_OK;
	}
	if (nearMatching == 1) {
		printf("got %zu places, only '%s' of that name is near the position.\n", hits.size(), hits[pool[nearest].index].name.c_str());
		*chosen = hits[pool[nearest].index];
		return B_OK;
	}

	std::vector<sen::Candidate> candidates;
	for (const Entry& entry : pool)
		candidates.push_back(Describe(hits[entry.index], entry.score, near != NULL ? place::DistanceText(entry.kilometres) : std::string()));
	printf("got %zu places, asking the user...\n", hits.size());
	const int32 picked = sen::ChooseCandidate("Choose a place", "OpenStreetMap found several places. Which one is yours?", candidates,
		sen::LoadPluginLogo(kApplicationSignature));
	if (picked < 0)
		return B_CANCELED;
	*chosen = hits[pool[picked].index];
	return B_OK;
}


/** The name for a search: the title of the file, else its name (without the extension, an underscore is a blank). */
static std::string
NameOf(BNode& node, const entry_ref& file)
{
	BString text;
	if (node.ReadAttrString(sen::onto::spatial::attr::kTitle, &text) == B_OK && !text.IsEmpty())
		return text.String();
	std::string name = file.name;
	const size_t dot = name.rfind('.');
	if (dot != std::string::npos && dot > 0 && name.size() - dot <= 5)
		name.erase(dot);
	std::replace(name.begin(), name.end(), '_', ' ');
	return name;
}


/** Whether the file is a Place itself (not a Location, not a photo): its data are the place's, and it is no use to relate it to one. */
static bool
IsPlaceType(BNode& node)
{
	BString semantic;
	if (node.ReadAttrString(sen::attr::kType, &semantic) == B_OK && semantic == sen::onto::spatial::mime::kPlace)
		return true;
	char mime[B_MIME_TYPE_LENGTH];
	BNodeInfo info(&node);
	return info.GetType(mime) == B_OK && strcmp(mime, sen::onto::spatial::mime::kPlace) == 0;
}


/** Whether the file is a place or a location, an entity of SEN (its semantic type, or its type for Haiku): the position that it has is what it says of itself, not where its user was. */
static bool
IsPlaceFile(BNode& node)
{
	auto isPlace = [](const char* type) {
		return strcmp(type, sen::onto::spatial::mime::kPlace) == 0 || strcmp(type, sen::onto::spatial::mime::kLocation) == 0;
	};
	BString semantic;
	if (node.ReadAttrString(sen::attr::kType, &semantic) == B_OK && isPlace(semantic.String()))
		return true;
	char mime[B_MIME_TYPE_LENGTH];
	BNodeInfo info(&node);
	return info.GetType(mime) == B_OK && isPlace(mime);
}


static bool
ReadDouble(BNode& node, const char* attribute, double* value)
{
	return node.ReadAttr(attribute, B_DOUBLE_TYPE, 0, value, sizeof(*value)) == (ssize_t)sizeof(*value);
}


bool
App::FindArea(BNode& node, const std::string& language, place::Area* area)
{
	namespace attr = sen::onto::spatial::attr;
	BString locality, region, country;
	node.ReadAttrString(attr::kLocality, &locality);
	node.ReadAttrString(attr::kRegion, &region);
	node.ReadAttrString(attr::kCountry, &country);
	locality.Trim();
	region.Trim();
	fHasAreaHit = false;

	std::vector<place::Hit> hits;
	const std::string url = place::AreaUrl(locality.String(), region.String(), country.String(), language);
	if (!url.empty()) {
		// (kept like every answer; if it fails the search goes on without the area: not knowing where the file is no reason not to look)
		std::string body;
		if (Get(url, kNominatim, &body) == B_OK)
			place::ParseHits(body, &hits);
	}
	const bool found = place::AreaFrom(hits, country.String(), area);
	// what the file says about its city or region is binding (a name only refines the search in it); a country alone only restricts
	area->strict = found && area->hasBox && (!locality.IsEmpty() || !region.IsEmpty());
	fHasAreaHit = found && !hits.empty() && area->strict;
	if (fHasAreaHit)
		fAreaHit = hits[0];
	if (found)
		printf("the file says that it is in %s%s%s: searching %s.\n", locality.String(), locality.IsEmpty() ? "" : ", ", area->countryCode.empty() ? "?" : area->countryCode.c_str(),
			area->countryCode.empty() ? "near it" : "in that country");
	return found;
}


status_t
App::FindByQuery(const std::string& query, place::Hit* hit)
{
	fWanted = query;
	// (nothing says where it is: where the user is, roughly, is where the search looks first, and the nearest of the places of that name is the best)
	place::Position user;
	double radius = 0;
	const bool hasUser = FindNearUser(&user, &radius);
	std::string body;
	status_t result = Get(hasUser ? place::SearchUrl(query, fLanguage, fSettings.boundary, 12, place::kBoundaryTolerance, place::AreaAround(user, radius))
		: place::SearchUrl(query, fLanguage, fSettings.boundary), kNominatim, &body);
	if (result != B_OK)
		return result;
	std::vector<place::Hit> hits;
	if (!place::ParseHits(body, &hits))
		return B_ERROR;
	place::RemoveStopDetails(&hits);
	if (hits.empty())
		return B_ENTRY_NOT_FOUND;
	return ChoosePlace(hits, query, hasUser ? &user : NULL, 0, hit, radius);
}


status_t
App::FindPlace(const entry_ref& file, place::Hit* hit)
{
	if (!fQuery.empty())
		return FindByQuery(fQuery, hit);
	BNode node(&file);
	BString text;
	const std::string language = fLanguage;

	// a place that was enriched before has its link to OpenStreetMap: no search, no question
	std::string osmType;
	int64_t osmId = 0;
	if (node.ReadAttrString(sen::onto::spatial::attr::kSameAs, &text) == B_OK && place::OsmFrom(text.String(), &osmType, &osmId)) {
		std::string body;
		status_t result = Get(place::LookupUrl(osmType, osmId, language, fSettings.boundary), kNominatim, &body);
		if (result != B_OK)
			return result;
		std::vector<place::Hit> hits;
		if (place::ParseHits(body, &hits) && !hits.empty()) {
			*hit = hits[0];
			return B_OK;
		}
		// (the object is gone from OpenStreetMap: what the file says is searched for instead)
	}

	// where the file says that it is, and what it is called
	place::Position position;
	const bool hasPosition = ReadDouble(node, sen::onto::spatial::attr::kLatitude, &position.latitude) && ReadDouble(node, sen::onto::spatial::attr::kLongitude, &position.longitude);
	const bool hasTitle = node.ReadAttrString(sen::onto::spatial::attr::kTitle, &text) == B_OK && !text.IsEmpty();
	const std::string name = NameOf(node, file);
	fWanted = name;

	// where the file says that it is (its city, region and country): the search stays there. Not asked for a file that is looked up by its position alone.
	place::Area area;
	const bool byPositionAlone = hasPosition && !hasTitle && !place::LooksLikeName(name);
	bool hasArea = !byPositionAlone && FindArea(node, language, &area);

	// nothing in the file says where it is (no position, no city): where the user is, roughly, is where the search looks first, and ranks the answers (a Westbahnhof in Wien, not the one in
	// Budapest that has the name in German, too)
	place::Position user;
	double userRadius = 0;
	bool hasUser = false;
	if (!hasArea && !hasPosition && !byPositionAlone && (hasUser = FindNearUser(&user, &userRadius))) {
		area = place::AreaAround(user, userRadius);
		hasArea = true;
	}

	// The city (region, country) that the file names comes first: what the name or the address finds is searched in it, and if OpenStreetMap does not know the name there (an apartment, a
	// room, "Home") the city itself is the place, with the name of the file. Only for a file that has no position of its own.
	auto cityOnly = [&](place::Hit* answer) {
		if (!fHasAreaHit || hasPosition)
			return false;
		BString title;
		if (hasTitle)
			node.ReadAttrString(sen::onto::spatial::attr::kTitle, &title);
		else
			title = name.c_str();
		title.Trim();
		fNamedPlace = title.String();
		fAreaOnly = true;
		*answer = fAreaHit;
		printf("OpenStreetMap does not know \"%s\" in %s: the place is the city.\n", title.String(), fAreaHit.name.c_str());
		return true;
	};

	// an address and no position: the address is what is asked for (the position is what the file lacks, and what the lookup gives it); the best answer of the search is the house or the street
	BString address;
	if (!hasPosition && node.ReadAttrString(sen::onto::spatial::attr::kAddress, &address) == B_OK && !address.IsEmpty()) {
		// a name and an address (a hairdresser in a street): the place of that name in that street first; the street alone is what is left when OpenStreetMap does not know the place.
		// The name is the title of the file, else the name of the file itself ("Ti Amo", but not IMG_0001.jpg)
		BString title;
		if (hasTitle)
			node.ReadAttrString(sen::onto::spatial::attr::kTitle, &title);
		else if (place::LooksLikeName(name))
			title = name.c_str();
		{
			title.Trim();
			if (!title.IsEmpty() && title != address) {
				BString both(title);
				both << ", " << address;
				fWanted = title.String();
				fNamedPlace = title.String();
				std::string namedBody;
				status_t named = Get(hasArea ? place::SearchUrl(both.String(), language, fSettings.boundary, 3, place::kBoundaryTolerance, area)
					: place::SearchUrl(both.String(), language, fSettings.boundary, 3), kNominatim, &namedBody);
				if (named != B_OK)
					return named;
				std::vector<place::Hit> namedHits;
				if (place::ParseHits(namedBody, &namedHits)) {
					if (hasArea)
						place::KeepInArea(&namedHits, area);
					if (!namedHits.empty()) {
						*hit = namedHits[0];
						return B_OK;
					}
				}
				fStreetOnly = true;		// (told to the user at the end if the street is what the answer is)
			}
		}
		fWanted = address.String();
		std::string addressBody;
		const std::string addressUrl = hasArea ? place::SearchUrl(address.String(), language, fSettings.boundary, 3, place::kBoundaryTolerance, area)
			: place::SearchUrl(address.String(), language, fSettings.boundary, 3);
		status_t found = Get(addressUrl, kNominatim, &addressBody);
		if (found != B_OK)
			return found;
		std::vector<place::Hit> addressHits;
		if (!place::ParseHits(addressBody, &addressHits))
			return B_ERROR;
		if (hasArea)
			place::KeepInArea(&addressHits, area);
		if (addressHits.empty())
			return cityOnly(hit) ? B_OK : B_ENTRY_NOT_FOUND;
		*hit = addressHits[0];
		return B_OK;
	}

	// sending the position of a file to OpenStreetMap: the position of a place is the place's own, the position of a photo is the user's and needs the user's word
	const bool mayUsePosition = hasPosition && !hasTitle && (IsPlaceFile(node) || fSettings.lookupByPosition);
	fNeedsConsent = false;

	// a position and no name to search for (a photo called IMG_0001.jpg): the place at that position
	if (hasPosition && !hasTitle && !place::LooksLikeName(name)) {
		if (mayUsePosition)
			return FindByPosition(position, hit);
		fNeedsConsent = true;
		return B_ENTRY_NOT_FOUND;
	}

	if (name.empty())
		return cityOnly(hit) ? B_OK : B_ENTRY_NOT_FOUND;
	std::string body;
	const std::string searchUrl = hasArea ? place::SearchUrl(name, language, fSettings.boundary, hasUser ? 12 : 8, place::kBoundaryTolerance, area) : place::SearchUrl(name, language, fSettings.boundary);
	status_t result = Get(searchUrl, kNominatim, &body);
	if (result != B_OK)
		return result;
	std::vector<place::Hit> hits;
	if (!place::ParseHits(body, &hits))
		return B_ERROR;
	place::RemoveStopDetails(&hits);
	if (hasArea) {
		// (never a place of another country, or outside of the city that the file names: what the search ranks first may be one that has the name in another language)
		const size_t before = hits.size();
		place::KeepInArea(&hits, area);
		if (hits.size() != before)
			printf("%zu of %zu places are in another country or city than the file says (%s): left out.\n", before - hits.size(), before, area.countryCode.c_str());
	}

	// a place that was made from Wikidata (by the spatial navigator, for a place that contains another one) has the link to Wikidata and none to OpenStreetMap: of the answers for its name
	// the one with that Wikidata item is the place, no question
	if (node.ReadAttrString(sen::onto::spatial::attr::kSameAs, &text) == B_OK) {
		const place::Hit* known = place::FindByWikidata(hits, place::WikidataFrom(text.String()));
		if (known != NULL) {
			*hit = *known;
			return B_OK;
		}
	}

	// by the name, and the position ranks the answers. The name of a file is a guess: of the places of that name only those that are near the position (25 km) fit, and if there is none
	// the position decides; a title is what the user said, and it is not set aside
	const double kMaxFileNameKilometres = 25.0;
	result = hits.empty() ? B_ENTRY_NOT_FOUND
		: ChoosePlace(hits, name, hasPosition ? &position : (hasUser ? &user : NULL), hasPosition && !hasTitle ? kMaxFileNameKilometres : 0, hit, hasUser ? userRadius : 5.0);
	if (result == B_ENTRY_NOT_FOUND && hasPosition && !hasTitle) {
		if (mayUsePosition)
			return FindByPosition(position, hit);
		fNeedsConsent = true;
	}
	if (result == B_ENTRY_NOT_FOUND && cityOnly(hit))
		return B_OK;
	return result;
}


status_t
App::FindByPosition(const place::Position& position, place::Hit* hit)
{
	fWanted = "";
	std::string body;
	status_t result = Get(place::ReverseUrl(position.latitude, position.longitude, fLanguage, fSettings.boundary), kNominatim, &body);
	if (result != B_OK)
		return result;
	return place::ParseHit(body, hit) ? B_OK : B_ENTRY_NOT_FOUND;
}


/** how near a place has to be to a position to be "near" it, and how large it may be (a district or a city contains the position: what contains it is reached through the places in it) */
static const double kNearKilometres = 0.25;
static const double kMaxNearKilometres = 2.0;


/** The files of the Places on this computer that are near the position (the place of the file itself and the one that was found are not among them). */
static void
FindNearbyPlaces(const place::Position& position, const std::vector<entry_ref>& except, std::vector<entry_ref>* found)
{
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (!volume.KnowsQuery())
			continue;
		BQuery query;
		query.SetVolume(&volume);
		query.PushAttr("BEOS:TYPE");
		query.PushString(sen::onto::spatial::mime::kPlace);
		query.PushOp(B_EQ);
		if (query.Fetch() != B_OK)
			continue;
		entry_ref ref;
		while (query.GetNextRef(&ref) == B_OK) {
			if (std::find(except.begin(), except.end(), ref) != except.end() || sen::views::IsInRelationViews(ref))
				continue;
			BNode node(&ref);
			place::Hit each;
			if (!ReadDouble(node, sen::onto::spatial::attr::kLatitude, &each.latitude) || !ReadDouble(node, sen::onto::spatial::attr::kLongitude, &each.longitude))
				continue;
			each.hasBox = ReadDouble(node, sen::onto::spatial::attr::kBoxSouth, &each.south) && ReadDouble(node, sen::onto::spatial::attr::kBoxNorth, &each.north)
				&& ReadDouble(node, sen::onto::spatial::attr::kBoxWest, &each.west) && ReadDouble(node, sen::onto::spatial::attr::kBoxEast, &each.east);
			if (place::IsNear(each, position, kNearKilometres, kMaxNearKilometres))
				found->push_back(ref);
		}
	}
}


status_t
App::RelatePlace(const entry_ref& file, const place::Hit& hit, const std::string& description, bool withNearby, const std::string& label)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;	// the SEN server is not running: the place is in the file, the relation is made by the next enrichment

	// the place that is meant: the one with this link to OpenStreetMap or Wikidata, or one of that name that has no link (made by hand)
	const std::string osm = place::OsmUrl(hit);
	const std::string wikidata = hit.wikidataId.empty() ? std::string() : "wikidata.org/wiki/" + hit.wikidataId;
	const std::string name = place::NameFor(hit);
	BString key;
	key << hit.osmType.c_str() << "-" << (int64) hit.osmId;

	entry_ref placeRef;
	bool created = false;
	status_t result = sensei::FindOrCreateEntityFile(file, sen::onto::spatial::mime::kPlace, name.c_str(), key.String(),
		[&osm, &wikidata](BNode& node) {
			BString links;
			node.ReadAttrString(sen::onto::spatial::attr::kSameAs, &links);
			return links.IsEmpty() || links.FindFirst(osm.c_str()) >= 0 || (!wikidata.empty() && links.FindFirst(wikidata.c_str()) >= 0);
		}, &placeRef, &created);
	if (result != B_OK)
		return result;
	if (created) {
		// all that Nominatim said (what the file of a place has); the picture, which needs more requests, is made later by the enrichment of the new place
		result = place::WritePlace(placeRef, hit, description, fSettings.boundary, false);
		if (result != B_OK)
			return result;
		BMessage enrich(sen::cmd::kEnrichRefs);
		sensei::PassOn(enrich);
		enrich.AddRef("refs", &placeRef);
		enrich.AddBool("wipe", false);
		enrich.AddBool("auto", true);
		server.SendMessage(&enrich);
	}

	// the places that are near the position as well: the places on this computer, not what OpenStreetMap has around (one request is made for the place; a search of the surroundings is not what its public service is for)
	std::vector<entry_ref> places(1, placeRef);
	if (withNearby) {
		place::Position position;
		BNode fileNode(&file);
		if (!ReadDouble(fileNode, sen::onto::spatial::attr::kLatitude, &position.latitude) || !ReadDouble(fileNode, sen::onto::spatial::attr::kLongitude, &position.longitude)) {
			position.latitude = hit.latitude;
			position.longitude = hit.longitude;
		}
		std::vector<entry_ref> except(places);
		except.push_back(file);
		FindNearbyPlaces(position, except, &places);
	}

	status_t status = B_OK;
	for (const entry_ref& target : places) {
		BMessage add(sen::cmd::kRelationAdd), answer;
		add.AddString(sen::key::kRelationType, sen::onto::spatial::mime::kLocatedNear);
		add.AddRef(sen::key::kSourceRef, &file);
		add.AddRef(sen::key::kTargetRef, &target);
		// a text that was looked up (the location of a person) is the label of the relation to its place: that is how the form finds the place again, and opens it instead of looking it up again
		if (!label.empty() && target == placeRef) {
			BMessage properties;
			properties.AddString(sen::attr::kRelationLabel, label.c_str());
			add.AddMessage(sen::key::kRelationProperties, &properties);
		}
		result = server.SendMessage(&add, &answer, 10000000, 10000000);
		if (result == B_OK && answer.GetInt32(sen::key::kStatus, 0) >= 400) {
			printf("the SEN server: %s\n", answer.GetString(sen::key::kDetail, "no relation"));
			result = B_ERROR;
		}
		if (result != B_OK) {
			status = result;
			continue;
		}
		if (fDebug)
			printf("%s is located near %s%s\n", file.name, target.name, (target == placeRef && created) ? " (made)" : "");
	}
	return status;
}


/**
 * The work of the plugin: find the place, write what Nominatim says of it to the attributes of the file, and a picture of it as its thumbnail. The result is that of the PLACE: that the
 * description or the picture could not be had does not undo it.
 */
status_t
App::Enrich(BMessage* message, BMessage* reply)
{
	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK) {
		ShowError("Failed to resolve input file.");
		return B_BAD_VALUE;
	}
	// (a file that was removed while it waited in the queue of the server is not enriched: that would make a new place for it)
	if (!BEntry(&ref).Exists()) {
		printf("%s does not exist (any more).\n", ref.name);
		return B_ENTRY_NOT_FOUND;
	}
	fDebug = message->GetBool("debug", fDebug);
	// the action decides what is replaced ("wipe": Enrich (Overwrite), the Shift key of the menu); the command line wins over the settings for one run
	fOverwrite = message->GetBool("wipe", true);
	fAuto = message->GetBool("auto", !fSettings.choose);
	// (a text to look up, which is not what the file is: the location of a person, from its form)
	fQuery = message->GetString("query", "");
	fStreetOnly = false;
	fAreaOnly = false;
	fHasAreaHit = false;
	fNamedPlace.clear();

	if (!fAuto)		// (the lookup takes a while: say that it has begun; a script that asked for --auto is not told, as at the end)
		sensei::NotifyStarted("SEN Spaces", "Enriching place", ref.name);

	delete fHttp;
	fHttp = new BaseEnricher(&ref, fMapper);
	fHttp->SetUserAgent(kUserAgent);

	place::Hit hit;
	fNeedsConsent = false;
	status_t result = FindPlace(ref, &hit);
	if (result == B_CANCELED)
		return result;
	if (result == B_BUSY) {
		ShowError("OpenStreetMap says there are too many requests (the public service allows one per second). Try again in a moment.");
		return result;
	}
	if (result == B_NOT_ALLOWED) {
		ShowError("OpenStreetMap refused the request (403 Forbidden): the service did not accept this program or this computer. Try again later.");
		return result;
	}
	if (result == B_ENTRY_NOT_FOUND) {
		BString text;
		if (fWanted.empty())
			text << "OpenStreetMap knows no place at the position of the file.";
		else if (!fQuery.empty())
			text << "OpenStreetMap has no place called \"" << fWanted.c_str() << "\".";
		else if (fNeedsConsent && !place::LooksLikeName(fWanted))
			text << "The file has a position but no name to search for. Turn on \"Use GPS location for lookup\" in the settings of SEN to look it up by that: the position is then sent to OpenStreetMap."
				" (Or set the title of the file, dc:title.)";
		else
			text << "OpenStreetMap has no place called \"" << fWanted.c_str() << "\". Set the title of the file (dc:title), or name the file after the place."
				<< (fNeedsConsent ? " The file has a position: turn on \"Use GPS location for lookup\" in the settings of SEN to look it up by that." : "");
		ShowError(text.String());
		return result;
	}
	if (result != B_OK) {
		ShowError("Failed to look up the place.");
		return result;
	}

	// an outline that is too large to keep (a country): asked for again, with a coarser tolerance (one more request, for those only)
	if (fSettings.boundary && hit.wkt.size() > place::kMaxBoundaryBytes && hit.hasBox && !hit.osmType.empty()) {
		std::string body;
		std::vector<place::Hit> coarse;
		if (Get(place::LookupUrl(hit.osmType, hit.osmId, fLanguage, true, place::BoundaryTolerance(hit)), kNominatim, &body) == B_OK && place::ParseHits(body, &coarse)
				&& !coarse.empty() && coarse[0].wkt.size() < hit.wkt.size()) {
			if (fDebug)
				printf("the outline of %s is %zu bytes, asked again for a coarser one: %zu bytes\n", hit.name.c_str(), hit.wkt.size(), coarse[0].wkt.size());
			hit.wkt = coarse[0].wkt;
		}
	}

	// what Wikidata says: the short description of the place in the language of the user, and the picture that it names (a failure of Wikidata does not undo the place)
	place::Entity entity;
	bool haveEntity = false;
	if (!hit.wikidataId.empty() && fSettings.picture && !fAreaOnly) {
		std::string body;
		haveEntity = Get(place::EntityUrl(hit.wikidataId, fLanguage), kWikimedia, &body) == B_OK && place::ParseEntity(body, hit.wikidataId, fLanguage, &entity);
		if (!haveEntity)
			printf("could not get %s from Wikidata, skipping the description and the picture.\n", hit.wikidataId.c_str());
	}

	// a text that was looked up (the location of a person): the place is made as a file of its own and the file is related to it, nothing of the place is written to the file
	if (!fQuery.empty()) {
		status_t related = RelatePlace(ref, hit, entity.description, false, fQuery);
		if (related == B_NOT_INITIALIZED)
			ShowError("The SEN server is not running: the place cannot be related to the file.");
		else if (related != B_OK)
			ShowError("Could not relate the file to the place.");
		else if (!fAuto) {
			const std::string kind = KindOf(hit);
			sensei::Notify("SEN Spaces", "Place linked (OpenStreetMap)", (hit.name + (kind.empty() ? "" : " - " + kind)).c_str(), true, &ref);
		}
		reply->AddString(sen::key::kDetail, hit.name.c_str());
		return related;
	}

	// a named place that OpenStreetMap does not know, in a street that it does: the position and the town are the street's, the rest (its name, kind, outline, link, postcode: it has several) is not the place's
	place::Hit written = hit;
	fStreetOnly = fStreetOnly && hit.category == "highway";
	if (fStreetOnly || fAreaOnly) {
		// (a city that stands for a place that OpenStreetMap does not know: its position and the names of the city, region and country; not its road, outline or links)
		if (fAreaOnly) {
			if (written.locality.empty() && (hit.addressType == "city" || hit.addressType == "town" || hit.addressType == "village" || hit.addressType == "municipality"))
				written.locality = hit.name;
			written.road.clear();
			written.houseNumber.clear();
		}
		written.name = fNamedPlace;		// (the name that the file has: the title is set if it had none, and never the name of the street)
		written.category.clear();
		written.type.clear();
		written.addressType.clear();
		written.hasBox = false;
		written.wkt.clear();
		written.osmType.clear();
		written.osmId = 0;
		written.wikidataId.clear();
		written.wikipedia.clear();
		written.website.clear();
		written.otherNames.clear();
		written.postcode.clear();
		entity = place::Entity();
		haveEntity = false;
	}
	result = place::WritePlace(ref, written, entity.description, fSettings.boundary, fOverwrite);
	if (result != B_OK) {
		ShowError("Failed to write the metadata to the file.");
		return result;
	}

	// the picture, like the cover of a book
	std::string pictured;
	if (haveEntity && fSettings.picture) {
		place::Image image = place::PickImage(entity, place::IsAdministrative(hit));
		BNode node(&ref);
		attr_info info;
		const bool has = node.GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) == B_OK && info.size > 0;
		if (!image.file.empty() && (fOverwrite || !has)) {
			std::string body, data;
			place::Image found;
			if (Get(place::ImageInfoUrl(image.file, kThumbnailWidth), kWikimedia, &body) == B_OK && place::ParseImageInfo(body, &found)
					&& GetImage(found.thumbnailUrl, &data) == B_OK && !data.empty()) {
				found.kind = image.kind;
				found.file = image.file;
				if (place::WriteImage(ref, data, found, fOverwrite) == B_OK)
					pictured = image.kind;
				else
					printf("error writing the picture to the thumbnail of %s.\n", ref.name);
			} else {
				printf("error fetching the picture '%s', skipping it.\n", image.file.c_str());
			}
		}
	}

	// a Location, a photo, any file that is no Place: it is located near the place that was found and the places that are near it (a Place has the data of the place itself)
	{
		BNode node(&ref);
		if (!IsPlaceType(node)) {
			status_t related = RelatePlace(ref, hit, entity.description);
			if (related != B_OK && related != B_NOT_INITIALIZED)
				printf("could not relate %s to the place %s: %s\n", ref.name, hit.name.c_str(), strerror(related));
		}
	}

	if (fAreaOnly) {
		BString only;
		only << "Only the city was found: " << hit.name.c_str() << ". OpenStreetMap does not know \"" << written.name.c_str() << "\" there; the position is the city's. Add the address to place it exactly.";
		printf("%s\n", only.String());
		if (!fAuto)
			sensei::Notify("SEN Spaces", "Place enriched (OpenStreetMap)", only.String(), true, &ref);
		reply->AddString(sen::key::kDetail, only.String());
		return B_OK;
	}

	if (fStreetOnly) {
		BString only;
		only << "Only the street was found: " << hit.road.c_str() << ". OpenStreetMap does not know \"" << written.name.c_str() << "\" there; the position is the street's. Add the house number to the address to place it exactly.";
		printf("%s\n", only.String());
		if (!fAuto)
			sensei::Notify("SEN Spaces", "Place enriched (OpenStreetMap)", only.String(), true, &ref);
		reply->AddString(sen::key::kDetail, only.String());
		return B_OK;
	}

	BString summary;
	summary << hit.name.c_str();
	const std::string kind = KindOf(hit);
	if (!kind.empty())
		summary << " - " << kind.c_str();
	if (!pictured.empty())
		summary << " - " << pictured.c_str();
	printf("%s\n", summary.String());
	if (!fAuto)
		sensei::Notify("SEN Spaces", haveEntity ? "Place enriched (OpenStreetMap, Wikidata)" : "Place enriched (OpenStreetMap)", summary.String(), true, &ref);
	reply->AddString(sen::key::kDetail, summary.String());
	return B_OK;
}
