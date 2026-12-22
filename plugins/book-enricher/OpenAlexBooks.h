/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

/**
 * The books of OpenAlex (https://openalex.org): what to ask and how to read the answer. OpenAlex knows many books of university presses and scholarly editions that
 * OpenLibrary lacks; it has no ISBN and no cover. Plain C++ (tests/BookSubjectsTest.cpp).
 */
namespace bert {

struct OpenAlexBook {
	std::string					id;			///< https://openalex.org/W...
	std::string					doi;		///< https://doi.org/..., empty if there is none
	std::string					title;
	std::vector<std::string>	authors;
	std::string					publisher;	///< empty if OpenAlex only knows where a copy lies (a repository)
	std::string					language;	///< two letters
	int							year = 0;
	int							citations = 0;
};

/**
 * The address of the search for books with a title (without the subtitle) and, if one is given, an author.
 * @param email, apiKey  what OpenAlex is given of the user (the settings of Paperboy), each can be empty
 */
std::string OpenAlexBooksUrl(const std::string& title, const std::string& author, const std::string& email, const std::string& apiKey);

/** The books of an answer; none for what cannot be read. */
std::vector<OpenAlexBook> ParseOpenAlexBooks(const std::string& json);

}	// namespace bert
