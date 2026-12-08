/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <cstddef>
#include <string>

/**
 * @file PaperNomenclature.h
 * @brief The words of scholarly citing ("et al.", "cf.", "ibid.", "n.d."), in English, German and Latin, in one place. They are no names and no titles.
 *
 * For short texts only (an entry of a reference list, the inside of a citation): std::regex must not see the text of whole pages.
 */
namespace paperboy {

/**
 * @brief The next phrase that stands for more authors, from @p from on: "et al.", "et. al", "et alii", "& al.", "and others", "and 12 other authors", "and co-workers", ", others",
 * "u. a.", "und 3 weitere". It says nothing about whether the phrase stands where authors do (a title can end with "and others"): that is for the caller.
 * @return false if there is none; else @p start and @p length are those of the phrase, with its own dot.
 */
bool FindFurtherAuthors(const std::string& text, size_t from, size_t* start, size_t* length);

/** @brief The text with every such phrase written as "et al.", so that there is one form to look for. */
std::string WithEtAl(const std::string& text);

/**
 * @brief The text without the signals that lead a citation: "cf.", "see also", "see, e.g.,", "but see", "compare", "vgl.", "siehe", "z. B.". "See" is a family name too
 * ("See, A.", "See et al.", "See A, Liu PJ"): it stays then.
 */
std::string WithoutCitationSignals(const std::string& text);

/** @brief What an entry says in place of what an earlier one already says. */
enum class BackReference {
	kNone,
	kSameWork,			///< "ibid.", "ebd.": the work of the entry before
	kSameAuthor,		///< "idem", "ders.", "dies.": another work of the authors of the entry before
	kEarlierWork		///< "op. cit.", "loc. cit.", "a. a. O.": the work of this author that was given earlier
};

/** @brief What the entry refers back to; @p at is where it says so. */
BackReference BackReferenceOf(const std::string& entry, size_t* at = nullptr);

/** @brief The text of an entry after its "idem" or "ders.". */
std::string WithoutSameAuthor(const std::string& entry);

/**
 * @brief What stands where the year does when there is none: "(n.d.)", "(in press)", "(forthcoming)", "(o. J.)", "(im Druck)".
 * @return false if there is none; else @p start is that of the parenthesis or bracket and @p end is behind it.
 */
bool FindDatePlaceholder(const std::string& text, size_t* start, size_t* end);

/** @brief Whether the dot at @p dot is that of an abbreviation ("cf.", "e.g.", "approx.") and no end of a sentence. */
bool IsAbbreviationDot(const std::string& text, size_t dot);

}	// namespace paperboy
