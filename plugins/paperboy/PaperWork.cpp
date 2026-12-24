/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWork.h"
#include "../../common/AttrWriter.h"

#include <Messenger.h>
#include <Roster.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <String.h>
#include <fs_attr.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <fs_attr.h>

#include <sen/SenAttributes.h>
#include <sen/Sen.h>
#include <sen/SenLibrary.h>
#include <sen/SenMessages.h>
#include <sen/SenMimeTypes.h>
#include <sen/SenOntoBooks.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoPapers.h>
#include <sen/SenTrash.h>
#include <sen/SenProvenance.h>
#include <spdlog/spdlog.h>

#include "../../common/EntityFile.h"
#include "../../common/OpenTarget.h"
#include "PaperDoi.h"
#include "PaperKeys.h"
#include "PaperServer.h"
#include "PaperSources.h"
#include "PaperStore.h"
#include "PaperUpdates.h"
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

constexpr char kPublicationsFolder[] = "Publications";
constexpr char kBookmarkType[] = "application/x-vnd.Be-bookmark";
constexpr char kBookmarkAddress[] = "META:url";
constexpr char kBookmarkTitle[] = "META:title";

bool
IsBookmark(const entry_ref& file)
{
	BNode node(&file);
	char type[B_MIME_TYPE_LENGTH];
	return node.InitCheck() == B_OK && BNodeInfo(&node).GetType(type) == B_OK && strcasecmp(type, kBookmarkType) == 0;
}

}	// namespace


std::string
BookmarkAddress(const entry_ref& file)
{
	BNode node(&file);
	BString address;
	if (!IsBookmark(file) || node.ReadAttrString(kBookmarkAddress, &address) != B_OK)
		return std::string();
	return address.String();
}


int
PreferredPublication(const std::vector<entry_ref>& publications)
{
	int best = -1, bestRank = 3;
	for (size_t index = 0; index < publications.size(); index++) {
		const int rank = IsBookmark(publications[index]) ? 2 : IsPreprint(publications[index]) ? 1 : 0;
		if (rank < bestRank) {
			best = static_cast<int>(index);
			bestRank = rank;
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


status_t
PublicationsFolder(BDirectory* folder)
{
	entry_ref library;
	status_t status = sen::library::FolderFor(NULL, &library);
	BDirectory root;
	if (status == B_OK)
		status = root.SetTo(&library);
	if (status == B_OK) {
		status = root.CreateDirectory(kPublicationsFolder, folder);
		if (status == B_FILE_EXISTS)
			status = folder->SetTo(&root, kPublicationsFolder);
	}
	return status;
}


std::string
PublicationName(const std::string& title)
{
	std::string name = TruncateUtf8(SqueezeBlanks(title), 120);
	std::replace(name.begin(), name.end(), '/', '-');
	return name;
}


status_t
KeepBookmark(const entry_ref& reference, const std::string& address, const std::string& title)
{
	if (address.empty())
		return B_BAD_VALUE;
	for (const entry_ref& publication : PublicationsOf(reference)) {
		if (BookmarkAddress(publication) == address)
			return B_OK;
	}

	BDirectory folder;
	status_t status = PublicationsFolder(&folder);
	if (status != B_OK)
		return status;
	const std::string name = PublicationName(title.empty() ? std::string(reference.name) : title);
	std::string fileName = name;
	entry_ref bookmark;
	// (the bookmark of the same page, made for another citation of it, serves this work too; another page of the same title gets a number)
	for (int number = 2; folder.Contains(fileName.c_str()); number++) {
		if (BEntry(&folder, fileName.c_str()).GetRef(&bookmark) == B_OK && BookmarkAddress(bookmark) == address)
			return RelatePublication(bookmark, reference, std::string());
		fileName = name + " (" + std::to_string(number) + ")";
	}

	BFile file;
	status = folder.CreateFile(fileName.c_str(), &file, true);
	if (status != B_OK)
		return status;
	sensei::AttrWriter writer(file);
	writer.Type(kBookmarkType);
	writer.String(kBookmarkAddress, address);
	writer.String(kBookmarkTitle, title);
	status = writer.Finish();
	file.Sync();
	if (status != B_OK)
		return status;
	status = BEntry(&folder, fileName.c_str()).GetRef(&bookmark);
	if (status != B_OK)
		return status;
	spdlog::info("bookmark {} for {}", fileName, reference.name);
	return RelatePublication(bookmark, reference, std::string());
}


std::string
VersionStageOf(const Paper& paper)
{
	static const std::string kArxivDoiPrefix = "10.48550/arxiv.";
	if (paper.type == "preprint" || paper.service == service::kArxiv || paper.doi.compare(0, kArxivDoiPrefix.size(), kArxivDoiPrefix) == 0)
		return "preprint";
	return "";
}


void
KeepAbstract(const entry_ref& reference, const Paper& paper, bool overwrite)
{
	const status_t result = StoreAbstract(reference, paper.abstract, paper.language, overwrite, NULL);
	if (result != B_OK && result != B_NOT_INITIALIZED)
		spdlog::warn("could not keep the abstract of {}: {}", reference.name, strerror(result));
}


status_t
MakeWork(const entry_ref& file, const Paper& paper, bool overwrite, entry_ref* reference, bool* created)
{
	*created = false;
	if (store::FindReference(paper.doi, paper.arxivId, paper.openAlexId, file, reference)) {
		BNode node(reference);
		const status_t updated = store::WriteReference(node, paper, overwrite);
		KeepAbstract(*reference, paper, overwrite);
		return updated;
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
	KeepAbstract(*reference, paper, overwrite);
	if (*created)
		spdlog::info("made the Reference '{}'", reference->name);
	return written;
}


status_t
Relate(const entry_ref& source, const entry_ref& target, const char* type, const BMessage& properties)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, type);
	add.AddRef(sen::key::kSourceRef, &source);
	add.AddRef(sen::key::kTargetRef, &target);
	if (!properties.IsEmpty())
		add.AddMessage(sen::key::kRelationProperties, &properties);
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		spdlog::warn("the SEN server: {}", answer.GetString(sen::key::kDetail, "no relation"));
		return B_ERROR;
	}
	return B_OK;
}


void
ForgetRelations(const entry_ref& reference)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return;
	// (the relations to the publications of the work are not here: other files are its publications as well)
	BMessage remove(sen::cmd::kRelationsRemoveMadeBy), answer;
	remove.AddRef(sen::key::kSourceRef, &reference);
	remove.AddString("types", sen::onto::books::mime::kAuthorship);
	remove.AddString("types", sen::onto::papers::mime::kSourceInstitution);
	remove.AddString("types", sen::mime::kAssociationRelation);
	if (AskServer(server, &remove, &answer) == B_OK && answer.GetInt32(sen::key::kStatus, 0) < 400 && answer.GetInt32(sen::key::kCount, 0) > 0)
		spdlog::info("{} relations of the Reference '{}' are made again", (int)answer.GetInt32(sen::key::kCount, 0), reference.name);
}


status_t
RelatePublication(const entry_ref& file, const entry_ref& reference, const std::string& stage)
{
	BMessage properties;
	if (!stage.empty())
		properties.AddString(sen::onto::papers::attr::kRelVersionStage, stage.c_str());
	return Relate(file, reference, sen::onto::papers::mime::kPublication, properties);
}


/** the language tag of a paper as a file name and a property can have it (en, de-AT) */
static std::string
LanguageTag(const std::string& language)
{
	std::string tag;
	for (char c : language) {
		if (!isalnum(static_cast<unsigned char>(c)) && c != '-')
			break;
		tag += c;
	}
	return tag;
}


static BMessage
AbstractProperties(const std::string& tag)
{
	BMessage properties;
	properties.AddString(sen::onto::core::attr::kRelDescriptionKind, "abstract");
	if (!tag.empty())
		properties.AddString(sen::onto::core::attr::kRelLanguage, tag.c_str());
	return properties;
}


/** whether the file says @p text (blanks at the ends aside) */
static bool
FileSays(const entry_ref& file, const char* text)
{
	BFile content(&file, B_READ_ONLY);
	off_t size = 0;
	if (content.InitCheck() != B_OK || content.GetSize(&size) != B_OK || size > 1024 * 1024)
		return false;
	std::string said(size, '\0');
	if (size > 0 && content.Read(&said[0], size) != size)
		return false;
	BString held(said.c_str()), wanted(text);
	held.Trim();
	wanted.Trim();
	return held == wanted;
}


/** a file of that name can take the abstract: there is none, it is empty, it describes something already, or it says the same. Else it is somebody's own */
static bool
CanTake(BDirectory& folder, const char* name, const std::string& text)
{
	BEntry entry(&folder, name);
	if (!entry.Exists())
		return true;
	BString relations(sen::onto::core::mime::kDescription);
	relations.RemoveFirst("relation/");
	relations.Prepend(sen::attr::kRelationPrefix);
	BNode node(&entry);
	attr_info info;
	off_t size = 0;
	entry_ref ref;
	return (node.GetSize(&size) == B_OK && size == 0) || node.GetAttrInfo(relations.String(), &info) == B_OK
		|| (entry.GetRef(&ref) == B_OK && FileSays(ref, text.c_str()));
}


status_t
StoreAbstract(const entry_ref& work, const std::string& abstract, const std::string& language, bool overwrite, entry_ref* stored)
{
	// an abstract that the work still has as attribute (made by an earlier version, or typed) moves into the file; it stays unless @p overwrite
	BNode node(&work);
	BString held;
	const bool inAttribute = node.ReadAttrString(attr::kDescription, &held) == B_OK && !held.IsEmpty();
	const std::string text = (inAttribute && !overwrite) || abstract.empty() ? std::string(held.String()) : abstract;
	if (text.empty())
		return B_OK;

	BEntry entry(&work), parent;
	BDirectory folder;
	status_t result = entry.GetParent(&parent);
	if (result == B_OK)
		result = folder.SetTo(&parent);
	if (result != B_OK)
		return result;

	// beside the work, with its name (a paper file without its extension); the abstract of another language is a file of its own
	std::string base = work.name;
	for (const char* extension : {".pdf", ".epub"}) {
		const size_t length = strlen(extension);
		if (base.size() > length && strcasecmp(base.c_str() + base.size() - length, extension) == 0)
			base.erase(base.size() - length);
	}
	// (a work that was named as retracted keeps the abstract that it has)
	base = TruncateUtf8(PlainTitle(base), B_FILE_NAME_LENGTH - 24);
	const std::string tag = LanguageTag(language);
	std::string name = base + ".md";
	BString other;
	if (!tag.empty() && BNode(&folder, name.c_str()).ReadAttrString(attr::kLanguage, &other) == B_OK && !other.IsEmpty() && other != tag.c_str())
		name = base + "." + tag + ".md";
	if (!CanTake(folder, name.c_str(), text))
		name = base + ".abstract" + (tag.empty() ? "" : "." + tag) + ".md";
	if (!CanTake(folder, name.c_str(), text))
		return B_FILE_EXISTS;

	BFile file(&folder, name.c_str(), B_READ_WRITE | B_CREATE_FILE);
	off_t size = 0;
	result = file.InitCheck();
	if (result == B_OK)
		result = file.GetSize(&size);
	if (result != B_OK)
		return result;
	// (what is in the file stays: it may have been corrected by hand)
	if (size == 0 || overwrite) {
		const std::string content = text + "\n";
		if (file.SetSize(0) != B_OK || file.WriteAt(0, content.data(), content.size()) != static_cast<ssize_t>(content.size()))
			return B_IO_ERROR;
	}
	sensei::AttrWriter writer(file);
	writer.Type("text/markdown");
	// (what it is, besides being Markdown; a type that someone gave it stays)
	BString semantic;
	if (file.ReadAttrString(sen::attr::kType, &semantic) != B_OK || semantic.IsEmpty())
		writer.String(sen::attr::kType, sen::onto::papers::mime::kAbstract, B_MIME_STRING_TYPE);
	if (!tag.empty())
		writer.String(attr::kLanguage, tag);
	result = writer.Finish(sen::provenance::OriginOf(node).String());
	file.Sync();
	if (result != B_OK)
		return result;

	entry_ref description;
	result = BEntry(&folder, name.c_str()).GetRef(&description);
	if (result != B_OK)
		return result;
	result = Relate(description, work, sen::onto::core::mime::kDescription, AbstractProperties(tag));
	if (result != B_OK)
		return result;
	if (stored != NULL)
		*stored = description;
	// (the attribute goes only when the file says what it said, or was replaced on request)
	if (inAttribute && (overwrite || FileSays(description, held.String())))
		node.RemoveAttr(attr::kDescription);
	return B_OK;
}


status_t
StorePaperAbstract(const entry_ref& file, const entry_ref* reference, const std::string& abstract, const std::string& language, bool overwrite)
{
	if (reference == NULL)
		return StoreAbstract(file, abstract, language, overwrite, NULL);

	// one text for the work and for the file that publishes it
	BNode node(&file);
	BString held;
	const bool inAttribute = node.ReadAttrString(attr::kDescription, &held) == B_OK && !held.IsEmpty();
	entry_ref text;
	status_t result = StoreAbstract(*reference, abstract.empty() ? std::string(held.String()) : abstract, language, overwrite, &text);
	if (result != B_OK || text.name == NULL)
		return result;
	result = Relate(text, file, sen::onto::core::mime::kDescription, AbstractProperties(LanguageTag(language)));
	if (result == B_OK && inAttribute && (overwrite || FileSays(text, held.String())))
		node.RemoveAttr(attr::kDescription);
	return result;
}

status_t
MoveAbstract(const entry_ref& file)
{
	BNode node(&file);
	BString held, language, arxivId, openAlexId;
	if (node.ReadAttrString(attr::kDescription, &held) != B_OK || held.IsEmpty())
		return B_ENTRY_NOT_FOUND;
	node.ReadAttrString(attr::kLanguage, &language);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo(&node).GetType(type);
	if (strcmp(type, sen::onto::papers::mime::kReference) == 0)
		return StoreAbstract(file, std::string(), language.String(), false, NULL);

	// only a paper: the description of anything else (a person, a place, an event) is not an abstract
	BString semantic;
	attr_info state;
	if ((node.ReadAttrString(sen::attr::kType, &semantic) != B_OK || semantic != kSemanticType) && node.GetAttrInfo(attr::kState, &state) != B_OK)
		return B_ENTRY_NOT_FOUND;

	node.ReadAttrString(attr::kArxivId, &arxivId);
	node.ReadAttrString(attr::kOpenAlexWork, &openAlexId);
	entry_ref reference;
	const bool found = store::FindReference(store::StoredDoi(node), arxivId.String(), openAlexId.String(), file, &reference);
	return StorePaperAbstract(file, found ? &reference : NULL, std::string(), language.String(), false);
}


}	// namespace work
}	// namespace paperboy
