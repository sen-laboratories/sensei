/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Entry.h>
#include <SupportDefs.h>

#include <string>
#include <vector>

namespace sensei {

/**
 * @brief The topics and labels of a file (a paper, a book, a movie), as classification entities, and the Association relation of the file to each.
 *
 * A **Topic** is a term of a controlled list (the topics of OpenAlex, arXiv categories, the genres of TMDB, the subjects of a library catalogue), a **Label** is a free keyword. Both are classification
 * entities of the **current** context (a context is a namespace: the same topic can mean something else in another one, and the default context stays free of them). One that exists in it is found again
 * (the name is compared as letters, `Deep Learning` is `deep learning`) and not made twice, so a paper, a book and a movie about the same topic share its entity; nothing is written into the entity.
 * The file is associated with each term and, if the caller has one, a second file too (the Reference of a paper: a publication of a work is classified as the work is).
 *
 * Used by Paperboy, the book enricher (BERT) and the movie enricher (Akari). The caller cleans and limits the terms (what a term is depends on the source); this makes the entities.
 */
class ClassificationMaker {
public:
	ClassificationMaker();

	/**
	 * Makes the entities of the terms and relates them. A term that cannot be made or related is skipped, with a message: it does not undo the others or the file.
	 * @param file the enriched file
	 * @param topics the names of the topics
	 * @param labels the names of the labels
	 * @param second a second file that is associated with the same terms (the Reference of a paper), or NULL
	 * @return the number of associations that exist now (a term of the file and of the second one counts twice); 0 without the SEN server
	 */
	int32	Make(const entry_ref& file, const std::vector<std::string>& topics, const std::vector<std::string>& labels, const entry_ref* second = NULL);

	int32	TopicsMade() const { return fTopicsMade; }
	int32	LabelsMade() const { return fLabelsMade; }

private:
	struct Known {
		std::string type;
		std::vector<entry_ref> entities;
		bool loaded = false;
	};

	void		_MakeAll(Known* known, const std::vector<std::string>& terms, int32* made, const entry_ref& file, const entry_ref* second, int32* associated);
	/** the entity of a type with the name (as letters), made if there is none */
	status_t	_FindOrCreate(Known* known, const std::string& name, entry_ref* found, bool* created);
	status_t	_Associate(const entry_ref& source, const entry_ref& classification);

	std::string	fContext;		///< the current context, where the entities are found and made
	Known		fTopics;
	Known		fLabels;
	int32		fTopicsMade = 0;
	int32		fLabelsMade = 0;
};

/**
 * @brief The name of the file of a term: no blanks at the ends or in a row, no slash (a file name cannot hold a path), at most 120 bytes (not in the middle of a character). Empty if nothing is left.
 */
std::string ClassificationFileName(const std::string& term);

}	// namespace sensei
