/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWork.h"

#include <Messenger.h>
#include <Node.h>
#include <String.h>

#include <sen/Sen.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoPapers.h>
#include <spdlog/spdlog.h>

#include "../../common/EntityFile.h"
#include "PaperDoi.h"
#include "PaperKeys.h"
#include "PaperServer.h"
#include "PaperSources.h"
#include "PaperStore.h"
#include "PaperString.h"

namespace paperboy {
namespace work {

namespace {

/** the longest name of a file that is made from a title */
constexpr size_t kMaxNameBytes = 120;

/** the key that tells two files of one name apart: the best id that the paper has */
std::string
Disambiguator(const Paper& paper)
{
	if (!paper.doi.empty())
		return paper.doi;
	if (!paper.arxivId.empty())
		return "arXiv:" + paper.arxivId;
	return paper.openAlexId.empty() ? std::string("work") : paper.openAlexId;
}

}	// namespace


std::string
VersionStageOf(const Paper& paper)
{
	static const std::string kArxivDoiPrefix = "10.48550/arxiv.";
	if (paper.type == "preprint" || paper.service == service::kArxiv || paper.doi.compare(0, kArxivDoiPrefix.size(), kArxivDoiPrefix) == 0)
		return "preprint";
	return "";
}


status_t
MakeWork(const entry_ref& file, const Paper& paper, bool overwrite, entry_ref* reference, bool* created)
{
	*created = false;
	if (store::FindReference(paper.doi, paper.arxivId, paper.openAlexId, file, reference)) {
		BNode node(reference);
		return store::WriteReference(node, paper, overwrite);
	}

	const std::string name = TruncateUtf8(SqueezeBlanks(paper.title), kMaxNameBytes);
	if (name.empty())
		return B_BAD_VALUE;

	store::EnsureIndex(file);
	const status_t result = sensei::FindOrCreateEntityFile(file, kReferenceType, name.c_str(), Disambiguator(paper).c_str(),
		[&paper](BNode& node) {
			// (a work of that name by hand, without ids, is the work; another DOI or arXiv id is another work)
			BString doi, arxiv;
			node.ReadAttrString(attr::kIdentifier, &doi);
			node.ReadAttrString(attr::kArxivId, &arxiv);
			if (!doi.IsEmpty() && !paper.doi.empty())
				return NormalizeDoi(doi.String()) == paper.doi;
			if (!arxiv.IsEmpty() && !paper.arxivId.empty())
				return arxiv == paper.arxivId.c_str();
			return true;
		}, reference, created);
	if (result != B_OK) {
		spdlog::warn("could not make the Reference of '{}': {}", paper.title, strerror(result));
		return result;
	}
	BNode node(reference);
	const status_t written = store::WriteReference(node, paper, overwrite);
	if (*created)
		spdlog::info("made the Reference '{}'", reference->name);
	return written;
}


status_t
RelatePublication(const entry_ref& file, const entry_ref& reference, const std::string& stage)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, sen::onto::papers::mime::kPublication);
	add.AddRef(sen::key::kSourceRef, &file);
	add.AddRef(sen::key::kTargetRef, &reference);
	if (!stage.empty()) {
		BMessage properties;
		properties.AddString(sen::onto::papers::attr::kRelVersionStage, stage.c_str());
		add.AddMessage(sen::key::kRelationProperties, &properties);
	}
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		spdlog::warn("the SEN server: {}", answer.GetString(sen::key::kDetail, "no relation"));
		return B_ERROR;
	}
	return B_OK;
}

}	// namespace work
}	// namespace paperboy
