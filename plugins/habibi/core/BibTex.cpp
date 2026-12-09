/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "BibTex.h"

#include <cctype>
#include <cstring>

namespace habibi {

namespace {

std::string
Lower(std::string text)
{
	for (char& c : text)
		c = (char) std::tolower((unsigned char) c);
	return text;
}

void
SkipBlanks(const std::string& text, size_t* at)
{
	while (*at < text.size() && std::isspace((unsigned char) text[*at]))
		(*at)++;
}

/** a name of a type, a field or an abbreviation */
std::string
ReadName(const std::string& text, size_t* at)
{
	const size_t start = *at;
	while (*at < text.size() && !std::isspace((unsigned char) text[*at]) && std::strchr("{}()=,#\"@", text[*at]) == nullptr)
		(*at)++;
	return text.substr(start, *at - start);
}

/** from an opening brace (or quote) to the one that closes it; what is between them. A quote inside braces does not end a quoted value. */
bool
ReadDelimited(const std::string& text, size_t* at, std::string* inside)
{
	const char open = text[*at];
	const size_t start = ++(*at);
	int depth = 0;
	while (*at < text.size()) {
		const char c = text[*at];
		if (c == '\\' && *at + 1 < text.size()) {
			*at += 2;
			continue;
		}
		if (c == '{') {
			depth++;
		} else if (c == '}') {
			if (depth == 0) {
				if (open != '{')
					return false;
				*inside = text.substr(start, *at - start);
				(*at)++;
				return true;
			}
			depth--;
		} else if (c == '"' && open == '"' && depth == 0) {
			*inside = text.substr(start, *at - start);
			(*at)++;
			return true;
		}
		(*at)++;
	}
	return false;
}

/** a value: parts in braces, in quotes, numbers or abbreviations, joined by `#` */
bool
ReadValue(const std::string& text, size_t* at, const std::map<std::string, std::string>& abbreviations, std::string* value)
{
	value->clear();
	for (;;) {
		SkipBlanks(text, at);
		if (*at >= text.size())
			return false;
		if (text[*at] == '{' || text[*at] == '"') {
			std::string part;
			if (!ReadDelimited(text, at, &part))
				return false;
			*value += part;
		} else {
			const std::string name = ReadName(text, at);
			if (name.empty())
				return false;
			const auto found = abbreviations.find(Lower(name));
			*value += found != abbreviations.end() ? found->second : name;
		}
		SkipBlanks(text, at);
		if (*at >= text.size() || text[*at] != '#')
			return true;
		(*at)++;
	}
}

// ---- LaTeX

struct Accented {
	char accent;
	char letter;
	const char* text;
};

const Accented kAccented[] = {
	{'\'', 'a', "á"}, {'\'', 'e', "é"}, {'\'', 'i', "í"}, {'\'', 'o', "ó"}, {'\'', 'u', "ú"}, {'\'', 'y', "ý"}, {'\'', 'c', "ć"}, {'\'', 'n', "ń"}, {'\'', 's', "ś"}, {'\'', 'z', "ź"},
	{'\'', 'l', "ĺ"}, {'\'', 'r', "ŕ"}, {'\'', 'A', "Á"}, {'\'', 'E', "É"}, {'\'', 'I', "Í"}, {'\'', 'O', "Ó"}, {'\'', 'U', "Ú"}, {'\'', 'Y', "Ý"}, {'\'', 'C', "Ć"}, {'\'', 'N', "Ń"},
	{'\'', 'S', "Ś"}, {'\'', 'Z', "Ź"},
	{'`', 'a', "à"}, {'`', 'e', "è"}, {'`', 'i', "ì"}, {'`', 'o', "ò"}, {'`', 'u', "ù"}, {'`', 'A', "À"}, {'`', 'E', "È"}, {'`', 'I', "Ì"}, {'`', 'O', "Ò"}, {'`', 'U', "Ù"},
	{'^', 'a', "â"}, {'^', 'e', "ê"}, {'^', 'i', "î"}, {'^', 'o', "ô"}, {'^', 'u', "û"}, {'^', 'A', "Â"}, {'^', 'E', "Ê"}, {'^', 'I', "Î"}, {'^', 'O', "Ô"}, {'^', 'U', "Û"},
	{'"', 'a', "ä"}, {'"', 'e', "ë"}, {'"', 'i', "ï"}, {'"', 'o', "ö"}, {'"', 'u', "ü"}, {'"', 'y', "ÿ"}, {'"', 'A', "Ä"}, {'"', 'E', "Ë"}, {'"', 'I', "Ï"}, {'"', 'O', "Ö"}, {'"', 'U', "Ü"},
	{'~', 'a', "ã"}, {'~', 'n', "ñ"}, {'~', 'o', "õ"}, {'~', 'A', "Ã"}, {'~', 'N', "Ñ"}, {'~', 'O', "Õ"},
	{'c', 'c', "ç"}, {'c', 's', "ş"}, {'c', 't', "ţ"}, {'c', 'C', "Ç"}, {'c', 'S', "Ş"}, {'c', 'T', "Ţ"},
	{'v', 'c', "č"}, {'v', 's', "š"}, {'v', 'z', "ž"}, {'v', 'r', "ř"}, {'v', 'e', "ě"}, {'v', 'n', "ň"}, {'v', 'd', "ď"}, {'v', 't', "ť"}, {'v', 'C', "Č"}, {'v', 'S', "Š"},
	{'v', 'Z', "Ž"}, {'v', 'R', "Ř"}, {'v', 'E', "Ě"}, {'v', 'N', "Ň"}, {'v', 'D', "Ď"}, {'v', 'T', "Ť"},
	{'=', 'a', "ā"}, {'=', 'e', "ē"}, {'=', 'i', "ī"}, {'=', 'o', "ō"}, {'=', 'u', "ū"},
	{'.', 'z', "ż"}, {'.', 'Z', "Ż"}, {'.', 'e', "ė"}, {'.', 'I', "İ"},
	{'u', 'a', "ă"}, {'u', 'g', "ğ"}, {'u', 'A', "Ă"}, {'u', 'G', "Ğ"},
	{'H', 'o', "ő"}, {'H', 'u', "ű"}, {'H', 'O', "Ő"}, {'H', 'U', "Ű"},
	{'r', 'a', "å"}, {'r', 'u', "ů"}, {'r', 'A', "Å"}, {'r', 'U', "Ů"},
	{'k', 'a', "ą"}, {'k', 'e', "ę"}, {'k', 'A', "Ą"}, {'k', 'E', "Ę"},
};

/** the commands that are a letter or a sign of their own */
const std::map<std::string, const char*> kSigns = {
	{"o", "ø"}, {"O", "Ø"}, {"l", "ł"}, {"L", "Ł"}, {"ss", "ß"}, {"ae", "æ"}, {"AE", "Æ"}, {"oe", "œ"}, {"OE", "Œ"}, {"aa", "å"}, {"AA", "Å"}, {"i", "i"}, {"j", "j"},
	{"textendash", "–"}, {"textemdash", "—"}, {"ldots", "…"}, {"dots", "…"}, {"textquoteright", "’"}, {"textquoteleft", "‘"}, {"S", "§"}, {"textbackslash", "\\"},
	{"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"}, {"lambda", "λ"}, {"mu", "μ"}, {"pi", "π"}, {"sigma", "σ"},
	{"LaTeX", "LaTeX"}, {"TeX", "TeX"},
};

}	// namespace


std::string
PlainText(const std::string& latex)
{
	std::string out;
	for (size_t i = 0; i < latex.size(); i++) {
		const char c = latex[i];
		if (c == '{' || c == '}' || c == '$')
			continue;
		if (c == '~') {
			out += ' ';
			continue;
		}
		if (c == '-' && i + 1 < latex.size() && latex[i + 1] == '-') {
			if (i + 2 < latex.size() && latex[i + 2] == '-') {
				out += "—";
				i += 2;
			} else {
				out += "–";
				i++;
			}
			continue;
		}
		if (c != '\\' || i + 1 >= latex.size()) {
			out += c;
			continue;
		}

		// a command: letters, or one sign
		size_t end = i + 1;
		while (end < latex.size() && std::isalpha((unsigned char) latex[end]))
			end++;
		std::string name = latex.substr(i + 1, end - i - 1);
		const bool word = !name.empty();
		if (!word) {
			name = latex.substr(i + 1, 1);
			end = i + 2;
		}
		const bool accent = (!word && std::strchr("'`^\"~=.", name[0]) != nullptr) || (name.size() == 1 && std::strchr("cvuHrk", name[0]) != nullptr);
		if (accent) {
			// the letter that follows, in braces or not: \'e, \'{e}, \c c, \"{\i}
			size_t at = end;
			while (at < latex.size() && (latex[at] == ' ' || latex[at] == '{'))
				at++;
			if (at + 1 < latex.size() && latex[at] == '\\' && (latex[at + 1] == 'i' || latex[at + 1] == 'j'))
				at++;
			if (at < latex.size() && std::isalpha((unsigned char) latex[at])) {
				const char letter = latex[at];
				const char* composed = nullptr;
				for (const Accented& each : kAccented) {
					if (each.accent == name[0] && each.letter == letter) {
						composed = each.text;
						break;
					}
				}
				if (composed != nullptr)
					out += composed;
				else
					out += letter;
				i = at;
				continue;
			}
		}
		const auto sign = kSigns.find(name);
		if (sign != kSigns.end()) {
			out += sign->second;
			// (the blank that ends a command is not printed)
			if (word && end < latex.size() && latex[end] == ' ')
				end++;
		} else if (!word) {
			// \& \% \_ \# \$ \{ \} print the sign; \\ and "\ " are a blank
			if (name == "\\" || name == " " || name == ",")
				out += ' ';
			else
				out += name;
		} else if (end < latex.size() && latex[end] == ' ') {
			end++;		// \emph, \textit, \url and their like: what they hold stays
		}
		i = end - 1;
	}

	std::string squeezed;
	bool blank = false;
	for (char each : out) {
		if (std::isspace((unsigned char) each)) {
			blank = true;
			continue;
		}
		if (blank && !squeezed.empty())
			squeezed += ' ';
		blank = false;
		squeezed += each;
	}
	return squeezed;
}


std::string
Entry::Raw(const char* name) const
{
	const auto found = fields.find(name);
	return found != fields.end() ? found->second : "";
}


std::string
Entry::Text(const char* name) const
{
	return PlainText(Raw(name));
}


std::vector<Entry>
Parse(const std::string& text)
{
	std::map<std::string, std::string> abbreviations = {
		{"jan", "January"}, {"feb", "February"}, {"mar", "March"}, {"apr", "April"}, {"may", "May"}, {"jun", "June"},
		{"jul", "July"}, {"aug", "August"}, {"sep", "September"}, {"oct", "October"}, {"nov", "November"}, {"dec", "December"},
	};
	std::vector<Entry> entries;
	size_t at = 0;
	while ((at = text.find('@', at)) != std::string::npos) {
		at++;
		SkipBlanks(text, &at);
		const std::string type = Lower(ReadName(text, &at));
		SkipBlanks(text, &at);
		if (type.empty() || at >= text.size() || (text[at] != '{' && text[at] != '('))
			continue;		// (an address, a text between the entries)
		const char close = text[at] == '{' ? '}' : ')';
		if (type == "comment" || type == "preamble") {
			std::string ignored;
			if (text[at] == '{') {
				const size_t from = at;
				if (!ReadDelimited(text, &at, &ignored))
					at = from + 1;
			}
			continue;
		}
		at++;
		if (type == "string") {
			SkipBlanks(text, &at);
			const std::string name = Lower(ReadName(text, &at));
			SkipBlanks(text, &at);
			std::string value;
			if (at < text.size() && text[at] == '=' && ++at && ReadValue(text, &at, abbreviations, &value) && !name.empty())
				abbreviations[name] = value;
			continue;
		}

		Entry entry;
		entry.type = type;
		SkipBlanks(text, &at);
		const size_t keyStart = at;
		while (at < text.size() && text[at] != ',' && text[at] != close && text[at] != '\n')
			at++;
		entry.key = text.substr(keyStart, at - keyStart);
		while (!entry.key.empty() && std::isspace((unsigned char) entry.key.back()))
			entry.key.pop_back();
		SkipBlanks(text, &at);
		if (at >= text.size() || entry.key.find('=') != std::string::npos)
			continue;

		bool whole = false;
		while (at < text.size()) {
			SkipBlanks(text, &at);
			if (at < text.size() && text[at] == ',') {
				at++;
				continue;
			}
			if (at < text.size() && text[at] == close) {
				at++;
				whole = true;
				break;
			}
			const std::string name = Lower(ReadName(text, &at));
			SkipBlanks(text, &at);
			if (name.empty() || at >= text.size() || text[at] != '=')
				break;
			at++;
			std::string value;
			if (!ReadValue(text, &at, abbreviations, &value))
				break;
			entry.fields.emplace(name, value);
		}
		if (whole) {
			entries.push_back(entry);
		} else {
			// broken: go on at the next entry that starts a line (what was read of this one may hold it)
			const size_t next = text.find("\n@", keyStart);
			at = next == std::string::npos ? text.size() : next;
		}
	}
	return entries;
}


bool
LooksLikeBibTex(const std::string& start)
{
	size_t at = 0;
	// a byte order mark
	if (start.compare(0, 3, "\xEF\xBB\xBF") == 0)
		at = 3;
	while (at < start.size()) {
		SkipBlanks(start, &at);
		if (at >= start.size())
			return false;
		if (start[at] == '%') {
			at = start.find('\n', at);
			if (at == std::string::npos)
				return false;
			continue;
		}
		if (start[at] != '@')
			return false;
		at++;
		const std::string type = Lower(ReadName(start, &at));
		SkipBlanks(start, &at);
		if (type.empty() || at >= start.size() || (start[at] != '{' && start[at] != '('))
			return false;
		for (const char* known : {"article", "book", "booklet", "conference", "inbook", "incollection", "inproceedings", "manual", "mastersthesis", "misc", "phdthesis", "proceedings",
				"techreport", "unpublished", "online", "report", "thesis", "software", "dataset", "collection", "string", "preamble", "comment"}) {
			if (type == known)
				return true;
		}
		return false;
	}
	return false;
}

}	// namespace habibi
