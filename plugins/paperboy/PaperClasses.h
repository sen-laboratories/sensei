/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Entry.h>
#include <SupportDefs.h>

#include <string>
#include <vector>

#include "PaperModel.h"

/**
 * @brief The topics and labels of a paper, as classification entities, and the Association relation of the paper to each.
 *
 * The topics of the classification that the paper has (OpenAlex topics, arXiv categories) become Topic entities, the keywords become Label entities. They are classification entities of
 * the **current** context (a context is a namespace: the same topic can mean something else in another one, and the default context stays free of them). One that exists in it is found again (the name is compared as letters, `Deep Learning` is
 * `deep learning`) and not made twice; nothing is written into it. The paper is associated with each: the file and, if there is one, the Reference of the work (as for the authors, a
 * publication of the work is classified as the work is).
 */
class ClassificationMaker {
public:
	ClassificationMaker();

	/**
	 * Makes the topics and labels of a paper. A term that cannot be made or related is skipped, with a message: it does not undo the others or the paper.
	 * @param file the enriched paper
	 * @param paper what the sources say; its topics and keywords are the terms
	 * @param work the Reference of the paper, if it has one
	 * @param maxTerms the most topics and the most labels that are made
	 * @return the number of associations that exist now (a term of the file and of the work counts twice)
	 */
	int32	Make(const entry_ref& file, const paperboy::Paper& paper, const entry_ref* work, int32 maxTerms);

	int32	TopicsMade() const { return fTopicsMade; }
	int32	LabelsMade() const { return fLabelsMade; }

private:
	struct Known {
		std::string type;
		std::vector<entry_ref> entities;
		bool loaded = false;
	};

	/** the entity of a type with the name (as letters), made if there is none */
	status_t	_FindOrCreate(const char* type, const std::string& name, entry_ref* found, bool* created);
	status_t	_Associate(const entry_ref& source, const entry_ref& classification);

	std::string	fContext;		///< the current context, where the entities are found and made
	Known		fTopics;
	Known		fLabels;
	int32		fTopicsMade = 0;
	int32		fLabelsMade = 0;
};
