/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "BookSubjects.h"

#include <algorithm>
#include <cctype>

namespace bert {

namespace {

/** the longest subject that is a term (a longer one is a sentence or a title) */
constexpr size_t kMaxTermBytes = 60;

/** words that mark a subject as a note of a shop, a library or a list and no subject (compared as letters, as a part of the subject) */
const char* const kNoise[] = {
	"large type", "large print", "new york times", "bestseller", "best seller", "winner", "award", "reading level", "accessible book", "protected daisy", "in library",
	"lending library", "overdrive", "open library", "long now", "staff pick", "internet archive", "textbooks for foreign", "coloring book", "reviewed", "nyt",
};

std::string
Lowered(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
		c = (char)std::tolower((unsigned char)c);
	return result;
}

/** blanks at the ends and in a row become one */
std::string
Squeezed(const std::string& text)
{
	std::string result;
	bool blank = false;
	for (unsigned char c : text) {
		if (std::isspace(c)) {
			blank = !result.empty();
			continue;
		}
		if (blank) {
			result += ' ';
			blank = false;
		}
		result += (char)c;
	}
	return result;
}

/** whether a subject is a plain term of a catalogue */
bool
IsTerm(const std::string& text)
{
	if (text.empty() || text.size() > kMaxTermBytes)
		return false;
	// shelf marks and numbers start with a digit or have digits and a dot; the other punctuation marks lists (`:` `=`), parts (`,` `--`), notes (`(...)`) and quotes
	if (std::isdigit((unsigned char)text[0]))
		return false;
	bool digit = false, dot = false;
	for (unsigned char c : text) {
		if (c >= 0x80)
			return false;		// (another language or script: a heading in English has none)
		if (c == ':' || c == '=' || c == ',' || c == '(' || c == ')' || c == '"' || c == ';')
			return false;
		digit = digit || std::isdigit(c);
		dot = dot || c == '.';
	}
	if (digit && dot)
		return false;
	if (text.find("--") != std::string::npos)
		return false;
	const std::string lower = Lowered(text);
	for (const char* noise : kNoise) {
		if (lower.find(noise) != std::string::npos)
			return false;
	}
	return true;
}

}	// namespace


std::vector<std::string>
TopicSubjects(const std::vector<std::string>& subjects, size_t limit)
{
	std::vector<std::string> topics, seen;
	for (const std::string& subject : subjects) {
		if (topics.size() >= limit)
			break;
		std::string text = Squeezed(subject);
		if (!IsTerm(text))
			continue;
		// (`Science-fiction` and `Science fiction` are one subject)
		std::string key = Lowered(text);
		std::replace(key.begin(), key.end(), '-', ' ');
		if (std::find(seen.begin(), seen.end(), key) != seen.end())
			continue;
		seen.push_back(key);
		text[0] = (char)std::toupper((unsigned char)text[0]);
		topics.push_back(text);
	}
	return topics;
}

}	// namespace bert
