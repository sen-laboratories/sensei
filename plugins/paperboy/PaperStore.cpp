/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperStore.h"
#include "../../common/AttrWriter.h"

#include <cstdlib>
#include <ctime>
#include <cstring>
#include <utility>
#include <vector>

#include <Entry.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Query.h>
#include <String.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>
#include <fs_index.h>

#include <sen/Sen.h>
#include <sen/SenList.h>
#include <sen/SenRelationViews.h>
#include <sen/SenTrash.h>
#include <sen/SenProvenance.h>
#include <spdlog/spdlog.h>

#include "PaperDate.h"
#include "PaperDoi.h"
#include "PaperKeys.h"
#include "PaperReferences.h"
#include "PaperSources.h"
#include "PaperTerms.h"

namespace paperboy {
namespace store {

namespace {

/** cap of the cited works that the state keeps: a survey with thousands of references would make a huge attribute */
constexpr size_t kMaxStoredReferences = 500;

bool
HasValue(BNode& node, const char* name)
{
	attr_info info;
	return node.GetAttrInfo(name, &info) == B_OK && info.size > 1;
}

status_t
PutString(sensei::AttrWriter& file, const char* name, const std::string& value, bool overwrite)
{
	if (value.empty())
		return B_OK;
	if (!overwrite && HasValue(file.Node(), name)) {
		spdlog::debug("keeping {}", name);
		return B_OK;
	}
	return file.String(name, value);
}

status_t
PutMessage(sensei::AttrWriter& file, const char* name, const BMessage& message)
{
	ssize_t size = message.FlattenedSize();
	std::vector<char> buffer(size);
	status_t status = message.Flatten(buffer.data(), size);
	if (status != B_OK)
		return file.Keep(name, status);
	return file.Write(name, B_MESSAGE_TYPE, buffer.data(), size);
}

/** the data of the access is replaced by every run, so a link that is gone does not stay */
void
Replace(sensei::AttrWriter& file, const char* name, const std::string& value)
{
	if (value.empty())
		file.Node().RemoveAttr(name);
	else
		PutString(file, name, value, true);
}

/** The values of a list attribute (authors, keywords) in one string: the papers ontology defines them as lists with a comma, a name that has one is quoted. */
std::string
Join(const std::vector<std::string>& values)
{
	return sen::list::Join(values, attr::kListSeparator);
}

BMessage
AuthorsMessage(const Paper& paper)
{
	BMessage authors;
	for (const Author& author : paper.authors) {
		BMessage person;
		person.AddString(key::kName, author.name.c_str());
		if (!author.orcid.empty())
			person.AddString(key::kOrcid, ("https://orcid.org/" + author.orcid).c_str());
		for (const Affiliation& affiliation : author.affiliations)
			person.AddString(key::kAffiliation, affiliation.name.c_str());
		authors.AddMessage(key::kPerson, &person);
	}
	return authors;
}

BMessage
EncodingMessage(const Paper& paper)
{
	BMessage encodings;
	for (const Location& location : paper.locations) {
		BMessage object;
		object.AddString(key::kContentUrl, location.Url().c_str());
		object.AddString(key::kFormat, location.pdfUrl.empty() ? "text/html" : "application/pdf");
		object.AddString(key::kSource, location.source.c_str());
		if (!paper.oaStatus.empty())
			object.AddString(key::kOaStatus, paper.oaStatus.c_str());
		if (!location.version.empty())
			object.AddString(key::kVersion, location.version.c_str());
		if (!location.license.empty())
			object.AddString(key::kLicense, location.license.c_str());
		object.AddBool(key::kIsBest, location.isBest);
		encodings.AddMessage(key::kMediaObject, &object);
	}
	return encodings;
}

BMessage
StateMessage(const char* status, const char* doiSource, const std::string& openAlexId, bool unpaywall,
	const std::vector<Reference>& references, const std::string& service = "")
{
	BMessage state;
	state.AddString(key::kStatus, status);
	state.AddInt64(key::kChecked, (int64) time(NULL));
	if (doiSource != NULL && doiSource[0] != '\0')
		state.AddString(key::kDoiSource, doiSource);
	if (!openAlexId.empty())
		state.AddString(key::kOpenAlexId, openAlexId.c_str());
	if (!service.empty())
		state.AddString(key::kService, service.c_str());
	state.AddBool(key::kUnpaywall, unpaywall);
	for (size_t i = 0; i < references.size() && i < kMaxStoredReferences; i++) {
		BMessage reference;
		reference.AddString(key::kRefId, references[i].openAlexId.c_str());
		reference.AddString(key::kRefDoi, references[i].doi.c_str());
		reference.AddString(key::kRefTitle, references[i].title.c_str());
		reference.AddInt32(key::kRefYear, references[i].year);
		if (references[i].retracted)
			reference.AddBool(key::kRefRetracted, true);
		state.AddMessage(key::kReference, &reference);
	}
	return state;
}

bool
ReadMessage(BNode& node, const char* name, BMessage* message)
{
	attr_info info;
	if (node.GetAttrInfo(name, &info) != B_OK || info.type != B_MESSAGE_TYPE || info.size <= 0)
		return false;
	std::vector<char> buffer(info.size);
	if (node.ReadAttr(name, B_MESSAGE_TYPE, 0, buffer.data(), info.size) != info.size)
		return false;
	return message->Unflatten(buffer.data()) == B_OK;
}

}	// namespace


std::string
StoredDoi(BNode& node)
{
	BString value;
	if (node.ReadAttrString(attr::kIdentifier, &value) != B_OK)
		return "";
	return NormalizeDoi(value.String());
}


bool
StoredReferences(BNode& node, std::vector<Reference>* references)
{
	BMessage state;
	if (!ReadMessage(node, attr::kState, &state))
		return false;

	type_code type;
	int32 count;
	if (state.GetInfo(key::kReference, &type, &count) != B_OK)
		return false;
	for (int32 i = 0; i < count; i++) {
		BMessage entry;
		if (state.FindMessage(key::kReference, i, &entry) != B_OK)
			continue;
		Reference reference;
		reference.openAlexId = entry.GetString(key::kRefId, "");
		reference.doi = entry.GetString(key::kRefDoi, "");
		reference.title = entry.GetString(key::kRefTitle, "");
		reference.year = entry.GetInt32(key::kRefYear, 0);
		reference.retracted = entry.GetBool(key::kRefRetracted, false);
		references->push_back(reference);
	}
	return true;
}


status_t
SetSemanticType(const entry_ref& file)
{
	BNode node(&file);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;

	BNodeInfo info(&node);
	char haikuType[B_MIME_TYPE_LENGTH];
	if (info.GetType(haikuType) != B_OK || haikuType[0] == '\0') {
		BMimeType guess;
		if (BMimeType::GuessMimeType(&file, &guess) == B_OK
				&& (status = info.SetType(guess.Type())) != B_OK) {
			spdlog::warn("could not set the type of {}: {}", file.name, strerror(status));
			return status;
		}
	}

	BString current;
	if (node.ReadAttrString(sen::attr::kType, &current) == B_OK && current == kSemanticType)
		return B_OK;

	status = sensei::AttrWriter(node).String(sen::attr::kType, kSemanticType, B_MIME_STRING_TYPE);
	if (status != B_OK)
		spdlog::warn("could not set {} of {}: {}", sen::attr::kType, file.name, strerror(status));
	else
		spdlog::info("{} of {} is {}", sen::attr::kType, file.name, kSemanticType);
	return status;
}


namespace {

/** the bibliographic data and the access data: what a paper and its work have in common. The caller ends the step (Finish), so that it can add to it. */
void
WriteFields(sensei::AttrWriter& writer, const Paper& paper, bool overwrite)
{
	BNode& node = writer.Node();

	// the DOI: another kind of identifier that someone put there stays
	BString existing;
	bool foreign = node.ReadAttrString(attr::kIdentifier, &existing) == B_OK && !existing.IsEmpty()
		&& NormalizeDoi(existing.String()).empty();
	if (foreign && !overwrite)
		spdlog::warn("{} holds '{}', not a DOI: keeping it", attr::kIdentifier, existing.String());
	else
		PutString(writer, attr::kIdentifier, paper.doi, true);
	// (the other ids are for finding the work: queries for a cited paper by its arXiv id, a Reference by its OpenAlex id)
	PutString(writer, attr::kArxivId, paper.arxivId, false);
	PutString(writer, attr::kOpenAlexWork, paper.openAlexId, false);

	// bibliographic data: fills what is missing
	PutString(writer, attr::kTitle, paper.title, overwrite);
	PutString(writer, attr::kType, paper.type, overwrite);
	PutString(writer, attr::kLanguage, paper.language, overwrite);
	PutString(writer, attr::kPublisher, paper.publisher, overwrite);
	PutString(writer, attr::kIsPartOf, paper.venue, overwrite);
	// (not the abstract: it is a text of its own, see work::StoreAbstract)
	PutString(writer, attr::kSubject, Join(SubjectTerms(paper)), overwrite);

	std::vector<std::string> names;
	for (const Author& author : paper.authors)
		names.push_back(author.name);
	PutString(writer, attr::kCreator, Join(names), overwrite);

	time_t date = ParseDate(paper.date);
	if (date != (time_t) -1 && (overwrite || !HasValue(node, attr::kDate))) {
		writer.Time(attr::kDate, date);
	}

	if (!paper.authors.empty() && (overwrite || !HasValue(node, attr::kAuthor)))
		PutMessage(writer, attr::kAuthor, AuthorsMessage(paper));
	else if (paper.authors.empty())
		spdlog::debug("no authors to write");

	// access: replaced on every run
	PutString(writer, attr::kUrl, SourcePage(paper), true);		// (without one, what is there stays: the address that a citation gave)
	Replace(writer, attr::kContentUrl, paper.FullTextUrl());
	Replace(writer, attr::kOaStatus, paper.oaStatus.empty() && paper.fromOpenAlex ? "closed" : paper.oaStatus);
	if (paper.locations.empty())
		node.RemoveAttr(attr::kEncoding);
	else
		PutMessage(writer, attr::kEncoding, EncodingMessage(paper));
	if (paper.citedByCount >= 0) {
		int32 count = paper.citedByCount;
		writer.Int32(attr::kCitationCount, count);
	}
}

}	// namespace


status_t
WritePaper(BNode& node, const Paper& paper, const char* doiSource, bool unpaywall, bool overwrite,
	const std::vector<Reference>& references)
{
	sensei::AttrWriter writer(node);
	if (writer.Status() != B_OK)
		return writer.Status();
	WriteFields(writer, paper, overwrite);
	// (the state says that the lookup was done: not after a failed write, so that it is done again)
	if (writer.Status() == B_OK)
		PutMessage(writer, attr::kState,
			StateMessage(outcome::kOk, doiSource, paper.openAlexId, unpaywall, references, paper.service));
	// (a file that cannot be written is a failure of the whole step)
	const status_t result = writer.Finish(RecordPage(paper).c_str());
	node.Sync();
	return result;
}


status_t
WriteReference(BNode& node, const Paper& paper, bool overwrite)
{
	sensei::AttrWriter writer(node);
	if (writer.Status() != B_OK)
		return writer.Status();
	WriteFields(writer, paper, overwrite);
	const status_t result = writer.Finish(RecordPage(paper).c_str());
	node.Sync();
	return result;
}


status_t
WriteNotFound(BNode& node, const char* statusName)
{
	sensei::AttrWriter writer(node);
	return PutMessage(writer, attr::kState, StateMessage(statusName, "", "", false, std::vector<Reference>()));
}


status_t
WriteDocumentTitle(BNode& node, const std::string& title, bool overwrite)
{
	sensei::AttrWriter writer(node);
	status_t result = PutString(writer, attr::kTitle, title, overwrite);
	if (result == B_OK)
		result = PutMessage(writer, attr::kState,
			StateMessage(outcome::kTitleFromDocument, "", "", false, std::vector<Reference>()));
	node.Sync();
	return result;
}


void
EnsureIndex(const entry_ref& file)
{
	dev_t device = file.device;
	// (the queries for a work that is on this computer: a query needs the index of its first attribute)
	for (const char* name : {attr::kIdentifier, attr::kArxivId, attr::kOpenAlexWork, attr::kTitle}) {
		index_info info;
		if (fs_stat_index(device, name, &info) == 0)
			continue;
		if (fs_create_index(device, name, B_STRING_TYPE, 0) == 0)
			spdlog::info("made the index {} on the volume of {}", name, file.name);
		else
			spdlog::debug("no index {} on the volume of {}: {}", name, file.name, strerror(errno));
	}
}


namespace {

/** the files that have the value in the attribute, on one volume (the paper itself and what is thrown away are not among them) */
void
FilesWith(const BVolume& volume, const char* attribute, const std::string& value, const entry_ref& near, std::vector<entry_ref>* hits)
{
	if (value.empty() || !volume.KnowsQuery() || !volume.KnowsAttr())
		return;
	BString predicate;
	predicate << attribute << "==\"" << value.c_str() << "\"";
	BQuery query;
	if (query.SetVolume(&volume) != B_OK || query.SetPredicate(predicate.String()) != B_OK || query.Fetch() != B_OK)
		return;
	entry_ref hit;
	while (query.GetNextRef(&hit) == B_OK) {
		if (hit.device == near.device && hit.directory == near.directory && BString(hit.name) == near.name)
			continue;		// the paper itself
		if (sen::trash::IsInTrash(hit) || sen::views::IsInRelationViews(hit))
			continue;		// (a paper that was thrown away is not the paper)
		hits->push_back(hit);
	}
}


}	// namespace


bool
FindLocalWork(const std::string& doi, const std::string& arxivId, const entry_ref& near, entry_ref* found)
{
	// the own volume first, then the others
	std::vector<BVolume> volumes;
	BVolume own(near.device);
	if (own.InitCheck() == B_OK)
		volumes.push_back(own);
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.Device() != near.device)
			volumes.push_back(volume);
	}

	// an arXiv paper has the DOI that arXiv gives it (10.48550/arxiv.1810.04805), and a list that names the preprint by its arXiv id means that file
	static const std::string kArxivDoiPrefix = "10.48550/arxiv.";
	const std::string arxivDoi = arxivId.empty() ? std::string() : kArxivDoiPrefix + arxivId;
	std::string doiArxivId;
	if (doi.size() > kArxivDoiPrefix.size()) {
		std::string lower = doi;
		for (char& letter : lower)
			letter = static_cast<char>(tolower(static_cast<unsigned char>(letter)));
		if (lower.compare(0, kArxivDoiPrefix.size(), kArxivDoiPrefix) == 0)
			doiArxivId = doi.substr(kArxivDoiPrefix.size());
	}
	const std::pair<const char*, const std::string*> keys[] = {{attr::kIdentifier, &doi}, {attr::kArxivId, &arxivId}, {attr::kIdentifier, &arxivDoi}, {attr::kArxivId, &doiArxivId}};
	for (const auto& key : keys) {
		std::vector<entry_ref> hits;
		for (const BVolume& each : volumes) {
			FilesWith(each, key.first, *key.second, near, &hits);
			if (!hits.empty())
				break;
		}
		if (hits.empty())
			continue;
		*found = hits.front();
		for (const entry_ref& hit : hits) {
			if (IsReference(hit)) {
				*found = hit;
				break;
			}
		}
		// a file of the work: its Reference is the target, if the work has one (found by the ids that the file has, which the list may not give)
		if (!IsReference(*found)) {
			BNode node(found);
			BString fileArxiv;
			node.ReadAttrString(attr::kArxivId, &fileArxiv);
			BString fileOpenAlex;
			node.ReadAttrString(attr::kOpenAlexWork, &fileOpenAlex);
			entry_ref reference;
			if (FindReference(StoredDoi(node), fileArxiv.String(), fileOpenAlex.String(), near, &reference))
				*found = reference;
		}
		return true;
	}
	return false;
}


namespace {

/** the letters and digits of a title in lower case without accents: what two spellings of one title have in common */
std::string
TitleKey(const std::string& title)
{
	std::string key;
	for (char letter : FoldName(title)) {
		if (isalnum(static_cast<unsigned char>(letter)))
			key += static_cast<char>(tolower(static_cast<unsigned char>(letter)));
	}
	return key;
}

/** a pattern for a query that finds a title in any case: every letter is a set of both ("[aA]"), what a pattern means is escaped */
std::string
AnyCasePattern(const std::string& title)
{
	std::string pattern;
	for (char letter : title) {
		const unsigned char byte = static_cast<unsigned char>(letter);
		if (isalpha(byte) && byte < 0x80) {
			pattern += '[';
			pattern += static_cast<char>(tolower(byte));
			pattern += static_cast<char>(toupper(byte));
			pattern += ']';
		} else if (letter == '*' || letter == '?' || letter == '[' || letter == ']' || letter == '\\' || letter == '"') {
			pattern += '?';		// (any character: the work is checked by its key afterwards)
		} else {
			pattern += letter;
		}
	}
	return pattern;
}

}	// namespace


bool
FindLocalWorkByTitle(const std::string& title, const std::string& firstFamily, int year, const entry_ref& near, entry_ref* found)
{
	const std::string wanted = TitleKey(title);
	if (wanted.size() < 12)
		return false;		// (a short title is any number of works)
	const std::string family = firstFamily.empty() ? std::string() : TitleKey(firstFamily);

	std::vector<BVolume> volumes;
	BVolume own(near.device);
	if (own.InitCheck() == B_OK)
		volumes.push_back(own);
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.Device() != near.device)
			volumes.push_back(volume);
	}

	std::vector<entry_ref> fits;
	const std::string pattern = AnyCasePattern(title);
	for (const BVolume& each : volumes) {
		if (!each.KnowsQuery() || !each.KnowsAttr())
			continue;
		BString predicate;
		predicate << attr::kTitle << "==\"" << pattern.c_str() << "\"";
		BQuery query;
		if (query.SetVolume(&each) != B_OK || query.SetPredicate(predicate.String()) != B_OK || query.Fetch() != B_OK)
			continue;
		entry_ref hit;
		while (query.GetNextRef(&hit) == B_OK) {
			if (hit.device == near.device && hit.directory == near.directory && BString(hit.name) == near.name)
				continue;
			if (sen::trash::IsInTrash(hit) || sen::views::IsInRelationViews(hit))
				continue;
			BNode node(&hit);
			BString value;
			if (node.ReadAttrString(attr::kTitle, &value) != B_OK || TitleKey(value.String()) != wanted)
				continue;
			// the year: the same or one off (the preprint and the paper); a file without a date does not contradict
			time_t date = 0;
			if (year > 0 && node.ReadAttr(attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) == sizeof(date)) {
				struct tm parts;
				gmtime_r(&date, &parts);
				if (abs(parts.tm_year + 1900 - year) > 1)
					continue;
			}
			// the first author: one of the authors of the file, when the file names any
			if (!family.empty() && node.ReadAttrString(attr::kCreator, &value) == B_OK && !value.IsEmpty()
					&& TitleKey(value.String()).find(family) == std::string::npos)
				continue;
			fits.push_back(hit);
		}
	}
	if (fits.empty())
		return false;

	// a Reference before a file; works that are different (not the same Reference and its publications) are no answer
	std::vector<entry_ref> references;
	for (const entry_ref& hit : fits) {
		if (IsReference(hit))
			references.push_back(hit);
	}
	if (references.size() > 1)
		return false;
	if (references.size() == 1) {
		*found = references.front();
		return true;
	}
	if (fits.size() > 1)
		return false;
	*found = fits.front();
	return true;
}


bool
FindLocalFile(const std::string& doi, const entry_ref& near, entry_ref* found)
{
	return FindLocalWork(doi, "", near, found);
}


status_t
WriteWebPage(BNode& node, const WebPage& page, bool overwrite)
{
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;
	sensei::AttrWriter writer(node);
	result = PutString(writer, attr::kUrl, page.url, true);
	if (result != B_OK)
		return result;
	PutString(writer, attr::kTitle, page.title, overwrite);
	PutString(writer, attr::kCreator, Join(page.authors), overwrite);
	PutString(writer, attr::kPublisher, page.publisher, overwrite);
	PutString(writer, attr::kLanguage, page.language, overwrite);
	// what the page of an article gives: where its PDF is, and its DOI (which is never replaced: it says which work this is)
	PutString(writer, attr::kContentUrl, page.pdfUrl, overwrite);
	PutString(writer, attr::kIdentifier, page.doi, false);
	const time_t date = ParseDate(page.date);
	if (date != (time_t) -1 && (overwrite || !HasValue(node, attr::kDate)))
		writer.Time(attr::kDate, date);
	node.Sync();
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish(page.url.c_str());
}


status_t
WriteWork(BNode& node, const WorkFields& fields)
{
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;
	sensei::AttrWriter writer(node);
	PutString(writer, attr::kTitle, fields.title, false);
	PutString(writer, attr::kCreator, Join(fields.authors), false);
	PutString(writer, attr::kIdentifier, fields.doi, false);
	PutString(writer, attr::kArxivId, fields.arxivId, false);
	PutString(writer, attr::kBibliographicCitation, fields.citation, false);
	PutString(writer, attr::kUrl, fields.url, false);
	PutString(writer, attr::kIsPartOf, fields.venue, false);
	if (fields.year > 0 && !HasValue(node, attr::kDate)) {
		time_t date = ParseDate(std::to_string(fields.year));
		if (date != (time_t) -1)
			writer.Time(attr::kDate, date);
	}
	node.Sync();
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish();
}


bool
IsReference(const entry_ref& file)
{
	BNode node(&file);
	char type[B_MIME_TYPE_LENGTH];
	type[0] = '\0';
	BNodeInfo(&node).GetType(type);
	return strcmp(type, kReferenceType) == 0;
}


bool
FindReference(const std::string& doi, const std::string& arxivId, const std::string& openAlexId, const entry_ref& near, entry_ref* found)
{
	std::vector<BVolume> volumes;
	BVolume own(near.device);
	if (own.InitCheck() == B_OK)
		volumes.push_back(own);
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.Device() != near.device)
			volumes.push_back(volume);
	}

	const std::pair<const char*, const std::string*> keys[] = {{attr::kIdentifier, &doi}, {attr::kArxivId, &arxivId}, {attr::kOpenAlexWork, &openAlexId}};
	for (const auto& key : keys) {
		for (const BVolume& each : volumes) {
			std::vector<entry_ref> hits;
			FilesWith(each, key.first, *key.second, near, &hits);
			for (const entry_ref& hit : hits) {
				if (IsReference(hit)) {
					*found = hit;
					return true;
				}
			}
		}
	}
	return false;
}


std::vector<entry_ref>
FindPublications(const std::string& doi, const std::string& arxivId, const entry_ref& reference)
{
	std::vector<BVolume> volumes;
	BVolume own(reference.device);
	if (own.InitCheck() == B_OK)
		volumes.push_back(own);
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.Device() != reference.device)
			volumes.push_back(volume);
	}

	std::vector<entry_ref> publications;
	const std::pair<const char*, const std::string*> keys[] = {{attr::kIdentifier, &doi}, {attr::kArxivId, &arxivId}};
	for (const auto& key : keys) {
		for (const BVolume& each : volumes) {
			std::vector<entry_ref> hits;
			FilesWith(each, key.first, *key.second, reference, &hits);
			for (const entry_ref& hit : hits) {
				if (IsReference(hit))
					continue;
				bool known = false;
				for (const entry_ref& other : publications)
					known = known || other == hit;
				if (!known)
					publications.push_back(hit);
			}
		}
	}
	return publications;
}

}	// namespace store
}	// namespace paperboy
