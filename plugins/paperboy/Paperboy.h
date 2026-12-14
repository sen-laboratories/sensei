/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

class BBitmap;

#include <string>
#include <vector>

#include <Entry.h>
#include <Message.h>

#include <sen/SenChoice.h>

#include "PaperApi.h"
#include "PaperCitations.h"
#include "PaperHttp.h"
#include "PaperModel.h"
#include "PaperSettings.h"
#include "PaperText.h"

/**
 * What the plugin does with a paper, in the three features of SENSEI:
 *
 *  - identify: is this a scientific paper? (a DOI in the document says so) sets the semantic type, no network
 *  - enrich:   look the paper up (OpenAlex, Unpaywall) and write the metadata, the open access links and the citations into the attributes
 *  - extract:  the papers that this one cites, as relations (from the attributes if enriched, else asked from OpenAlex)
 */
class Paperboy {
public:
								Paperboy(const paperboy::Settings& settings);

	status_t					Identify(const entry_ref& file, BMessage* reply);
	/**
	 * @param file may be renamed (settings), then it holds the new name
	 * @param overwrite replace title, authors, ... that the file has (Shift in the menu of Tracker), else only fill what is missing
	 */
	status_t					Enrich(entry_ref* file, BMessage* reply, bool overwrite);
	/**
	 * Enriches a Reference (the work, no file of a paper): what it knows of the work is looked up (by its DOI, else by its arXiv id, else by what its citation or title and authors say, at Crossref:
	 * only a work that is the same by title, year and first author), and the data of the work is written into it. Nothing is guessed.
	 */
	status_t					EnrichReference(entry_ref* file, BMessage* reply, bool overwrite, paperboy::Paper* looked = NULL);
	/**
	 * Fetches an open access copy of the work of a Reference (a citation was opened and no file of the work is here): the work is looked up as EnrichReference() does, else by its title, the
	 * PDF of the best open access location that answers with one is saved into `Publications` of the Library of the current context, gets the metadata of the paper and is related to the
	 * Reference. The hosts of the copies are not told the e-mail address of the settings.
	 * A work without a DOI or arXiv id that has no copy is a page on the web: its address is that of the Reference, else the web is searched for it (see _SearchWeb()) and what was found
	 * is kept in the Reference.
	 * @param[out] page the address to open instead of a file (then @p file is not set), else empty
	 * @return B_OK, B_ENTRY_NOT_FOUND if no free copy is known or none could be downloaded (Summary() says which), B_CANCELED if the user chose no page, another error
	 */
	status_t					FetchPublication(entry_ref* reference, entry_ref* file, std::string* page);
	/** @param self contained relations are wanted: a paper has none, the reply stays empty */
	status_t					Extract(const entry_ref& file, bool self, BMessage* reply);

	/**
	 * The relation Citation of the paper (sensei::cmd::kResolve): the reference list and the places in the text that cite its entries, read from the document (no network); OpenAlex's list
	 * of cited works only if the document has no list that can be read. @p reply gets the items, see paperboy::citation::AddItems().
	 * @return B_OK, B_ENTRY_NOT_FOUND if the paper cites nothing that can be found, an error if the document cannot be read
	 */
	status_t					Resolve(const entry_ref& file, const char* relationType, BMessage* reply);
	/** The References of the cited works that the server asks for (sensei::cmd::kMaterialise). */
	status_t					Materialise(const entry_ref& file, const BMessage& request, BMessage* reply);

	/** Whether the paper of a file was never looked up (and may be: not with the setting `local_only`, and not a Reference, which is the work). */
	bool						NeedsEnrichment(const entry_ref& file);

	const paperboy::Settings&	GetSettings() const { return fSettings; }

	/** What the last request found or why it found nothing, in a sentence for people (a notification, a reply detail). */
	const std::string&			Summary() const { return fSummary; }
	/** The headline of the notification for it: "Paper enriched (OpenAlex)" (where it was found), "Title from the document" or "Paper not enriched". */
	const std::string&			SummaryTitle() const { return fSummaryTitle; }

	/**
	 * Writes the thumbnail of a file (--thumbnail): the title page of a document, the first screen of the page of a bookmark; of a Reference those of its publications, and it takes
	 * the one of the best. @param replace replace a thumbnail that is there (else only what is missing is made)
	 * @return B_OK if the file has a thumbnail then
	 */
	status_t					MakeThumbnail(const entry_ref& file, bool replace);

	/** Prints what is read from the beginning of the document (fields, the title-like text, the first page): what a lookup works with. */
	status_t					PrintFacts(const entry_ref& file);
	/** Prints the text of all pages, a form feed between them (the input of the reference parser: for fixtures and for finding out why a list is not read). */
	status_t					PrintText(const entry_ref& file);

private:
	/** a DOI and where it was found, see paperboy::source */
	struct Candidate {
		std::string				doi;
		const char*				source;
	};

	/** The DOIs that a file may have, the most trusted first. A DOI stored by an earlier run is the only one. */
	std::vector<Candidate>		_Candidates(const entry_ref& file, DocumentFacts* facts, bool* factsRead);
	/** @return B_OK, B_ENTRY_NOT_FOUND if OpenAlex does not know the DOI, another error if the service could not be asked */
	status_t					_LookUp(const std::string& doi, paperboy::Paper* paper, bool withAccess);
	/** The paper that OpenAlex has under this id, for one that has no DOI (a preprint of a workshop): the same as _LookUp, without Unpaywall (it knows DOIs only). */
	status_t					_LookUpById(const std::string& openAlexId, paperboy::Paper* paper);
	/**
	 * The paper whose title is the title of the document (its DOI, if it has one: not every paper does; and its id in OpenAlex). Several papers can match (a preprint and the published paper): the best is taken,
	 * or, with the setting `choose`, the user is asked in a window (sen::ChooseCandidate).
	 * @return B_OK, B_ENTRY_NOT_FOUND if no paper matches, B_CANCELED if the user did not choose
	 */
	/** writes what a page says of a work into its Reference; fSummary says what is wrong */
	status_t					_KeepPage(const entry_ref& file, const paperboy::WebPage& page, bool overwrite);
	void						_KeepBookmark(const entry_ref& reference, const std::string& address, const std::string& title);
	/** The thumbnails of the web page of a Reference are made by a process of their own: drawing a page takes seconds, and nobody waits for it. */
	void						_PreviewInBackground(const entry_ref& reference);
	/**
	 * The page of a cited work that has no id: the address of the Reference, else the one that the web search finds. @p paper is set instead of @p address if the search led to the paper itself.
	 */
	status_t					_PageOfCited(const entry_ref& reference, paperboy::Paper* paper, std::string* address, std::string* providers, std::string* problems);
	/** reads the page of a work and checks that it is the one with this title; fSummary says what is wrong */
	status_t					_ReadWebPage(const std::string& address, const std::string& title, paperboy::WebPage* page);
	status_t					_FindByTitle(const DocumentFacts& facts, paperboy::Reference* paper);
	/**
	 * The paper in the other sources, when OpenAlex does not know it: at arXiv by an identifier that the document names; then by the title at Semantic Scholar,
	 * DBLP and arXiv (the settings say which are asked; a source that does not answer is skipped).
	 * @param how source::kArxiv if the document named the identifier, else source::kTitle
	 * @return B_OK, B_ENTRY_NOT_FOUND if none knows it, B_CANCELED if the user did not choose
	 */
	status_t					_FindElsewhere(const DocumentFacts& facts, bool factsRead, const std::vector<std::string>& arxivIds, paperboy::Paper* found,
									const char** how);
	/** The work of a Reference that has no id, by its title (OpenAlex, then the other sources); a work of another year (more than one off) is not it. What is found is written into the Reference. */
	status_t					_FindWorkByTitle(const entry_ref& reference, paperboy::Paper* paper);
	/** The user says which of several papers is the one (a window), -1 if none was chosen. */
	int32						_AskWhich(const std::vector<sen::Candidate>& candidates, const char* title = "Choose a paper",
									const char* prompt = "Several papers have this title. Which one is it?");
	/** the picture of the plugin for the stripe of a dialog (the caller takes it), NULL if there is none */
	BBitmap*					_Logo();
	/**
	 * A web search for a work that has no address, at the providers that have a key (PaperSearch.h). A hit with the cited title that is a DOI or on arXiv gives the paper; else the pages with the
	 * title are read. One page that names the first author is taken; with several (or one that does not) the user is asked, without the setting `choose` the best that names the author is taken.
	 * @param[out] paper the work, if a hit was its identifier (then `paper->title` is not empty)
	 * @param[out] page else the page, with `providers` who found it
	 * @param[out] problems what a provider did not do, as sentences for the user
	 * @return B_OK, B_ENTRY_NOT_FOUND, B_CANCELED if the user did not choose
	 */
	status_t					_SearchWeb(const std::string& title, const std::vector<std::string>& families, int year, paperboy::Paper* paper, paperboy::WebPage* page,
									std::string* providers, std::string* problems);
	/** The works that the paper of a file cites, as OpenAlex has them (what the file stored, else asked), for a document whose reference list cannot be read. */
	std::vector<paperboy::CitedWork> _CitedWorksFromOpenAlex(const entry_ref& file);
	/** the reference list that the page of the work gives (`citation_reference`): for a work that has no file here and whose citations OpenAlex does not know */
	std::vector<paperboy::CitedWork> _CitedWorksFromPage(const entry_ref& file);
	/** Puts the intents and the influence of Semantic Scholar into the works that the paper of @p file cites (setting `intents`); nothing if the paper has no DOI or arXiv id that is known, or the
	 *  service does not answer. @return how many works got something */
	size_t						_AddCitationFacts(const entry_ref& file, const DocumentFacts& facts, std::vector<paperboy::CitedWork>* works);
	/** Marks the cited works that OpenAlex says were retracted (setting `check_updates`; asked by DOI, also for those of the reference list). @return how many */
	size_t						_MarkRetracted(std::vector<paperboy::CitedWork>* works);
	/** The works that a paper cites, with DOI and title where OpenAlex has them. */
	void						_FetchReferences(const paperboy::Paper& paper, std::vector<paperboy::Reference>* references);
	/** The title page of the document as the thumbnail of the file (setting `thumbnail`); one that is there stays unless @p replace. @return true if it was written */
	bool						_WriteThumbnail(const entry_ref& file, bool replace);
	/** the number of pages of a PDF, as schema:numberOfPages (what is there stays unless @p replace) */
	void						_WritePageCount(const entry_ref& file, bool replace);
	/** The thumbnail of a paper is the one of its Reference, if that has none or @p replace. */
	void						_ShareThumbnail(const entry_ref& from, const entry_ref& to, bool replace = false);
	/** @return true if the file was renamed after the pattern of the settings */
	bool						_Rename(entry_ref* file, const paperboy::Paper& paper);
	/** A title that the document gives: its Title field if that looks like a title, else its biggest text on the first page. */
	std::string					_DocumentTitle(const DocumentFacts& facts) const;

	paperboy::Settings			fSettings;
	paperboy::OpenAlexAccess	fAccess;
	HttpClient					fHttp;
	std::string					fSummary;
	std::string					fSummaryTitle;
};
