/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

#include <Entry.h>
#include <SupportDefs.h>

#include "PaperModel.h"

namespace paperboy {
namespace work {

/**
 * The work of an enriched paper: the Reference (the entity `fabio:Work`) that the PDF is a publication of. The Reference is found by the DOI, the arXiv id or the OpenAlex id (it may
 * be there already: another citing paper made it from its reference list, or the preprint was enriched first); else it is made in the Library of the current context. It gets what the
 * sources say of the work, the file is related to it (Publication, `schema:exampleOfWork`) with the stage of the version where that is known, and the institutions that the paper comes
 * from are related to the Reference instead of the file.
 *
 * @param file the paper (a file that was enriched)
 * @param overwrite replace what the Reference has (else it fills what is missing)
 * @param reference gets the Reference
 * @param created true if the Reference was made now
 * @return B_OK, B_BAD_VALUE if the paper has no title (nothing is made then), another error of the file system
 */
status_t MakeWork(const entry_ref& file, const Paper& paper, bool overwrite, entry_ref* reference, bool* created);

/**
 * The file is a publication of the Reference (the server writes both directions). A relation that is there is the same one. @p stage is a value of the stage of the version
 * ("preprint", "accepted manuscript", "version of record"), "" if it is not known.
 * @return B_OK, B_NOT_INITIALIZED if the SEN server is not running (the next enrichment relates), another error
 */
status_t RelatePublication(const entry_ref& file, const entry_ref& reference, const std::string& stage);

/** The stage of the version that a paper that was found is, as far as the sources tell: a preprint (arXiv, the type of OpenAlex) is one; else "". */
std::string VersionStageOf(const Paper& paper);

}	// namespace work
}	// namespace paperboy
