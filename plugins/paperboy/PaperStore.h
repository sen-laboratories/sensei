/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include <Entry.h>
#include <Message.h>
#include <Node.h>

#include "PaperModel.h"
#include "PaperWeb.h"

/**
 * The attributes of the file: reading what is there and writing what was found. Everything about BFS is here, so that the
 * service (Paperboy) says what it found and not how it is stored.
 */
namespace paperboy {
namespace store {

/** @brief The DOI that an earlier run stored as dc:identifier, "" if there is none or it is no DOI. */
std::string StoredDoi(BNode& node);

/** @brief The references that an earlier run stored in the state; @return false if the state has none. */
bool StoredReferences(BNode& node, std::vector<Reference>* references);

/** @brief Sets META:TYPE to the semantic type, after making sure that the file has its Haiku type (BEOS:TYPE): without it Haiku takes the file for an entry of the MIME database. */
status_t SetSemanticType(const entry_ref& file);

/**
 * @brief Writes what is known about the paper into the attributes.
 *
 * The data of the access (open access status, links, number of citations) is replaced on every run. The bibliographic data (title,
 * authors, ...) fills what is missing, unless @p overwrite is set: what a person or another program has put there stays.
 * @param overwrite replace bibliographic attributes that already have a value
 * @param references the cited works to keep in the state, so that the extraction needs no network
 */
status_t WritePaper(BNode& node, const Paper& paper, const char* doiSource, bool unpaywall, bool overwrite,
	const std::vector<Reference>& references);

/** @brief Writes the state of a run that found nothing (so people can see that the file was tried). */
status_t WriteNotFound(BNode& node, const char* status);

/**
 * @brief Writes the title that the document itself gives, for a paper that no service knows. The title fills what is missing (unless
 * @p overwrite), and the state says that it comes from the document and not from OpenAlex.
 */
status_t WriteDocumentTitle(BNode& node, const std::string& title, bool overwrite);

/**
 * @brief The file on this computer that has a DOI as its dc:identifier, searched on the volume of @p near first, then on all.
 * Needs the index on dc:identifier, which this makes for the volume of the file that is enriched (see EnsureIndex()).
 */
bool FindLocalFile(const std::string& doi, const entry_ref& near, entry_ref* found);

/**
 * @brief The file on this computer that is the work that a paper cites: found by its DOI (dc:identifier), else its arXiv id (SEN:arxivId), on the volume of @p near first, then on all.
 * A Reference (an entity) is taken before a file of a paper. Not the paper itself, not what is in the Trash.
 */
bool FindLocalWork(const std::string& doi, const std::string& arxivId, const entry_ref& near, entry_ref* found);

/**
 * @brief The file on this computer that is a cited work that has no id in the list: found by its title (the same words, any case), when the year is the same or one off (a preprint and its
 * paper) and the first author's family name is one of the authors of the file (if the file has any). A Reference is taken before a file; two different works that fit equally are no answer
 * (nothing is guessed). Not the paper itself, not what is in the Trash.
 * @param firstFamily the family name of the first author of the entry, "" if it has none
 * @param year the year of the entry, 0 if it has none
 */
bool FindLocalWorkByTitle(const std::string& title, const std::string& firstFamily, int year, const entry_ref& near, entry_ref* found);

/**
 * @brief The Reference (the entity of the work) that has the DOI, the arXiv id or the OpenAlex id, searched in this order, on the volume of @p near first, then on all. Not what is in the Trash.
 */
bool FindReference(const std::string& doi, const std::string& arxivId, const std::string& openAlexId, const entry_ref& near, entry_ref* found);

/**
 * @brief The files that publish a work: the files (a PDF, an EPUB) that have the DOI or the arXiv id as their identifier and are no Reference. The first is the one that was enriched with
 * the most trusted id (the DOI before the arXiv id).
 */
std::vector<entry_ref> FindPublications(const std::string& doi, const std::string& arxivId, const entry_ref& reference);

/** @brief Whether the file is a Reference (an entity of the work). */
bool IsReference(const entry_ref& file);

/**
 * @brief Writes what is known about the work into a Reference: the bibliographic data (as WritePaper(): what is there stays unless @p overwrite), the ids (DOI, arXiv id, OpenAlex id), the
 * access data and the number of citations. No state: the Reference is not enriched, it is the result. Not the abstract: see work::StoreAbstract.
 */
status_t WriteReference(BNode& node, const Paper& paper, bool overwrite);

/** @brief The fields that a cited work gets as an entity of the type Reference (what the reference list of the citing paper says of it). */
struct WorkFields {
	std::string title;
	std::vector<std::string> authors;			///< family names
	int year = 0;
	std::string doi;
	std::string arxivId;
	std::string citation;						///< the entry as it stands in the list
	std::string url;							///< where the entry says that it is on the web
	std::string venue;							///< the journal or the proceedings
};

/** @brief Writes what the page of a work on the web says into the attributes of its Reference: fills what is missing; the address is the one that the page calls its own. */
status_t WriteWebPage(BNode& node, const WebPage& page, bool overwrite);

/** @brief Writes the fields into the attributes of a Reference that was just made (what is empty is not written; what is there is kept). */
status_t WriteWork(BNode& node, const WorkFields& fields);

/** @brief Makes the BFS index of dc:identifier on the volume of a file, which queries for local papers need. Harmless if it exists. */
void EnsureIndex(const entry_ref& file);

}	// namespace store
}	// namespace paperboy
