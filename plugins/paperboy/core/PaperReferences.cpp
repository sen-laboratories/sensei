/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperReferences.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "PaperDoi.h"
#include "PaperName.h"
#include "PaperString.h"

namespace paperboy {

namespace {

// ---- characters and strings

/** Latin-1 Supplement and Latin Extended-A (U+00C0 to U+017F) as lower case ASCII, for comparing names */
const char* const kFold[192] = {
	"a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i", "d", "n", "o", "o", "o", "o", "o", "x", "o", "u", "u", "u", "u", "y", "th", "ss",
	"a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i", "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y",
	"a", "a", "a", "a", "a", "a", "c", "c", "c", "c", "c", "c", "c", "c", "d", "d", "d", "d", "e", "e", "e", "e", "e", "e", "e", "e", "e", "e", "g", "g", "g", "g",
	"g", "g", "g", "g", "h", "h", "h", "h", "i", "i", "i", "i", "i", "i", "i", "i", "i", "i", "ij", "ij", "j", "j", "k", "k", "k", "l", "l", "l", "l", "l", "l", "l",
	"l", "l", "l", "n", "n", "n", "n", "n", "n", "n", "n", "n", "o", "o", "o", "o", "o", "o", "oe", "oe", "r", "r", "r", "r", "r", "r", "s", "s", "s", "s", "s", "s",
	"s", "s", "t", "t", "t", "t", "t", "t", "u", "u", "u", "u", "u", "u", "u", "u", "u", "u", "u", "u", "w", "w", "y", "y", "y", "z", "z", "z", "z", "z", "z", "s"
};

bool IsUpperAscii(char c) { return c >= 'A' && c <= 'Z'; }
bool IsLowerAscii(char c) { return c >= 'a' && c <= 'z'; }
bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsLetter(char c) { return std::isalpha((unsigned char) c) || (unsigned char) c >= 0x80; }
/** a capital, or a letter that is not ASCII (a name may start with Ł or Š: whether it is one is not told here) */
bool IsCapital(char c) { return IsUpperAscii(c) || (unsigned char) c >= 0x80; }

/** the bytes of the capital letter at @p at: 1 for "A", 2 for "É" or "Ł" (Latin-1 and Latin Extended-A), 0 if there is none */
size_t
CapitalLength(const std::string& text, size_t at)
{
	if (at >= text.size())
		return 0;
	if (IsUpperAscii(text[at]))
		return 1;
	const unsigned char lead = text[at];
	if (at + 1 >= text.size() || lead < 0xC3 || lead > 0xC5)
		return 0;
	return lead != 0xC3 || (unsigned char) text[at + 1] <= 0x9E ? 2 : 0;
}

/** a word that can be part of a name: capitalized, or with the particle in front of it ("d’Amato", "l'Huillier") */
bool
StartsName(const std::string& word)
{
	if (word.empty())
		return false;
	if (IsCapital(word[0]))
		return true;
	if (word[0] != 'd' && word[0] != 'l')
		return false;
	if (word.compare(1, 1, "'") == 0)
		return CapitalLength(word, 2) > 0;
	return word.compare(1, 3, "\xE2\x80\x99") == 0 && CapitalLength(word, 4) > 0;
}

std::string
Trim(const std::string& text)
{
	size_t start = 0, end = text.size();
	while (start < end && std::isspace((unsigned char) text[start]))
		start++;
	while (end > start && std::isspace((unsigned char) text[end - 1]))
		end--;
	return text.substr(start, end - start);
}

/** trims blanks and the punctuation that ends a part of an entry */
std::string
TrimPunctuation(const std::string& text)
{
	size_t start = 0, end = text.size();
	while (start < end && (std::isspace((unsigned char) text[start]) || std::strchr(",.;:", text[start])))
		start++;
	while (end > start && (std::isspace((unsigned char) text[end - 1]) || std::strchr(",;:", text[end - 1])))
		end--;
	return text.substr(start, end - start);
}

std::string
LowerAscii(std::string text)
{
	for (char& c : text)
		c = (char) std::tolower((unsigned char) c);
	return text;
}

bool
StartsWith(const std::string& text, const char* prefix, size_t at = 0)
{
	return text.compare(at, std::strlen(prefix), prefix) == 0;
}

bool
StartsWithNoCase(const std::string& text, const char* prefix, size_t at = 0)
{
	size_t length = std::strlen(prefix);
	if (text.size() < at + length)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (std::tolower((unsigned char) text[at + i]) != std::tolower((unsigned char) prefix[i]))
			return false;
	}
	return true;
}

std::vector<std::string>
Words(const std::string& text)
{
	std::vector<std::string> words;
	size_t i = 0;
	while (i < text.size()) {
		while (i < text.size() && std::isspace((unsigned char) text[i]))
			i++;
		size_t start = i;
		while (i < text.size() && !std::isspace((unsigned char) text[i]))
			i++;
		if (i > start)
			words.push_back(text.substr(start, i - start));
	}
	return words;
}

std::vector<std::string>
SplitOn(const std::string& text, char separator)
{
	std::vector<std::string> parts;
	size_t start = 0;
	for (size_t i = 0; i <= text.size(); i++) {
		if (i == text.size() || text[i] == separator) {
			parts.push_back(text.substr(start, i - start));
			start = i + 1;
		}
	}
	return parts;
}

std::string
Join(const std::vector<std::string>& parts, const char* separator)
{
	std::string out;
	for (size_t i = 0; i < parts.size(); i++) {
		if (i > 0)
			out += separator;
		out += parts[i];
	}
	return out;
}

/** the code point at @p at and its length in bytes (a broken sequence is its first byte) */
unsigned
DecodeAt(const std::string& text, size_t at, size_t* length)
{
	unsigned char c = (unsigned char) text[at];
	size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
	if (need == 1 || at + need > text.size()) {
		*length = 1;
		return c;
	}
	unsigned code = c & (0xFF >> (need + 1));
	for (size_t i = 1; i < need; i++) {
		unsigned char next = (unsigned char) text[at + i];
		if ((next & 0xC0) != 0x80) {
			*length = 1;
			return c;
		}
		code = (code << 6) | (next & 0x3F);
	}
	*length = need;
	return code;
}

const std::set<std::string> kParticles = {"van", "von", "der", "den", "de", "la", "le", "da", "di", "du", "del", "della", "dos", "das", "bin", "ibn", "al", "el",
	"ter", "ten", "op", "zu", "zur", "vom", "ben", "mac", "st", "y"};

bool
IsParticle(const std::string& word)
{
	return kParticles.count(LowerAscii(word)) > 0 && IsLowerAscii(word[0]);
}

/** an initial, with or without the dot: `A.`, `A`, `A.B.`, `J.-P.` */
bool
IsInitials(std::string word)
{
	while (!word.empty() && (word.back() == ',' || word.back() == ';'))
		word.pop_back();
	if (word.empty() || word.size() > 8)
		return false;
	int letters = 0;
	for (size_t i = 0; i < word.size(); i++) {
		const size_t capital = CapitalLength(word, i);
		if (capital > 0) {
			letters++;
			i += capital - 1;
		} else if (word[i] != '.' && word[i] != '-')
			return false;
	}
	return letters > 0 && letters <= 4;
}

// ---- the text of a page

/** whether a line goes on with the address that the line before it ended in the middle of ("e.aeg1895 (cit. on p. 2)" after "10.1126/scienc"): its first word is no prose, it has a digit or a dot inside */
bool
ContinuesAddress(const std::string& line)
{
	size_t end = line.find(' ');
	const std::string word = line.substr(0, end);
	if (word.empty() || !(IsLowerAscii(word[0]) || IsDigit(word[0])))
		return false;
	for (size_t i = 0; i < word.size(); i++) {
		if (IsDigit(word[i]) || (word[i] == '.' && i > 0 && i + 1 < word.size()))
			return true;
	}
	return false;
}

/**
 * The lines of a page joined to one text: blanks squeezed, a word that is hyphenated at the end of a line is whole again (`Subra-` and `mahmian`), and so is
 * a DOI or address that was broken after a slash or a dash.
 */
std::string
JoinLines(const std::vector<std::string>& lines)
{
	std::string out;
	for (const std::string& raw : lines) {
		std::string line = Trim(raw);
		if (line.empty())
			continue;
		if (out.empty()) {
			out = line;
			continue;
		}
		const char last = out.back();
		const size_t lastWord = out.find_last_of(" \t");
		const std::string tail = lastWord == std::string::npos ? out : out.substr(lastWord + 1);
		const bool addressLike = StartsWithNoCase(tail, "http") || StartsWithNoCase(tail, "www") || StartsWithNoCase(tail, "doi") || StartsWith(tail, "10.");
		if (last == '-' && out.size() >= 2 && IsLetter(out[out.size() - 2]) && IsLowerAscii(line[0]) && !addressLike) {
			out.pop_back();
			out += line;
		} else if (addressLike && (std::strchr("/-_=&?", last) || (last == '.' && IsDigit(line[0])) || ContinuesAddress(line))) {
			out += line;
		} else {
			out += ' ';
			out += line;
		}
	}
	return out;
}

/** zero width spaces (a numbered list has them after "1.") and non breaking blanks are blanks, a soft hyphen is nothing */
std::string
NormalizeInvisible(const std::string& text)
{
	std::string out;
	out.reserve(text.size());
	for (size_t i = 0; i < text.size();) {
		if (StartsWith(text, "\xE2\x80\x8B", i) || StartsWith(text, "\xE2\x80\x8C", i) || StartsWith(text, "\xE2\x80\x8D", i) || StartsWith(text, "\xE2\x81\xA0", i)
				|| StartsWith(text, "\xEF\xBB\xBF", i)) {
			out += ' ';
			i += 3;
		} else if (StartsWith(text, "\xC2\xA0", i)) {
			out += ' ';
			i += 2;
		} else if (StartsWith(text, "\xC2\xAD", i)) {
			i += 2;
		} else {
			out += text[i++];
		}
	}
	return out;
}

std::vector<std::string>
Lines(const std::string& raw)
{
	const std::string text = NormalizeInvisible(raw);
	std::vector<std::string> lines;
	size_t start = 0;
	for (size_t i = 0; i <= text.size(); i++) {
		if (i == text.size() || text[i] == '\n' || text[i] == '\r') {
			if (i > start)
				lines.push_back(text.substr(start, i - start));
			start = i + 1;
		}
	}
	return lines;
}

}	// namespace


std::string
FoldName(const std::string& utf8)
{
	std::string out;
	bool blank = true;
	for (size_t i = 0; i < utf8.size();) {
		size_t length;
		unsigned code = DecodeAt(utf8, i, &length);
		if (code < 0x80) {
			char c = (char) code;
			if (std::isalnum((unsigned char) c)) {
				out += (char) std::tolower((unsigned char) c);
				blank = false;
			} else if (c == '\'') {
				// (O'Brien is obrien)
			} else if (!blank) {
				out += ' ';
				blank = true;
			}
		} else if (code >= 0xC0 && code < 0x180) {
			out += kFold[code - 0xC0];
			blank = false;
		} else if (code == 0x2019 || code == 0x2018) {
			// (the apostrophe of a typesetter)
		} else if (code >= 0x2000 && code < 0x2070) {
			if (!blank) {
				out += ' ';
				blank = true;
			}
		} else {
			out.append(utf8, i, length);
			blank = false;
		}
		i += length;
	}
	if (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out;
}

namespace {

/** the last word of a folded name: "van der Maaten" is "maaten" */
std::string
LastWord(const std::string& name)
{
	std::string folded = FoldName(name);
	size_t blank = folded.find_last_of(' ');
	return blank == std::string::npos ? folded : folded.substr(blank + 1);
}

// ---- pinpoints

struct Cursor {
	Cursor(const std::string& string, size_t position) : textPointer(&string), text(string), at(position) {}
	Cursor(const Cursor&) = default;
	Cursor& operator=(const Cursor& other) { at = other.at; return *this; }
	const std::string* textPointer;
	const std::string& text;
	size_t at;

	bool End() const { return at >= text.size(); }
	char Peek(size_t ahead = 0) const { return at + ahead < text.size() ? text[at + ahead] : '\0'; }
	void SkipBlanks() { while (!End() && std::isspace((unsigned char) text[at])) at++; }
};

bool
ReadNumber(Cursor* cursor, int* number, size_t* digits = nullptr)
{
	size_t start = cursor->at;
	long value = 0;
	while (IsDigit(cursor->Peek()) && cursor->at - start < 6) {
		value = value * 10 + (cursor->Peek() - '0');
		cursor->at++;
	}
	if (cursor->at == start)
		return false;
	*number = (int) value;
	if (digits != nullptr)
		*digits = cursor->at - start;
	return true;
}

/** `-`, `--`, an en or em dash, "to", "bis": between the ends of a range; moves past it */
bool
SkipRangeSeparator(Cursor* cursor)
{
	size_t saved = cursor->at;
	cursor->SkipBlanks();
	if (StartsWith(cursor->text, "\xE2\x80\x93", cursor->at) || StartsWith(cursor->text, "\xE2\x80\x94", cursor->at)) {
		cursor->at += 3;
	} else if (cursor->Peek() == '-' || cursor->Peek() == '\xAD') {
		cursor->at++;
		if (cursor->Peek() == '-')
			cursor->at++;
	} else if (StartsWithNoCase(cursor->text, "to ", cursor->at)) {
		cursor->at += 2;
	} else if (StartsWithNoCase(cursor->text, "bis ", cursor->at)) {
		cursor->at += 3;
	} else {
		cursor->at = saved;
		return false;
	}
	cursor->SkipBlanks();
	return true;
}

/** `45-7` is 45 to 47, `1234-45` is 1234 to 1245: an end that is shorter than the start keeps the digits that it leaves out */
int
ExpandEnd(int start, int end, size_t endDigits)
{
	if (end >= start)
		return end;
	std::string digits = std::to_string(start);
	if (endDigits < digits.size()) {
		int expanded = std::atoi((digits.substr(0, digits.size() - endDigits) + std::to_string(end)).c_str());
		if (expanded >= start)
			return expanded;
	}
	return 0;
}

/** `p`, `pp`, `page`, `pages`, `S`, `Seite`... before a page number; moves past it, with the dot and the blanks */
bool
SkipPageWord(Cursor* cursor)
{
	static const char* const words[] = {"pages", "page", "seiten", "seite", "pp", "ss", "p", "s", nullptr};
	for (int i = 0; words[i] != nullptr; i++) {
		size_t length = std::strlen(words[i]);
		if (!StartsWithNoCase(cursor->text, words[i], cursor->at))
			continue;
		char after = cursor->at + length < cursor->text.size() ? cursor->text[cursor->at + length] : '\0';
		const bool shortWord = length <= 2;
		// ("s" and "ss" are German only with the dot: `S. 12`; "p46" is a page)
		if (shortWord && (words[i][0] == 's') && after != '.')
			continue;
		if (IsLetter(after))
			continue;
		cursor->at += length;
		if (cursor->Peek() == '.')
			cursor->at++;
		cursor->SkipBlanks();
		return true;
	}
	return false;
}

/** the canonical name of the word before a section number (`sec.`, `Section`, `§`...), or "" */
std::string
SectionWord(Cursor* cursor)
{
	struct Word { const char* text; const char* name; };
	static const Word words[] = {
		{"\xC2\xA7\xC2\xA7", "\xC2\xA7"}, {"\xC2\xA7", "\xC2\xA7"},
		{"sections", "Section"}, {"section", "Section"}, {"sect", "Section"}, {"sec", "Section"}, {"abschnitt", "Section"},
		{"chapter", "Chapter"}, {"chap", "Chapter"}, {"kapitel", "Chapter"}, {"kap", "Chapter"}, {"ch", "Chapter"},
		{"figure", "Figure"}, {"fig", "Figure"}, {"abbildung", "Figure"}, {"abb", "Figure"},
		{"table", "Table"}, {"tab", "Table"}, {"tabelle", "Table"},
		{"equation", "Equation"}, {"eq", "Equation"}, {"theorem", "Theorem"}, {"thm", "Theorem"}, {"lemma", "Lemma"},
		{"appendix", "Appendix"}, {"app", "Appendix"}, {nullptr, nullptr}
	};
	for (int i = 0; words[i].text != nullptr; i++) {
		size_t length = std::strlen(words[i].text);
		if (!StartsWithNoCase(cursor->text, words[i].text, cursor->at))
			continue;
		const bool sign = (unsigned char) words[i].text[0] == 0xC2;
		char after = cursor->at + length < cursor->text.size() ? cursor->text[cursor->at + length] : '\0';
		if (!sign && IsLetter(after))
			continue;
		cursor->at += length;
		if (cursor->Peek() == '.')
			cursor->at++;
		cursor->SkipBlanks();
		return words[i].name;
	}
	return "";
}

/** a section number: `3`, `3.2`, `A.1` (a dot only when a digit follows) */
std::string
ReadSectionNumber(Cursor* cursor)
{
	size_t start = cursor->at;
	if (IsUpperAscii(cursor->Peek()) && (IsDigit(cursor->Peek(1)) || (cursor->Peek(1) == '.' && IsDigit(cursor->Peek(2)))))
		cursor->at++;
	if (cursor->Peek() == '.' && cursor->at > start)
		cursor->at++;
	size_t digitsStart = cursor->at;
	while (IsDigit(cursor->Peek()))
		cursor->at++;
	if (cursor->at == digitsStart) {
		cursor->at = start;
		return "";
	}
	while (cursor->Peek() == '.' && IsDigit(cursor->Peek(1))) {
		cursor->at++;
		while (IsDigit(cursor->Peek()))
			cursor->at++;
	}
	return cursor->text.substr(start, cursor->at - start);
}

}	// namespace


Pinpoint
ParsePinpoint(const std::string& text, bool bareIsPage)
{
	Pinpoint pinpoint;
	const std::string s = SqueezeBlanks(text);
	size_t i = 0;
	bool first = true;
	while (i < s.size()) {
		// (a token starts after a separator, not inside a word)
		if (i > 0 && IsLetter(s[i - 1]) && !IsDigit(s[i - 1])) {
			i++;
			continue;
		}
		Cursor cursor(s, i);
		const bool atStart = first;

		// a section: `§3`, `Sec. 3.2`, `Chapter 2`, `Fig. 3`
		if (pinpoint.section.empty()) {
			Cursor trial(s, i);
			std::string word = SectionWord(&trial);
			if (!word.empty()) {
				std::string number = ReadSectionNumber(&trial);
				if (!number.empty()) {
					pinpoint.section = word == "\xC2\xA7" ? word + number : word + " " + number;
					i = trial.at;
					first = false;
					continue;
				}
			}
		}

		// a page, a range of pages: `p. 46`, `p46ff`, `pp. 45-67`, `S. 12 f.`
		if (pinpoint.pageStart == 0) {
			Cursor trial(s, i);
			const bool word = SkipPageWord(&trial);
			if (word || (bareIsPage && atStart && IsDigit(s[i]))) {
				int start = 0, end = 0;
				size_t endDigits = 0;
				if (ReadNumber(&trial, &start) && start > 0) {
					Cursor afterStart = trial;
					bool openEnded = false;
					if (SkipRangeSeparator(&trial) && ReadNumber(&trial, &end, &endDigits)) {
						end = ExpandEnd(start, end, endDigits);
					} else {
						trial = afterStart;
						end = 0;
						trial.SkipBlanks();
						// `f` is the page that follows, `ff` the pages that follow
						if (StartsWith(s, "ff", trial.at) && !IsLetter(trial.Peek(2))) {
							openEnded = true;
							trial.at += 2;
						} else if (trial.Peek() == 'f' && !IsLetter(trial.Peek(1))) {
							end = start + 1;
							trial.at += 1;
						} else {
							trial = afterStart;
						}
					}
					pinpoint.pageStart = start;
					pinpoint.pageEnd = end > start ? end : 0;
					pinpoint.openEnded = openEnded;
					i = trial.at;
					first = false;
					continue;
				}
			}
		}
		i++;
		if (!std::isspace((unsigned char) s[i - 1]) && !std::strchr(",;:()[]{}", s[i - 1]))
			first = false;
	}
	return pinpoint;
}


std::string
ReferenceEntry::Label() const
{
	if (authors.empty())
		return "";
	std::string label = authors[0];
	if (etAl || authors.size() >= 3)
		label += " et al.";
	else if (authors.size() == 2)
		label += " and " + authors[1];
	if (year > 0)
		label += " " + std::to_string(year) + yearSuffix;
	return label;
}


// ---- one entry

namespace {

/** the words that tell that a family name stands alone: "Vaswani", "van der Maaten" (no initials, one capitalized word besides the particles) */
bool
IsFamilyOnly(const std::string& segment)
{
	std::vector<std::string> words = Words(segment);
	if (words.empty() || words.size() > 4)
		return false;
	int capitals = 0;
	for (const std::string& word : words) {
		if (IsParticle(word))
			continue;
		if (!StartsName(word) || IsInitials(word))
			return false;
		capitals++;
	}
	return capitals == 1;
}

/** what follows a family name in a list that starts with it: initials ("A. N."), or given names ("Eugene", "John Adam") */
bool
IsGivenNames(const std::string& segment)
{
	std::vector<std::string> words = Words(segment);
	if (words.empty() || words.size() > 4)
		return false;
	for (const std::string& word : words) {
		if (!StartsName(word) && !IsParticle(word))
			return false;
	}
	return true;
}

/** the family name of "Ashish Vaswani", "A. N. Gomez", "Laurens van der Maaten", "Vaswani A" (the initials of Vancouver come last) */
std::string
FamilyOfName(const std::string& name)
{
	std::vector<std::string> words = Words(name);
	while (!words.empty() && (words.back() == "Jr." || words.back() == "Jr" || words.back() == "Sr." || words.back() == "III" || words.back() == "II"))
		words.pop_back();
	if (words.empty())
		return "";
	// Vancouver: "Vaswani A", "Shazeer NM", "van der Maaten L"
	if (words.size() >= 2 && words.back().size() <= 3 && words.back().find('.') == std::string::npos) {
		bool initials = true;
		for (char c : words.back())
			initials = initials && IsUpperAscii(c);
		if (initials)
			words.pop_back();
	}
	size_t first = words.size() - 1;
	while (first > 0 && IsParticle(words[first - 1]))
		first--;
	std::vector<std::string> family(words.begin() + first, words.end());
	return Join(family, " ");
}

/** the family names of an author block ("Vaswani, A., Shazeer, N., & Polosukhin, I.", "A. Vaswani, N. Shazeer, and I. Polosukhin", "Vaswani A, Shazeer N, et al.") */
std::vector<std::string>
AuthorsOfBlock(std::string block, bool* etAl)
{
	std::vector<std::string> authors;
	block = Trim(block);
	// "et al." ends the list (its other forms were written that way before, see WithEtAl)
	for (const char* marker : {" et al", ",et al"}) {
		size_t at = block.find(marker);
		if (at != std::string::npos) {
			block = block.substr(0, at);
			*etAl = true;
		}
	}
	if (block.empty())
		return authors;
	// the words that join the last author
	std::string joined;
	for (const std::string& word : Words(block)) {
		if (!joined.empty())
			joined += ' ';
		joined += word;
	}
	for (const char* connector : {", and ", ", & ", " and ", " & ", " und ", " et "}) {
		const std::string with = connector;
		size_t at;
		while ((at = joined.find(with)) != std::string::npos)
			joined.replace(at, with.size(), ", ");
	}
	std::vector<std::string> segments;
	for (const std::string& each : SplitOn(joined, ',')) {
		std::string segment = TrimPunctuation(each);
		if (!segment.empty())
			segments.push_back(segment);
	}
	if (segments.empty())
		return authors;

	// "Vaswani, A., Shazeer, N." (a family name and what follows it), "Bornmann, Lutz, and Hans-Dieter Daniel" (the later ones given name first), "A. Vaswani", "Shazeer N"
	for (size_t i = 0; i < segments.size();) {
		if (i + 1 < segments.size() && IsFamilyOnly(segments[i]) && IsGivenNames(segments[i + 1])) {
			authors.push_back(segments[i]);
			i += 2;
			continue;
		}
		std::string family = FamilyOfName(segments[i]);
		if (!family.empty())
			authors.push_back(family);
		i++;
	}
	return authors;
}

struct YearAt {
	int year = 0;
	std::string suffix;
	size_t start = std::string::npos;		///< the first digit
	size_t end = 0;							///< after the year and its suffix
	bool parenthesis = false;				///< "(2017)": it is the year of the publication, not a number in a title
};

/** a year (1500 to 2099), not part of a longer number, with the letter that tells it from another of the same author ("2010a") */
bool
YearAtPosition(const std::string& text, size_t at, YearAt* found)
{
	if (at + 4 > text.size() || !IsDigit(text[at]) || !IsDigit(text[at + 1]) || !IsDigit(text[at + 2]) || !IsDigit(text[at + 3]))
		return false;
	if (at > 0 && (IsDigit(text[at - 1]) || IsLetter(text[at - 1]) || text[at - 1] == '/' || text[at - 1] == '-' || text[at - 1] == '.'))
		return false;
	int year = std::atoi(text.substr(at, 4).c_str());
	if (year < 1500 || year > 2099)
		return false;
	// an end of a range of pages ("pages 1638–1649") is no year
	// (a line may end after the dash: "pages 1914–" and "1925.")
	size_t before = at;
	while (before > 0 && text[before - 1] == ' ')
		before--;
	if (before >= 3 && (StartsWith(text, "\xE2\x80\x93", before - 3) || StartsWith(text, "\xE2\x80\x94", before - 3)))
		return false;
	if (StartsWith(text, "\xE2\x80\x93", at + 4) || StartsWith(text, "\xE2\x80\x94", at + 4))
		return false;
	size_t end = at + 4;
	if (end < text.size() && IsDigit(text[end]))
		return false;
	std::string suffix;
	if (end < text.size() && IsLowerAscii(text[end]) && (end + 1 >= text.size() || !IsLetter(text[end + 1]))) {
		suffix = std::string(1, text[end]);
		end++;
	}
	if (end < text.size() && !std::strchr(" .,;:)]}\xE2\xA0", text[end]) && (unsigned char) text[end] < 0x80)
		return false;
	found->year = year;
	found->suffix = suffix;
	found->start = at;
	found->end = end;
	return true;
}

/** the year of an entry: the one in parentheses ("(2017)", "(2017a)") if there is one, else the first one that is no part of an address */
YearAt
FindYear(const std::string& text)
{
	YearAt found;
	for (size_t i = 0; i + 1 < text.size(); i++) {
		if (text[i] == '(' || text[i] == '[') {
			size_t at = i + 1;
			while (at < text.size() && text[at] == ' ')
				at++;
			if (YearAtPosition(text, at, &found)) {
				found.parenthesis = true;
				return found;
			}
		}
	}
	// (the year that stands alone: the last one, a number in the title ("AI 2027, Apr. 2025") comes before it)
	YearAt last;
	for (size_t i = 0; i + 3 < text.size(); i++) {
		YearAt here;
		if (YearAtPosition(text, i, &here))
			last = here;
	}
	return last;
}

/** a text without its addresses (`https://...`, `doi:...`, `10.1038/...`, `arXiv:...`): what the year and the title are looked for in */
std::string
WithoutAddresses(const std::string& text)
{
	std::vector<std::string> kept;
	for (const std::string& word : Words(text)) {
		std::string lower = LowerAscii(word);
		bool address = StartsWith(lower, "http") || StartsWith(lower, "www.") || StartsWith(lower, "doi:") || StartsWith(lower, "arxiv:") || StartsWith(lower, "ssrn")
			|| StartsWith(lower, "pmid") || (StartsWith(lower, "10.") && lower.find('/') != std::string::npos) || lower.find("doi.org") != std::string::npos;
		if (!address)
			kept.push_back(word);
	}
	return Join(kept, " ");
}

/** The position of a quotation mark that opens the title ("“Attention is all you need,”" or "\"The meaning...\""), or npos. */
size_t
FindOpeningQuote(const std::string& text, size_t* length)
{
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '"') {
			*length = 1;
			return i;
		}
		if (StartsWith(text, "\xE2\x80\x9C", i)) {
			*length = 3;
			return i;
		}
	}
	return std::string::npos;
}

/** Whether the '.' at @p dot ends a sentence: not after an initial ("A."), a title ("Dr."), "vs", "et al" or "St", and a blank (or the end) follows. */
bool
EndsSentence(const std::string& text, size_t dot)
{
	if (text[dot] != '.' && text[dot] != '?' && text[dot] != '!')
		return false;
	if (dot + 1 < text.size() && text[dot + 1] != ' ')
		return false;
	if (text[dot] != '.')
	{
		// ("Bam! born-again networks" goes on; "...a language model? arXiv preprint" and "...? in Proceedings" do not)
		const size_t next = dot + 2;
		const bool venue = StartsWith(text, "arXiv", next) || StartsWith(text, "bioRxiv", next) || StartsWith(text, "medRxiv", next) || StartsWith(text, "in:", next)
			|| (StartsWith(text, "in ", next) && next + 3 < text.size() && IsCapital(text[next + 3]));
		return !(next < text.size() && IsLowerAscii(text[next]) && !venue);
	}
	size_t start = dot;
	while (start > 0 && IsLetter(text[start - 1]))
		start--;
	std::string word = text.substr(start, dot - start);
	if (!word.empty() && CapitalLength(word, 0) == word.size())
		return false;						// an initial
	return !IsAbbreviationDot(text, dot);
}

/** Vancouver: "Vaswani A, Shazeer N, Parmar N, et al. Attention is all you need..." the end of the author block, if the entry has one like it, else npos */
size_t
FindVancouverAuthorEnd(const std::string& text)
{
	// (the block ends at the first ". " after names that all have initials without dots)
	size_t dot = text.find(". ");
	if (dot == std::string::npos || dot > 400)
		return std::string::npos;
	// ("Horace B. Barlow. Possible...", "Daniel D. Johnson, Ayoub El Hanchi, ...": the word after the dot goes on with the names, "Wang L. Short report." has the title there)
	{
		size_t next = dot + 2;
		size_t nextEnd = text.find(' ', next);
		const std::string word = text.substr(next, nextEnd == std::string::npos ? std::string::npos : nextEnd - next);
		if (!word.empty() && (word.back() == ',' || word.back() == '.'))
			return std::string::npos;
	}
	std::string head = text.substr(0, dot);
	if (head.size() > 6 && head.compare(head.size() - 6, 6, " et al") == 0)
		head = TrimPunctuation(head.substr(0, head.size() - 6));
	std::vector<std::string> names = SplitOn(head, ',');
	if (names.empty())
		return std::string::npos;
	for (const std::string& each : names) {
		std::vector<std::string> words = Words(each);
		if (words.size() < 2 || words.back().size() > 3 || words.back().find('.') != std::string::npos)
			return std::string::npos;
		for (char c : words.back()) {
			if (!IsUpperAscii(c))
				return std::string::npos;
		}
		if (!IsCapital(words[0][0]))
			return std::string::npos;
	}
	return dot;
}

}	// namespace


namespace {

/** "(cit. on p. 2)", "(cited on pages 2, 3)": what LaTeX's backref puts after an entry, no part of it */
std::string
RemoveBackReferences(std::string text)
{
	for (const char* marker : {"(cit. on", "(cited on", "(zitiert auf"}) {
		size_t at;
		while ((at = text.find(marker)) != std::string::npos) {
			size_t close = text.find(')', at);
			if (close == std::string::npos || close - at > 60)
				break;
			text.erase(at, close - at + 1);
		}
	}
	return Trim(text);
}

/**
 * Where the journal starts in "Title, Journal of Things 30 " (what stands before the "(2018)" of a list that parts title and journal with a comma, as Elsevier does): the last
 * comma, if the text ends with the number of a volume; npos if it does not.
 */
size_t
JournalStart(const std::string& text)
{
	size_t end = text.size();
	while (end > 0 && text[end - 1] == ' ')
		end--;
	size_t number = end;
	while (number > 0 && IsDigit(text[number - 1]))
		number--;
	if (number == end || end - number > 4 || number == 0 || text[number - 1] != ' ')
		return std::string::npos;
	const size_t comma = text.rfind(", ", number - 1);
	if (comma == std::string::npos || comma == 0 || comma + 2 >= number - 1 || !IsCapital(text[comma + 2]))
		return std::string::npos;
	return comma;
}

/** "..., first edition ed., O’Reilly", "..., 2nd ed.": where the note of the edition starts, or npos */
size_t
EditionStart(const std::string& text)
{
	for (size_t comma = text.find(", "); comma != std::string::npos; comma = text.find(", ", comma + 1)) {
		const std::vector<std::string> words = Words(text.substr(comma + 2, 24));
		if (words.size() < 2 || (words[1] != "edition" && words[1].compare(0, 2, "ed") != 0) || words[1].size() > 8)
			continue;
		const std::string first = LowerAscii(words[0]);
		const bool ordinal = !first.empty() && IsDigit(first[0]) && first.size() <= 4 && !IsDigit(first.back());
		if (ordinal || first == "first" || first == "second" || first == "third" || first == "fourth" || first == "fifth" || first == "revised")
			return comma;
	}
	return std::string::npos;
}

/** a title without what a list in the style of Elsevier runs on with after a comma (the proceedings, the preprint server), without the month that stood before the year, and
 * without punctuation at its ends */
std::string
TrimTitle(const std::string& text)
{
	size_t cut = text.size();
	for (const char* venue : {", in:", ", In:", ", CoRR"}) {
		const size_t found = text.find(venue);
		if (found != std::string::npos && found > 0 && found < cut)
			cut = found;
	}
	cut = std::min(cut, EditionStart(text));
	std::string title = TrimPunctuation(text.substr(0, cut));
	while (!title.empty() && (title.back() == '(' || title.back() == '[' || title.back() == ' '))
		title.pop_back();
	static const char* const months[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "sept", "oct", "nov", "dec", "january", "february", "march", "april", "june",
		"july", "august", "september", "october", "november", "december", nullptr};
	size_t blank = title.find_last_of(' ');
	if (blank != std::string::npos) {
		std::string last = LowerAscii(title.substr(blank + 1));
		if (!last.empty() && last.back() == '.')
			last.pop_back();
		for (int i = 0; months[i] != nullptr; i++) {
			if (last == months[i]) {
				title = TrimPunctuation(title.substr(0, blank));
				break;
			}
		}
	}
	return title;
}

/** Whether a segment between commas can be the name of an author: up to four words that are capitalized, initials, particles or the words that join names. */
bool
IsNameLike(const std::string& segment)
{
	std::vector<std::string> words = Words(segment);
	// ("S. G. Hatch et al." is one name)
	bool etAl = false;
	while (words.size() >= 2 && (words.back() == "al." || words.back() == "al") && words[words.size() - 2] == "et") {
		words.resize(words.size() - 2);
		etAl = true;
	}
	if (etAl && words.empty())
		return true;
	// ("and Wen tau Yih": the last of the authors, with a part of the name in small letters)
	const bool last = words.size() == 4 && (words[0] == "and" || words[0] == "&") && words[2].size() <= 3 && IsCapital(words[1][0]) && IsCapital(words[3][0]);
	if (last)
		return true;
	size_t counted = 0;
	for (const std::string& word : words) {
		const std::string lower = LowerAscii(word);
		if (lower != "and" && lower != "&" && lower != "und")
			counted++;
	}
	if (words.empty() || counted > 4)
		return false;
	for (std::string word : words) {
		while (!word.empty() && std::strchr(".,;", word.back()))
			word.pop_back();
		if (word.empty())
			continue;
		const std::string lower = LowerAscii(word);
		if (lower == "and" || lower == "&" || lower == "und" || lower == "et" || lower == "al" || lower == "jr" || lower == "sr")
			continue;
		if (IsInitials(word) || IsParticle(word) || StartsName(word))
			continue;
		return false;
	}
	return true;
}

/** Where the names at the start of an entry end: the start of the first part (between commas) that is no name, or npos if all of it can be names. */
size_t
NameRunEnd(const std::string& joined)
{
	// ("A and B" are two names: the blank before the word that joins them is a comma, the length stays. Only if what follows can be a name, an "and" of a title stays; from
	// the end, so that "A and B and C" is parted at both)
	std::string text = joined;
	for (const char* connector : {" and ", " & ", " und "}) {
		size_t at = text.rfind(connector);
		while (at != std::string::npos) {
			const size_t comma = text.find(',', at + 1);
			if (IsNameLike(text.substr(at + 1, comma == std::string::npos ? std::string::npos : comma - at - 1)))
				text[at] = ',';
			at = at > 0 ? text.rfind(connector, at - 1) : std::string::npos;
		}
	}
	size_t start = 0, previous = std::string::npos;
	while (start < text.size()) {
		size_t comma = text.find(',', start);
		const size_t end = comma == std::string::npos ? text.size() : comma;
		const std::string segment = text.substr(start, end - start);
		if (!Trim(segment).empty()) {
			if (!IsNameLike(segment)) {
				// ("..., Ontology Design Patterns, in: ...": what stands before "in:" is the title, also when it could be a name)
				return previous != std::string::npos && StartsWithNoCase(Trim(segment), "in:") ? previous : start;
			}
			previous = start;
		}
		if (comma == std::string::npos)
			break;
		start = comma + 1;
		while (start < text.size() && text[start] == ' ')
			start++;
	}
	return std::string::npos;
}

}	// namespace


/**
 * The style of F1000 and Open Research Europe: "Allen AE, Dupont CL, et al.: The title. Journal. 2011; ...". Only if all that stands before the colon are names with initials.
 */
static bool
AuthorsBeforeColon(const std::string& text, ReferenceEntry* entry)
{
	const size_t colon = text.find(": ");
	if (colon == std::string::npos)
		return false;
	std::vector<std::string> families;
	bool etAl = false;
	for (size_t start = 0; start < colon;) {
		size_t end = text.find(", ", start);
		if (end == std::string::npos || end > colon)
			end = colon;
		const std::string name = text.substr(start, end - start);
		start = end + 2;
		if (name == "et al." || name == "et al") {
			etAl = true;
			continue;
		}
		std::vector<std::string> words;
		for (size_t at = 0; at < name.size();) {
			size_t blank = name.find(' ', at);
			if (blank == std::string::npos)
				blank = name.size();
			if (blank > at)
				words.push_back(name.substr(at, blank - at));
			at = blank + 1;
		}
		if (words.size() > 2 && (words.back() == "Jr" || words.back() == "Sr" || words.back() == "Jr." || words.back() == "III"))
			words.pop_back();
		if (words.size() < 2 || words.size() > 5 || !IsInitials(words.back()))
			return false;
		std::string family = words[0];
		for (size_t i = 1; i + 1 < words.size(); i++)
			family += " " + words[i];
		families.push_back(family);
	}
	if (families.empty())
		return false;

	// the title ends with the sentence: not at "E. coli" and not at "U.S. Census"
	size_t from = colon + 2;
	size_t end = text.size();
	for (size_t i = from; i < text.size(); i++) {
		const bool last = i + 1 == text.size();
		if (text[i] != '.' && text[i] != '?' && text[i] != '!')
			continue;
		// ("Title.[Dataset].2022" has no blank)
		if (!last && text[i + 1] != '[' && (text[i + 1] != ' ' || (i + 2 < text.size() && std::islower((unsigned char) text[i + 2]))))
			continue;
		const size_t blank = text.rfind(' ', i);
		const std::string word = text.substr(blank + 1, i - blank - 1);
		if (text[i] == '.' && (word.size() < 2 || word.find('.') != std::string::npos))
			continue;
		end = text[i] == '.' ? i : i + 1;
		break;
	}
	const std::string title = SqueezeBlanks(text.substr(from, end - from));
	if (title.empty())
		return false;
	entry->authors = families;
	entry->etAl = etAl;
	entry->title = title;

	// the year stands behind the journal or the publisher, "Nature. 2011; 473(7346)", "New York,1983;": a volume in brackets can look like a year, this is the place that counts
	for (size_t i = end; i + 4 <= text.size(); i++) {
		if (!std::isdigit((unsigned char) text[i]) || !std::isdigit((unsigned char) text[i + 1]) || !std::isdigit((unsigned char) text[i + 2])
				|| !std::isdigit((unsigned char) text[i + 3]))
			continue;
		const size_t before = i > 0 && text[i - 1] == ' ' ? i - 1 : i;
		const int value = std::atoi(text.substr(i, 4).c_str());
		const char after = i + 4 < text.size() ? text[i + 4] : '.';
		if (before > 0 && (text[before - 1] == '.' || text[before - 1] == ',') && (after == ';' || after == '.') && value >= 1500 && value < 2100) {
			entry->year = value;
			entry->yearSuffix.clear();
			break;
		}
	}
	return true;
}


ReferenceEntry
ParseReferenceTag(const std::string& content)
{
	if (content.compare(0, 9, "citation_") != 0)
		return ParseReferenceEntry(content);

	// "citation_journal_title=Nature; citation_title=Deep learning; citation_author=Y LeCun; ..." (a value may hold a semicolon: a field starts at "citation_")
	ReferenceEntry entry;
	std::string venue, authors, doi;
	for (size_t start = 0; start < content.size();) {
		size_t end = content.find("; citation_", start);
		if (end == std::string::npos)
			end = content.size();
		const std::string field = content.substr(start, end - start);
		start = end + 2;
		const size_t equals = field.find('=');
		if (equals == std::string::npos)
			continue;
		const std::string name = field.substr(0, equals);
		std::string value = SqueezeBlanks(field.substr(equals + 1));
		while (!value.empty() && (value.back() == ';' || value.back() == ' '))
			value.pop_back();
		if (value.empty())
			continue;
		if (name == "citation_title") {
			entry.title = value;
		} else if (name == "citation_author") {
			authors += (authors.empty() ? "" : ", ") + value;
			// ("LeCun, Y" or "Y LeCun")
			const size_t comma = value.find(',');
			const std::string family = comma != std::string::npos ? value.substr(0, comma) : FamilyName(value);
			if (!family.empty())
				entry.authors.push_back(family);
		} else if (name == "citation_publication_date" || name == "citation_year" || name == "citation_date") {
			if (entry.year == 0)
				entry.year = std::atoi(value.c_str());
		} else if (name == "citation_journal_title" || name == "citation_inbook_title" || name == "citation_conference_title") {
			venue = value;
		} else if (name == "citation_doi") {
			doi = value;
		}
	}
	const std::vector<std::string> dois = FindDois(doi);
	if (!dois.empty())
		entry.doi = dois[0];
	// as a list would print it: what Crossref is asked with, if there is no DOI
	for (const std::string& part : {authors, entry.title, venue, entry.year > 0 ? std::to_string(entry.year) : std::string()}) {
		if (!part.empty())
			entry.raw += (entry.raw.empty() ? "" : ". ") + part;
	}
	return entry;
}


ReferenceEntry
ParseReferenceEntry(const std::string& text)
{
	ReferenceEntry entry;
	entry.raw = RemoveBackReferences(SqueezeBlanks(text));
	const std::string& raw = entry.raw;

	std::vector<std::string> dois = FindDois(raw);
	if (!dois.empty())
		entry.doi = dois[0];
	std::vector<std::string> arxiv = FindArxivIds(raw);
	if (!arxiv.empty())
		entry.arxivId = arxiv[0];
	entry.url = CitedAddress(raw);

	// the year and the title are looked for in the text without addresses and without the day it was read ("Accessed 10 September 2026"); the positions are those of this text
	std::string clean = WithoutAddresses(raw);
	for (const char* marker : {"Accessed", "accessed", "Retrieved", "retrieved", "Last visited", "Zugriff"}) {
		size_t at = clean.find(marker);
		if (at != std::string::npos && at > 0)
			clean.resize(at);
	}
	// "cf.", "see also": no part of the entry
	clean = WithoutCitationSignals(clean);
	// "ibid.", "op. cit.": what an earlier entry says. "idem": another work of its authors, whose name is not here
	size_t backAt = std::string::npos;
	entry.backReference = BackReferenceOf(clean, &backAt);
	if (entry.backReference == BackReference::kSameWork)
		return entry;
	if (entry.backReference == BackReference::kEarlierWork) {
		std::string name = clean.substr(0, backAt);
		name = TrimPunctuation(name.substr(0, name.find('(')));
		entry.authors = AuthorsOfBlock(name, &entry.etAl);
		return entry;
	}
	if (entry.backReference == BackReference::kSameAuthor)
		clean = "Anon. " + WithoutSameAuthor(clean);
	// "and 12 others" and its like, where authors stand (a title may end so too): written "et al."
	size_t phraseFrom = 0, phraseStart = 0, phraseLength = 0;
	while (FindFurtherAuthors(clean, phraseFrom, &phraseStart, &phraseLength)) {
		const std::string before = TrimPunctuation(clean.substr(0, phraseStart));
		if (before.empty() || NameRunEnd(before) != std::string::npos)
			break;
		if (phraseStart + phraseLength < clean.size() && clean[phraseStart + phraseLength] == '.')
			phraseLength++;
		clean.replace(phraseStart, phraseLength, "et al.");
		phraseFrom = phraseStart + 6;
	}
	YearAt year = FindYear(clean);
	// "(n.d.)", "(in press)": in the place of the year
	size_t dateStart = 0, dateEnd = 0;
	if (FindDatePlaceholder(clean, &dateStart, &dateEnd) && (year.start == std::string::npos || dateStart < year.start)) {
		year = YearAt();
		year.start = dateStart + 1;
		year.end = dateEnd;
		year.parenthesis = true;
	}
	entry.year = year.year;
	entry.yearSuffix = year.suffix;

	if (AuthorsBeforeColon(clean, &entry))
		return entry;

	// the end of the authors
	size_t quoteLength = 0;
	const size_t quote = FindOpeningQuote(clean, &quoteLength);
	size_t authorEnd = FindVancouverAuthorEnd(clean);
	const bool vancouver = authorEnd != std::string::npos;
	if (!vancouver) {
		authorEnd = clean.size();
		if (quote != std::string::npos)
			authorEnd = quote;
		if (year.start != std::string::npos) {
			size_t yearBlock = year.parenthesis ? clean.find_last_of("([", year.start) : year.start;
			if (yearBlock != std::string::npos && yearBlock < authorEnd)
				authorEnd = yearBlock;
		}
		for (size_t i = 0; i < authorEnd; i++) {
			if (EndsSentence(clean, i)) {
				authorEnd = i;
				break;
			}
		}
	}
	// "A. M. Turing, Intelligent machinery, a heretical theory, 1951": the authors are the names, the title starts with the first part that is no name
	if (!vancouver) {
		const size_t run = NameRunEnd(clean.substr(0, authorEnd));
		if (run != std::string::npos)
			authorEnd = run;
	}
	// (an entry that has no year, no quote and no sentence has only its authors: not an entry that can be read)
	std::string block = clean.substr(0, std::min(authorEnd, clean.size()));
	if (authorEnd >= clean.size())
		block.clear();
	entry.authors = AuthorsOfBlock(block, &entry.etAl);
	if (entry.backReference == BackReference::kSameAuthor)
		entry.authors.clear();

	// the title: after the authors (and the year, if it is there), up to the end of the sentence, or between the quotation marks
	size_t at = authorEnd;
	if (at >= clean.size())
		return entry;
	if (quote != std::string::npos && at == quote) {
		size_t from = quote + quoteLength;
		size_t close = std::string::npos;
		for (size_t i = from; i < clean.size(); i++) {
			if (clean[i] == '"' || StartsWith(clean, "\xE2\x80\x9D", i)) {
				close = i;
				break;
			}
		}
		entry.title = TrimPunctuation(clean.substr(from, close == std::string::npos ? std::string::npos : close - from));
		return entry;
	}
	// past the separator, then past the year
	auto skipSeparators = [&](size_t position) {
		while (position < clean.size() && (clean[position] == ' ' || clean[position] == '.' || clean[position] == ',' || clean[position] == ':' || clean[position] == ')'))
			position++;
		return position;
	};
	at = skipSeparators(at);
	if (clean[at] == '(' && at > authorEnd) {
		size_t close = clean.find(')', at);
		if (close != std::string::npos && close - at < 12)
			at = skipSeparators(close + 1);
	}
	if (clean[authorEnd] == '(' || (authorEnd + 1 == year.start && clean[authorEnd] == '[')) {
		size_t close = clean.find(clean[authorEnd] == '(' ? ')' : ']', authorEnd);
		at = skipSeparators(close == std::string::npos ? clean.size() : close + 1);
	} else {
		YearAt here;
		if (YearAtPosition(clean, at, &here))
			at = skipSeparators(here.end);
	}
	if (at >= clean.size())
		return entry;
	// (a quoted title after the year: Chicago, `Garfield, E. 2003. "The meaning of the impact factor."`)
	size_t afterQuoteLength = 0;
	if (clean[at] == '"' || StartsWith(clean, "\xE2\x80\x9C", at)) {
		afterQuoteLength = clean[at] == '"' ? 1 : 3;
		size_t from = at + afterQuoteLength, close = std::string::npos;
		for (size_t i = from; i < clean.size(); i++) {
			if (clean[i] == '"' || StartsWith(clean, "\xE2\x80\x9D", i)) {
				close = i;
				break;
			}
		}
		entry.title = TrimPunctuation(clean.substr(from, close == std::string::npos ? std::string::npos : close - from));
		if (!entry.title.empty() && entry.title.back() == '.')
			entry.title.pop_back();
		return entry;
	}
	size_t end = clean.size();
	for (size_t i = at; i < clean.size(); i++) {
		if (EndsSentence(clean, i)) {
			end = clean[i] == '.' ? i : i + 1;
			while (clean[i] == '.' && end > at && clean[end - 1] == '.')		// ("Disagreement.. In AIRWeb")
				end--;
			break;
		}
	}
	// (a title that ends where the year comes: "Title, Sep. 2026 (cit. on p. 2)")
	if (year.start != std::string::npos && year.start > at && year.start < end)
		end = year.start;
	// (title, journal and volume parted by commas: "Wikidata: a free knowledge base, Communications of the ACM 57 (2014)"; the dots of "ACM Trans. Knowl." end nothing there)
	size_t before = at;
	while (before > 0 && clean[before - 1] == ' ')
		before--;
	if (year.parenthesis && year.start > at && before > 0 && clean[before - 1] == ',') {
		const size_t open = clean.find_last_of("([", year.start);
		const size_t journal = open != std::string::npos && open > at ? JournalStart(clean.substr(at, open - at)) : std::string::npos;
		if (journal != std::string::npos)
			end = at + journal;
	}
	entry.title = TrimTitle(clean.substr(at, end - at));
	return entry;
}


// ---- the list

namespace {

/** the headings of a reference list, folded (see FoldName) */
const std::set<std::string> kListHeadings = {"references", "reference", "bibliography", "works cited", "literature cited", "literature", "references and notes",
	"literaturverzeichnis", "literatur", "bibliographie", "referencias", "bibliografia", "referenzen", "quellen", "quellenverzeichnis", "reference list", "cited literature"};

bool
IsRomanNumeral(const std::string& word)
{
	for (char c : word) {
		if (c != 'i' && c != 'v' && c != 'x')
			return false;
	}
	return !word.empty();
}

bool
IsListHeading(const std::string& line)
{
	if (line.size() > 40)
		return false;
	std::vector<std::string> words = Words(FoldName(line));
	// ("7 References", "VII. References")
	while (words.size() > 1 && (IsRomanNumeral(words[0]) || std::isdigit((unsigned char) words[0][0])))
		words.erase(words.begin());
	return kListHeadings.count(Join(words, " ")) > 0;
}

bool
EndsList(const std::string& line)
{
	if (line.size() > 60)
		return false;
	std::string folded = FoldName(line);
	for (const char* marker : {"appendix", "appendices", "supplementary", "supplemental", "anhang", "annex", "about the authors", "author biographies"}) {
		if (StartsWith(folded, marker))
			return true;
	}
	return false;
}

/** a line that is only a page number ("12", "Page 3") */
bool
IsPageNumber(const std::string& line)
{
	std::string trimmed = Trim(line);
	if (trimmed.empty() || trimmed.size() > 8)
		return false;
	if (StartsWithNoCase(trimmed, "page "))
		trimmed = Trim(trimmed.substr(5));
	for (char c : trimmed) {
		if (!IsDigit(c))
			return false;
	}
	return !trimmed.empty();
}

struct Marker {
	size_t line;
	int number;
	size_t textStart;
};

/** the numbered entries of a list: `[1] ...` or `1. ...`, the numbers in order from 1 (a number in the text of an entry is no marker) */
std::vector<Marker>
NumberedMarkers(const std::vector<std::string>& lines, bool bracket)
{
	std::vector<Marker> markers;
	int last = 0;
	for (size_t i = 0; i < lines.size(); i++) {
		const std::string& line = lines[i];
		size_t at = 0;
		if (bracket) {
			if (line.empty() || line[0] != '[')
				continue;
			at = 1;
		}
		size_t digitsStart = at;
		while (at < line.size() && IsDigit(line[at]))
			at++;
		if (at == digitsStart || at - digitsStart > 3)
			continue;
		int number = std::atoi(line.substr(digitsStart, at - digitsStart).c_str());
		if (bracket) {
			if (at >= line.size() || line[at] != ']')
				continue;
			at++;
		} else {
			if (at >= line.size() || (line[at] != '.' && line[at] != ')'))
				continue;
			at++;
			if (at >= line.size() || line[at] != ' ')
				continue;
		}
		if (number != last + 1)
			continue;
		size_t textStart = at;
		while (textStart < line.size() && line[textStart] == ' ')
			textStart++;
		markers.push_back({i, number, textStart});
		last = number;
	}
	return markers;
}

/** the label of a list in the alpha style at the start of a line: "[ADG+16] Marcin..." gives "ADG+16" and where the text starts; "" if the line has none ("[12]" is a number) */
std::string
LabelMarker(const std::string& line, size_t* textStart)
{
	if (line.size() < 6 || line[0] != '[' || !IsCapital(line[1]))
		return "";
	const size_t close = line.find(']');
	if (close == std::string::npos || close < 4 || close > 12)
		return "";
	const std::string inner = line.substr(1, close - 1);
	size_t end = inner.size();
	if (IsLowerAscii(inner[end - 1]))
		end--;
	if (end < 3 || !IsDigit(inner[end - 1]) || !IsDigit(inner[end - 2]))
		return "";
	for (size_t i = 0; i + 2 < end; i++) {
		if (!IsLetter(inner[i]) && inner[i] != '+')
			return "";
	}
	size_t at = close + 1;
	while (at < line.size() && line[at] == ' ')
		at++;
	if (at == close + 1 || at >= line.size())
		return "";
	*textStart = at;
	return inner;
}

/** Whether a line can start an entry of an author-year list, and how sure that is: 2 = "Vaswani, A." or "Garfield, Eugene", 1 = "A. Vaswani" or "Ashish Vaswani,", 0 = no */
int
StartsLikeAuthor(const std::string& line)
{
	if (line.empty() || !IsCapital(line[0]))
		return 0;
	// the family name first: one or two capitalized words (and particles), a comma, initials or a given name
	size_t comma = line.find(',');
	if (comma != std::string::npos && comma <= 40) {
		std::string family = line.substr(0, comma);
		std::string rest = Trim(line.substr(comma + 1));
		std::vector<std::string> restWords = Words(rest);
		if (IsFamilyOnly(family) && !restWords.empty() && (IsInitials(restWords[0]) || (IsCapital(restWords[0][0]) && restWords[0].size() > 1 && IsLowerAscii(restWords[0][1]))))
			return 2;
	}
	// initials first: "A. Vaswani", "J.-P. Sartre"
	std::vector<std::string> words = Words(line);
	if (words.size() >= 2 && IsInitials(words[0]) && words[0].find('.') != std::string::npos && IsCapital(words[1][0]))
		return 1;
	// given name first: "Ashish Vaswani, Noam Shazeer"
	if (words.size() >= 2 && comma != std::string::npos && comma <= 40 && IsCapital(words[0][0]) && IsCapital(words[1][0]) && words[1].back() != ',' ) {
		return 1;
	}
	// given name and family name, then the next author: "Daniel Cer, Mona Diab, Eneko Agirre," (the list goes on in the next lines; the entry before has ended, which the caller checks)
	if (words.size() >= 2 && comma != std::string::npos && comma <= 40 && words[1].back() == ',' && IsCapital(words[0][0]) && IsCapital(words[1][0]) && IsLowerAscii(words[0][1])) {
		// (or the line ends there: the names are one to a line)
		if (words.size() == 2)
			return 1;
		const std::string& next = words[2];
		if (next == "and" || next == "&" || (IsCapital(next[0]) && next.size() > 1 && IsLowerAscii(next[1])))
			return 1;
	}
	// given name first, no comma: "Piotr Nowak. 2018. Title", "Ravi Subramahmian. 2015."
	for (size_t i = 3; i + 4 <= line.size() && i < 90; i++) {
		YearAt year;
		if (line[i - 1] == ' ' && line[i - 2] == '.' && YearAtPosition(line, i, &year)) {
			bool names = true;
			for (const std::string& word : Words(line.substr(0, i - 2))) {
				std::string bare = word;
				while (!bare.empty() && bare.back() == ',')
					bare.pop_back();
				if (!(IsCapital(bare[0]) || IsParticle(bare) || bare == "and" || bare == "&" || bare == "und"))
					names = false;
			}
			return names ? 1 : 0;
		}
	}
	return 0;
}

bool
LooksComplete(const std::string& text)
{
	if (text.empty())
		return false;
	// ("Jeff Z." at the end of a line: the names go on in the next one)
	if (text.size() >= 2 && text.back() == '.' && IsUpperAscii(text[text.size() - 2]) && (text.size() == 2 || !IsLetter(text[text.size() - 3])))
		return false;
	char last = text.back();
	return last == '.' || last == ')' || IsDigit(last) || last == ']' || last == '?' || last == '!' || last == '"' || StartsWith(text.substr(text.size() > 3 ? text.size() - 3 : 0), "\xE2\x80\x9D");
}

}	// namespace


namespace {

std::vector<ReferenceEntry>
SplitReferenceList(const std::string& listText, bool* numberedOut)
{
	std::vector<ReferenceEntry> entries;
	std::vector<std::string> lines;
	for (const std::string& each : Lines(listText)) {
		std::string line = Trim(each);
		if (!line.empty() && !IsPageNumber(line))
			lines.push_back(line);
	}
	// a line that is at the top or bottom of several pages (a running head) is no part of an entry
	std::map<std::string, int> seen;
	for (const std::string& line : lines)
		seen[line]++;
	std::vector<std::string> kept;
	for (const std::string& line : lines) {
		if (line.size() < 100 && seen[line] >= 3 && StartsLikeAuthor(line) == 0 && line[0] != '[' && !IsDigit(line[0]))
			continue;
		kept.push_back(line);
	}
	lines = kept;
	if (numberedOut != nullptr)
		*numberedOut = false;
	if (lines.empty())
		return entries;

	std::vector<Marker> bracket = NumberedMarkers(lines, true), dotted = NumberedMarkers(lines, false);
	const std::vector<Marker>& markers = bracket.size() >= dotted.size() ? bracket : dotted;
	if (markers.size() >= 2) {
		if (numberedOut != nullptr)
			*numberedOut = true;
		for (size_t m = 0; m < markers.size(); m++) {
			size_t endLine = m + 1 < markers.size() ? markers[m + 1].line : lines.size();
			std::vector<std::string> part;
			part.push_back(lines[markers[m].line].substr(markers[m].textStart));
			for (size_t i = markers[m].line + 1; i < endLine; i++)
				part.push_back(lines[i]);
			ReferenceEntry entry = ParseReferenceEntry(JoinLines(part));
			entry.number = markers[m].number;
			entries.push_back(entry);
		}
		return entries;
	}

	// labels ([ADG+16], the alpha style): an entry starts at its label
	{
		std::vector<std::pair<size_t, std::pair<std::string, size_t>>> labelled;			// line, label, where the text starts
		for (size_t i = 0; i < lines.size(); i++) {
			size_t textStart = 0;
			const std::string label = LabelMarker(lines[i], &textStart);
			if (!label.empty())
				labelled.push_back({i, {label, textStart}});
		}
		if (labelled.size() >= 4) {
			for (size_t m = 0; m < labelled.size(); m++) {
				const size_t endLine = m + 1 < labelled.size() ? labelled[m + 1].first : lines.size();
				std::vector<std::string> part;
				part.push_back(lines[labelled[m].first].substr(labelled[m].second.second));
				for (size_t i = labelled[m].first + 1; i < endLine; i++)
					part.push_back(lines[i]);
				ReferenceEntry entry = ParseReferenceEntry(JoinLines(part));
				entry.label = labelled[m].second.first;
				entries.push_back(entry);
			}
			return entries;
		}
	}

	// author-year: an entry starts where a line starts like an author and the line before it has ended
	size_t longest = 0;
	for (const std::string& line : lines)
		longest = std::max(longest, line.size());
	std::vector<std::vector<std::string>> parts;
	for (size_t i = 0; i < lines.size(); i++) {
		bool start = parts.empty();
		if (!start) {
			const std::string& before = lines[i - 1];
			int sure = StartsLikeAuthor(lines[i]);
			// (an entry ends on a line that is not full; a strong start is enough when the entry before is complete)
			if (sure == 2 && LooksComplete(before))
				start = true;
			else if (sure == 1 && LooksComplete(before) && before.size() < longest * 9 / 10)
				start = true;
		}
		if (start)
			parts.emplace_back();
		parts.back().push_back(lines[i]);
	}
	for (const std::vector<std::string>& part : parts) {
		ReferenceEntry entry = ParseReferenceEntry(JoinLines(part));
		// (a chunk without a year or an author is the end of a page, a footnote: not an entry)
		if (entry.authors.empty() && entry.year == 0 && entry.doi.empty() && entry.backReference == BackReference::kNone)
			continue;
		entries.push_back(entry);
	}
	return entries;
}


/** the work that an entry stands for, taken from the one that says it in full; what the entry itself says stays */
void
TakeWork(const ReferenceEntry& from, ReferenceEntry* entry)
{
	entry->authors = from.authors;
	entry->etAl = from.etAl;
	entry->year = from.year;
	entry->yearSuffix = from.yearSuffix;
	entry->title = from.title;
	entry->doi = from.doi;
	entry->arxivId = from.arxivId;
	entry->url = from.url;
}

/** "ibid.", "idem" and "op. cit." point at entries before them */
void
ResolveBackReferences(std::vector<ReferenceEntry>& entries)
{
	for (size_t i = 0; i < entries.size(); i++) {
		ReferenceEntry& entry = entries[i];
		if (entry.backReference == BackReference::kSameWork && i > 0 && !entries[i - 1].title.empty()) {
			TakeWork(entries[i - 1], &entry);
		} else if (entry.backReference == BackReference::kSameAuthor && i > 0) {
			entry.authors = entries[i - 1].authors;
			entry.etAl = entries[i - 1].etAl;
		} else if (entry.backReference == BackReference::kEarlierWork && !entry.authors.empty()) {
			// only if there is just one work of this author before: nothing is guessed
			const std::string wanted = FoldName(entry.authors.front());
			const ReferenceEntry* found = nullptr;
			bool several = false;
			for (size_t j = 0; j < i; j++) {
				const ReferenceEntry& other = entries[j];
				if (other.title.empty() || other.authors.empty() || FoldName(other.authors.front()) != wanted)
					continue;
				several = several || (found != nullptr && FoldName(found->title) != FoldName(other.title));
				found = &other;
			}
			if (found != nullptr && !several)
				TakeWork(*found, &entry);
		}
	}
}

}	// namespace


std::vector<ReferenceEntry>
ParseReferenceList(const std::string& listText, bool* numbered)
{
	std::vector<ReferenceEntry> entries = SplitReferenceList(listText, numbered);
	ResolveBackReferences(entries);
	return entries;
}


// ---- the citations in the text

namespace {

struct EntryIndex {
	std::map<int, size_t> byNumber;
};

/** the entry for the first author and the year, or -1 if there is none or more than one (nothing is guessed) */
int
MatchEntry(const std::vector<ReferenceEntry>& entries, const std::string& family, int year, const std::string& suffix)
{
	const std::string wanted = LastWord(family);
	if (wanted.empty())
		return -1;
	int found = -1;
	for (size_t i = 0; i < entries.size(); i++) {
		const ReferenceEntry& entry = entries[i];
		if (entry.authors.empty() || LastWord(entry.authors[0]) != wanted)
			continue;
		if (year > 0 && entry.year != year)
			continue;
		if (!suffix.empty() && entry.yearSuffix != suffix)
			continue;
		if (found >= 0)
			return -1;
		found = (int) i;
	}
	return found;
}

/** the family name that ends a text: "as shown by Smith" is "Smith", "see van der Maaten" is "van der Maaten"; "" if it ends with no name */
std::string
FamilyAtEnd(const std::string& text)
{
	std::vector<std::string> words = Words(text);
	while (!words.empty() && words.back().size() > 1 && std::strchr(",;:.", words.back().back()) != nullptr && words.back() != "al.")
		words.back().pop_back();
	if (words.empty() || words.back().empty())
		return "";
	std::string last = words.back();
	// ("Smith's")
	if (last.size() > 2 && (last.compare(last.size() - 2, 2, "'s") == 0))
		last.resize(last.size() - 2);
	else if (last.size() > 4 && last.compare(last.size() - 4, 4, "\xE2\x80\x99s") == 0)
		last.resize(last.size() - 4);
	if (!StartsName(last) || IsInitials(last))
		return "";
	std::vector<std::string> family{last};
	for (size_t i = words.size() - 1; i > 0 && IsParticle(words[i - 1]); i--)
		family.insert(family.begin(), words[i - 1]);
	return Join(family, " ");
}

/** the first author of a text that ends with the names of authors: "... as Smith and Jones", "Vaswani et al.", "Smith" */
std::string
FirstAuthorAtEnd(std::string text)
{
	text = WithEtAl(Trim(text));
	size_t etAl = text.rfind(" et al");
	if (etAl != std::string::npos && text.find_first_not_of(" .,", etAl + 6) == std::string::npos)
		return FamilyAtEnd(text.substr(0, etAl));
	std::string family = FamilyAtEnd(text);
	if (family.empty())
		return "";
	// the name before "and", "&", "und": that one is the first author
	size_t cut = text.rfind(family);
	std::string before = Trim(text.substr(0, cut));
	for (const char* connector : {" and", " &", " und"}) {
		size_t length = std::strlen(connector);
		if (before.size() >= length && before.compare(before.size() - length, length, connector) == 0) {
			std::string first = FamilyAtEnd(before.substr(0, before.size() - length));
			return first.empty() ? family : first;
		}
	}
	return family;
}

/** the first author in the text of a citation ("Vaswani et al.", "Smith and Jones", "van der Maaten"), "" if there is none */
std::string
FirstAuthorOfCite(const std::string& text)
{
	std::string cut = WithEtAl(text);
	// (a list with commas: "Devlin, Chang, Lee, & Toutanova": the first one)
	size_t comma = cut.find(',');
	if (comma != std::string::npos && comma > 0)
		cut = cut.substr(0, comma);
	size_t etAl = cut.find(" et al");
	if (etAl != std::string::npos)
		cut = cut.substr(0, etAl);
	for (const char* connector : {" and ", " & ", " und "}) {
		size_t at = cut.find(connector);
		if (at != std::string::npos)
			cut = cut.substr(0, at);
	}
	// (a lead-in: "see", "e.g.", "as shown in")
	return FamilyAtEnd(cut);
}

struct Cite {
	std::string family;
	int year = 0;
	std::string suffix;
	Pinpoint pinpoint;
	std::string marker;
};

/**
 * One citation of a group: "Vaswani et al., 2017, p. 46", "Smith and Jones 2010a: 12", "2017, pp. 3-5" (narrative: the author is the name in front of the group), "Subramahmian, p46ff" (no year,
 * a pinpoint). @p narrative is the family name before the group. @return false if it is no citation.
 */
bool
ParseCite(const std::string& part, const std::string& narrative, const std::string& narrativeText, Cite* cite)
{
	std::string text = Trim(WithoutCitationSignals(Trim(part)));
	if (text.empty())
		return false;
	YearAt year;
	size_t yearAt = std::string::npos;
	for (size_t i = 0; i + 3 < text.size(); i++) {
		if (YearAtPosition(text, i, &year)) {
			yearAt = i;
			break;
		}
	}
	std::string authorText;
	if (yearAt != std::string::npos) {
		authorText = TrimPunctuation(text.substr(0, yearAt));
		cite->year = year.year;
		cite->suffix = year.suffix;
		cite->pinpoint = ParsePinpoint(TrimPunctuation(text.substr(year.end)), true);
		if (authorText.empty()) {
			cite->family = narrative;
			authorText = narrativeText;
		} else {
			cite->family = FirstAuthorOfCite(authorText);
		}
		if (cite->family.empty())
			return false;
		cite->marker = authorText + " " + std::to_string(year.year) + year.suffix;
		return true;
	}
	// no year: a name and a pinpoint ("Subramahmian, p46ff")
	size_t comma = text.find(',');
	if (comma == std::string::npos)
		return false;
	authorText = Trim(text.substr(0, comma));
	Pinpoint pinpoint = ParsePinpoint(text.substr(comma + 1));
	if (pinpoint.IsEmpty() || authorText.empty())
		return false;
	cite->family = FirstAuthorOfCite(authorText);
	cite->pinpoint = pinpoint;
	cite->marker = authorText;
	return !cite->family.empty();
}

/** the end of the group that starts at @p open, in the same line of text, or npos */
size_t
FindClose(const std::string& text, size_t open)
{
	char close = text[open] == '(' ? ')' : text[open] == '[' ? ']' : '}';
	for (size_t i = open + 1; i < text.size() && i - open < 300; i++) {
		if (text[i] == close)
			return i;
		if (text[i] == text[open])
			return std::string::npos;		// (nested)
	}
	return std::string::npos;
}

void
FindNumberedCitations(const std::string& text, int page, const ParsedReferences& parsed, const EntryIndex& index, const char* openers, std::vector<TextCitation>* out)
{
	for (size_t open = text.find_first_of(openers); open != std::string::npos; open = text.find_first_of(openers, open + 1)) {
		size_t close = FindClose(text, open);
		if (close == std::string::npos || close == open + 1)
			continue;
		std::string content = text.substr(open + 1, close - open - 1);
		if (!IsDigit(content[0]))
			continue;
		// (a number in parentheses is a citation only as a plain list of numbers: "(1)", "(2, 3)", "(4-6)", never "(1999)" or "(p. 3)")
		if (text[open] == '(') {
			bool plain = true;
			for (size_t i = 0; i < content.size(); i++) {
				const bool dash = StartsWith(content, "\xE2\x80\x93", i);
				if (!IsDigit(content[i]) && !std::strchr(", -", content[i]) && !dash && !((unsigned char) content[i] >= 0x80 && i > 0))
					plain = false;
			}
			if (!plain)
				continue;
		}
		std::vector<std::pair<int, Pinpoint>> found;			// number, pinpoint
		bool valid = true;
		int lastStart = -1;
		for (const std::string& each : SplitOn(content, ';')) {
			for (const std::string& token : SplitOn(each, ',')) {
				std::string item = Trim(token);
				if (item.empty())
					continue;
				Cursor cursor(item, 0);
				int from = 0, to = 0;
				if (IsDigit(item[0]) && ReadNumber(&cursor, &from)) {
					size_t digits = 0;
					Cursor afterFrom = cursor;
					if (SkipRangeSeparator(&cursor) && ReadNumber(&cursor, &to, &digits)) {
						// a range of numbers: [1-3]
						if (to < from || to - from > 40) {
							valid = false;
							break;
						}
					} else {
						cursor = afterFrom;
						to = from;
					}
					cursor.SkipBlanks();
					if (!cursor.End()) {
						// (a number with a pinpoint after it: "46 ff" is no citation)
						valid = false;
						break;
					}
					for (int n = from; n <= to; n++)
						found.push_back({n, Pinpoint()});
					lastStart = (int) found.size() - 1;
				} else {
					Pinpoint pinpoint = ParsePinpoint(item);
					if (pinpoint.IsEmpty() || lastStart < 0 || lastStart != (int) found.size() - 1) {
						valid = false;
						break;
					}
					found.back().second = pinpoint;
				}
			}
			if (!valid)
				break;
		}
		if (!valid || found.empty())
			continue;
		// "[4]-[6]": the numbers between the two groups are cited too
		{
			Cursor after(text, close + 1);
			if (SkipRangeSeparator(&after) && after.Peek() == '[' && IsDigit(after.Peek(1))) {
				after.at++;
				int next = 0;
				if (ReadNumber(&after, &next) && after.Peek() == ']' && next > found.back().first + 1 && next - found.back().first <= 40) {
					for (int n = found.back().first + 1; n < next; n++)
						found.push_back({n, Pinpoint()});
				}
			}
		}
		for (const auto& each : found) {
			auto entry = index.byNumber.find(each.first);
			if (entry == index.byNumber.end())
				continue;
			TextCitation citation;
			citation.entry = (int) entry->second;
			citation.page = page;
			citation.marker = (text[open] == '(' ? "(" : "[") + std::to_string(each.first) + (text[open] == '(' ? ")" : "]");
			citation.pinpoint = each.second;
			out->push_back(citation);
		}
		open = close;
	}
	(void) parsed;
}

/** the places that cite entries with labels: "[BCFL13]", "[ADG+16, BHT+20]", with a pinpoint after the label ("[BCFL13, p. 5]") */
void
FindLabelCitations(const std::string& text, int page, const std::vector<ReferenceEntry>& entries, std::vector<TextCitation>* out)
{
	std::map<std::string, size_t> byLabel;
	for (size_t i = 0; i < entries.size(); i++) {
		if (!entries[i].label.empty())
			byLabel[entries[i].label] = i;
	}
	for (size_t open = text.find('['); open != std::string::npos; open = text.find('[', open + 1)) {
		const size_t close = text.find(']', open);
		if (close == std::string::npos || close - open > 160)
			continue;
		std::vector<std::pair<std::string, Pinpoint>> found;
		bool valid = true;
		for (const std::string& each : SplitOn(text.substr(open + 1, close - open - 1), ';')) {
			for (const std::string& token : SplitOn(each, ',')) {
				std::string item = Trim(token);
				std::string joined;
				for (char letter : item)
					joined += letter == '\n' ? ' ' : letter;
				item = Trim(joined);
				if (item.empty())
					continue;
				if (byLabel.count(item)) {
					found.push_back({item, Pinpoint()});
					continue;
				}
				Pinpoint pinpoint = ParsePinpoint(item);
				if (found.empty() || pinpoint.IsEmpty() || !found.back().second.IsEmpty()) {
					valid = false;
					break;
				}
				found.back().second = pinpoint;
			}
			if (!valid)
				break;
		}
		if (!valid || found.empty())
			continue;
		for (const auto& each : found) {
			TextCitation citation;
			citation.entry = (int) byLabel[each.first];
			citation.page = page;
			citation.marker = "[" + each.first + "]";
			citation.pinpoint = each.second;
			out->push_back(citation);
		}
		open = close;
	}
}

void
FindAuthorYearCitations(const std::string& text, int page, const std::vector<ReferenceEntry>& entries, std::vector<TextCitation>* out)
{
	for (size_t open = 0; open < text.size(); open++) {
		if (text[open] != '(' && text[open] != '[' && text[open] != '{')
			continue;
		size_t close = FindClose(text, open);
		if (close == std::string::npos)
			continue;
		std::string content = text.substr(open + 1, close - open - 1);
		// the name in front of a group that has only the year: "Vaswani et al. (2017)", "Smith and Jones (2010, p. 3)"
		std::string narrative, narrativeText;
		const size_t lookBack = open > 100 ? open - 100 : 0;
		const std::string before = text.substr(lookBack, open - lookBack);
		bool narrativeOnly = false;
		{
			Cursor cursor(content, 0);
			cursor.SkipBlanks();
			YearAt probe;
			narrativeOnly = YearAtPosition(content, cursor.at, &probe);
		}
		if (narrativeOnly) {
			narrative = FirstAuthorAtEnd(before);
			size_t at = narrative.empty() ? std::string::npos : before.rfind(narrative.substr(narrative.rfind(' ') == std::string::npos ? 0 : narrative.rfind(' ') + 1));
			narrativeText = at == std::string::npos ? narrative : Trim(before.substr(at));
		}
		bool any = false;
		for (const std::string& part : SplitOn(content, ';')) {
			Cite cite;
			if (!ParseCite(part, narrative, narrativeText, &cite))
				continue;
			int entry = MatchEntry(entries, cite.family, cite.year, cite.suffix);
			if (entry < 0)
				continue;
			TextCitation citation;
			citation.entry = entry;
			citation.page = page;
			citation.marker = cite.marker;
			citation.pinpoint = cite.pinpoint;
			out->push_back(citation);
			any = true;
		}
		if (any)
			open = close;
	}
}

}	// namespace


ParsedReferences
ParseReferences(const std::vector<std::string>& pages)
{
	ParsedReferences parsed;
	std::vector<std::vector<std::string>> pageLines;
	for (const std::string& page : pages)
		pageLines.push_back(Lines(page));

	// the list starts at the last heading that is followed by enough lines to be one
	int headingPage = -1;
	size_t headingLine = 0;
	for (size_t p = 0; p < pageLines.size(); p++) {
		for (size_t l = 0; l < pageLines[p].size(); l++) {
			if (!IsListHeading(pageLines[p][l]))
				continue;
			size_t after = pageLines[p].size() - l - 1;
			for (size_t q = p + 1; q < pageLines.size(); q++)
				after += pageLines[q].size();
			if (after >= 3) {
				headingPage = (int) p;
				headingLine = l;
			}
		}
	}
	if (headingPage < 0)
		return parsed;
	parsed.listPage = headingPage + 1;

	std::string listText;
	bool ended = false;
	for (size_t p = (size_t) headingPage; p < pageLines.size() && !ended; p++) {
		for (size_t l = (p == (size_t) headingPage ? headingLine + 1 : 0); l < pageLines[p].size(); l++) {
			if (EndsList(pageLines[p][l])) {
				ended = true;
				break;
			}
			listText += pageLines[p][l] + "\n";
		}
	}
	parsed.entries = ParseReferenceList(listText, &parsed.numbered);
	if (parsed.entries.empty())
		return parsed;

	EntryIndex index;
	for (size_t i = 0; i < parsed.entries.size(); i++) {
		if (parsed.entries[i].number > 0)
			index.byNumber[parsed.entries[i].number] = i;
	}
	// the text before the list: the pages before, and the lines of the page of the heading that come before it
	std::vector<std::string> pageTexts;
	for (size_t p = 0; p <= (size_t) headingPage; p++) {
		std::vector<std::string> lines = pageLines[p];
		if (p == (size_t) headingPage)
			lines.resize(headingLine);
		const std::string text = JoinLines(lines);
		if (parsed.numbered)
			FindNumberedCitations(text, (int) p + 1, parsed, index, "[", &parsed.citations);
		else if (!parsed.entries.front().label.empty())
			FindLabelCitations(text, (int) p + 1, parsed.entries, &parsed.citations);
		else
			FindAuthorYearCitations(text, (int) p + 1, parsed.entries, &parsed.citations);
		pageTexts.push_back(text);
	}
	// a document that cites with numbers in parentheses (Science: "(1, 2)") has none in brackets; where there are some, "(1)" is an equation or a list
	if (parsed.numbered && parsed.citations.empty()) {
		for (size_t p = 0; p < pageTexts.size(); p++)
			FindNumberedCitations(pageTexts[p], (int) p + 1, parsed, index, "(", &parsed.citations);
	}
	return parsed;
}


void
AttachLinks(ParsedReferences& parsed, const std::vector<DocumentLink>& links)
{
	if (parsed.listPage == 0 || parsed.entries.empty())
		return;
	std::vector<std::string> texts;
	for (const ReferenceEntry& entry : parsed.entries)
		texts.push_back(" " + FoldName(entry.raw) + " ");
	for (const DocumentLink& link : links) {
		if (link.page < parsed.listPage || !IsWebAddress(link.uri))
			continue;
		// (a link over a whole entry covers its number in the list, "[4]" or "4.", which the entry does not have)
		std::string words = link.text;
		size_t at = words.find_first_not_of(' ');
		if (at != std::string::npos && words[at] == '[') {
			const size_t close = words.find(']', at);
			if (close != std::string::npos && close - at < 16)
				words.erase(0, close + 1);
		} else if (at != std::string::npos) {
			size_t end = at;
			while (end < words.size() && IsDigit(words[end]) && end - at < 4)
				end++;
			if (end > at && end + 1 < words.size() && (words[end] == '.' || words[end] == ')') && words[end + 1] == ' ')
				words.erase(0, end + 1);
		}
		// (a few letters are in many entries: "arXiv", "doi")
		const std::string anchor = FoldName(words);
		if (anchor.size() < 8)
			continue;
		int found = -1, hits = 0;
		for (size_t i = 0; i < texts.size(); i++) {
			if (texts[i].find(anchor) != std::string::npos) {
				found = (int) i;
				hits++;
			}
		}
		if (hits != 1)
			continue;
		ReferenceEntry& entry = parsed.entries[found];
		const std::string host = HostOf(link.uri);
		if (host == "doi.org" || host == "dx.doi.org") {
			const std::vector<std::string> dois = FindDois(link.uri);
			if (entry.doi.empty() && !dois.empty())
				entry.doi = dois.front();
		} else if (host == "arxiv.org") {
			const std::vector<std::string> ids = FindArxivIds("arXiv:" + link.uri.substr(link.uri.rfind('/') + 1));
			if (entry.arxivId.empty() && !ids.empty())
				entry.arxivId = ids.front();
		} else if (!IsIdentifierAddress(link.uri)) {
			entry.url = CleanAddress(link.uri);
		}
	}
}

}	// namespace paperboy
