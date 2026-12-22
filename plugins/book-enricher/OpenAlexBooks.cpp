/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "OpenAlexBooks.h"

#include "../../common/UrlQuery.h"

#include <nlohmann/json.hpp>

namespace bert {

namespace {

using nlohmann::json;

std::string
Text(const json& object, const char* field)
{
	const auto found = object.find(field);
	return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}


int
Number(const json& object, const char* field)
{
	const auto found = object.find(field);
	return found != object.end() && found->is_number() ? found->get<int>() : 0;
}


/** a part of a filter: the characters that separate filters and values are no part of a title */
std::string
FilterValue(const std::string& text)
{
	std::string clean;
	for (char c : text)
		clean += (c == ',' || c == '|' || c == ':' || c == '!' || c == '\n' || c == '\r') ? ' ' : c;
	return sensei::EncodeQueryValue(clean);
}


/** who published it: the source of a repository only holds a copy; an e-book platform is named like the publisher with " eBooks" */
std::string
PublisherOf(const json& work)
{
	const auto location = work.find("primary_location");
	if (location == work.end() || !location->is_object())
		return std::string();
	const auto source = location->find("source");
	if (source == location->end() || !source->is_object())
		return std::string();
	const std::string type = Text(*source, "type");
	if (type == "repository")
		return std::string();
	if (type == "ebook platform") {
		std::string name = Text(*source, "display_name");
		const std::string suffix = " eBooks";
		if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
			name.erase(name.size() - suffix.size());
		return name;
	}
	return Text(*source, "host_organization_name");
}

}	// namespace


std::string
OpenAlexBooksUrl(const std::string& title, const std::string& author, const std::string& email, const std::string& apiKey)
{
	std::string url = "https://api.openalex.org/works?filter=title.search:" + FilterValue(title) + ",type:book";
	if (!author.empty())
		url += ",raw_author_name.search:" + FilterValue(author);
	url += "&per-page=10&select=id,doi,display_name,publication_year,language,authorships,primary_location,cited_by_count";
	if (!email.empty())
		url += "&mailto=" + sensei::EncodeQueryValue(email);
	if (!apiKey.empty())
		url += "&api_key=" + sensei::EncodeQueryValue(apiKey);
	return url;
}


std::vector<OpenAlexBook>
ParseOpenAlexBooks(const std::string& text)
{
	std::vector<OpenAlexBook> books;
	const json answer = json::parse(text, nullptr, false);
	if (!answer.is_object() || !answer.contains("results") || !answer["results"].is_array())
		return books;
	for (const json& work : answer["results"]) {
		if (!work.is_object())
			continue;
		OpenAlexBook book;
		book.id = Text(work, "id");
		book.title = Text(work, "display_name");
		if (book.title.empty())
			continue;
		book.doi = Text(work, "doi");
		book.language = Text(work, "language");
		book.year = Number(work, "publication_year");
		book.citations = Number(work, "cited_by_count");
		book.publisher = PublisherOf(work);
		const auto authorships = work.find("authorships");
		if (authorships != work.end() && authorships->is_array()) {
			for (const json& authorship : *authorships) {
				if (!authorship.is_object() || !authorship.contains("author") || !authorship["author"].is_object())
					continue;
				const std::string name = Text(authorship["author"], "display_name");
				if (!name.empty())
					book.authors.push_back(name);
			}
		}
		books.push_back(book);
	}
	return books;
}

}	// namespace bert
