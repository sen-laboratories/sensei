/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include <Entry.h>
#include <SupportDefs.h>

class BDirectory;
class BMessage;

#include "PaperModel.h"

namespace paperboy {
namespace work {

/**
 * The work of an enriched paper: the Reference (the entity `fabio:Work`) that the PDF is a publication of. The Reference is found by the DOI, the arXiv id or the OpenAlex id (it may
 * be there already: another citing paper made it from its reference list, or the preprint was enriched first); else it is made in the Library of the current context. It gets what the
 * sources say of the work, the file is related to it (Publication, `schema:exampleOfWork`) with the stage of the version where that is known, and the institutions that the paper comes
 * from are related to the Reference instead of the file.
 *
 * @param file the paper (a file that was enriched)
 * @param overwrite replace what the Reference has (else it fills what is missing)
 * @param reference gets the Reference
 * @param created true if the Reference was made now
 * @return B_OK, B_BAD_VALUE if the paper has no title (nothing is made then), another error of the file system
 */
status_t MakeWork(const entry_ref& file, const Paper& paper, bool overwrite, entry_ref* reference, bool* created);

/**
 * The file is a publication of the Reference (the server writes both directions). A relation that is there is the same one. @p stage is a value of the stage of the version
 * ("preprint", "accepted manuscript", "version of record"), "" if it is not known.
 * @return B_OK, B_NOT_INITIALIZED if the SEN server is not running (the next enrichment relates), another error
 */
/** the relation @p type from @p source to @p target, with its properties, made by the server (made again, it is the same one) */
status_t Relate(const entry_ref& source, const entry_ref& target, const char* type, const BMessage& properties);

/** takes away what Paperboy made of the Reference before (its authors, institutions and topics), which it makes again from what it knows now: the relations to the publications stay */
void ForgetRelations(const entry_ref& reference);

status_t RelatePublication(const entry_ref& file, const entry_ref& reference, const std::string& stage);

/**
 * An abstract is a Markdown file beside what it describes, not an attribute of it, linked by the relation Description (kind abstract, with the language of the text); the
 * abstract of another language is a further file. An abstract that @p work (a Reference, or a paper without one) holds as attribute moves into the file. What a file has stays
 * unless @p overwrite; a file of that name that is somebody's own is left alone.
 * @param stored gets the file, if there is an abstract and it was linked
 * @return B_OK (also without any abstract), B_NOT_INITIALIZED if the SEN server is not running (the attribute stays), another error
 */
status_t StoreAbstract(const entry_ref& work, const std::string& abstract, const std::string& language, bool overwrite, entry_ref* stored);

/** The abstract of a paper file: the file of its Reference describes the paper file as well; without a Reference (NULL) it is beside the paper. */
status_t StorePaperAbstract(const entry_ref& file, const entry_ref* reference, const std::string& abstract, const std::string& language, bool overwrite);

/**
 * The abstract that a Reference or a paper file holds as attribute (written by an earlier version) moves into a file of its own, as above; nothing is looked up.
 * @return B_ENTRY_NOT_FOUND if it holds none, or is neither a Reference nor a paper (the description of anything else stays)
 */
status_t MoveAbstract(const entry_ref& file);

/** StoreAbstract() of what a paper says, with a warning in the log if it fails */
void KeepAbstract(const entry_ref& reference, const Paper& paper, bool overwrite);

/** The stage of the version that a paper that was found is, as far as the sources tell: a preprint (arXiv, the type of OpenAlex) is one; else "". */
std::string VersionStageOf(const Paper& paper);

/** The files that are publications of the work of a Reference: those that have its DOI or arXiv id, and those that are related to it (a work without ids). */
std::vector<entry_ref> PublicationsOf(const entry_ref& reference);

/** Opens a publication at the page of the cited work (see OpenCited()). */
status_t OpenAt(const entry_ref& file, int32 citedPage);

/**
 * Opens a cited work at the place that a citation names: the publication of the Reference that is best to read (the version of record or the accepted manuscript before a preprint; among
 * equals the first that is found) in the viewer, at the page of the cited work (`schema:pageStart` of the citation, a printed page number, turned into a page of the file with its page labels).
 * The viewer is told by the navigator for places in documents (DocumentReference), so that Toji and BePDF get the place the way each takes it.
 *
 * @param reference the Reference (the target of the citation)
 * @param citedPage the page of the cited work that the citation names, 0 if it names none (the first page is shown then)
 * @return B_OK, B_ENTRY_NOT_FOUND if no file of the work is known (the caller fetches one, or opens the Reference itself, in Shoji)
 */
status_t OpenCited(const entry_ref& reference, int32 citedPage);

/** The folder of the files that works are published as: Publications in the Library of the current context, made if it is not there. */
status_t PublicationsFolder(BDirectory* folder);

/** The name of such a file: the title of the work, cut to a length that a name can take. */
std::string PublicationName(const std::string& title);

/**
 * The page of a work that is read on the web (an essay, a post) as a publication of it: a bookmark in Publications, named after the title, related to the Reference. The one that
 * is there for the same address stays.
 */
status_t KeepBookmark(const entry_ref& reference, const std::string& address, const std::string& title);

/** The address that a bookmark points to, "" for any other file. */
std::string BookmarkAddress(const entry_ref& file);

/** The best of the publications of a work to read: a file before the bookmark of its page, not a preprint, else the first. @return the index in @p publications, -1 if there are none */
int PreferredPublication(const std::vector<entry_ref>& publications);

}	// namespace work
}	// namespace paperboy
