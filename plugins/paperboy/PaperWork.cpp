/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWork.h"

#include <Messenger.h>
#include <Roster.h>
#include <Entry.h>
#include <Node.h>
#include <Path.h>
#include <String.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <fs_attr.h>

#include <sen/Sen.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoPapers.h>
#include <sen/SenTrash.h>
#include <spdlog/spdlog.h>

#include "../../common/EntityFile.h"
#include "../../common/OpenTarget.h"
#include "PaperDoi.h"
#include "PaperKeys.h"
#include "PaperServer.h"
#include "PaperSources.h"
#include "PaperStore.h"
#include "PaperText.h"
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

/** the viewer of places in documents (it knows how Toji and BePDF are told a page) */
const char kPlaceNavigator[] = "application/x-vnd.sen-plugin.sen-labs.document-reference-navigator";

/** true for a file that is the preprint of a work: the type says so, or its DOI is the one that arXiv gives */
bool
IsPreprint(const entry_ref& file)
{
	BNode node(&file);
	BString type;
	if (node.ReadAttrString(attr::kType, &type) == B_OK && type == "preprint")
		return true;
	std::string doi = store::StoredDoi(node);
	for (char& letter : doi)
		letter = static_cast<char>(tolower(static_cast<unsigned char>(letter)));
	return doi.compare(0, 15, "10.48550/arxiv.") == 0;
}

}	// namespace


int
PreferredPublication(const std::vector<entry_ref>& publications)
{
	int best = publications.empty() ? -1 : 0;
	for (size_t index = 0; index < publications.size(); index++) {
		if (!IsPreprint(publications[index])) {
			best = static_cast<int>(index);
			break;
		}
	}
	return best;
}


std::vector<entry_ref>
PublicationsOf(const entry_ref& reference)
{
	BNode node(&reference);
	if (node.InitCheck() != B_OK)
		return std::vector<entry_ref>();
	BString arxivId;
	node.ReadAttrString(attr::kArxivId, &arxivId);
	std::vector<entry_ref> publications = store::FindPublications(store::StoredDoi(node), arxivId.String(), reference);

	// the relation of the Reference lists them by their ids
	BString attribute(sen::onto::papers::mime::kPublication);
	attribute.RemoveFirst("relation/");
	attribute.Prepend(sen::attr::kRelationPrefix);
	attr_info info;
	if (node.GetAttrInfo(attribute.String(), &info) != B_OK || info.size <= 0)
		return publications;
	std::vector<char> buffer(info.size);
	BMessage relations;
	if (node.ReadAttr(attribute.String(), info.type, 0, buffer.data(), info.size) != info.size || relations.Unflatten(buffer.data()) != B_OK)
		return publications;

	BMessenger server(sen::kServerSignature);
	char* targetId;
	type_code type;
	for (int32 index = 0; relations.GetInfo(B_MESSAGE_TYPE, index, &targetId, &type) == B_OK; index++) {
		BMessage ask(sen::cmd::kQueryRefForId), answer;
		ask.AddString(sen::attr::kId, targetId);
		entry_ref file;
		if (AskServer(server, &ask, &answer) != B_OK || answer.FindRef("ref", &file) != B_OK || !BEntry(&file).Exists()
				|| sen::trash::IsInTrash(file) || store::IsReference(file))
			continue;
		if (std::find(publications.begin(), publications.end(), file) == publications.end())
			publications.push_back(file);
	}
	return publications;
}


status_t
OpenCited(const entry_ref& reference, int32 citedPage)
{
	const std::vector<entry_ref> publications = PublicationsOf(reference);
	const int best = PreferredPublication(publications);
	if (best < 0)
		return B_ENTRY_NOT_FOUND;
	return OpenAt(publications[best], citedPage);
}


status_t
OpenAt(const entry_ref& file, int32 citedPage)
{
	int page = 0;
	if (citedPage > 0) {
		BEntry entry(&file);
		BPath path;
		if (entry.GetPath(&path) == B_OK) {
			char label[16];
			snprintf(label, sizeof(label), "%d", static_cast<int>(citedPage));
			page = PageOfLabel(path.Path(), label);
		}
	}
	spdlog::info("opening {} for the citation (page {} of the work, {} of the file)", file.name, static_cast<int>(citedPage), page);

	if (page > 0) {
		BMessage launch(B_REFS_RECEIVED), properties;
		launch.AddRef("refs", &file);
		properties.AddInt32(sen::onto::core::attr::kPageStart, page);
		launch.AddMessage(sen::key::kRelationProperties, &properties);
		const status_t started = be_roster->Launch(kPlaceNavigator, &launch);
		if (started == B_OK || started == B_ALREADY_RUNNING)
			return B_OK;
		spdlog::warn("the navigator for places in documents did not start ({}): the file is opened without the place", strerror(started));
	}
	return sensei::OpenTarget(file);
}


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
