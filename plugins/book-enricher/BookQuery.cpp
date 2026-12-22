/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "BookQuery.h"

#include <algorithm>
#include <ctype.h>

namespace bert {

std::string
MainTitle(const std::string& title)
{
	size_t cut = std::string::npos;
	// (a colon, a hyphen, an en dash or an em dash, with a blank after it; a hyphen and the dashes with one before it, too)
	for (const char* separator : {": ", " - ", " \xe2\x80\x93 ", " \xe2\x80\x94 "}) {
		const size_t at = title.find(separator);
		if (at < cut)
			cut = at;
	}
	if (cut == std::string::npos)
		return title;
	while (cut > 0 && title[cut - 1] == ' ')
		cut--;
	return cut < 4 ? title : title.substr(0, cut);
}


namespace {

/** two letters, the code of the libraries (ISO 639-2/B), the other three letter code where there is one (/T) */
const char* const kLanguages[][3] = {{"ar", "ara", ""}, {"bg", "bul", ""}, {"ca", "cat", ""}, {"cs", "cze", "ces"}, {"da", "dan", ""}, {"de", "ger", "deu"},
	{"el", "gre", "ell"}, {"en", "eng", ""}, {"es", "spa", ""}, {"et", "est", ""}, {"eu", "baq", "eus"}, {"fa", "per", "fas"}, {"fi", "fin", ""}, {"fr", "fre", "fra"},
	{"he", "heb", ""}, {"hi", "hin", ""}, {"hr", "hrv", ""}, {"hu", "hun", ""}, {"hy", "arm", "hye"}, {"id", "ind", ""}, {"is", "ice", "isl"}, {"it", "ita", ""},
	{"ja", "jpn", ""}, {"ka", "geo", "kat"}, {"ko", "kor", ""}, {"la", "lat", ""}, {"lt", "lit", ""}, {"lv", "lav", ""}, {"mk", "mac", "mkd"}, {"nl", "dut", "nld"},
	{"no", "nor", ""}, {"pl", "pol", ""}, {"pt", "por", ""}, {"ro", "rum", "ron"}, {"ru", "rus", ""}, {"sk", "slo", "slk"}, {"sl", "slv", ""}, {"sq", "alb", "sqi"},
	{"sr", "srp", ""}, {"sv", "swe", ""}, {"th", "tha", ""}, {"tr", "tur", ""}, {"uk", "ukr", ""}, {"vi", "vie", ""}, {"zh", "chi", "zho"}};

/** the letters of a code or tag, in lower case: "fr-BE" is "fr" */
std::string
LanguageCode(const std::string& language)
{
	std::string code;
	for (char c : language) {
		if (!isalpha(static_cast<unsigned char>(c)))
			break;
		code += static_cast<char>(tolower(static_cast<unsigned char>(c)));
	}
	return code;
}


/** lower case letters and digits only (what is outside of ASCII stays as it is) */
std::string
Plain(const std::string& text)
{
	std::string plain;
	for (char character : text) {
		const unsigned char c = static_cast<unsigned char>(character);
		if (c >= 0x80 || isalnum(c))
			plain += static_cast<char>(c >= 0x80 ? c : tolower(c));
	}
	return plain;
}


/** the family name: what stands before a comma ("Otlet, Paul"), else the last word */
std::string
FamilyName(const std::string& name)
{
	const size_t comma = name.find(',');
	if (comma != std::string::npos)
		return Plain(name.substr(0, comma));
	const size_t blank = name.find_last_of(' ');
	return Plain(blank == std::string::npos ? name : name.substr(blank + 1));
}

}	// namespace


std::string
CatalogueLanguage(const std::string& language)
{
	const std::string code = LanguageCode(language);
	if (code.empty())
		return std::string();
	for (const auto& row : kLanguages) {
		if (code == row[0] || code == row[2])
			return row[1];
	}
	return code.size() == 3 ? code : std::string();
}


std::string
LanguageTag(const std::string& language)
{
	const std::string code = LanguageCode(language);
	if (code.empty())
		return language;
	for (const auto& row : kLanguages) {
		if (code == row[0] || code == row[1] || code == row[2])
			return row[0];
	}
	return language;
}


std::vector<std::string>
OfOneEdition(const std::vector<std::string>& found, const std::vector<std::string>& known, size_t most)
{
	std::vector<std::string> confirmed;
	for (const std::string& value : known) {
		if (std::find(found.begin(), found.end(), value) != found.end())
			confirmed.push_back(value);
	}
	if (!confirmed.empty() && confirmed.size() <= most)
		return confirmed;
	return found.size() <= most ? found : std::vector<std::string>();
}


bool
SameBook(const std::string& title, const std::string& author, int year, const std::string& otherTitle, const std::string& otherAuthor, int otherYear)
{
	const std::string name = Plain(MainTitle(title));
	if (name.empty() || name != Plain(MainTitle(otherTitle)))
		return false;
	if (!author.empty() && !otherAuthor.empty() && FamilyName(author) != FamilyName(otherAuthor))
		return false;
	return year == 0 || otherYear == 0 || (year - otherYear <= 1 && otherYear - year <= 1);
}


std::string
FreeQuery(const std::string& text)
{
	std::string out;
	for (size_t i = 0; i < text.size(); i++) {
		const char c = text[i];
		const bool wordStart = i == 0 || text[i - 1] == ' ';
		// (a hyphen inside a word stays: "Jean-Paul")
		const bool blank = c == ':' || c == '"' || c == '(' || c == ')' || c == '[' || c == ']' || c == ' ' || (c == '-' && wordStart);
		if (!blank)
			out += c;
		else if (!out.empty() && out.back() != ' ')
			out += ' ';
	}
	while (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out;
}

}	// namespace bert
