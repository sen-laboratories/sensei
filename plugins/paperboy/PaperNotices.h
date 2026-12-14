/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

#include <Entry.h>

#include "PaperModel.h"

class HttpClient;

namespace paperboy {
namespace work {

/** what the notices say of a work that was enriched */
struct NoticeSummary {
	std::string status;		///< "retracted", "expression of concern", "superseded", "corrected", or "" (no notice)
	std::string date;		///< of the notice that gives the status, "" if not said
	int about = 0;			///< the works that this one is itself a notice about
};

/**
 * Retractions, corrections and new versions: what Crossref (with the findings of Retraction Watch) says of the DOI of the paper, and OpenAlex of its retraction.
 *
 * The state of the work is kept in `bibo:status` of the Reference and of the files that publish it (it is only raised: a retracted work stays retracted). With a Reference, each notice
 * is a Reference of its own (made if it is not there) with the relation Retraction, Revision or Supersession to the work; a work that is a notice gets the relation to the works that
 * it is about. A work without a DOI that Crossref has is left as it is.
 *
 * @param reference the Reference of the work, NULL without one (only the state is kept then, on @p file)
 * @param file the file that was enriched: the paper, or the Reference itself
 */
void KeepNotices(HttpClient& http, entry_ref* reference, const entry_ref& file, const Paper& paper, NoticeSummary* summary);

/** The state of the work of @p reference (an entity, or a file) with the DOI: on it and on the files that publish it; only raised. */
void RaiseStatusOfWork(entry_ref* reference, const std::string& doi, const std::string& status);

}	// namespace work
}	// namespace paperboy
