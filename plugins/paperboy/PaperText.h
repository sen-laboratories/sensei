/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include <SupportDefs.h>

#include "PaperWeb.h"

/** What can be read from the beginning of a document without asking anybody: the fields of the document and the text of the first pages. */
struct DocumentFacts {
	/** the text of each page that was read (the first pages) */
	std::vector<std::string> pages;
	/** values of the fields of the document that may hold a DOI (Subject, Keywords, doi, ...) */
	std::vector<std::string> metadata;
	/** the Title field of the document; word processors fill it with junk, see paperboy::LooksLikeTitle() */
	std::string infoTitle;
	/** the biggest text of the first page, which is the title of a paper more often than not */
	std::string headline;
	/** the links to the web of the pages that were read, with the words under them */
	std::vector<paperboy::DocumentLink> links;
	int pageCount = 0;
};

/**
 * @brief Reads the fields and the text of the first pages of a PDF or EPUB with MuPDF.
 * @param maxPages how many pages from the start are read
 * @return B_OK, B_NOT_ALLOWED for a document that needs a password, B_BAD_DATA for a document that cannot be read
 */
status_t ReadDocumentFacts(const std::string& path, int maxPages, DocumentFacts* facts);

/**
 * @brief The first page of a document as a PNG (white background), scaled so that its longer side is @p maxSide pixels: the thumbnail of a paper. A document of several pages is
 * shown as a stapled stack: the page is repeated behind itself, each sheet shifted to the left and up (StapleLayers() of them, on a transparent background), so that the picture
 * is not larger than @p maxSide in the end.
 * @return B_OK, B_NOT_ALLOWED for a document that needs a password, B_BAD_DATA for one that cannot be read or has no page
 */
status_t RenderTitlePage(const std::string& path, int maxSide, std::string* png);

/**
 * @brief The page of a document that carries a printed page number: how the pinpoint of a citation (`p. 46`) is turned into a page of the file.
 *
 * The labels of the pages (PDF page labels: `iv`, `46`) are compared with @p label first; a document without labels (an arXiv preprint) is taken as numbered from 1, so that the number is the page.
 * @param label the printed page number as text
 * @return the page, counted from 1; 0 if the document has no such page or cannot be read
 */
int PageOfLabel(const std::string& path, const std::string& label);
