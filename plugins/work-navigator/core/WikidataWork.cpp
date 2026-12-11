/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "WikidataWork.h"

#include <algorithm>
#include <set>

#include <nlohmann/json.hpp>

namespace work {

namespace {

bool
IsDigits(const std::string& text)
{
	return !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

std::string
PercentEncoded(const std::string& text)
{
	static const char* kHex = "0123456789ABCDEF";
	std::string encoded;
	for (unsigned char c : text) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
			encoded += (char)c;
		else {
			encoded += '%';
			encoded += kHex[c >> 4];
			encoded += kHex[c & 15];
		}
	}
	return encoded;
}

/** the part of an address after one of the prefixes, else empty */
std::string
After(const std::string& address, const char* const* prefixes)
{
	for (; *prefixes != nullptr; prefixes++) {
		const std::string prefix(*prefixes);
		if (address.size() > prefix.size() && address.compare(0, prefix.size(), prefix) == 0)
			return address.substr(prefix.size());
	}
	return std::string();
}

/** an id at the start of the rest of an address: up to the next `/`, `?`, `#` */
std::string
FirstSegment(const std::string& rest)
{
	return rest.substr(0, rest.find_first_of("/?#"));
}

std::vector<std::string>
Tokens(const std::string& text)
{
	std::vector<std::string> tokens;
	std::string token;
	for (char c : text) {
		if (c == ';' || c == ',' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '"' || c == '\'') {
			if (!token.empty())
				tokens.push_back(token);
			token.clear();
		} else
			token += c;
	}
	if (!token.empty())
		tokens.push_back(token);
	return tokens;
}

/** the statements of a property that say something (not deprecated, with a value) */
std::vector<const nlohmann::json*>
Values(const nlohmann::json& claims, const char* property)
{
	std::vector<const nlohmann::json*> values;
	if (!claims.contains(property) || !claims[property].is_array())
		return values;
	for (const auto& statement : claims[property]) {
		// ("no value" and "unknown value" have no datavalue)
		if (!statement.is_object() || statement.value("rank", "normal") == "deprecated" || !statement.contains("mainsnak") || !statement["mainsnak"].contains("datavalue")
				|| !statement["mainsnak"]["datavalue"].contains("value"))
			continue;
		values.push_back(&statement["mainsnak"]["datavalue"]["value"]);
	}
	return values;
}

/** the ids of the items that a property points to */
std::vector<std::string>
ItemsOf(const nlohmann::json& claims, const char* property)
{
	std::vector<std::string> ids;
	for (const nlohmann::json* value : Values(claims, property)) {
		if (value->is_object() && value->contains("id") && (*value)["id"].is_string())
			ids.push_back((*value)["id"].get<std::string>());
	}
	return ids;
}

/** the text of the first statement of a property (an external id) */
std::string
TextOf(const nlohmann::json& claims, const char* property)
{
	for (const nlohmann::json* value : Values(claims, property)) {
		if (value->is_string())
			return value->get<std::string>();
	}
	return std::string();
}

/** the earliest year of the publication dates (`+1982-06-25T00:00:00Z`) */
int
YearOf(const nlohmann::json& claims)
{
	int year = 0;
	for (const nlohmann::json* value : Values(claims, "P577")) {
		if (!value->is_object() || !value->contains("time") || !(*value)["time"].is_string())
			continue;
		const std::string time = (*value)["time"].get<std::string>();		// (a minus sign: before our era)
		if (time.size() < 5 || time[0] != '+' || !IsDigits(time.substr(1, 4)))
			continue;
		const int found = std::stoi(time.substr(1, 4));
		if (found > 0 && (year == 0 || found < year))
			year = found;
	}
	return year;
}

std::string
LabelOf(const nlohmann::json& texts, const std::string& language)
{
	if (!texts.is_object() || texts.empty())
		return std::string();
	for (const std::string& wanted : {language, std::string("en")}) {
		if (texts.contains(wanted) && texts[wanted].contains("value") && texts[wanted]["value"].is_string())
			return texts[wanted]["value"].get<std::string>();
	}
	for (const auto& entry : texts) {
		if (entry.contains("value") && entry["value"].is_string())
			return entry["value"].get<std::string>();
	}
	return std::string();
}

// The classes that are a kind of work by themselves (instance of). The others lead there by "subclass of".
const std::set<std::string> kMovieClasses = {
	"Q11424",		// film
	"Q24862",		// short film
	"Q202866",		// animated film
	"Q506240",		// television film
	"Q93204",		// documentary film
	"Q226730",		// silent film
};

const std::set<std::string> kBookClasses = {
	"Q7725634",		// literary work
	"Q47461344",	// written work
	"Q571",			// book
	"Q8261",		// novel
	"Q49084",		// short story
	"Q1004",		// comics
	"Q1760610",		// comic book
	"Q725377",		// graphic novel
	"Q5185279",		// poem
	"Q35760",		// essay
};

const std::set<std::string> kPlayClasses = {
	"Q25379",		// play
};

const std::set<std::string> kRadioPlayClasses = {
	"Q2635894",		// radio drama
};

const std::set<std::string> kMusicClasses = {
	"Q207628",		// composed musical work
	"Q2188189",		// musical work
	"Q105543609",	// musical work/composition
	"Q1344",		// opera
};

const std::set<std::string> kGameClasses = {
	"Q7889",		// video game
};

}	// namespace


Ids
Work::ToIds() const
{
	Ids ids;
	ids.wikidata = id;
	ids.tmdbMovie = tmdbMovie;
	ids.imdb = imdb;
	ids.openLibraryWork = openLibraryWork;
	return ids;
}


bool
IsItemId(const std::string& id)
{
	return id.size() > 1 && id[0] == 'Q' && IsDigits(id.substr(1));
}


Ids
IdsOfAddresses(const std::string& text)
{
	static const char* const kWikidata[] = {"https://www.wikidata.org/entity/", "http://www.wikidata.org/entity/", "https://www.wikidata.org/wiki/", "http://www.wikidata.org/wiki/", nullptr};
	static const char* const kTmdb[] = {"https://www.themoviedb.org/movie/", "http://www.themoviedb.org/movie/", nullptr};
	static const char* const kImdb[] = {"https://www.imdb.com/title/", "http://www.imdb.com/title/", nullptr};
	static const char* const kOpenLibrary[] = {"https://openlibrary.org/works/", "http://openlibrary.org/works/", nullptr};

	Ids ids;
	for (const std::string& token : Tokens(text)) {
		std::string id = FirstSegment(After(token, kWikidata));
		if (ids.wikidata.empty() && IsItemId(id)) {
			ids.wikidata = id;
			continue;
		}
		// (an address of TMDB may carry the title: /movie/78-blade-runner)
		id = FirstSegment(After(token, kTmdb));
		id = id.substr(0, id.find('-'));
		if (ids.tmdbMovie.empty() && IsDigits(id)) {
			ids.tmdbMovie = id;
			continue;
		}
		id = FirstSegment(After(token, kImdb));
		if (ids.imdb.empty() && id.size() > 2 && id.compare(0, 2, "tt") == 0 && IsDigits(id.substr(2))) {
			ids.imdb = id;
			continue;
		}
		id = FirstSegment(After(token, kOpenLibrary));
		if (ids.openLibraryWork.empty() && id.size() > 3 && id.compare(0, 2, "OL") == 0 && id.back() == 'W' && IsDigits(id.substr(2, id.size() - 3)))
			ids.openLibraryWork = id;
	}
	return ids;
}


std::string
AddressOf(const std::string& id)
{
	return "https://www.wikidata.org/entity/" + id;
}


std::vector<std::string>
AddressesOf(const Ids& ids)
{
	std::vector<std::string> addresses;
	if (!ids.wikidata.empty())
		addresses.push_back(AddressOf(ids.wikidata));
	if (!ids.tmdbMovie.empty())
		addresses.push_back("https://www.themoviedb.org/movie/" + ids.tmdbMovie);
	if (!ids.imdb.empty())
		addresses.push_back("https://www.imdb.com/title/" + ids.imdb + "/");
	if (!ids.openLibraryWork.empty())
		addresses.push_back("https://openlibrary.org/works/" + ids.openLibraryWork);
	return addresses;
}


bool
LookupBy(const Ids& ids, std::string* property, std::string* value)
{
	if (!ids.tmdbMovie.empty()) {
		*property = "P4947";
		*value = ids.tmdbMovie;
	} else if (!ids.imdb.empty()) {
		*property = "P345";
		*value = ids.imdb;
	} else if (!ids.openLibraryWork.empty()) {
		*property = "P648";
		*value = ids.openLibraryWork;
	} else
		return false;
	return true;
}


std::string
SearchUrl(const std::string& property, const std::string& value)
{
	return "https://www.wikidata.org/w/api.php?action=query&list=search&format=json&srlimit=5&srsearch=" + PercentEncoded("haswbstatement:" + property + "=" + value);
}


std::vector<std::string>
ParseSearch(const std::string& json)
{
	std::vector<std::string> ids;
	const nlohmann::json document = nlohmann::json::parse(json, nullptr, false);
	if (!document.is_object() || !document.contains("query") || !document["query"].contains("search") || !document["query"]["search"].is_array())
		return ids;
	for (const auto& hit : document["query"]["search"]) {
		const std::string title = hit.value("title", "");
		if (IsItemId(title))
			ids.push_back(title);
	}
	return ids;
}


std::string
EntityUrl(const std::string& id)
{
	return "https://www.wikidata.org/wiki/Special:EntityData/" + id + ".json";
}


std::string
ClassesUrl(const std::vector<std::string>& ids)
{
	std::string joined;
	for (const std::string& id : ids) {
		if (!IsItemId(id))
			continue;
		joined += joined.empty() ? id : "|" + id;
	}
	return "https://www.wikidata.org/w/api.php?action=wbgetentities&format=json&props=claims&ids=" + PercentEncoded(joined);
}


bool
ParseParents(const std::string& json, std::vector<std::pair<std::string, std::vector<std::string>>>* parents)
{
	const nlohmann::json document = nlohmann::json::parse(json, nullptr, false);
	if (!document.is_object() || !document.contains("entities") || !document["entities"].is_object())
		return false;
	for (auto it = document["entities"].begin(); it != document["entities"].end(); ++it) {
		if (!IsItemId(it.key()) || !it.value().is_object() || !it.value().contains("claims"))
			continue;
		parents->push_back({it.key(), ItemsOf(it.value()["claims"], "P279")});
	}
	return true;
}


bool
ParseEntity(const std::string& json, const std::string& id, const std::string& language, Work* work)
{
	const nlohmann::json document = nlohmann::json::parse(json, nullptr, false);
	if (!document.is_object() || !document.contains("entities") || !document["entities"].is_object() || !document["entities"].contains(id))
		return false;
	const auto& item = document["entities"][id];
	if (!item.is_object() || item.value("id", "") != id)
		return false;

	Work result;
	result.id = id;
	if (item.contains("labels"))
		result.label = LabelOf(item["labels"], language);
	if (item.contains("descriptions"))
		result.description = LabelOf(item["descriptions"], language);
	if (item.contains("claims") && item["claims"].is_object()) {
		const auto& claims = item["claims"];
		result.classes = ItemsOf(claims, "P31");
		// (the form of the work, P7937: a play that Wikidata calls a literary work by its class says "play" here)
		for (const std::string& form : ItemsOf(claims, "P7937")) {
			if (std::find(result.classes.begin(), result.classes.end(), form) == result.classes.end())
				result.classes.push_back(form);
		}
		result.basedOn = ItemsOf(claims, "P144");
		result.derivatives = ItemsOf(claims, "P4969");
		result.openLibraryWork = TextOf(claims, "P648");
		result.tmdbMovie = TextOf(claims, "P4947");
		result.imdb = TextOf(claims, "P345");
		result.year = YearOf(claims);
	}
	*work = result;
	return true;
}


Kind
KindOfClass(const std::string& classId)
{
	if (kMovieClasses.count(classId) > 0)
		return Kind::Movie;
	if (kBookClasses.count(classId) > 0)
		return Kind::Book;
	if (kPlayClasses.count(classId) > 0)
		return Kind::Play;
	if (kRadioPlayClasses.count(classId) > 0)
		return Kind::RadioPlay;
	if (kMusicClasses.count(classId) > 0)
		return Kind::MusicComposition;
	if (kGameClasses.count(classId) > 0)
		return Kind::VideoGame;
	return Kind::Unknown;
}


Kind
KindOf(const std::vector<std::string>& classes, const std::function<std::vector<std::string>(const std::string&)>& parents, int depth)
{
	// (the kind that the classes say: "literary work" and "written work" only say a book when no class says more, and a work that is a play and a radio drama is a radio play:
	// the more specific medium wins)
	Kind best = Kind::Unknown;
	int bestRank = -1;
	for (const std::string& each : classes) {
		const Kind kind = KindOfClass(each);
		if (kind == Kind::Unknown)
			continue;
		int rank = 0;
		switch (kind) {
			case Kind::RadioPlay: rank = 5; break;
			case Kind::VideoGame: rank = 5; break;
			case Kind::MusicComposition: rank = 5; break;
			case Kind::Movie: rank = 4; break;
			case Kind::Play: rank = 3; break;
			default: rank = (each == "Q7725634" || each == "Q47461344") ? 1 : 2; break;		// (a book; the generic classes last)
		}
		if (rank > bestRank) {
			best = kind;
			bestRank = rank;
		}
	}
	if (best != Kind::Unknown)
		return best;
	if (depth <= 0 || !parents)
		return Kind::Unknown;
	// (the superclasses of all classes, one level further; a class that was seen is not followed twice)
	std::vector<std::string> next;
	std::set<std::string> seen(classes.begin(), classes.end());
	for (const std::string& each : classes) {
		for (const std::string& parent : parents(each)) {
			if (seen.insert(parent).second)
				next.push_back(parent);
		}
	}
	return next.empty() ? Kind::Unknown : KindOf(next, parents, depth - 1);
}


const char*
EntityTypeOf(Kind kind)
{
	switch (kind) {
		case Kind::Movie:
			return "entity/x-vnd.sen-labs.entity.movie";
		case Kind::Book:
			return "entity/x-vnd.sen-labs.entity.book";
		case Kind::Play:
			return "entity/x-vnd.sen-labs.entity.play";
		case Kind::RadioPlay:
			return "entity/x-vnd.sen-labs.entity.radio-play";
		case Kind::MusicComposition:
			return "entity/x-vnd.sen-labs.entity.music-composition";
		case Kind::VideoGame:
			return "entity/x-vnd.sen-labs.entity.video-game";
		default:
			return "";
	}
}

}	// namespace work
