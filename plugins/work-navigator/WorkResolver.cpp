/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "WorkResolver.h"

#include <stdio.h>
#include <string.h>

#include <Directory.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Query.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>

#include <algorithm>

#include <sen/Sen.h>
#include <sen/SenAttributes.h>
#include <sen/SenMessages.h>
#include <sen/SenAttrInfo.h>
#include <sen/SenList.h>
#include <sen/SenOntoBooks.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoCreativeWork.h>
#include <sen/SenOntoMovies.h>
#include <sen/SenSettingsPath.h>
#include <sen/Sensei.h>
#include <sen/SenSocketHttp.h>
#include <sen/SenProvenance.h>

#include "../../common/AttrWriter.h"
#include "../../common/EntityFile.h"

namespace hashi {

namespace {

const char* const kUserAgent = "SEN-Hashi/0.1 (Haiku; https://sen-labs.org)";
const char* const kPluginSignature = "application/x-vnd.sen-plugin.sen-labs.work-navigator";
const char* const kSameAs = "schema:sameAs";
const char* const kTitle = "dc:title";
const char* const kKeyPrefix = "wd:";
const size_t kMostWorks = 8;		// (what one work is based on: a film is based on one or two works, an anthology on many)

/** the separator of the list attribute of a type, as its attribute info says it (a comma if it says nothing) */
char
SeparatorOf(const char* mimeType, const char* attribute)
{
	BMessage info;
	BMimeType type(mimeType);
	if (type.InitCheck() == B_OK && type.GetAttrInfo(&info) == B_OK) {
		const sen::ListConfig config = sen::ListConfigOf(info, attribute);
		if (config.isList)
			return config.separator;
	}
	return ',';
}

work::Kind
KindOfEntityType(const char* type)
{
	if (strcmp(type, sen::onto::movies::mime::kMovie) == 0)
		return work::Kind::Movie;
	if (strcmp(type, sen::onto::books::mime::kBook) == 0)
		return work::Kind::Book;
	for (work::Kind kind : {work::Kind::Play, work::Kind::RadioPlay, work::Kind::MusicComposition, work::Kind::VideoGame}) {
		if (strcmp(type, work::EntityTypeOf(kind)) == 0)
			return kind;
	}
	return work::Kind::Unknown;
}

/** whether the ontology of the type is installed (the types of creative_work are optional) */
bool
TypeIsInstalled(const char* type)
{
	BMimeType mime(type);
	return mime.InitCheck() == B_OK && mime.IsInstalled();
}

/** a work that is a written work for the one who has no ontology for plays: a play is a book then; the other kinds without their ontology are none of the media that are here */
work::Kind
AvailableKind(work::Kind kind)
{
	if (kind == work::Kind::Movie || kind == work::Kind::Book || kind == work::Kind::Unknown)
		return kind;
	if (TypeIsInstalled(work::EntityTypeOf(kind)))
		return kind;
	return kind == work::Kind::Play ? work::Kind::Book : work::Kind::Unknown;
}

/**
 * The kind of an Adaptation, where the two works say it (the property Kind says what the adapting work is of the original): a movie made from a movie is a remake, one made from a written
 * work, a play or a game a film adaptation; a stage production a stage adaptation; a novel made from a movie or a game a novelization; a radio play, a radio play; a game, a game adaptation.
 * Empty where nothing is certain (a novel from a novel, music): the user says it.
 */
const char*
AdaptationKindOf(work::Kind source, work::Kind target)
{
	switch (source) {
		case work::Kind::Movie:
			return target == work::Kind::Movie ? "remake" : "film adaptation";
		case work::Kind::Play:
			return target == work::Kind::Play ? "" : "stage adaptation";
		case work::Kind::RadioPlay:
			return target == work::Kind::RadioPlay ? "" : "radio play";
		case work::Kind::VideoGame:
			return target == work::Kind::VideoGame ? "" : "game adaptation";
		case work::Kind::Book:
			return target == work::Kind::Movie || target == work::Kind::VideoGame ? "novelization" : "";
		default:
			return "";
	}
}

/** the type of a file for SEN: its semantic type if it has one, else its type for Haiku */
std::string
TypeOf(const entry_ref& file)
{
	BNode node(&file);
	BString type;
	if (node.ReadAttrString(sen::attr::kType, &type) == B_OK && type.Length() > 0)
		return type.String();
	char mime[B_MIME_TYPE_LENGTH];
	mime[0] = '\0';
	BNodeInfo(&node).GetType(mime);
	return mime;
}

/** the attribute that the entity of a work has its date of publication in: a book has the one of its ontology, the other media share one */
const char*
DateAttributeOf(const char* entityType)
{
	return KindOfEntityType(entityType) == work::Kind::Book ? "dc:date" : "schema:datePublished";
}

/** the name of a work as a menu shows it: the title and the year (Blade Runner (1982)) */
std::string
NameOf(const work::Work& work)
{
	std::string name = work.label.empty() ? work.id : work.label;
	if (work.year > 0)
		name += " (" + std::to_string(work.year) + ")";
	return name;
}

}	// namespace


Resolver::Resolver(bool debug)
	:
	fDebug(debug),
	fLanguage("en")
{
}


status_t
Resolver::_Get(const std::string& url, std::string* body)
{
	int status = 0;
	std::string text;
	const status_t result = sen::http::SocketGet(url, kUserAgent, "application/json", &text, &status);
	if (fDebug)
		printf("GET %s -> %s, HTTP %d, %d bytes\n", url.c_str(), strerror(result), status, (int)text.size());
	if (result != B_OK)
		return result;
	if (status == 404)
		return B_ENTRY_NOT_FOUND;
	if (status != 200)
		return status == 429 || status >= 500 ? B_BUSY : B_ERROR;
	*body = text;
	return B_OK;
}


bool
Resolver::_GetWork(const std::string& id, work::Work* work)
{
	const auto found = fWorks.find(id);
	if (found != fWorks.end()) {
		*work = found->second;
		return !work->id.empty();
	}
	std::string body;
	work::Work result;
	if (_Get(work::EntityUrl(id), &body) != B_OK || !work::ParseEntity(body, id, fLanguage, &result))
		result = work::Work();		// (not asked again in this run)
	fWorks[id] = result;
	*work = result;
	return !result.id.empty();
}


bool
Resolver::_FindItem(const work::Ids& ids, std::string* id)
{
	if (!ids.wikidata.empty()) {
		*id = ids.wikidata;
		return true;
	}
	std::string property, value, body;
	if (!work::LookupBy(ids, &property, &value) || _Get(work::SearchUrl(property, value), &body) != B_OK)
		return false;
	// (an id of another source names one item; two items with it are two mistakes of the sources: nothing is guessed)
	const std::vector<std::string> hits = work::ParseSearch(body);
	if (hits.size() != 1)
		return false;
	*id = hits[0];
	return true;
}


std::vector<std::string>
Resolver::_ParentsOf(const std::string& classId)
{
	const auto found = fParents.find(classId);
	if (found != fParents.end())
		return found->second;
	std::vector<std::string> parents;
	std::string body;
	std::vector<std::pair<std::string, std::vector<std::string>>> answered;
	if (_Get(work::ClassesUrl({classId}), &body) == B_OK && work::ParseParents(body, &answered)) {
		for (const auto& each : answered) {
			if (each.first == classId)
				parents = each.second;
		}
	}
	fParents[classId] = parents;
	return parents;
}


work::Kind
Resolver::_KindOf(const work::Work& work)
{
	return AvailableKind(work::KindOf(work.classes, [this](const std::string& classId) { return _ParentsOf(classId); }));
}


const std::vector<Resolver::Candidate>&
Resolver::_Candidates(work::Kind kind)
{
	const int key = (int)kind;
	if (fCandidatesRead[key])
		return fCandidates[key];
	fCandidatesRead[key] = true;

	// the files of the entity type on all volumes (BEOS:TYPE is indexed everywhere), with the ids that they say they have elsewhere
	std::vector<Candidate>& candidates = fCandidates[key];
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (!volume.KnowsQuery())
			continue;
		BQuery query;
		query.SetVolume(&volume);
		query.PushAttr("BEOS:TYPE");
		query.PushString(work::EntityTypeOf(kind));
		query.PushOp(B_EQ);
		if (query.Fetch() != B_OK)
			continue;
		entry_ref ref;
		while (query.GetNextRef(&ref) == B_OK) {
			BNode node(&ref);
			BString sameAs;
			if (node.InitCheck() != B_OK || node.ReadAttrString(kSameAs, &sameAs) != B_OK)
				continue;
			Candidate candidate;
			candidate.ref = ref;
			candidate.ids = work::IdsOfAddresses(sameAs.String());
			if (candidate.ids.Any())
				candidates.push_back(candidate);
		}
	}
	return candidates;
}


bool
Resolver::_FindLocal(work::Kind kind, const work::Work& work, entry_ref* found)
{
	const work::Ids ids = work.ToIds();
	for (const Candidate& candidate : _Candidates(kind)) {
		// (any id that both have is the work: they are the ids of one item)
		if ((!ids.wikidata.empty() && ids.wikidata == candidate.ids.wikidata) || (!ids.tmdbMovie.empty() && ids.tmdbMovie == candidate.ids.tmdbMovie)
				|| (!ids.imdb.empty() && ids.imdb == candidate.ids.imdb) || (!ids.openLibraryWork.empty() && ids.openLibraryWork == candidate.ids.openLibraryWork)) {
			*found = candidate.ref;
			return true;
		}
	}
	return false;
}


status_t
Resolver::Resolve(const entry_ref& file, const char* relationType, BMessage* reply)
{
	if (strcmp(relationType, sen::onto::creative_work::mime::kAdaptation) != 0)
		return B_OK;

	// the file says where else it is known (a movie: Wikidata, TMDB, IMDb; a book: OpenLibrary); a file that says nothing is not guessed from its title
	BNode node(&file);
	BString sameAs;
	if (node.InitCheck() != B_OK || node.ReadAttrString(kSameAs, &sameAs) != B_OK)
		return B_OK;
	const work::Ids ids = work::IdsOfAddresses(sameAs.String());
	std::string id;
	if (!ids.Any() || !_FindItem(ids, &id)) {
		if (fDebug)
			printf("%s: no item in Wikidata for it\n", file.name);
		return B_OK;
	}
	work::Work source;
	if (!_GetWork(id, &source))
		return B_ERROR;		// (Wikidata did not answer: the relation is asked for again, nothing is stored)

	int32 found = 0, skipped = 0;
	for (size_t i = 0; i < source.basedOn.size() && i < kMostWorks; i++) {
		work::Work target;
		if (!_GetWork(source.basedOn[i], &target))
			continue;
		const work::Kind kind = _KindOf(target);
		if (kind == work::Kind::Unknown) {
			skipped++;		// (a person, an event: not a work of the media of SEN, or of an ontology that is not installed)
			if (fDebug)
				printf("%s (%s): neither a movie nor a written work, left out\n", target.label.c_str(), target.id.c_str());
			continue;
		}

		BMessage item;
		item.AddString(sen::key::kItemId, (std::string(kKeyPrefix) + target.id).c_str());
		item.AddString(sensei::key::kName, NameOf(target).c_str());
		entry_ref local;
		if (_FindLocal(kind, target, &local)) {
			item.AddRef(sen::key::kTargetRef, &local);
		} else {
			// what an entity is made from (the title and where else the work is known); the rest is up to the enrichment of the entity
			const char* type = work::EntityTypeOf(kind);
			const char separator = SeparatorOf(type, kSameAs);
			item.AddString(sen::conf::kMaterialiseAs, type);
			item.AddString(sen::conf::kMaterialiseBy, kPluginSignature);
			item.AddString(kTitle, target.label.c_str());
			item.AddString(kSameAs, sen::list::Join(work::AddressesOf(target.ToIds()), separator).c_str());
			// (only the year is known: the first day of it, as for the other works of which only the year is known)
			if (target.year > 0 && target.year <= 9999) {
				char date[16];
				snprintf(date, sizeof(date), "%04d-01-01", target.year);
				item.AddString(DateAttributeOf(type), date);
			}
		}
		item.AddString(sen::onto::core::attr::kRelProvenance, kPluginSignature);
		item.AddString(sen::onto::core::attr::kRelOrigin, work::AddressOf(source.id).c_str());
		// the kind, where the two works say it: a movie made from a written work is a film adaptation, a movie made from a movie a remake (the others are left to the user)
		const char* adaptation = AdaptationKindOf(_KindOf(source), kind);
		if (adaptation[0] != '\0')
			item.AddString(sen::attr::kRelationKind, adaptation);
		reply->AddMessage(sensei::key::kTargets, &item);
		found++;
	}
	printf("%s: based on %d work(s)%s\n", file.name, (int)found, skipped > 0 ? " (others left out)" : "");
	return B_OK;
}


status_t
Resolver::Materialise(const entry_ref& file, const BMessage& request, BMessage* reply)
{
	BMessage libraries;
	request.FindMessage(sensei::key::kLibraries, &libraries);

	BMessage item;
	for (int32 index = 0; request.FindMessage(sensei::key::kItems, index, &item) == B_OK; index++) {
		const std::string key = item.GetString(sen::key::kItemId, "");
		const std::string type = item.GetString(sen::conf::kMaterialiseAs, "");
		const std::string title = item.GetString(kTitle, "");
		if (key.compare(0, strlen(kKeyPrefix), kKeyPrefix) != 0 || KindOfEntityType(type.c_str()) == work::Kind::Unknown || title.empty())
			continue;
		const std::string id = key.substr(strlen(kKeyPrefix));
		const std::string sameAs = item.GetString(kSameAs, "");

		entry_ref library, entity;
		const bool haveLibrary = libraries.FindRef(type.c_str(), &library) == B_OK;
		bool created = false;
		// the entity of this work is the file that says so (its Wikidata item), whatever its name
		const status_t result = sensei::FindOrCreateEntityFile(file, type.c_str(), title.c_str(), id.c_str(),
			[&id](BNode& node) {
				BString text;
				return node.ReadAttrString(kSameAs, &text) == B_OK && work::IdsOfAddresses(text.String()).wikidata == id;
			},
			&entity, &created, haveLibrary ? &library : NULL);
		if (result != B_OK) {
			fprintf(stderr, "could not make the entity of %s (%s): %s\n", title.c_str(), id.c_str(), strerror(result));
			continue;
		}
		if (created) {
			BNode node(&entity);
			sensei::AttrWriter writer(node);
			writer.String(kTitle, title);
			writer.String(kSameAs, sameAs);
			// the semantic type: what a file is for SEN (its type for Haiku stays)
			writer.String(sen::attr::kType, type);
			writer.Finish(work::AddressOf(id).c_str());		// (a failure is told by the writer)
		}
		// the year, also for an entity that was there without one
		const char* dateAttribute = DateAttributeOf(type.c_str());
		int64_t seconds;
		BNode dated(&entity);
		attr_info dateInfo;
		if (sen::settings::ParseTime(item.GetString(dateAttribute, ""), &seconds) && dated.GetAttrInfo(dateAttribute, &dateInfo) != B_OK) {
			const time_t date = (time_t)seconds;
			sensei::AttrWriter writer(dated);
			writer.Time(dateAttribute, date);
			writer.Finish(work::AddressOf(id).c_str());
		}
		BMessage answer;
		answer.AddRef(sen::key::kTargetRef, &entity);
		answer.AddString(sen::key::kItemId, key.c_str());
		reply->AddMessage(sensei::key::kTargets, &answer);
		printf("%s: %s %s\n", title.c_str(), created ? "made" : "found", entity.name);
	}
	return B_OK;
}

}	// namespace hashi
