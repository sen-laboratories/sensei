/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperNomenclature.h"

#include <cctype>
#include <regex>

namespace paperboy {

namespace {

/* Every repetition in a pattern here has an upper bound: the std::regex of GCC recurses once for each, and an open "+" over a word of junk overflows the stack. */

/** longer than any entry or citation: a list that could not be split is left as it is */
const size_t kLongest = 2000;

const std::regex&
FurtherAuthors()
{
	// (1: what stands before; 2: the phrase. "others" and its like only in small letters: "Others, A." is a name)
	static const std::regex pattern(
		"(^|[ ,;])("
		"(?:[Ee]t\\.? ?|& ?)al(?:ii|iae|ia)?\\.?"
		"|(?:and|&|et) (?:(?:[0-9]{1,4}|several|many|numerous) )?(?:other (?:authors|contributors)|others|colleagues|co-?workers|co-?authors|collaborators)"
		"|u\\. ?a\\."
		"|und (?:(?:[0-9]{1,4}|viele) )?(?:andere|weitere)(?: Autor(?:en|innen))?"
		")(?=$|[ .,;:(\\[])");
	return pattern;
}

/** "J. Doe, J. Roe, others, Title": with nothing but a comma before it */
const std::regex&
BareOthers()
{
	static const std::regex pattern("(, ?)((?:[0-9]{1,4} )?others)(?=$|[.,;:]| \\()");
	return pattern;
}

bool
StartsWith(const std::string& text, size_t at, const char* what)
{
	return text.compare(at, std::char_traits<char>::length(what), what) == 0;
}

/** whether "See" or "Compare" with this behind it is a family name */
bool
IsFamilyName(const std::string& rest)
{
	static const std::regex pattern(
		"^(?:et\\.? ?al|and |& |\\(?[0-9]{4}"
		"|[A-Z]{1,3}(?:[,;]|$)"								// "See A, Liu PJ"
		"|[A-Z]{1,3}\\. [A-Z][a-z]{1,30} (?!and |et |& ))");		// "See A. Get to the point"
	return std::regex_search(rest, pattern);
}

}	// namespace


bool
FindFurtherAuthors(const std::string& text, size_t from, size_t* start, size_t* length)
{
	if (text.size() > kLongest || from >= text.size())
		return false;
	std::smatch phrase, bare;
	const auto flags = from > 0 ? std::regex_constants::match_not_bol : std::regex_constants::match_default;
	const bool hasPhrase = std::regex_search(text.begin() + from, text.end(), phrase, FurtherAuthors(), flags);
	const bool hasBare = std::regex_search(text.begin() + from, text.end(), bare, BareOthers(), flags);
	if (!hasPhrase && !hasBare)
		return false;
	const std::smatch& first = hasPhrase && (!hasBare || phrase.position(2) <= bare.position(2)) ? phrase : bare;
	*start = from + first.position(2);
	*length = first.length(2);
	return true;
}


std::string
WithEtAl(const std::string& text)
{
	std::string out = text;
	size_t from = 0, start = 0, length = 0;
	while (FindFurtherAuthors(out, from, &start, &length)) {
		// (the dot that ends the sentence behind "and others." is the one of "al.")
		if (start + length < out.size() && out[start + length] == '.')
			length++;
		out.replace(start, length, "et al.");
		from = start + 6;
	}
	return out;
}


std::string
WithoutCitationSignals(const std::string& text)
{
	if (text.size() > kLongest)
		return text;
	// the signals that are nothing else
	static const std::regex sure(
		"^ {0,4}(?:(?:[Bb]ut )?(?:[Cc]f\\.?|[Cc]p\\.|[Vv]gl\\.|[Ss]iehe(?: auch)?|[Ss]ee (?:also|generally)|[Ss]ee(?=,? (?:e\\. ?g\\.|for example)))"
		"|[Aa]lso|[Ee]\\. ?g\\.|eg(?=,)|[Ii]\\. ?e\\.|[Zz]\\. ?B\\.|[Ff]or (?:example|instance))(?:[,:] {0,4}| {1,4}|(?=[A-Z\\[(]))");
	// "see" and "compare", which can be the name of an author
	static const std::regex open("^ {0,4}(?:[Bb]ut )?(?:[Ss]ee|[Cc]ompare)(?:: {0,4}| {1,4})");
	std::string out = text;
	std::smatch found;
	while (true) {
		if (std::regex_search(out, found, sure)) {
			out.erase(0, found.length(0));
			continue;
		}
		if (std::regex_search(out, found, open) && found.length(0) < (std::ptrdiff_t) out.size() && !IsFamilyName(out.substr(found.length(0)))) {
			out.erase(0, found.length(0));
			continue;
		}
		return out;
	}
}


BackReference
BackReferenceOf(const std::string& entry, size_t* at)
{
	if (entry.size() > kLongest)
		return BackReference::kNone;
	static const std::regex sameWork("^ {0,4}(?:[Ii]bid(?:em)?\\.?|[Ii]bd\\.|[Ee]bd\\.|[Ee]benda)(?![A-Za-z])");
	static const std::regex sameAuthor("^ {0,4}(?:[Ii]dem\\b|[Ii]d\\.|[Dd]ers\\.|[Dd]ies\\.)");
	// (behind the name, in place of the title: "Smith, op. cit., p. 3")
	static const std::regex earlier("(?:^|[ ,])(?:[Oo]p\\. ?cit\\.|[Ll]oc\\. ?cit\\.|a\\. ?a\\. ?O\\.)");
	std::smatch found;
	BackReference kind = BackReference::kNone;
	if (std::regex_search(entry, found, sameWork))
		kind = BackReference::kSameWork;
	else if (std::regex_search(entry, found, earlier))
		kind = BackReference::kEarlierWork;
	else if (std::regex_search(entry, found, sameAuthor))
		kind = BackReference::kSameAuthor;
	if (at != nullptr)
		*at = kind == BackReference::kNone ? std::string::npos : (size_t) found.position(0);
	return kind;
}


std::string
WithoutSameAuthor(const std::string& entry)
{
	static const std::regex sameAuthor("^ {0,4}(?:[Ii]dem|[Ii]d\\.|[Dd]ers\\.|[Dd]ies\\.)[,:.]? {0,4}");
	return std::regex_replace(entry, sameAuthor, "", std::regex_constants::format_first_only);
}


bool
FindDatePlaceholder(const std::string& text, size_t* start, size_t* end)
{
	if (text.size() > kLongest)
		return false;
	static const std::regex pattern(
		"[(\\[] ?(?:n\\. ?d\\.|o\\. ?J\\.|[Ii]n press|[Ii]m Druck|[Ff]orthcoming|[Tt]o appear|[Ii]n preparation|[Uu]nder review|[Ss]ubmitted) ?[)\\]]");
	std::smatch found;
	if (!std::regex_search(text, found, pattern))
		return false;
	*start = found.position(0);
	*end = *start + found.length(0);
	return true;
}


bool
IsAbbreviationDot(const std::string& text, size_t dot)
{
	size_t start = dot;
	while (start > 0 && std::isalpha((unsigned char) text[start - 1]))
		start--;
	std::string word = text.substr(start, dot - start);
	for (char& c : word)
		c = (char) std::tolower((unsigned char) c);

	// those that never end a sentence ("al." is not one of them: "Vaswani A, et al. Attention is all you need")
	for (const char* never : {"vs", "dr", "prof", "st", "jr", "sr", "ed", "eds", "no", "vol", "cf", "vgl", "viz"}) {
		if (word == never)
			return true;
	}
	// "e.g.", "i.e.": letters with a dot each
	if (word.size() == 1 && start >= 2 && text[start - 1] == '.' && std::isalpha((unsigned char) text[start - 2])
		&& (start == 2 || !std::isalpha((unsigned char) text[start - 3]))) {
		if ((text[start - 2] == 'e' && word == "g") || (text[start - 2] == 'i' && word == "e"))
			return true;
	}
	// those that can, but not when the sentence goes on in small letters (a preprint server is no going on)
	const size_t next = dot + 2;
	if (next >= text.size() || !std::islower((unsigned char) text[next]) || StartsWith(text, next, "arXiv") || StartsWith(text, next, "bioRxiv")
		|| StartsWith(text, next, "medRxiv")) {
		return false;
	}
	for (const char* often : {"approx", "ca", "resp", "incl", "excl", "esp", "etc", "fig", "figs", "sec", "ch", "chap", "pp", "p", "proc", "conf", "int", "trans", "univ", "tech", "rep",
			"dept", "def", "eq", "ref", "refs", "bzw", "ggf"}) {
		if (word == often)
			return true;
	}
	// ("w.r.t. the", "s.t. each")
	return word.size() == 1 && start >= 2 && text[start - 1] == '.';
}

}	// namespace paperboy
