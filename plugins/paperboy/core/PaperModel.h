/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

/**
 * @file PaperModel.h
 * @brief What paperboy knows about a paper: plain C++ types, filled from the answers of OpenAlex and Unpaywall.
 *
 * The code in `core/` uses the standard library only (and nlohmann::json), so that it is tested on any machine.
 */
namespace paperboy {

/** The institution that a paper names for an author. Only an institution with a ROR id is an institution of SEN: a name alone is not guessed into one. */
struct Affiliation {
	std::string name;
	std::string rorId;							///< bare ROR id (04d836q62), empty if the source does not give one
	std::string openAlexId;						///< I145847075
	std::string country;						///< ISO 3166-1 alpha-2
	std::string type;							///< the type of the Research Organization Registry as OpenAlex says it (education, company...), lower case

	bool HasRor() const { return !rorId.empty(); }
};

struct Author {
	std::string name;
	std::string orcid;							///< bare ORCID iD (0000-0002-1992-2684), not the URL
	std::vector<Affiliation> affiliations;
};

/** A place where the paper can be read: the landing page and/or a direct link to the PDF. */
struct Location {
	std::string landingUrl;
	std::string pdfUrl;
	std::string version;						///< publishedVersion, acceptedVersion, submittedVersion
	std::string license;
	std::string hostType;						///< publisher or repository
	std::string source;							///< unpaywall or openalex
	bool isBest = false;

	/** The address to open: the PDF if there is one, else the landing page. */
	const std::string& Url() const { return pdfUrl.empty() ? landingUrl : pdfUrl; }
};

/** A work that a paper cites. */
struct Reference {
	std::string openAlexId;						///< W2919115771
	std::string doi;
	std::string title;
	int year = 0;
	bool retracted = false;
};

struct Paper {
	std::string doi;							///< bare, lower case: 10.1038/nature14539
	std::string openAlexId;						///< W2919115771
	std::string arxivId;						///< 1706.03762, if the paper is on arXiv
	std::string service;						///< where the data comes from: openalex, arxiv, semanticscholar, dblp
	std::string title;
	std::string type;							///< OpenAlex work type: article, preprint, book-chapter, ...
	std::string date;							///< publication date as YYYY-MM-DD (or YYYY)
	int year = 0;
	std::string language;
	std::string publisher;
	std::string venue;							///< journal, conference or repository
	std::string abstract;
	std::vector<std::string> topics;			///< the classification of the work: the topics of OpenAlex, the categories of arXiv (by name)
	std::vector<std::string> keywords;			///< free words: the keywords that OpenAlex extracts (else its concepts)
	std::vector<Author> authors;

	bool isOa = false;
	std::string oaStatus;						///< gold, green, hybrid, bronze, diamond, closed
	std::vector<Location> locations;			///< the best first
	int citedByCount = -1;						///< -1: not known
	bool retracted = false;						///< OpenAlex says that the work was retracted
	std::vector<std::string> referencedWorks;	///< OpenAlex ids

	bool fromOpenAlex = false;
	bool fromUnpaywall = false;

	/** The best location, or NULL for a closed paper. */
	const Location* BestLocation() const { return locations.empty() ? nullptr : &locations.front(); }

	/**
	 * The direct link to a free PDF: that of the best location if it has one. The best one can be only a page (the published version at a conference), then it is the PDF of the
	 * location with the latest version (published, accepted, submitted), else that of arXiv; "" if none is known.
	 */
	std::string FullTextUrl() const {
		if (!locations.empty() && !locations.front().pdfUrl.empty())
			return locations.front().pdfUrl;
		for (const char* version : {"publishedVersion", "acceptedVersion", "submittedVersion", ""}) {
			for (const Location& location : locations) {
				if (!location.pdfUrl.empty() && (*version == '\0' || location.version == version))
					return location.pdfUrl;
			}
		}
		return arxivId.empty() ? std::string() : "https://arxiv.org/pdf/" + arxivId;
	}
};

}	// namespace paperboy
