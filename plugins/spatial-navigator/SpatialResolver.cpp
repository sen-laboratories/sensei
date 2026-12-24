/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "SpatialResolver.h"

#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <String.h>
#include <TypeConstants.h>
#include <fs_attr.h>

#include <OS.h>
#include <Roster.h>

#include <geos_c.h>

#include <stdarg.h>
#include <string.h>
#include <stdio.h>

#include <algorithm>
#include <set>

#include <sen/Sen.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoSpatial.h>
#include <sen/SenPluginSettings.h>
#include <sen/SenProvenance.h>

#include "../../common/AttrWriter.h"
#include "../../common/EnrichOnDemand.h"
#include "../../common/EntityFile.h"
#include "../../common/Notice.h"
#include "../../common/SocketHttp.h"
#include "SpatialSettingsForm.h"
#include "SpatialWikidata.h"

namespace spatial {

namespace {

const char* const kUserAgent = "SEN-SpatialNavigator/0.1 (Haiku; https://sen-labs.org)";
// the chain of parents of a place changes rarely: kept for a month
const long kCacheSeconds = 30L * 24 * 3600;
// what is around a place changes now and then (a shop closes), but the map is not remapped that often: kept for a day (setting poi_cache_hours)
// the places that are made for the things nearby and are enriched (their picture, from Wikidata) at once: only those with a Wikidata item, and not more than this per question
const size_t kMaxPoiPictures = 12;
// all of the time that Overpass has for one question, in microseconds
const bigtime_t kPoiLimit = 80 * 1000000LL;
// a mirror of the user's choice: a server that is there answers in seconds; one that does not is not waited for (the settings window tests it with 20 seconds as well)
const bigtime_t kMirrorLimit = 20 * 1000000LL;
// the public server when others follow it in the list: it is not waited for more than this, so that they have time (the sum is that of kPoiLimit); each of the others gets
// the time of a mirror: the busy public ones answer in 20 seconds when they do
const bigtime_t kPublicLimit = 30 * 1000000LL;
const bigtime_t kFollowingLimit = 25 * 1000000LL;

void
GeosMessage(const char* format, ...)
{
	// (GEOS says what is wrong with a geometry: that is no news for the user, the pair is left out)
	va_list arguments;
	va_start(arguments, format);
	va_end(arguments);
}

void
PutString(sensei::AttrWriter& file, const char* attribute, const std::string& value)
{
	if (!value.empty())
		file.String(attribute, value);
}

}	// namespace


Resolver::Resolver(const std::string& language, bool debug, const BMessage* libraries)
	:
	fLanguage(language),
	fDebug(debug),
	fCache(NULL),
	fContext(NULL)
{
	LoadSettings(&fSettings);
	BPath folder;
	if (find_directory(B_USER_CACHE_DIRECTORY, &folder, true) == B_OK && folder.Append("sen/spatial-navigator") == B_OK)
		fCache = new sensei::DiskCache(folder.Path());
	if (libraries != NULL && libraries->FindRef(sen::onto::spatial::mime::kPlace, &fLibrary) == B_OK)
		fHasLibrary = true;
	GEOSContextHandle_t context = GEOS_init_r();
	GEOSContext_setNoticeHandler_r(context, GeosMessage);
	GEOSContext_setErrorHandler_r(context, GeosMessage);
	fContext = context;
}


Resolver::~Resolver()
{
	GEOS_finish_r((GEOSContextHandle_t)fContext);
	delete fCache;
}


std::string
Resolver::_Matrix(const std::string& wktA, const std::string& wktB)
{
	GEOSContextHandle_t context = (GEOSContextHandle_t)fContext;
	GEOSWKTReader* reader = GEOSWKTReader_create_r(context);
	GEOSGeometry* a = GEOSWKTReader_read_r(context, reader, wktA.c_str());
	GEOSGeometry* b = GEOSWKTReader_read_r(context, reader, wktB.c_str());
	GEOSWKTReader_destroy_r(context, reader);

	std::string matrix;
	if (a != NULL && b != NULL) {
		char* text = GEOSRelate_r(context, a, b);
		if (text == NULL) {
			// (a simplified outline can cross itself: made valid, it can be compared)
			GEOSGeometry* validA = GEOSMakeValid_r(context, a);
			GEOSGeometry* validB = GEOSMakeValid_r(context, b);
			if (validA != NULL && validB != NULL)
				text = GEOSRelate_r(context, validA, validB);
			if (validA != NULL)
				GEOSGeom_destroy_r(context, validA);
			if (validB != NULL)
				GEOSGeom_destroy_r(context, validB);
		}
		if (text != NULL) {
			matrix = text;
			GEOSFree_r(context, text);
		}
	}
	if (a != NULL)
		GEOSGeom_destroy_r(context, a);
	if (b != NULL)
		GEOSGeom_destroy_r(context, b);
	return matrix;
}


status_t
Resolver::_MakePlace(const entry_ref& beside, const Ancestor& ancestor, entry_ref* made)
{
	const std::string link = "https://www.wikidata.org/wiki/" + ancestor.id;
	bool created = false;
	status_t result = sensei::FindOrCreateEntityFile(beside, sen::onto::spatial::mime::kPlace, ancestor.label.c_str(), ancestor.id.c_str(),
		[&link](BNode& node) {
			// the place that is meant: the one with this link, or one of that name that has no link at all (a place that was made by hand)
			BString links;
			node.ReadAttrString(sen::onto::spatial::attr::kSameAs, &links);
			return links.IsEmpty() || links.FindFirst(link.c_str()) >= 0;
		}, made, &created, fHasLibrary ? &fLibrary : NULL);
	if (result != B_OK)
		return result;
	if (created) {
		BNode node(made);
		namespace attr = sen::onto::spatial::attr;
		sensei::AttrWriter writer(node);
		PutString(writer, attr::kTitle, ancestor.label);
		PutString(writer, attr::kSameAs, link);
		PutString(writer, attr::kDescription, ancestor.description);
		PutString(writer, attr::kPlaceType, ancestor.kind);			// (the kind in a word, and as the class at Wikidata)
		PutString(writer, attr::kPlaceTypeUri, ancestor.kindUri);
		if (ancestor.hasPosition) {
			writer.Double(attr::kLatitude, ancestor.latitude);
			writer.Double(attr::kLongitude, ancestor.longitude);
		}
		PutString(writer, sen::attr::kType, sen::onto::spatial::mime::kPlace);
		writer.Finish(link.c_str());		// (a failure is told by the writer: the place stays as far as it got, and is not noted as imported)
		fMade.push_back(*made);
	}
	return B_OK;
}


bool
Resolver::_Ancestors(const std::string& wikidataId, std::vector<Ancestor>* ancestors)
{
	auto known = fAncestors.find(wikidataId);
	if (known != fAncestors.end()) {
		*ancestors = known->second;
		return true;
	}
	const std::string url = AncestorsUrl(wikidataId, fLanguage);
	std::string body;
	if (fCache == NULL || !fCache->Get(url, &body, kCacheSeconds)) {
		// (the query service answers 502 or 503 now and then: asked once more after a moment)
		int status = 0;
		status_t result = B_ERROR;
		for (int attempt = 0; attempt < 2 && result != B_OK; attempt++) {
			if (attempt > 0)
				snooze(2000000);
			result = sensei::SocketGet(url, kUserAgent, "application/sparql-results+json", &body, &status);
		}
		if (result != B_OK) {
			printf("could not ask Wikidata for the places that contain %s (status %d)\n", wikidataId.c_str(), status);
			return false;
		}
		if (fCache != NULL)
			fCache->Put(url, body);
	}
	if (!ParseAncestors(body, ancestors)) {
		printf("the answer of Wikidata for %s is not one\n", wikidataId.c_str());
		return false;
	}
	fAncestors[wikidataId] = *ancestors;
	return true;
}


bool
Resolver::_WikidataContains(const std::string& a, const std::string& b)
{
	std::vector<Ancestor> ancestors;
	for (const auto& pair : {std::make_pair(a, b), std::make_pair(b, a)}) {
		if (!_Ancestors(pair.first, &ancestors))
			continue;
		for (const Ancestor& each : ancestors) {
			if (each.id == pair.second)
				return true;
		}
	}
	return false;
}


void
Resolver::_AddAncestors(const PlaceData& place, const std::map<std::string, entry_ref>& byWikidata, std::vector<Target>* targets)
{
	if (place.wikidataId.empty())
		return;
	std::vector<Ancestor> ancestors;
	if (!_Ancestors(place.wikidataId, &ancestors))
		return;

	for (const Ancestor& ancestor : ancestors) {
		entry_ref ref;
		auto known = byWikidata.find(ancestor.id);
		if (known != byWikidata.end()) {
			ref = known->second;
		} else if (!ancestor.label.empty()) {
			if (_MakePlace(place.ref, ancestor, &ref) != B_OK) {
				printf("could not make a place for %s (%s)\n", ancestor.label.c_str(), ancestor.id.c_str());
				continue;
			}
			if (fDebug)
				printf("made %s (%s)\n", ancestor.label.c_str(), ancestor.id.c_str());
		} else {
			continue;
		}
		bool present = false;
		for (const Target& each : *targets)
			present = present || each.ref == ref;
		if (present || ref == place.ref)
			continue;
		Target target;
		target.ref = ref;
		target.relation = Relation::kWithin;
		target.fromWikidata = true;
		targets->push_back(target);
	}
}


status_t
Resolver::_MakePoi(const entry_ref& beside, const Poi& poi, entry_ref* made)
{
	const std::string link = OsmUrl(poi);
	bool created = false;
	// (a name that many have - Billa, a bus stop - is told apart by its address, else by the number at OpenStreetMap; up to a hundred are made at once: not put into the sticky context,
	// which would be a hundred messages to the server that waits for this plugin)
	auto isThis = [&link](BNode& node) {
		BString links;
		node.ReadAttrString(sen::onto::spatial::attr::kSameAs, &links);
		return links.FindFirst(link.c_str()) >= 0;
	};
	status_t result = sensei::FindOrCreateEntityFile(beside, sen::onto::spatial::mime::kPlace, poi.name.c_str(), poi.address.empty() ? std::to_string(poi.osmId).c_str() : poi.address.c_str(),
		isThis, made, &created, fHasLibrary ? &fLibrary : NULL, false);
	if (result == B_NAME_IN_USE && !poi.address.empty()) {
		result = sensei::FindOrCreateEntityFile(beside, sen::onto::spatial::mime::kPlace, poi.name.c_str(), std::to_string(poi.osmId).c_str(),
			isThis, made, &created, fHasLibrary ? &fLibrary : NULL, false);
	}
	if (result != B_OK)
		return result;
	if (created) {
		BNode node(made);
		namespace attr = sen::onto::spatial::attr;
		sensei::AttrWriter writer(node);
		PutString(writer, attr::kTitle, poi.name);
		PutString(writer, attr::kDescription, poi.description);
		std::string otherNames;
		for (const std::string& other : poi.alternateNames) {
			if (other.find(',') == std::string::npos)
				otherNames += (otherNames.empty() ? "" : ",") + other;
		}
		PutString(writer, attr::kAlternateName, otherNames);
		std::string links = link;
		if (!poi.wikidataId.empty())
			links += ",https://www.wikidata.org/wiki/" + poi.wikidataId;
		PutString(writer, attr::kSameAs, links);
		PutString(writer, attr::kPlaceType, poi.kind);
		PutString(writer, attr::kPlaceTypeUri, poi.kindUri);
		PutString(writer, attr::kUrl, poi.website);
		PutString(writer, attr::kAddress, poi.address);
		PutString(writer, attr::kPostalCode, poi.postcode);
		PutString(writer, attr::kLocality, poi.locality);
		writer.Double(attr::kLatitude, poi.latitude);
		writer.Double(attr::kLongitude, poi.longitude);
		PutString(writer, sen::attr::kType, sen::onto::spatial::mime::kPlace);
		writer.Finish(link.c_str());		// (a failure is told by the writer: the place stays as far as it got, and is not noted as imported)
		fMadePois++;
		// a thing with a Wikidata item can have a picture (a photo, the coat of arms): Spaces finds it in the background, for the first few
		if (!poi.wikidataId.empty() && fMadePictures < kMaxPoiPictures) {
			fMade.push_back(*made);
			fMadePictures++;
		}
	}
	return B_OK;
}


bool
Resolver::_Pois(const Box& area, std::vector<Poi>* pois)
{
	// (the answer is kept under the question of the public server, whichever server answered: the data are the same)
	const std::string url = PoisUrl(area);
	std::string body;
	if (fCache == NULL || !fCache->Get(url, &body, (long) fSettings.poiCacheHours * 3600L)) {
		// the servers of the list that are on, in its order, each asked once (the same question, the same data); the first that answers wins. One that is not complete or that the test
		// of the settings found not working is not asked at all. When there is none the user is told at once.
		const std::vector<Server> servers = ActiveServers(fSettings);
		if (servers.empty()) {
			printf("no Overpass server is on and complete in the settings\n");
			sensei::Notify("SEN Spatial Navigator", "OSM mirror not working", kMirrorNotWorking, false);
			return false;
		}
		const bigtime_t started = system_time();
		bool answered = false;
		bool askedOwn = false;
		for (size_t i = 0; i < servers.size() && !answered; i++) {
			const Server& server = servers[i];
			const bigtime_t remaining = kPoiLimit - (system_time() - started);
			if (i > 0 && remaining < 5 * 1000000LL)
				break;
			// the key goes in the address, or is sent as a bearer token (not over a connection that is not secure)
			const std::string endpoint = WithKey(server.endpoint, server.key);
			std::string authorization;
			if (!server.key.empty() && server.endpoint.find("{key}") == std::string::npos) {
				if (endpoint.compare(0, 8, "https://") == 0)
					authorization = "Bearer " + server.key;
				else
					printf("the key of the Overpass server %s is not sent: the address is not https\n", server.name.c_str());
			}
			const std::string request = PoisUrl(area, endpoint);
			if (!server.isPublic)
				askedOwn = true;
			if (fDebug)
				printf("asking %s\n", server.name.c_str());		// (not the address with the key)
			// (the public server works out an answer for half a minute when it is busy; the SEN server waits 90 seconds for a navigator. When it is the only one, a server that is only
			// busy - 429, 5xx, no answer yet - is asked once more after a moment, if there is time; an error that will not go away fails at once. With others in the list, each is asked
			// once and the next one follows)
			const bool alone = servers.size() == 1 && server.isPublic;
			const bigtime_t limit = std::min(remaining, server.isPublic ? (alone ? kPoiLimit : kPublicLimit) : (i == 0 ? kMirrorLimit : kFollowingLimit));
			int status = 0;
			status_t result = B_ERROR;
			const bigtime_t asked = system_time();
			for (int attempt = 0; attempt < (alone ? 2 : 1) && result != B_OK; attempt++) {
				if (attempt > 0) {
					if (system_time() - asked > 15 * 1000000LL)
						break;
					snooze(3000000);
				}
				result = sensei::SocketGet(request, kUserAgent, "application/json", &body, &status, limit - (system_time() - asked), authorization);
				if (result != B_OK) {
					const bool busy = status == 429 || status >= 500 || result == B_TIMED_OUT || result == B_WOULD_BLOCK;
					if (!busy)
						break;
				}
			}
			if (result != B_OK) {
				printf("could not ask Overpass (%s) for what is nearby (status %d, %s)\n", server.name.c_str(), status, strerror(result));
				continue;
			}
			// (kept only if it is an answer: a timeout is one with a remark and no elements)
			std::vector<Poi> found;
			if (!ParsePois(body, fLanguage, &found)) {
				printf("the answer of Overpass (%s) is not one for what is nearby\n", server.name.c_str());
				continue;
			}
			*pois = found;
			answered = true;
			if (i > 0)
				printf("answered by %s\n", server.name.c_str());
		}
		if (!answered) {
			if (askedOwn)
				sensei::Notify("SEN Spatial Navigator", "OSM mirror not working", kMirrorNotWorking, false);
			return false;
		}
		if (fCache != NULL)
			fCache->Put(url, body);
		return true;
	}
	return ParsePois(body, fLanguage, pois);
}


status_t
Resolver::_AddPointsOfInterest(const PlaceData& place, const std::map<std::string, entry_ref>& byOsm, std::vector<Target>* targets)
{
	const Box area = PoiBox(place.box, 2.0 * fSettings.poiRadius / 1000.0);
	if (!area.valid) {
		printf("%s: %s\n", place.name.c_str(), place.box.valid ? "too large for what is nearby (more than 3 km across)" : "no position");
		return B_OK;
	}
	std::vector<Poi> found;
	if (!_Pois(area, &found))
		return B_ERROR;		// (Overpass could not be asked: the user is told, an empty list would say that there is nothing)
	// the notable ones and the nearest first, from the middle of the place, as many as the settings say
	const double middleLatitude = (place.box.south + place.box.north) / 2;
	const double middleLongitude = (place.box.west + place.box.east) / 2;
	const std::vector<Poi> pois = Rank(found, middleLatitude, middleLongitude, (size_t)fSettings.poiLimit + 1);

	const std::string own = OsmKeyFrom(place.sameAs);
	size_t added = 0;
	for (const Poi& poi : pois) {
		if (added >= (size_t)fSettings.poiLimit)
			break;
		if (OsmKey(poi) == own)
			continue;
		entry_ref ref;
		auto known = byOsm.find(OsmKey(poi));
		if (known != byOsm.end()) {
			ref = known->second;
		} else if (_MakePoi(place.ref, poi, &ref) != B_OK) {
			printf("could not make a place for %s (%s)\n", poi.name.c_str(), OsmKey(poi).c_str());
			continue;
		}
		if (ref == place.ref)
			continue;
		Target target;
		target.ref = ref;
		target.nearby = true;
		target.label = LabelFor(poi);
		target.distanceMetres = (int)(DistanceKm(middleLatitude, middleLongitude, poi.latitude, poi.longitude) * 1000 + 0.5);
		targets->push_back(target);
		added++;
	}
	if (fDebug)
		printf("%s: %zu of %zu named things in the area, %d made\n", place.name.c_str(), added, found.size(), fMadePois);
	return B_OK;
}


// Spaces, the place enricher: it finds the position of a place from its name and address
static const char* const kPlaceEnricherSignature = "application/x-vnd.sen-plugin.sen-labs.place-enricher";
// the longest that Spaces is waited for (a lookup of an address and of the Wikidata item); the server waits 90 seconds for this plugin altogether
static const bigtime_t kEnrichWait = 40 * 1000000LL;

bool
Resolver::_NeedsPosition(const entry_ref& file, PlaceData* place)
{
	if (!sen::plugins::EnrichOnDemand()) {
		sensei::Notify("SEN Spatial Navigator", "This place has no position yet",
			(std::string(place->name.empty() ? file.name : place->name.c_str()) + " has no position, so there is nothing near it to find. Enrich it first (Spaces looks up its address); "
				"or turn on \"Enrich automatically on demand\" in the settings of SEN, under Plugins > Enrich.").c_str(), false, &file);
		printf("%s: no position (the setting Enrich automatically on demand is off)\n", place->name.c_str());
		return false;
	}

	// (Spaces is started as the server starts it, with the file; it asks nothing of the user, and it says by a notification what it found)
	if (!sensei::EnrichNow(kPlaceEnricherSignature, file, kEnrichWait)) {
		entry_ref plugin;
		if (be_roster->FindApp(kPlaceEnricherSignature, &plugin) != B_OK) {
			sensei::Notify("SEN Spatial Navigator", "This place has no position yet",
				(std::string(place->name.empty() ? file.name : place->name.c_str()) + " has no position, and Spaces, the place enricher, is not installed to look it up.").c_str(), false, &file);
			return false;
		}
		printf("%s: Spaces did not end in time\n", place->name.c_str());
	}

	if (!ReadPlace(file, place))
		return false;
	if (!place->box.valid) {
		printf("%s: Spaces found no position\n", place->name.c_str());
		sensei::Notify("SEN Spatial Navigator", "No position found",
			(std::string("Spaces found no position for ") + (place->name.empty() ? file.name : place->name.c_str()) + ". Check its name and address.").c_str(), false, &file);
		return false;
	}
	return true;
}


status_t
Resolver::Resolve(const entry_ref& file, const std::string& relationType, std::vector<Target>* targets)
{
	PlaceData place;
	if (!ReadPlace(file, &place))
		return B_ENTRY_NOT_FOUND;

	// A relation starts from a position. A place that has none (an address only: a place that was made by hand) is enriched first, if the settings say so, else the user is told: an empty
	// list would say that there is nothing, and nothing that there is a reason. (The places of Wikidata need no position: `within` goes by the link.)
	const bool pointsOfInterest = relationType == sen::onto::spatial::mime::kNearby;
	const bool hasStart = place.box.valid || !place.outline.empty()
		|| (!pointsOfInterest && !place.wikidataId.empty());
	if (!hasStart && !_NeedsPosition(file, &place))
		return B_OK;
	const std::string geometry = GeometryOf(place);

	std::vector<entry_ref> candidates;
	FindPlaceFiles(&candidates);

	std::map<std::string, entry_ref> byWikidata;
	std::map<std::string, entry_ref> byOsm;
	for (const entry_ref& candidate : candidates) {
		PlaceData other;
		if (!ReadPlace(candidate, &other) || other.node == place.node)
			continue;
		if (!other.wikidataId.empty())
			byWikidata[other.wikidataId] = candidate;
		if (pointsOfInterest) {
			const std::string key = OsmKeyFrom(other.sameAs);
			if (!key.empty())
				byOsm[key] = candidate;
			continue;		// (no outlines to compare for this relation)
		}

		// only the places whose boxes meet can be related at all (the others are disjoint): the geometry engine is asked about those
		if (geometry.empty() || !BoxesMeet(place.box, other.box))
			continue;
		const std::string otherGeometry = GeometryOf(other);
		if (otherGeometry.empty())
			continue;
		const Relation relation = FromDe9im(_Matrix(geometry, otherGeometry));
		if (relation == Relation::kNone || relation == Relation::kDisjoint || TypeOf(relation) != relationType)
			continue;
		// what Wikidata says wins over simplified outlines that cross or meet where a place reaches the limit of its parent
		if ((relation == Relation::kOverlap || relation == Relation::kTouch) && !place.wikidataId.empty() && !other.wikidataId.empty()
				&& !AgreesWithWikidata(relation, _WikidataContains(place.wikidataId, other.wikidataId))) {
			if (fDebug)
				printf("%s %s %s (%s): left out, Wikidata says that one is located in the other\n", place.name.c_str(), LabelOf(relation).c_str(), other.name.c_str(), CodeOf(relation).c_str());
			continue;
		}
		if (fDebug)
			printf("%s %s %s (%s)\n", place.name.c_str(), LabelOf(relation).c_str(), other.name.c_str(), CodeOf(relation).c_str());
		Target target;
		target.ref = candidate;
		target.relation = relation;
		targets->push_back(target);
	}

	// the places that contain this one, from Wikidata: also those that have no outline or are not on this computer yet
	if (relationType == TypeOf(Relation::kWithin))
		_AddAncestors(place, byWikidata, targets);
	else if (pointsOfInterest)
		return _AddPointsOfInterest(place, byOsm, targets);
	return B_OK;
}

}	// namespace spatial
