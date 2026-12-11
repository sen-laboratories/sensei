/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

/**
 * What the plugin Hashi needs to know of a work in Wikidata (plain C++, no Haiku): the ids that a file says it has elsewhere, the address of an item, what an item says of the
 * work, and what kind of work it is. Wikidata is the hub that knows a movie, the novel it is based on and the play behind that by their ids at TMDB, IMDb and OpenLibrary, so the
 * relations between works of different media are found by those ids, never by titles.
 */
namespace work {

/**
 * the kind of a work as SEN has it: a movie, a book (a novel, a short story, a comic: written work), or one of the media of the ontology creative_work (a play, a radio play, a
 * composition, a video game)
 */
enum class Kind { Unknown, Movie, Book, Play, RadioPlay, MusicComposition, VideoGame };

/** what a file says it is elsewhere (its sameAs addresses), as the ids of the sources that Wikidata links */
struct Ids {
	std::string wikidata;			///< Q184843
	std::string tmdbMovie;			///< 78
	std::string imdb;				///< tt0083658
	std::string openLibraryWork;	///< OL893415W

	bool Any() const { return !wikidata.empty() || !tmdbMovie.empty() || !imdb.empty() || !openLibraryWork.empty(); }
};

/** what an item says of a work */
struct Work {
	std::string id;					///< Q184843
	std::string label;
	std::string description;
	std::vector<std::string> classes;		///< instance of (P31)
	std::vector<std::string> basedOn;		///< based on (P144): the works that this one adapts
	std::vector<std::string> derivatives;	///< derivative work (P4969): the works that adapt this one
	std::string openLibraryWork;			///< OpenLibrary work id (P648)
	std::string tmdbMovie;					///< TMDB movie id (P4947)
	std::string imdb;						///< IMDb title id (P345)
	int year = 0;							///< publication date (P577), the earliest

	Ids ToIds() const;
};

/**
 * The ids in the text of an attribute with addresses (`schema:sameAs`: addresses separated by `;` or `,` or blanks): the Wikidata item (`https://www.wikidata.org/entity/Q184843`, also
 * `/wiki/Q184843`), the TMDB movie (`https://www.themoviedb.org/movie/78`), the IMDb title and the OpenLibrary work. The first of each is taken.
 */
Ids IdsOfAddresses(const std::string& text);

/** The address of the item of a work, as Wikidata names things: `https://www.wikidata.org/entity/Q184843`. */
std::string AddressOf(const std::string& id);

/** The addresses that stand for a work in the `schema:sameAs` of an entity made for it (Wikidata, TMDB, IMDb, OpenLibrary: those that are known). */
std::vector<std::string> AddressesOf(const Ids& ids);

/** Whether a text is the id of an item (`Q` and digits). */
bool IsItemId(const std::string& id);

/**
 * The property and the value to look the item of a work up by, the id of the best source first (TMDB, IMDb, OpenLibrary). False if @p ids has nothing to look up by (the Wikidata item is
 * the item: it is not looked up).
 */
bool LookupBy(const Ids& ids, std::string* property, std::string* value);

/** The address of the search of Wikidata for the item that has @p value for @p property (`haswbstatement:P648=OL893415W`): its answer is read by ParseSearch(). */
std::string SearchUrl(const std::string& property, const std::string& value);

/** The ids of the items in the answer of the search (JSON); empty if there is none or the answer is no search result. */
std::vector<std::string> ParseSearch(const std::string& json);

/** The address that returns the item as JSON (`Special:EntityData`). */
std::string EntityUrl(const std::string& id);

/** The address that returns the claims of several items (up to 50) as JSON (`wbgetentities`): what the classes of a work are made of, one level at a time. */
std::string ClassesUrl(const std::vector<std::string>& ids);

/** What the answer of ClassesUrl() says: for each item the items that it is a subclass of (P279). */
bool ParseParents(const std::string& json, std::vector<std::pair<std::string, std::vector<std::string>>>* parents);

/**
 * Reads the item @p id out of the JSON of Special:EntityData. The label is in @p language, else in English, else the first that the item has.
 * @return false if the text is no item of that id
 */
bool ParseEntity(const std::string& json, const std::string& id, const std::string& language, Work* work);

/** The kind that an item class (instance of) stands for by itself: film, novel, play... */
Kind KindOfClass(const std::string& classId);

/**
 * The kind of a work from its classes: the first class that is a kind of its own, else the first of the classes that their superclasses lead to (up to @p depth levels; @p parents
 * answers the P279 of a class, the plugin asks Wikidata for it). Unknown if none is.
 */
Kind KindOf(const std::vector<std::string>& classes, const std::function<std::vector<std::string>(const std::string&)>& parents, int depth = 4);

/** The entity type that stands for a kind (`entity/x-vnd.sen-labs.entity.movie`, `...book`, `...play`); empty for Unknown. */
const char* EntityTypeOf(Kind kind);

}	// namespace work
