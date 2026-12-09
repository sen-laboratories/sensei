/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperNomenclature.h"
#include "PaperWeb.h"

/**
 * @file PaperReferences.h
 * @brief The references of a paper from the text of its PDF: the entries of the reference list, and the places in the text that cite them, with the pinpoints
 * (page, page range, section) that a citation gives into the cited work.
 *
 * The input is the text of each page (what MuPDF extracts); nothing here touches a file or the network, so it is tested on any system. Local first: this is what Paperboy
 * reads before it asks OpenAlex for anything. A citation that cannot be matched to exactly one entry is left out: nothing is guessed.
 */
namespace paperboy {

/** @brief Where a citation points into the cited work. Pages are those of the cited work (its own numbering), not of a PDF of it. */
struct Pinpoint {
	int pageStart = 0;							///< 0: no page
	int pageEnd = 0;							///< 0: no end (`p. 46`); `p. 46f` is 47, `pp. 45-67` is 67
	bool openEnded = false;						///< `p. 46ff`: it goes on for an unknown number of pages (pageEnd is 0)
	std::string section;						///< "Section 3.2", "Chapter 2", "Figure 3", "§3"; as the text says it, in English words

	bool IsEmpty() const { return pageStart == 0 && section.empty(); }
};

/** @brief One entry of the reference list. */
struct ReferenceEntry {
	int number = 0;								///< its number in a numbered list ([12] or 12.), else 0
	std::string label;							///< its label in a list of labels ([ADG+16], the alpha style), without the brackets, else ""
	std::string raw;							///< the entry as one line: the text that Crossref `query.bibliographic` takes
	std::string doi;							///< bare, lower case
	std::string arxivId;						///< without the version
	std::string url;							///< the web address that it prints or links to, other than one of its DOI or arXiv id
	std::vector<std::string> authors;			///< the family names, in the order of the entry ("van der Maaten")
	bool etAl = false;							///< the entry says "et al." (there are more authors than the ones that it names)
	int year = 0;								///< 0 if the entry gives none
	std::string yearSuffix;						///< "a" for 2010a
	std::string title;							///< "" if it could not be told
	BackReference backReference = BackReference::kNone;	///< "ibid.", "op. cit.": ParseReferenceList() fills the entry from the one that it points to

	/** "Vaswani et al. 2017", "Smith and Jones 2010a", "Garfield 2003": for the menus, before there is more than that */
	std::string Label() const;
};

/** @brief One place in the text that cites an entry. Several places that cite one entry are several of these (each its own set of properties of the relation). */
struct TextCitation {
	int entry = -1;								///< index in ParsedReferences::entries; always a match, a citation that is not one is not listed
	int page = 0;								///< the page of the citing document (1-based) that the place is on
	std::string marker;							///< as written: "[12]", "Vaswani et al., 2017"
	Pinpoint pinpoint;							///< what the place says of where in the cited work
};

struct ParsedReferences {
	std::vector<ReferenceEntry> entries;
	std::vector<TextCitation> citations;
	bool numbered = false;						///< the list is numbered ([1], 1.): the citations are numbers
	int listPage = 0;							///< the page (1-based) where the list starts, 0 if there is none
};

/**
 * @brief Gives the entries what the links of the document over them say: an address (which is exact, where a printed one may be broken by the end of a line), a DOI or an arXiv
 * id that the text does not print. A link is of the entry that holds the words under it, if just one does; links before the list are none of its.
 */
void AttachLinks(ParsedReferences& parsed, const std::vector<DocumentLink>& links);

/**
 * @brief Reads the references of a document from the text of its pages: finds the list (a heading "References", "Bibliography", "Literatur"... near the end), splits and parses
 * its entries (numbered: IEEE, Vancouver; author-year: APA, Harvard, Chicago, ACM), and finds the citations in the text before it, matched to the entries by number, or by the family
 * name of the first author and the year.
 */
ParsedReferences ParseReferences(const std::vector<std::string>& pages);

/** @brief The entries of a reference list (the text after its heading); @p numbered says whether it was a numbered list. */
std::vector<ReferenceEntry> ParseReferenceList(const std::string& listText, bool* numbered = nullptr);

/** @brief One entry as one line of text. */
ReferenceEntry ParseReferenceEntry(const std::string& text);

/**
 * @brief One `citation_reference` tag of a web page: either the entry as a reference list prints it, or the fields of it (`citation_title=...; citation_author=...;
 * citation_doi=...`, as the pages of some publishers give them).
 */
ReferenceEntry ParseReferenceTag(const std::string& content);

/**
 * @brief The coordinates that a citation gives: `p. 46`, `p46ff` (open ended), `p. 46f` (46 and the page that follows), `pp. 45-67`, `S. 12`, `§3`, `Sec. 3.2`, `Chapter 2`, `Fig. 3`.
 * Page and section can both be there (`p. 46, Section 3`). A bare number counts as a page only with @p bareIsPage (after a year: `Smith 2010: 46`).
 */
Pinpoint ParsePinpoint(const std::string& text, bool bareIsPage = false);

/** @brief For comparing names: lower case ASCII (`Łukasz` is `lukasz`, `Müller` is `muller`), punctuation gone, blanks squeezed. Letters of other scripts stay as they are. */
std::string FoldName(const std::string& utf8);

}	// namespace paperboy
