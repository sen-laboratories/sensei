/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include <Entry.h>
#include <Message.h>

#include "core/WikidataWork.h"

/**
 * The relation Adaptation as the SEN server takes it: the answer to sensei::cmd::kResolve (the works that a work is based on) and the entities of the items that the server asks for
 * with sensei::cmd::kMaterialise.
 *
 * The work is found in Wikidata by an id that its file has (the Wikidata item, the TMDB movie, the IMDb title, the OpenLibrary work: `schema:sameAs`), never by its title. What it is
 * based on (P144) is a target at once if the file of that work is on this computer (found by the same ids), else a pending item that becomes a Book or a Movie when it is opened.
 */
namespace hashi {

class Resolver {
public:
							Resolver(bool debug = false);

	/**
	 * @brief The items of the relation of @p file: one for each work that it is based on and that is a movie or a written work (the others are left out: a person or an event that a
	 * film is based on has no entity of this relation). A work of another kind than a movie, a book or a Reference has none.
	 * @return B_OK, also if there is nothing to find; an error of the network if Wikidata could not be asked
	 */
	status_t				Resolve(const entry_ref& file, const char* relationType, BMessage* reply);

	/**
	 * @brief Makes the entities of the items of @p request (sensei::key::kItems): a Book or a Movie with the title and the addresses of the work, in the Library folder that the server gives
	 * (sensei::key::kLibraries), else next to @p file. A work that has a file by now is found, not made again. @p reply gets sensei::key::kTargets: the entity and the key of each item.
	 */
	status_t				Materialise(const entry_ref& file, const BMessage& request, BMessage* reply);

private:
	struct Candidate {
		entry_ref			ref;
		work::Ids			ids;
	};

	status_t				_Get(const std::string& url, std::string* body);
	bool					_GetWork(const std::string& id, work::Work* work);
	bool					_FindItem(const work::Ids& ids, std::string* id);
	work::Kind				_KindOf(const work::Work& work);
	std::vector<std::string> _ParentsOf(const std::string& classId);
	bool					_FindLocal(work::Kind kind, const work::Work& work, entry_ref* found);
	const std::vector<Candidate>& _Candidates(work::Kind kind);

	bool					fDebug;
	std::string				fLanguage;
	std::map<std::string, work::Work> fWorks;
	std::map<std::string, std::vector<std::string>> fParents;
	std::map<int, std::vector<Candidate>> fCandidates;		// (by kind: the files of an entity type that say what they are elsewhere)
	std::map<int, bool> fCandidatesRead;
};

}	// namespace hashi
