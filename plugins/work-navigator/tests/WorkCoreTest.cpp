/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
// The Wikidata core of Hashi (no Haiku needed). The items are shaped like the answer of Special:EntityData (the statements of the properties that the plugin reads).
#include <stdio.h>

#include <map>
#include <string>
#include <vector>

#include "../core/WikidataWork.h"

static int sFailed = 0;
static int sChecks = 0;

#define CHECK(condition) do { sChecks++; if (!(condition)) { sFailed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static const char* kBladeRunner = R"({"entities":{"Q184843":{"id":"Q184843","type":"item",
 "labels":{"en":{"language":"en","value":"Blade Runner"},"de":{"language":"de","value":"Blade Runner"}},
 "descriptions":{"en":{"language":"en","value":"1982 film directed by Ridley Scott"}},
 "claims":{
  "P31":[{"mainsnak":{"snaktype":"value","property":"P31","datavalue":{"value":{"entity-type":"item","id":"Q11424"},"type":"wikibase-entityid"}},"type":"statement","rank":"normal"}],
  "P144":[{"mainsnak":{"snaktype":"value","property":"P144","datavalue":{"value":{"entity-type":"item","id":"Q605249"},"type":"wikibase-entityid"}},"type":"statement","rank":"normal"},
          {"mainsnak":{"snaktype":"value","property":"P144","datavalue":{"value":{"entity-type":"item","id":"Q999"},"type":"wikibase-entityid"}},"type":"statement","rank":"deprecated"},
          {"mainsnak":{"snaktype":"somevalue","property":"P144"},"type":"statement","rank":"normal"}],
  "P4947":[{"mainsnak":{"snaktype":"value","property":"P4947","datavalue":{"value":"78","type":"string"}},"type":"statement","rank":"normal"}],
  "P345":[{"mainsnak":{"snaktype":"value","property":"P345","datavalue":{"value":"tt0083658","type":"string"}},"type":"statement","rank":"normal"}],
  "P577":[{"mainsnak":{"snaktype":"value","property":"P577","datavalue":{"value":{"time":"+1982-06-25T00:00:00Z","precision":11},"type":"time"}},"type":"statement","rank":"normal"},
          {"mainsnak":{"snaktype":"value","property":"P577","datavalue":{"value":{"time":"+1992-09-11T00:00:00Z","precision":11},"type":"time"}},"type":"statement","rank":"normal"}]
 }}}})";

static const char* kAndroids = R"({"entities":{"Q605249":{"id":"Q605249","type":"item",
 "labels":{"en":{"language":"en","value":"Do Androids Dream of Electric Sheep?"}},
 "claims":{
  "P31":[{"mainsnak":{"snaktype":"value","property":"P31","datavalue":{"value":{"entity-type":"item","id":"Q7725634"},"type":"wikibase-entityid"}},"type":"statement","rank":"normal"}],
  "P648":[{"mainsnak":{"snaktype":"value","property":"P648","datavalue":{"value":"OL2172372W","type":"string"}},"type":"statement","rank":"normal"}],
  "P4969":[{"mainsnak":{"snaktype":"value","property":"P4969","datavalue":{"value":{"entity-type":"item","id":"Q184843"},"type":"wikibase-entityid"}},"type":"statement","rank":"normal"},
           {"mainsnak":{"snaktype":"value","property":"P4969","datavalue":{"value":{"entity-type":"item","id":"Q881018"},"type":"wikibase-entityid"}},"type":"statement","rank":"normal"}]
 }}}})";

int
main()
{
	using namespace work;

	// the ids of the addresses of a movie, as Akari writes them
	Ids ids = IdsOfAddresses("https://www.wikidata.org/entity/Q184843;https://www.themoviedb.org/movie/78;https://www.imdb.com/title/tt0083658/;https://letterboxd.com/tmdb/78");
	CHECK(ids.wikidata == "Q184843" && ids.tmdbMovie == "78" && ids.imdb == "tt0083658" && ids.openLibraryWork.empty());
	// of a book, as BERT writes them; the separator is not fixed
	ids = IdsOfAddresses("\"https://openlibrary.org/works/OL893415W\", https://www.wikidata.org/wiki/Q190192");
	CHECK(ids.openLibraryWork == "OL893415W" && ids.wikidata == "Q190192" && ids.tmdbMovie.empty());
	// (what is no address of those, or no id, says nothing)
	ids = IdsOfAddresses("https://www.themoviedb.org/movie/78-blade-runner https://www.imdb.com/title/notanid https://www.wikidata.org/entity/Property:P31 https://openlibrary.org/works/OL1A");
	CHECK(ids.tmdbMovie == "78" && ids.imdb.empty() && ids.wikidata.empty() && ids.openLibraryWork.empty() && ids.Any());
	CHECK(!IdsOfAddresses("").Any() && !IdsOfAddresses("https://example.org/Q5").Any());
	const std::vector<std::string> back = AddressesOf(IdsOfAddresses("https://www.wikidata.org/entity/Q184843 https://www.themoviedb.org/movie/78"));
	CHECK(back.size() == 2 && back[0] == "https://www.wikidata.org/entity/Q184843" && back[1] == "https://www.themoviedb.org/movie/78");

	// how an item is looked up when the file does not say its Wikidata id
	std::string property, value;
	CHECK(LookupBy(IdsOfAddresses("https://www.imdb.com/title/tt0083658/ https://www.themoviedb.org/movie/78"), &property, &value) && property == "P4947" && value == "78");
	CHECK(LookupBy(IdsOfAddresses("https://openlibrary.org/works/OL2172372W"), &property, &value) && property == "P648" && value == "OL2172372W");
	CHECK(!LookupBy(IdsOfAddresses("https://www.wikidata.org/entity/Q184843"), &property, &value));
	CHECK(SearchUrl("P648", "OL2172372W") == "https://www.wikidata.org/w/api.php?action=query&list=search&format=json&srlimit=5&srsearch=haswbstatement%3AP648%3DOL2172372W");
	const std::vector<std::string> hits = ParseSearch(R"({"query":{"search":[{"ns":0,"title":"Q605249"},{"ns":0,"title":"Property:P1"}]}})");
	CHECK(hits.size() == 1 && hits[0] == "Q605249");
	CHECK(ParseSearch("not json").empty() && ParseSearch("{}").empty());
	CHECK(EntityUrl("Q184843") == "https://www.wikidata.org/wiki/Special:EntityData/Q184843.json");

	// a movie
	Work movie;
	CHECK(ParseEntity(kBladeRunner, "Q184843", "de", &movie));
	CHECK(movie.id == "Q184843" && movie.label == "Blade Runner" && movie.description == "1982 film directed by Ridley Scott");
	CHECK(movie.classes.size() == 1 && movie.classes[0] == "Q11424");
	// (the deprecated statement and the unknown value are not works that it is based on)
	CHECK(movie.basedOn.size() == 1 && movie.basedOn[0] == "Q605249" && movie.derivatives.empty());
	CHECK(movie.tmdbMovie == "78" && movie.imdb == "tt0083658" && movie.openLibraryWork.empty() && movie.year == 1982);
	CHECK(movie.ToIds().wikidata == "Q184843" && movie.ToIds().tmdbMovie == "78");
	// a novel
	Work novel;
	CHECK(ParseEntity(kAndroids, "Q605249", "de", &novel));
	CHECK(novel.label == "Do Androids Dream of Electric Sheep?" && novel.description.empty() && novel.openLibraryWork == "OL2172372W");
	CHECK(novel.basedOn.empty() && novel.derivatives.size() == 2 && novel.derivatives[1] == "Q881018" && novel.year == 0);
	// not the item that was asked for, not an item
	Work other;
	CHECK(!ParseEntity(kBladeRunner, "Q605249", "en", &other) && !ParseEntity("nonsense", "Q1", "en", &other) && !ParseEntity("[]", "Q1", "en", &other));

	// the kind of a work: by its class, else by the superclasses
	CHECK(KindOf(movie.classes, nullptr) == Kind::Movie && KindOf(novel.classes, nullptr) == Kind::Book);
	CHECK(KindOf({"Q5"}, nullptr) == Kind::Unknown && KindOf({}, nullptr) == Kind::Unknown);
	// (a play, a radio drama, a composition, an opera and a game are kinds of their own: they are no books)
	CHECK(KindOf({"Q25379"}, nullptr) == Kind::Play && KindOf({"Q2635894"}, nullptr) == Kind::RadioPlay && KindOf({"Q1344"}, nullptr) == Kind::MusicComposition
		&& KindOf({"Q207628"}, nullptr) == Kind::MusicComposition && KindOf({"Q7889"}, nullptr) == Kind::VideoGame && KindOf({"Q8261"}, nullptr) == Kind::Book);
	CHECK(KindOf({"Q7725634", "Q25379"}, nullptr) == Kind::Play && KindOf({"Q7725634"}, nullptr) == Kind::Book);		// (a play is also a literary work)
	CHECK(KindOf({"Q7725634", "Q25379", "Q2635894"}, nullptr) == Kind::RadioPlay);		// (a radio drama that is also a play: the radio play)
	CHECK(KindOf({"Q105543609"}, nullptr) == Kind::MusicComposition && KindOf({"Q8261", "Q25379"}, nullptr) == Kind::Play);
	const std::map<std::string, std::vector<std::string>> supers = {{"Q1", {"Q2", "Q3"}}, {"Q3", {"Q4"}}, {"Q4", {"Q25379"}}, {"Q9", {"Q9"}}};
	int asked = 0;
	const auto parents = [&](const std::string& id) {
		asked++;
		const auto found = supers.find(id);
		return found == supers.end() ? std::vector<std::string>() : found->second;
	};
	CHECK(KindOf({"Q1"}, parents) == Kind::Play);			// (play, three levels up)
	CHECK(KindOf({"Q1"}, parents, 2) == Kind::Unknown);		// (too far)
	CHECK(KindOf({"Q9"}, parents) == Kind::Unknown && asked < 20);	// (a class that is its own superclass ends)
	CHECK(std::string(EntityTypeOf(Kind::Movie)) == "entity/x-vnd.sen-labs.entity.movie" && std::string(EntityTypeOf(Kind::Book)) == "entity/x-vnd.sen-labs.entity.book" && *EntityTypeOf(Kind::Unknown) == '\0');
	CHECK(std::string(EntityTypeOf(Kind::Play)) == "entity/x-vnd.sen-labs.entity.play" && std::string(EntityTypeOf(Kind::VideoGame)) == "entity/x-vnd.sen-labs.entity.video-game");

	// the superclasses of classes, as wbgetentities answers
	CHECK(ClassesUrl({"Q1", "Q3", "bad"}) == "https://www.wikidata.org/w/api.php?action=wbgetentities&format=json&props=claims&ids=Q1%7CQ3");
	std::vector<std::pair<std::string, std::vector<std::string>>> answered;
	CHECK(ParseParents(R"({"entities":{"Q1":{"id":"Q1","claims":{"P279":[{"mainsnak":{"snaktype":"value","datavalue":{"value":{"id":"Q2"}}},"rank":"normal"}]}},"Q3":{"id":"Q3","claims":{}},"-1":{"missing":""}}})", &answered));
	CHECK(answered.size() == 2 && answered[0].first == "Q1" && answered[0].second.size() == 1 && answered[0].second[0] == "Q2" && answered[1].second.empty());
	CHECK(!ParseParents("nonsense", &answered));

	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed == 0 ? 0 : 1;
}
