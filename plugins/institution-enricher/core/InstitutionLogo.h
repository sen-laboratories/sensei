/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "InstitutionModel.h"

/**
 * The logo of an institution, as its thumbnail: Wikidata (https://www.wikidata.org) names the image (a small logo or icon, the logo, the seal or the coat of arms), Wikimedia Commons
 * (https://commons.wikimedia.org) has it, with its license and author. The item of Wikidata is found by the link that the registry or OpenAlex has, else by the ROR id that the item
 * names (P6782), else by the name (one item whose label or alias is the name, and that names no other ROR id). No network and no Haiku here: the answers are the JSON text.
 *
 * Wikidata is in the public domain (CC0); the images at Commons have the license of their author, which CreditOf() says. Wikimedia wants an identifying User-Agent.
 * (The Commons part is the same as the Place enricher's, PlaceWikidata: share it when a third plugin needs it.)
 */
namespace institution {

/** An image that Wikidata names for an institution. */
struct LogoFile {
	std::string	file;		///< the name of the file at Commons (without `File:`)
	std::string	kind;		///< `small logo`, `logo`, `seal`, `coat of arms`
};

/** What Wikidata says of the logo of an institution. */
struct LogoChoice {
	std::vector<LogoFile>		files;		///< in the order in which they are tried (P8972 small logo or icon, P154 logo, P158 seal, P94 coat of arms); empty if the item names none
	std::vector<std::string>	rorIds;		///< the ROR ids that the item names (P6782)
};

/** An image at Commons. */
struct LogoImage {
	std::string	file;
	std::string	kind;
	std::string	thumbnailUrl;		///< in the size that was asked for (a PNG or JPEG, also for an SVG)
	std::string	pageUrl;			///< the page of the file at Commons
	std::string	mime;
	int			width = 0;			///< of the image itself
	int			height = 0;
	std::string	license;			///< `CC BY-SA 4.0`, `Public domain`
	std::string	artist;				///< the author, as plain text
	std::string	credit;				///< what Commons says as the credit, as plain text
	bool		attributionRequired = false;
};

/** The id of the item of Wikidata that the record links (`Q689400`), empty if none. */
std::string WikidataIdOf(const Record& record);

// ---- the addresses
/** A search for the items that name the ROR id (`haswbstatement:P6782=<id>`). */
std::string WikidataByRorUrl(const std::string& rorId);
/** A search for the items whose label or alias is @p name. */
std::string WikidataByNameUrl(const std::string& name, const std::string& language);
/** The claims of an item. */
std::string WikidataClaimsUrl(const std::string& wikidataId);
/** The information on a file at Commons, with a thumbnail of the width @p width. */
std::string LogoInfoUrl(const std::string& file, int width);

// ---- the answers
/** The item of a search by ROR id: only if there is exactly one. */
std::string ParseWikidataRorSearch(const std::string& json, bool* found = nullptr);
/** The item of a search by name: the one hit whose label or alias is the name (several such hits: none). */
std::string ParseWikidataNameSearch(const std::string& json, const std::string& name);
/** The images that an item names for its logo (P8972 small logo or icon, P154 logo, P158 seal, P94 coat of arms) and its ROR ids; false if the answer is not that of @p id. */
bool ParseLogoChoice(const std::string& json, const std::string& wikidataId, LogoChoice* choice);
/** False if the answer has no image (the file does not exist). */
bool ParseLogoInfo(const std::string& json, LogoImage* image);

/**
 * Whether an image is about as high as it is wide (at most 3:2): it is still seen as an icon, where a wordmark is a thin line. The first of the images of a LogoChoice that is, else
 * the first of them, is the thumbnail.
 */
bool IsSquarish(const LogoImage& image);

/** The credit that the license asks to say, as one line: `Jane Doe, CC BY-SA 4.0 (Wikimedia Commons)`; `Public domain (Wikimedia Commons)`. */
std::string CreditOf(const LogoImage& image);

}	// namespace institution
