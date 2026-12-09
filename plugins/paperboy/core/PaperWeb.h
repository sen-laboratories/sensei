/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperModel.h"

/**
 * @file PaperWeb.h
 * @brief Works that are on the web (essays, posts of a lab, reports): their addresses, and what a page says of itself.
 *
 * Nothing here touches a file or the network, so it is tested on any system. Only what a page declares in its head (JSON-LD, the meta tags of Highwire, Dublin Core and
 * OpenGraph) is read; its prose is not.
 */
namespace paperboy {

/** @brief A link of a document: where it points, and the words under it. */
struct DocumentLink {
	int page = 0;				///< 1-based
	std::string uri;
	std::string text;
};

/** @brief What a web page declares about itself; what it does not say is empty. */
struct WebPage {
	std::string title;
	std::string description;
	std::string publisher;		///< who publishes it, else the name of the site
	std::string url;			///< the address that the page calls its own, on the same host as the one that was asked; else the one that was asked
	std::string date;			///< YYYY-MM-DD, YYYY-MM or YYYY
	std::string language;		///< "en"
	std::string doi;
	std::vector<std::string> authors;
	std::string abstract;		///< what a journal page gives as the abstract (`citation_abstract`); `description` is the same then
	std::string pdfUrl;			///< the full text as a PDF (`citation_pdf_url`)
	std::vector<std::string> references;	///< the reference list, an entry each (`citation_reference`), see ParseReferenceTag()
};

/** @brief Whether this is an address that can be asked: http or https, with a host. */
bool IsWebAddress(const std::string& url);

/** @brief The host of an address, in small letters, without "www."; "" if it has none. */
std::string HostOf(const std::string& url);

/** @brief Whether the address only names an identifier (a DOI or arXiv id, an entry of an index): the work is found by that, not by the page. */
bool IsIdentifierAddress(const std::string& url);

/** @brief The address without its fragment and without the parameters that only tell where a reader came from (utm_*, fbclid, ...). */
std::string CleanAddress(const std::string& url);

/** @brief The first web address that an entry of a reference list prints, other than one of an identifier; "" if there is none, or if it is cut off. */
std::string CitedAddress(const std::string& entry);

/** @brief Reads the head of a page. @p url is the address that it was fetched from (after any redirect). */
WebPage ParseWebPage(const std::string& html, const std::string& url);

/** @brief Gives a paper that a source found what only its page says: the abstract and the PDF, where the paper has none. */
void AddFromPage(const WebPage& page, Paper* paper);

/** @brief Whether the page is of the work with this title (one of the two titles holds the other; a work without a title is of any page). */
bool PageIsOf(const WebPage& page, const std::string& title);

}	// namespace paperboy
