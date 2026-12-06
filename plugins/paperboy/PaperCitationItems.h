/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <vector>

#include <Entry.h>
#include <Message.h>

#include "PaperCitations.h"

/**
 * The relation Citation of a paper as the SEN server takes it: the items of the answer to sensei::cmd::kResolve, and the entities (References) of the items that the server
 * asks for with sensei::cmd::kMaterialise. A cited work that is on this computer is a target at once (found by DOI or arXiv id); any other is an item with a key and a name only, which
 * the server keeps as a pending item until it is opened.
 */
namespace paperboy {
namespace citation {

/**
 * @brief Adds the items of the works to @p reply (sensei::key::kTargets): one for each place that cites a work, with the properties of the place (marker, page, pinpoint). A work that is a
 * file already has its target ref; any other has its key, its name, and (in its first item) what the list says of it, which a Reference is made from.
 * @param file the citing paper (it is not its own target)
 * @param byTitle a work with no DOI and no arXiv id is looked for by its title (setting title_match)
 * @return how many works are files on this computer
 */
int32 AddItems(const entry_ref& file, const std::vector<CitedWork>& works, BMessage* reply, bool byTitle = true);

/**
 * @brief Makes the References of the items (sensei::key::kItems of @p request), in the Library folder that the server gives (sensei::key::kLibraries), else next to the paper. A work that has a
 * file by now is not made again. @p reply gets sensei::key::kTargets: the entity and the key of each item.
 */
status_t Materialise(const entry_ref& file, const BMessage& request, BMessage* reply, bool byTitle = true);

}	// namespace citation
}	// namespace paperboy
