/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperCitationItems.h"

#include <string.h>

#include <Directory.h>
#include <Node.h>
#include <String.h>

#include <sen/Sen.h>
#include <sen/SenList.h>
#include <sen/SenOntoPapers.h>
#include <sen/Sensei.h>
#include <spdlog/spdlog.h>

#include "../../common/EntityFile.h"
#include "PaperKeys.h"
#include "PaperNotices.h"
#include "PaperStore.h"
#include "PaperString.h"
#include "PaperUpdates.h"

namespace paperboy {
namespace citation {

namespace {

/** the properties of one place of the citation */
void
AddPlace(BMessage* item, const CitationPlace& place, int year)
{
	if (!place.marker.empty())
		item->AddString(relation::kMarker, place.marker.c_str());
	if (year > 0)
		item->AddInt32(relation::kYear, year);
	if (place.pinpoint.pageStart > 0)
		item->AddInt32(relation::kPageStart, place.pinpoint.pageStart);
	if (place.pinpoint.pageEnd > 0)
		item->AddInt32(relation::kPageEnd, place.pinpoint.pageEnd);
	if (!place.pinpoint.section.empty())
		item->AddString(relation::kSection, place.pinpoint.section.c_str());
}

/** what Semantic Scholar says of the citation: the same for every place of the work */
void
AddFacts(BMessage* item, const CitedWork& work)
{
	for (const std::string& intent : work.intents)
		item->AddString(relation::kIntent, intent.c_str());
	if (work.influential >= 0)
		item->AddBool(relation::kInfluential, work.influential == 1);
}

/** what the list says of the work: the fields that a Reference is made from */
void
AddWork(BMessage* item, const ReferenceEntry& entry)
{
	if (!entry.title.empty())
		item->AddString(attr::kTitle, entry.title.c_str());
	if (!entry.authors.empty()) {
		std::vector<std::string> names = entry.authors;
		item->AddString(attr::kCreator, sen::list::Join(names, attr::kListSeparator).c_str());
	}
	if (!entry.doi.empty())
		item->AddString(attr::kIdentifier, entry.doi.c_str());
	if (!entry.arxivId.empty())
		item->AddString(attr::kArxivId, entry.arxivId.c_str());
	if (!entry.url.empty())
		item->AddString(attr::kUrl, entry.url.c_str());
	if (!entry.raw.empty())
		item->AddString(attr::kBibliographicCitation, entry.raw.c_str());
}

}	// namespace


int32
AddItems(const entry_ref& file, const std::vector<CitedWork>& works, BMessage* reply, bool byTitle)
{
	store::EnsureIndex(file);
	int32 local = 0;
	for (const CitedWork& work : works) {
		entry_ref target;
		bool isLocal = store::FindLocalWork(work.entry.doi, work.entry.arxivId, file, &target);
		// (the title is that of the work, without the mark of a publisher: bibo:status says that it was retracted)
		ReferenceEntry entry = work.entry;
		const bool retracted = work.retracted || SaysRetracted(entry.title);
		if (retracted)
			entry.title = PlainTitle(entry.title);
		// an entry without an id (the list of an ACL paper has none) is found by what it says of the work
		if (byTitle && !isLocal && entry.doi.empty() && entry.arxivId.empty() && !entry.title.empty())
			isLocal = store::FindLocalWorkByTitle(entry.title, entry.authors.empty() ? "" : entry.authors.front(), entry.year, file, &target);
		if (isLocal)
			local++;
		// (a retracted work is said so in the menu; a file or Reference of it that is here gets the status)
		if (isLocal && retracted)
			work::RaiseStatusOfWork(&target, entry.doi, "retracted");
		ReferenceEntry shown = entry;
		if (retracted)
			shown.title = RetractedName(entry.title);
		const std::string label = WorkLabel(shown) + (retracted && entry.title.empty() ? " (retracted)" : "");
		bool first = true;
		for (const CitationPlace& place : work.places) {
			BMessage item;
			item.AddString(sen::key::kItemId, work.key.c_str());
			item.AddString(sensei::key::kName, label.c_str());
			if (retracted)
				item.AddString(sen::onto::papers::attr::kStatus, "retracted");
			if (isLocal)
				item.AddRef(sen::key::kTargetRef, &target);
			else if (first)
				AddWork(&item, entry);
			AddPlace(&item, place, work.entry.year);
			AddFacts(&item, work);
			reply->AddMessage(sensei::key::kTargets, &item);
			first = false;
		}
	}
	return local;
}


status_t
Materialise(const entry_ref& file, const BMessage& request, BMessage* reply, bool byTitle)
{
	BMessage libraries;
	request.FindMessage(sensei::key::kLibraries, &libraries);
	entry_ref folder;
	bool haveFolder = libraries.FindRef(kReferenceType, &folder) == B_OK;
	if (!haveFolder) {
		BEntry entry(&file), parent;
		haveFolder = entry.GetParent(&parent) == B_OK && parent.GetRef(&folder) == B_OK;
	}
	if (!haveFolder)
		return B_ERROR;

	int32 made = 0, found = 0;
	BMessage item;
	for (int32 index = 0; request.FindMessage(sensei::key::kItems, index, &item) == B_OK; index++) {
		const std::string key = item.GetString(sen::key::kItemId, "");
		if (key.empty())
			continue;
		store::WorkFields fields;
		fields.title = item.GetString(attr::kTitle, "");
		fields.doi = item.GetString(attr::kIdentifier, "");
		fields.arxivId = item.GetString(attr::kArxivId, "");
		fields.citation = item.GetString(attr::kBibliographicCitation, "");
		fields.url = item.GetString(attr::kUrl, "");
		fields.venue = item.GetString(attr::kIsPartOf, "");
		fields.year = item.GetInt32(relation::kYear, 0);
		const char* authors = item.GetString(attr::kCreator, "");
		fields.authors = sen::list::Split(authors, attr::kListSeparator);

		// the work may be a file by now (the paper was added after the list was read)
		entry_ref entity;
		bool known = store::FindLocalWork(fields.doi, fields.arxivId, file, &entity);
		if (byTitle && !known && fields.doi.empty() && fields.arxivId.empty() && !fields.title.empty())
			known = store::FindLocalWorkByTitle(fields.title, fields.authors.empty() ? "" : fields.authors.front(), fields.year, file, &entity);
		if (known) {
			found++;
		} else {
			const std::string label = item.GetString(sensei::key::kName, "");
			// (a retracted work is named "<title> (retracted)" by RaiseStatusOfWork() below)
			std::string name = TruncateUtf8(!fields.title.empty() ? fields.title : (!label.empty() ? label : fields.citation), 120);
			if (name.empty())
				continue;
			const std::string disambiguator = fields.year > 0 ? std::to_string(fields.year) : key.substr(0, 12);
			bool created = false;
			status_t status = sensei::FindOrCreateEntityFile(file, kReferenceType, name.c_str(), disambiguator.c_str(),
				[&](BNode& node) {
					BString value;
					if (!fields.doi.empty() && node.ReadAttrString(attr::kIdentifier, &value) == B_OK)
						return fields.doi == value.String();
					if (!fields.arxivId.empty() && node.ReadAttrString(attr::kArxivId, &value) == B_OK)
						return fields.arxivId == value.String();
					return node.ReadAttrString(attr::kTitle, &value) == B_OK && fields.title == value.String();
				}, &entity, &created, &folder);
			if (status != B_OK) {
				spdlog::warn("no file for {}: {}", name, strerror(status));
				continue;
			}
			BNode node(&entity);
			const status_t written = store::WriteWork(node, fields);
			if (written != B_OK)
				spdlog::warn("could not write the attributes of {}: {}", name, strerror(written));
			if (created)
				made++;
			else
				found++;
		}
		const char* status = item.GetString(sen::onto::papers::attr::kStatus, "");
		if (*status != '\0')
			work::RaiseStatusOfWork(&entity, fields.doi, status);
		BMessage target;
		target.AddRef(sen::key::kTargetRef, &entity);
		target.AddString(sen::key::kItemId, key.c_str());
		reply->AddMessage(sensei::key::kTargets, &target);
	}
	spdlog::info("{}: {} reference(s) made, {} found", file.name, made, found);
	return B_OK;
}

}	// namespace citation
}	// namespace paperboy
