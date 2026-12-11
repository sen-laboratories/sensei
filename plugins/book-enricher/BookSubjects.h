/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

namespace bert {

/**
 * @brief The subjects of a book that are worth a Topic entity.
 *
 * OpenLibrary lists the subjects of all editions of a work together: subject headings (`Courtship`, `Science fiction`), but also the shelf marks of a library (`Qa76.6 .h857 1999`), prizes and lists
 * (`award:hugo_award=1966`, `New York Times bestseller`), people and places of the story (`Elizabeth Bennet (Fictitious character)`), BISAC strings (`Fiction, romance, general`), the reading
 * levels of a school, the headings in other languages and a few words of the shop (`Large type books`). Kept are the single plain terms in Latin script, in the order of the list, none twice (as
 * letters, and `Science-fiction` is `Science fiction`), the first letter in capital; at most @p limit.
 */
std::vector<std::string> TopicSubjects(const std::vector<std::string>& subjects, size_t limit);

}	// namespace bert
