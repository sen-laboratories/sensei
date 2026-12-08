/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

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
	status_t					EnrichReference(const entry_ref& file, BMessage* reply, bool overwrite, paperboy::Paper* looked = NULL);
	/**
	 * Fetches an open access copy of the work of a Reference (a citation was opened and no file of the work is here): the work is looked up as EnrichReference() does, else by its title, the
	 * PDF of the best open access location that answers with one is saved into `Publications` of the Library of the current context, gets the metadata of the paper and is related to the
	 * Reference. The hosts of the copies are not told the e-mail address of the settings.
	 * @return B_OK, B_ENTRY_NOT_FOUND if no free copy is known or none could be downloaded (Summary() says which), another error
	 */
	status_t					FetchPublication(const entry_ref& reference, entry_ref* file);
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

	/** Writes the title page as the thumbnail of the file, replacing one that is there (--thumbnail). @return B_OK, or why not */
	status_t					MakeThumbnail(const entry_ref& file);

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
	int32						_AskWhich(const std::vector<sen::Candidate>& candidates);
	/** The works that the paper of a file cites, as OpenAlex has them (what the file stored, else asked), for a document whose reference list cannot be read. */
	std::vector<paperboy::CitedWork> _CitedWorksFromOpenAlex(const entry_ref& file);
	/** Puts the intents and the influence of Semantic Scholar into the works that the paper of @p file cites (setting `intents`); nothing if the paper has no DOI or arXiv id that is known, or the
	 *  service does not answer. @return how many works got something */
	size_t						_AddCitationFacts(const entry_ref& file, const DocumentFacts& facts, std::vector<paperboy::CitedWork>* works);
	/** The works that a paper cites, with DOI and title where OpenAlex has them. */
	void						_FetchReferences(const paperboy::Paper& paper, std::vector<paperboy::Reference>* references);
	/** The title page of the document as the thumbnail of the file (setting `thumbnail`); one that is there stays unless @p replace. @return true if it was written */
	bool						_WriteThumbnail(const entry_ref& file, bool replace);
	/** The thumbnail of a paper is the one of its Reference, if that has none. */
	void						_ShareThumbnail(const entry_ref& from, const entry_ref& to);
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
