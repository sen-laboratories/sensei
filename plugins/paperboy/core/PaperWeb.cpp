/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWeb.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

#include <nlohmann/json.hpp>

#include "PaperDoi.h"
#include "PaperReferences.h"

using nlohmann::json;

namespace paperboy {

namespace {

std::string
Lower(std::string text)
{
	for (char& c : text)
		c = (char) std::tolower((unsigned char) c);
	return text;
}

std::string
Trimmed(const std::string& text)
{
	// (blanks and line breaks within a value are one blank)
	std::string out;
	for (char c : text) {
		if (std::isspace((unsigned char) c)) {
			if (!out.empty() && out.back() != ' ')
				out += ' ';
		} else
			out += c;
	}
	if (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out;
}

void
AppendUtf8(std::string* out, unsigned long code)
{
	if (code < 0x80) {
		*out += (char) code;
	} else if (code < 0x800) {
		*out += (char) (0xC0 | (code >> 6));
		*out += (char) (0x80 | (code & 0x3F));
	} else if (code < 0x10000) {
		*out += (char) (0xE0 | (code >> 12));
		*out += (char) (0x80 | ((code >> 6) & 0x3F));
		*out += (char) (0x80 | (code & 0x3F));
	} else if (code < 0x110000) {
		*out += (char) (0xF0 | (code >> 18));
		*out += (char) (0x80 | ((code >> 12) & 0x3F));
		*out += (char) (0x80 | ((code >> 6) & 0x3F));
		*out += (char) (0x80 | (code & 0x3F));
	}
}

/** the entities of HTML that pages use in their heads */
std::string
Decoded(const std::string& text)
{
	static const std::map<std::string, unsigned long> named = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '}, {"rsquo", 0x2019},
		{"lsquo", 0x2018}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026}};
	std::string out;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] != '&') {
			out += text[i];
			continue;
		}
		const size_t end = text.find(';', i + 1);
		if (end == std::string::npos || end - i > 10) {
			out += '&';
			continue;
		}
		const std::string name = text.substr(i + 1, end - i - 1);
		unsigned long code = 0;
		if (name.size() > 1 && name[0] == '#')
			code = name[1] == 'x' || name[1] == 'X' ? std::strtoul(name.c_str() + 2, nullptr, 16) : std::strtoul(name.c_str() + 1, nullptr, 10);
		else if (named.count(name))
			code = named.at(name);
		if (code == 0) {
			out += '&';
			continue;
		}
		AppendUtf8(&out, code);
		i = end;
	}
	return out;
}

/** the attributes of a tag, from behind its name to its '>'; @p at is moved behind that */
std::map<std::string, std::string>
ReadAttributes(const std::string& html, size_t* at)
{
	std::map<std::string, std::string> attributes;
	size_t i = *at;
	const size_t size = html.size();
	while (i < size && html[i] != '>') {
		if (std::isspace((unsigned char) html[i]) || html[i] == '/') {
			i++;
			continue;
		}
		const size_t nameStart = i;
		while (i < size && !std::isspace((unsigned char) html[i]) && html[i] != '=' && html[i] != '>' && html[i] != '/')
			i++;
		const std::string name = Lower(html.substr(nameStart, i - nameStart));
		while (i < size && std::isspace((unsigned char) html[i]))
			i++;
		std::string value;
		if (i < size && html[i] == '=') {
			i++;
			while (i < size && std::isspace((unsigned char) html[i]))
				i++;
			if (i < size && (html[i] == '"' || html[i] == '\'')) {
				const size_t close = html.find(html[i], i + 1);
				const size_t end = close == std::string::npos ? size : close;
				value = html.substr(i + 1, end - i - 1);
				i = close == std::string::npos ? size : close + 1;
			} else {
				const size_t start = i;
				while (i < size && !std::isspace((unsigned char) html[i]) && html[i] != '>')
					i++;
				value = html.substr(start, i - start);
			}
		}
		if (!name.empty())
			attributes.emplace(name, value);
		else
			i++;
	}
	*at = i < size ? i + 1 : size;
	return attributes;
}

/** where the closing tag of @p name starts, from @p from on */
size_t
FindClosing(const std::string& html, const std::string& name, size_t from)
{
	for (size_t at = html.find("</", from); at != std::string::npos; at = html.find("</", at + 2)) {
		if (Lower(html.substr(at + 2, name.size())) == name)
			return at;
	}
	return std::string::npos;
}

struct Head {
	std::multimap<std::string, std::string> meta;		///< the name or property in small letters
	std::vector<std::string> linkedData;
	std::string canonical;
	std::string title;
	std::string language;
};

Head
ReadHead(const std::string& html)
{
	Head head;
	size_t at = 0;
	while ((at = html.find('<', at)) != std::string::npos) {
		if (html.compare(at, 4, "<!--") == 0) {
			const size_t end = html.find("-->", at + 4);
			if (end == std::string::npos)
				break;
			at = end + 3;
			continue;
		}
		size_t end = at + 1;
		while (end < html.size() && std::isalnum((unsigned char) html[end]))
			end++;
		const std::string name = Lower(html.substr(at + 1, end - at - 1));
		if (name.empty()) {
			at++;
			continue;
		}
		at = end;
		std::map<std::string, std::string> attributes = ReadAttributes(html, &at);
		if (name == "meta") {
			std::string key = attributes["property"];
			if (key.empty())
				key = attributes["name"];
			const std::string value = Trimmed(Decoded(attributes["content"]));
			if (!key.empty() && !value.empty())
				head.meta.emplace(Lower(key), value);
		} else if (name == "link" && Lower(attributes["rel"]) == "canonical") {
			head.canonical = Trimmed(Decoded(attributes["href"]));
		} else if (name == "html") {
			head.language = attributes["lang"];
		} else if (name == "script" || name == "style" || name == "title") {
			// (what is inside is no markup: a "<meta" in a script is a string)
			const size_t close = FindClosing(html, name, at);
			const std::string inside = html.substr(at, close == std::string::npos ? std::string::npos : close - at);
			if (name == "title" && head.title.empty())
				head.title = Trimmed(Decoded(inside));
			else if (name == "script" && Lower(attributes["type"]) == "application/ld+json")
				head.linkedData.push_back(inside);
			if (close == std::string::npos)
				break;
			at = close;
		}
	}
	return head;
}

std::string
Meta(const Head& head, std::initializer_list<const char*> names)
{
	for (const char* name : names) {
		auto found = head.meta.find(name);
		if (found != head.meta.end())
			return found->second;
	}
	return "";
}

std::string
Text(const json& object, const char* name)
{
	if (!object.is_object() || !object.contains(name))
		return "";
	const json& value = object[name];
	return value.is_string() ? Trimmed(Decoded(value.get<std::string>())) : "";
}

/** the names of "author" or "publisher": a text, an object with a name, or a list of these */
std::vector<std::string>
Names(const json& value)
{
	std::vector<std::string> names;
	if (value.is_string()) {
		names.push_back(Trimmed(Decoded(value.get<std::string>())));
	} else if (value.is_object()) {
		const std::string name = Text(value, "name");
		if (!name.empty())
			names.push_back(name);
	} else if (value.is_array()) {
		for (const json& each : value) {
			if (each.is_array())
				continue;
			for (const std::string& name : Names(each))
				names.push_back(name);
		}
	}
	return names;
}

bool
IsArticle(const json& object)
{
	if (!object.is_object() || !object.contains("@type"))
		return false;
	for (const std::string& type : Names(object["@type"])) {
		if (type == "Article" || type == "BlogPosting" || type == "NewsArticle" || type == "TechArticle" || type == "ScholarlyArticle" || type == "Report"
			|| type == "SocialMediaPosting") {
			return true;
		}
	}
	return false;
}

/** the object of linked data that describes an article, "@graph" and lists looked into; a null value if there is none */
json
FindArticle(const json& value, int depth = 0)
{
	if (depth > 3)
		return json();
	if (IsArticle(value))
		return value;
	if (value.is_array()) {
		for (const json& each : value) {
			json found = FindArticle(each, depth + 1);
			if (!found.is_null())
				return found;
		}
	}
	if (value.is_object() && value.contains("@graph"))
		return FindArticle(value["@graph"], depth + 1);
	return json();
}

/** "2026-09-06T10:00:00Z", "2026/09/06", "2026" -> the date alone; "" for anything else */
std::string
DateOnly(std::string text)
{
	size_t end = 0;
	while (end < text.size() && end < 10 && (std::isdigit((unsigned char) text[end]) || text[end] == '-' || text[end] == '/'))
		end++;
	text = text.substr(0, end);
	for (char& c : text) {
		if (c == '/')
			c = '-';
	}
	return text.size() >= 4 && text.find('-') != 0 ? text : "";
}

/** a text that may hold markup and the line breaks of a template: the words, with a blank line between paragraphs */
std::string
Paragraphs(const std::string& text)
{
	std::string plain;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '<' && i + 1 < text.size() && (std::isalpha((unsigned char) text[i + 1]) || text[i + 1] == '/')) {
			const size_t close = text.find('>', i);
			if (close != std::string::npos) {
				const std::string tag = Lower(text.substr(i, close - i + 1));
				if (tag == "</p>" || tag.compare(0, 3, "<br") == 0)
					plain += "\n\n";
				i = close;
				continue;
			}
		}
		plain += text[i];
	}
	std::string out;
	int breaks = 0;
	bool blank = false;
	for (char each : plain) {
		if (std::isspace((unsigned char) each)) {
			blank = true;
			if (each == '\n')
				breaks++;
			continue;
		}
		if (blank && !out.empty())
			out += breaks > 1 ? "\n\n" : " ";
		blank = false;
		breaks = 0;
		out += each;
	}
	return out;
}

}	// namespace


bool
IsWebAddress(const std::string& url)
{
	const std::string lower = Lower(url);
	if (lower.compare(0, 7, "http://") != 0 && lower.compare(0, 8, "https://") != 0)
		return false;
	for (char c : url) {
		if ((unsigned char) c <= ' ' || c == '<' || c == '>' || c == '"')
			return false;
	}
	return HostOf(url).find('.') != std::string::npos;
}


std::string
HostOf(const std::string& url)
{
	size_t start = url.find("://");
	if (start == std::string::npos)
		return "";
	start += 3;
	const size_t end = url.find_first_of("/?#", start);
	std::string host = Lower(url.substr(start, end == std::string::npos ? std::string::npos : end - start));
	const size_t at = host.rfind('@');
	if (at != std::string::npos)
		host.erase(0, at + 1);
	const size_t port = host.find(':');
	if (port != std::string::npos)
		host.resize(port);
	if (host.compare(0, 4, "www.") == 0)
		host.erase(0, 4);
	return host;
}


bool
IsIdentifierAddress(const std::string& url)
{
	const std::string host = HostOf(url);
	return host == "doi.org" || host == "dx.doi.org" || host == "arxiv.org" || host == "api.semanticscholar.org";
}


std::string
CleanAddress(const std::string& url)
{
	std::string out = url.substr(0, url.find('#'));
	const size_t query = out.find('?');
	if (query == std::string::npos)
		return out;
	std::string kept;
	for (size_t start = query + 1; start <= out.size();) {
		size_t end = out.find('&', start);
		if (end == std::string::npos)
			end = out.size();
		const std::string parameter = out.substr(start, end - start);
		const std::string name = parameter.substr(0, parameter.find('='));
		if (!parameter.empty() && name.compare(0, 4, "utm_") != 0 && name != "fbclid" && name != "gclid" && name != "ref" && name != "mc_cid" && name != "mc_eid")
			kept += (kept.empty() ? "?" : "&") + parameter;
		start = end + 1;
	}
	return out.substr(0, query) + kept;
}


std::string
CitedAddress(const std::string& entry)
{
	std::string text = entry;
	// (a line break after the colon: "http: //link.springer.com")
	for (const char* scheme : {"http:", "https:"}) {
		const std::string broken = std::string(scheme) + " //";
		for (size_t at = text.find(broken); at != std::string::npos; at = text.find(broken, at))
			text.erase(at + broken.size() - 3, 1);
	}
	for (size_t at = text.find("http"); at != std::string::npos; at = text.find("http", at + 4)) {
		size_t end = at;
		while (end < text.size() && !std::isspace((unsigned char) text[end]) && text[end] != '<' && text[end] != '>' && text[end] != '"' && text[end] != ',')
			end++;
		std::string url = text.substr(at, end - at);
		// ("...3_32.doi:10.1007/..." and "\_" of LaTeX)
		const size_t doi = url.find("doi:", 8);
		if (doi != std::string::npos)
			url.resize(doi);
		for (size_t slash = url.find("\\_"); slash != std::string::npos; slash = url.find("\\_"))
			url.erase(slash, 1);
		while (!url.empty()) {
			const char last = url.back();
			if (last == '.' || last == ';' || last == ':' || last == ']' || last == '}' || last == '\''
				|| (last == ')' && std::count(url.begin(), url.end(), ')') > std::count(url.begin(), url.end(), '(')))
				url.pop_back();
			else
				break;
		}
		// (it ends in the middle: the rest is on the next line, and a part of an address is another address)
		if (url.empty() || url.back() == '-' || url.back() == '_' || !IsWebAddress(url) || IsIdentifierAddress(url))
			continue;
		return CleanAddress(url);
	}
	return "";
}


WebPage
ParseWebPage(const std::string& html, const std::string& url)
{
	const Head head = ReadHead(html);
	WebPage page;

	json article;
	for (const std::string& data : head.linkedData) {
		const json parsed = json::parse(data, nullptr, false);
		if (parsed.is_discarded())
			continue;
		article = FindArticle(parsed);
		if (!article.is_null())
			break;
	}
	if (!article.is_null()) {
		page.title = Text(article, "headline");
		if (page.title.empty())
			page.title = Text(article, "name");
		page.description = Text(article, "description");
		page.date = DateOnly(Text(article, "datePublished"));
		page.language = Text(article, "inLanguage");
		if (article.contains("author"))
			page.authors = Names(article["author"]);
		if (article.contains("publisher")) {
			const std::vector<std::string> names = Names(article["publisher"]);
			if (!names.empty())
				page.publisher = names.front();
		}
	}

	// the tags that indexes of papers read, and Dublin Core
	if (page.authors.empty()) {
		for (const char* name : {"citation_author", "dc.creator", "author"}) {
			auto range = head.meta.equal_range(name);
			for (auto each = range.first; each != range.second; ++each)
				page.authors.push_back(each->second);
			if (!page.authors.empty())
				break;
		}
	}
	const std::string citationTitle = Meta(head, {"citation_title", "dc.title"});
	if (!citationTitle.empty())
		page.title = citationTitle;
	if (page.date.empty())
		page.date = DateOnly(Meta(head, {"citation_publication_date", "citation_date", "dc.date", "article:published_time"}));
	const std::vector<std::string> dois = FindDois(Meta(head, {"citation_doi", "dc.identifier"}));
	if (!dois.empty())
		page.doi = dois.front();

	// OpenGraph, then what any page has
	const std::string site = Meta(head, {"og:site_name"});
	if (page.title.empty())
		page.title = Meta(head, {"og:title", "twitter:title"});
	if (page.title.empty()) {
		page.title = head.title;
		// ("An essay | The Site")
		for (const char* separator : {" | ", " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 "}) {
			const size_t at = page.title.rfind(separator);
			if (at != std::string::npos && !site.empty() && Lower(page.title.substr(at + std::char_traits<char>::length(separator))) == Lower(site)) {
				page.title.resize(at);
				break;
			}
		}
	}
	if (page.description.empty())
		page.description = Meta(head, {"og:description", "description", "dc.description"});
	if (page.publisher.empty())
		page.publisher = Meta(head, {"citation_publisher", "dc.publisher"});
	if (page.publisher.empty())
		page.publisher = site;
	if (page.language.empty())
		page.language = !head.language.empty() ? head.language : Meta(head, {"og:locale", "dc.language"});
	page.language = Lower(page.language.substr(0, page.language.find_first_of("-_")));

	// what a journal page gives for the indexes of papers (Highwire; OJS and most publishers)
	page.abstract = Paragraphs(Meta(head, {"citation_abstract"}));
	if (!page.abstract.empty())
		page.description = page.abstract;
	const std::string pdf = Meta(head, {"citation_pdf_url"});
	if (IsWebAddress(pdf))
		page.pdfUrl = pdf;
	const auto references = head.meta.equal_range("citation_reference");
	for (auto each = references.first; each != references.second; ++each)
		page.references.push_back(each->second);

	std::string own = !head.canonical.empty() ? head.canonical : Meta(head, {"og:url", "citation_abstract_html_url"});
	page.url = CleanAddress(IsWebAddress(own) && HostOf(own) == HostOf(url) ? own : url);
	return page;
}


void
AddFromPage(const WebPage& page, Paper* paper)
{
	if (paper->abstract.empty())
		paper->abstract = page.abstract;
	const bool hasPdf = std::any_of(paper->locations.begin(), paper->locations.end(), [](const Location& each) { return !each.pdfUrl.empty(); });
	if (!hasPdf && !page.pdfUrl.empty()) {
		Location location;
		location.landingUrl = page.url;
		location.pdfUrl = page.pdfUrl;
		location.source = "page";
		paper->locations.push_back(location);
	}
}


bool
PageIsOf(const WebPage& page, const std::string& title)
{
	const std::string wanted = FoldName(title);
	if (wanted.empty())
		return true;
	const std::string found = FoldName(page.title);
	if (found.empty())
		return false;
	if ((" " + found + " ").find(" " + wanted + " ") != std::string::npos)
		return true;
	// (the list may give the subtitle too: the title of the page is its start, and long enough to mean something)
	return found.size() >= 12 && (wanted + " ").compare(0, found.size() + 1, found + " ") == 0;
}

}	// namespace paperboy
