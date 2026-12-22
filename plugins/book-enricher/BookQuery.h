/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

/**
 * What the search of OpenLibrary wants the attributes of a book to look like. Plain C++ (tests/BookSubjectsTest.cpp).
 */
namespace bert {

/**
 * The title without its subtitle ("Traité de documentation : le livre sur le livre" is "Traité de documentation"): OpenLibrary keeps the two apart, and finds nothing for
 * both in one title. A colon or a dash with a blank after it separates them; a title that would get very short stays as it is.
 */
std::string MainTitle(const std::string& title);

/**
 * A language as OpenLibrary names it: the three letters of the libraries (ISO 639-2/B: "fr" is "fre", "de" is "ger"). The other three letter code of the standard
 * ("fra", "deu") means the same and becomes that one; any other code of three letters stays; a tag with a region ("fr-BE") counts as its language. Empty for what is not
 * known: it is better not asked than asked wrong.
 */
std::string CatalogueLanguage(const std::string& language);

/** A language as `dc:language` has it (two letters, "fre" and "fra" are "fr"); what has no two letter code stays as it is. */
std::string LanguageTag(const std::string& language);

/**
 * A search of OpenLibrary answers for a work: a list holds the values of ALL its editions (thousands of ISBNs for a classic). What belongs to one edition is taken only if it
 * is certain: the values that the file has and the answer confirms, else the list of the answer if it has no more than @p most; else nothing.
 */
std::vector<std::string> OfOneEdition(const std::vector<std::string>& found, const std::vector<std::string>& known, size_t most);

/**
 * Whether two answers are the same book: the main titles are equal (letters and digits, without regard to case), so are the family names of the first authors, and the
 * years are at most one apart. What one of them does not say (no author, year 0) does not tell them apart.
 */
bool SameBook(const std::string& title, const std::string& author, int year, const std::string& otherTitle, const std::string& otherAuthor, int otherYear);

/** A free query (`q`) made of a name: without what the search reads as an operator (" - " leaves out the word after it, ":" asks a field). */
std::string FreeQuery(const std::string& text);

}	// namespace bert
