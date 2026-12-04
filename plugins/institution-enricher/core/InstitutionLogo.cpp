/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "InstitutionLogo.h"

#include <cctype>
#include <cstdlib>

#include <nlohmann/json.hpp>

#include "InstitutionApi.h"

namespace institution {

namespace {

using nlohmann::json;

const char* const kWikidataApi = "https://www.wikidata.org/w/api.php";

std::string
Str(const json& object, const char* key)
{
	if (!object.is_object())
		return std::string();
	auto it = object.find(key);
	return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::string
ValueOf(const json& claim)
{
	auto snak = claim.find("mainsnak");
	if (snak == claim.end() || !snak->is_object())
		return std::string();
	auto data = snak->find("datavalue");
	if (data == snak->end() || !data->is_object())
		return std::string();
	auto value = data->find("value");
	return value != data->end() && value->is_string() ? value->get<std::string>() : std::string();
}

/** The value of a property: the claim that is preferred, else the first that is not deprecated and has not ended (P582, end time), else the first that is not deprecated. */
std::string
ClaimOf(const json& claims, const char* property)
{
	auto it = claims.find(property);
	if (it == claims.end() || !it->is_array())
		return std::string();
	auto rank = [](const json& claim) {
		const std::string r = Str(claim, "rank");
		return r.empty() ? std::string("normal") : r;
	};
	auto ended = [](const json& claim) {
		auto qualifiers = claim.find("qualifiers");
		return qualifiers != claim.end() && qualifiers->is_object() && qualifiers->contains("P582");
	};
	for (const json& claim : *it) {
		if (rank(claim) == "preferred" && !ValueOf(claim).empty())
			return ValueOf(claim);
	}
	for (const json& claim : *it) {
		if (rank(claim) != "deprecated" && !ended(claim) && !ValueOf(claim).empty())
			return ValueOf(claim);
	}
	for (const json& claim : *it) {
		if (rank(claim) != "deprecated" && !ValueOf(claim).empty())
			return ValueOf(claim);
	}
	return std::string();
}

std::string
Meta(const json& meta, const char* key)
{
	auto it = meta.find(key);
	if (it == meta.end() || !it->is_object())
		return std::string();
	return Str(*it, "value");
}

void
AppendUtf8(std::string* out, unsigned long code)
{
	if (code < 0x80) {
		*out += (char)code;
	} else if (code < 0x800) {
		*out += (char)(0xC0 | (code >> 6));
		*out += (char)(0x80 | (code & 0x3F));
	} else if (code < 0x10000) {
		*out += (char)(0xE0 | (code >> 12));
		*out += (char)(0x80 | ((code >> 6) & 0x3F));
		*out += (char)(0x80 | (code & 0x3F));
	} else {
		*out += (char)(0xF0 | (code >> 18));
		*out += (char)(0x80 | ((code >> 12) & 0x3F));
		*out += (char)(0x80 | ((code >> 6) & 0x3F));
		*out += (char)(0x80 | (code & 0x3F));
	}
}

/** Text of HTML without the tags (each a blank), the entities decoded, one blank between words (the author at Commons is a link, often with a hidden copy of the name) */
std::string
StripHtml(const std::string& html)
{
	std::string text;
	bool inTag = false;
	bool hidden = false;
	for (size_t i = 0; i < html.size(); i++) {
		const char c = html[i];
		if (inTag) {
			if (c == '>')
				inTag = false;
			continue;
		}
		if (c == '<') {
			// (a part that is not shown, `<span style="display: none;">`, is left out up to its end)
			const size_t end = html.find('>', i);
			const std::string tag = html.substr(i, end == std::string::npos ? std::string::npos : end - i);
			if (tag.find("display: none") != std::string::npos || tag.find("display:none") != std::string::npos)
				hidden = true;
			else if (hidden && tag.compare(0, 2, "</") == 0)
				hidden = false;
			inTag = true;
			text += ' ';		// (a tag parts words: `name</span><a>link` is two)
			continue;
		}
		if (hidden)
			continue;
		if (c == '&') {
			const size_t end = html.find(';', i);
			if (end != std::string::npos && end - i <= 10) {
				const std::string entity = html.substr(i + 1, end - i - 1);
				std::string decoded;
				if (entity == "amp") decoded = "&";
				else if (entity == "lt") decoded = "<";
				else if (entity == "gt") decoded = ">";
				else if (entity == "quot") decoded = "\"";
				else if (entity == "apos") decoded = "'";
				else if (entity == "nbsp") decoded = " ";
				else if (entity.size() > 1 && entity[0] == '#') {
					const bool hex = entity[1] == 'x' || entity[1] == 'X';
					const unsigned long code = std::strtoul(entity.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
					if (code > 0)
						AppendUtf8(&decoded, code);
				}
				if (!decoded.empty()) {
					text += decoded;
					i = end;
					continue;
				}
			}
		}
		text += c;
	}
	std::string out;
	bool space = false;
	for (unsigned char c : text) {
		if (std::isspace(c)) {
			space = !out.empty();
		} else {
			if (space)
				out += ' ';
			space = false;
			out += (char)c;
		}
	}
	return out;
}

}	// namespace


std::string
WikidataIdOf(const Record& record)
{
	static const std::string kPrefixes[] = {"https://www.wikidata.org/entity/", "http://www.wikidata.org/entity/", "https://www.wikidata.org/wiki/"};
	for (const std::string& link : record.sameAs) {
		for (const std::string& prefix : kPrefixes) {
			if (link.compare(0, prefix.size(), prefix) == 0) {
				const std::string id = link.substr(prefix.size());
				if (id.size() > 1 && (id[0] == 'Q' || id[0] == 'q'))
					return "Q" + id.substr(1);
			}
		}
	}
	return std::string();
}


std::string
WikidataByRorUrl(const std::string& rorId)
{
	return std::string(kWikidataApi) + "?action=query&list=search&srlimit=2&format=json&srsearch=" + UrlEncode("haswbstatement:P6782=" + BareRorId(rorId));
}


std::string
WikidataByNameUrl(const std::string& name, const std::string& language)
{
	const size_t dash = language.find_first_of("-_");
	std::string base = dash == std::string::npos ? language : language.substr(0, dash);
	if (base.empty())
		base = "en";
	return std::string(kWikidataApi) + "?action=wbsearchentities&type=item&limit=10&format=json&language=" + UrlEncode(base) + "&uselang=" + UrlEncode(base)
		+ "&search=" + UrlEncode(name);
}


std::string
WikidataClaimsUrl(const std::string& wikidataId)
{
	return std::string(kWikidataApi) + "?action=wbgetentities&props=claims&format=json&ids=" + UrlEncode(wikidataId);
}


std::string
LogoInfoUrl(const std::string& file, int width)
{
	return "https://commons.wikimedia.org/w/api.php?action=query&format=json&titles=" + UrlEncode("File:" + file)
		+ "&prop=imageinfo&iiprop=url%7Cextmetadata%7Cmime%7Csize&iiurlwidth=" + std::to_string(width)
		+ "&iiextmetadatafilter=LicenseShortName%7CUsageTerms%7CArtist%7CCredit%7CAttributionRequired";
}


std::string
ParseWikidataRorSearch(const std::string& text, bool* found)
{
	if (found != nullptr)
		*found = false;
	json answer = json::parse(text, nullptr, false);
	if (!answer.is_object() || !answer.contains("query"))
		return std::string();
	if (found != nullptr)
		*found = true;		// (an answer: it may name no item)
	auto search = answer["query"].find("search");
	if (search == answer["query"].end() || !search->is_array() || search->size() != 1)
		return std::string();
	const std::string id = Str((*search)[0], "title");
	return id.size() > 1 && id[0] == 'Q' ? id : std::string();
}


std::string
ParseWikidataNameSearch(const std::string& text, const std::string& name)
{
	json answer = json::parse(text, nullptr, false);
	if (!answer.is_object())
		return std::string();
	auto search = answer.find("search");
	if (search == answer.end() || !search->is_array())
		return std::string();
	const std::string wanted = NormalizeName(name);
	if (wanted.empty())
		return std::string();
	std::string id;
	for (const json& hit : *search) {
		std::string matched;
		auto match = hit.find("match");
		if (match != hit.end() && match->is_object())
			matched = Str(*match, "text");
		if (matched.empty())
			matched = Str(hit, "label");
		if (NormalizeName(matched) != wanted)
			continue;
		const std::string hitId = Str(hit, "id");
		if (hitId.empty() || hitId == id)
			continue;
		if (!id.empty())
			return std::string();		// (two items of that name: which one is not known)
		id = hitId;
	}
	return id;
}


bool
ParseLogoChoice(const std::string& text, const std::string& wikidataId, LogoChoice* choice)
{
	json answer = json::parse(text, nullptr, false);
	if (!answer.is_object())
		return false;
	auto entities = answer.find("entities");
	if (entities == answer.end() || !entities->is_object())
		return false;
	auto item = entities->find(wikidataId);
	if (item == entities->end() || !item->is_object() || item->contains("missing"))
		return false;

	LogoChoice result;
	auto claims = item->find("claims");
	if (claims != item->end() && claims->is_object()) {
		static const struct { const char* property; const char* kind; } kOrder[] = {
			{"P8972", "small logo"}, {"P154", "logo"}, {"P158", "seal"}, {"P94", "coat of arms"},
		};
		for (const auto& entry : kOrder) {
			const std::string file = ClaimOf(*claims, entry.property);
			bool known = false;
			for (const LogoFile& have : result.files)
				known = known || have.file == file;
			if (!file.empty() && !known)
				result.files.push_back(LogoFile{file, entry.kind});
		}
		auto ror = claims->find("P6782");
		if (ror != claims->end() && ror->is_array()) {
			for (const json& claim : *ror) {
				const std::string id = ValueOf(claim);
				if (!id.empty())
					result.rorIds.push_back(BareRorId(id));
			}
		}
	}
	*choice = result;
	return true;
}


bool
ParseLogoInfo(const std::string& text, LogoImage* image)
{
	json answer = json::parse(text, nullptr, false);
	if (!answer.is_object())
		return false;
	auto query = answer.find("query");
	if (query == answer.end() || !query->is_object())
		return false;
	auto pages = query->find("pages");
	if (pages == query->end() || !pages->is_object() || pages->empty())
		return false;
	auto first = pages->begin();
	const json& page = first.value();
	if (!page.is_object() || page.contains("missing"))
		return false;
	auto infos = page.find("imageinfo");
	if (infos == page.end() || !infos->is_array() || infos->empty() || !(*infos)[0].is_object())
		return false;
	const json& info = (*infos)[0];

	LogoImage i;
	i.thumbnailUrl = Str(info, "thumburl");
	if (i.thumbnailUrl.empty())
		i.thumbnailUrl = Str(info, "url");
	i.pageUrl = Str(info, "descriptionurl");
	i.mime = Str(info, "mime");
	auto number = [&info](const char* key) {
		auto it = info.find(key);
		return it != info.end() && it->is_number_integer() ? it->get<int>() : 0;
	};
	i.width = number("width");
	i.height = number("height");
	auto meta = info.find("extmetadata");
	if (meta != info.end() && meta->is_object()) {
		i.license = StripHtml(Meta(*meta, "LicenseShortName"));
		if (i.license.empty())
			i.license = StripHtml(Meta(*meta, "UsageTerms"));
		i.artist = StripHtml(Meta(*meta, "Artist"));
		i.credit = StripHtml(Meta(*meta, "Credit"));
		i.attributionRequired = Meta(*meta, "AttributionRequired") == "true";
	}
	const std::string title = Str(page, "title");
	if (title.compare(0, 5, "File:") == 0)
		i.file = title.substr(5);
	*image = i;
	return !i.thumbnailUrl.empty();
}


bool
IsSquarish(const LogoImage& image)
{
	if (image.width <= 0 || image.height <= 0)
		return false;
	const int longer = image.width > image.height ? image.width : image.height;
	const int shorter = image.width > image.height ? image.height : image.width;
	return longer * 2 <= shorter * 3;
}


std::string
CreditOf(const LogoImage& image)
{
	std::string credit = image.artist;
	// (Commons says "Unknown author", often followed by links to the articles about the institution: no author)
	if (credit.compare(0, 7, "Unknown") == 0)
		credit.clear();
	if (credit.empty() && image.attributionRequired)
		credit = image.credit;
	std::string text = credit;
	if (!image.license.empty())
		text += (text.empty() ? "" : ", ") + image.license;
	if (text.empty())
		return std::string();
	return text + " (Wikimedia Commons)";
}

}	// namespace institution
