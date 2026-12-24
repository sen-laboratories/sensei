/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperNotices.h"
#include "../../common/AttrWriter.h"

#include <ctime>

#include <Entry.h>
#include <Message.h>
#include <Node.h>
#include <NodeInfo.h>
#include <String.h>
#include <TypeConstants.h>

#include <sen/SenOntoPapers.h>
#include <sen/SenProvenance.h>
#include <spdlog/spdlog.h>

#include "PaperDate.h"
#include "PaperDoi.h"
#include "PaperHttp.h"
#include "PaperKeys.h"
#include "PaperStore.h"
#include "PaperString.h"
#include "PaperUpdates.h"
#include "PaperWork.h"

namespace paperboy {
namespace work {

namespace {

/** the DOIs of arXiv and Zenodo are not of Crossref: there is nothing to ask */
bool
AtCrossref(const std::string& doi)
{
	return !doi.empty() && doi.compare(0, 9, "10.48550/") != 0 && doi.compare(0, 9, "10.5281/z") != 0;
}


bool
ReadRecord(HttpClient& http, const std::string& doi, UpdateRecord* record)
{
	if (!AtCrossref(doi))
		return false;
	HttpOptions options;
	options.minInterval = 200000;
	options.maxAttempts = 2;
	std::string body;
	const status_t status = http.Get(CrossrefWorkUrl(doi), &body, options);
	if (status != B_OK) {
		if (status != B_ENTRY_NOT_FOUND)
			spdlog::warn("Crossref could not be asked about notices for {}: {}", doi, strerror(status));
		return false;
	}
	return ParseCrossrefUpdates(body, record);
}


/** the state of a work is only raised: what is worse stays */
void
RaiseStatus(const entry_ref& file, const std::string& status)
{
	if (status.empty())
		return;
	BNode node(&file);
	BString held;
	node.ReadAttrString(sen::onto::papers::attr::kStatus, &held);
	if (StatusRank(status) <= StatusRank(held.String()))
		return;
	const BString value(status.c_str());
	const status_t written = node.WriteAttrString(sen::onto::papers::attr::kStatus, &value);
	if (written == B_OK)
		sen::provenance::Stamp(node);
	else
		spdlog::warn("could not write the status of {}: {}", file.name, strerror(written));
}


/** The Reference @p file (a file that SEN made) gets the name @p name, with a number if that is taken. @p file is updated. */
void
NameReference(entry_ref* file, const std::string& name)
{
	BNode node(file);
	char type[B_MIME_TYPE_LENGTH];
	if (name.empty() || name == file->name || BNodeInfo(&node).GetType(type) != B_OK || strcasecmp(type, kReferenceType) != 0)
		return;
	BEntry entry(file);
	for (int attempt = 1; attempt <= 9; attempt++) {
		const std::string candidate = attempt == 1 ? name : name + " " + std::to_string(attempt);
		if (candidate == file->name)
			return;
		const status_t status = entry.Rename(candidate.c_str(), false);
		if (status == B_OK) {
			entry.GetRef(file);
			return;
		}
		if (status != B_FILE_EXISTS) {
			spdlog::warn("could not rename {} to {}: {}", file->name, candidate, strerror(status));
			return;
		}
	}
}


/** The Reference of a retraction notice is called after the work alone, in its title as in its name (menus and folders show the title): the relation says that it is the retraction. */
void
NameAsNotice(entry_ref* file)
{
	BNode node(file);
	char type[B_MIME_TYPE_LENGTH];
	if (BNodeInfo(&node).GetType(type) != B_OK || strcasecmp(type, kReferenceType) != 0)
		return;
	BString title;
	if (node.ReadAttrString(sen::onto::papers::attr::kTitle, &title) == B_OK) {
		const std::string plain = PlainNoticeTitle(title.String());
		if (plain != title.String()) {
			sensei::AttrWriter writer(node);
			writer.String(sen::onto::papers::attr::kTitle, plain);
			writer.Finish();
		}
	}
	NameReference(file, TruncateUtf8(PlainNoticeTitle(file->name), 120));
}


/**
 * A Reference of a retracted work is called "<title> (retracted)" (SEN made the file and named it after the title), its title has no mark. Other files keep their name: the
 * paper that is enriched is renamed by the rename setting. @p file is updated.
 */
void
NameAsRetracted(entry_ref* file)
{
	BNode node(file);
	char type[B_MIME_TYPE_LENGTH];
	if (BNodeInfo(&node).GetType(type) != B_OK || strcasecmp(type, kReferenceType) != 0)
		return;
	BString title;
	if (node.ReadAttrString(sen::onto::papers::attr::kTitle, &title) == B_OK) {
		const std::string plain = PlainTitle(title.String());
		if (plain != title.String()) {
			sensei::AttrWriter writer(node);
			writer.String(sen::onto::papers::attr::kTitle, plain);
			writer.Finish();
		}
	}
	NameReference(file, RetractedName(TruncateUtf8(PlainTitle(file->name), 108)));
}


/** the Reference of the work with the DOI: the one that is there, else made of what Crossref says of it (@p fallbackTitle if it says nothing) */
status_t
ReferenceFor(HttpClient& http, const entry_ref& context, const std::string& doi, const std::string& fallbackTitle, const std::string& fallbackDate, entry_ref* reference)
{
	if (store::FindReference(doi, "", "", context, reference))
		return B_OK;
	Paper paper;
	paper.doi = doi;
	paper.title = fallbackTitle;
	paper.date = fallbackDate;
	UpdateRecord record;
	if (ReadRecord(http, doi, &record) && !record.title.empty()) {
		paper.title = record.title;
		paper.date = record.date;
		paper.year = record.year;
		paper.venue = record.venue;
	}
	// (a publisher's mark in the title says it even before the notice is read)
	UnmarkTitle(&paper);
	bool created = false;
	const status_t result = MakeWork(context, paper, false, reference, &created);
	if (result == B_OK && paper.retracted)
		RaiseStatusOfWork(reference, doi, "retracted");
	return result;
}


/** the notice @p source says something of the work @p target: the relation of the kind of the notice */
void
RelateNotice(const entry_ref& source, const entry_ref& target, const Notice& notice)
{
	const char* type = nullptr;
	BMessage properties;
	switch (KindOf(notice.type)) {
		case UpdateKind::kRetraction:
			type = sen::onto::papers::mime::kRetraction;
			break;
		case UpdateKind::kRevision:
			type = sen::onto::papers::mime::kRevision;
			if (!notice.label.empty())
				properties.AddString(sen::onto::papers::attr::kRelNoticeType, notice.label.c_str());
			break;
		case UpdateKind::kSupersession:
			type = sen::onto::papers::mime::kSupersession;
			break;
		default:
			return;
	}
	const time_t date = ParseDate(notice.date);
	if (date != (time_t) -1)
		properties.AddData(sen::onto::papers::attr::kRelNoticeDate, B_TIME_TYPE, &date, sizeof(date));
	const status_t result = Relate(source, target, type, properties);
	if (result != B_OK && result != B_NOT_INITIALIZED)
		spdlog::warn("could not relate the notice {} to {}: {}", source.name, target.name, strerror(result));
}


void
Take(NoticeSummary* summary, const std::string& status, const std::string& date)
{
	if (StatusRank(status) > StatusRank(summary->status)) {
		summary->status = status;
		summary->date = date;
	} else if (status == summary->status && summary->date.empty()) {
		summary->date = date;
	}
}

}	// namespace


void
RaiseStatusOfWork(entry_ref* reference, const std::string& doi, const std::string& status)
{
	if (status.empty())
		return;
	RaiseStatus(*reference, status);
	if (status == "retracted")
		NameAsRetracted(reference);
	for (const entry_ref& publication : store::FindPublications(doi, "", *reference))
		RaiseStatus(publication, status);
}


void
KeepNotices(HttpClient& http, entry_ref* reference, const entry_ref& file, const Paper& paper, NoticeSummary* summary)
{
	*summary = NoticeSummary();
	if (paper.retracted)
		summary->status = "retracted";

	UpdateRecord record;
	if (ReadRecord(http, paper.doi, &record)) {
		for (const Notice& notice : record.updatedBy) {
			const std::string status = StatusOf(notice.type);
			if (status.empty())
				continue;
			Take(summary, status, notice.date);
			// (a publisher can give the notice the DOI of the article itself: then it is only a state)
			if (reference == NULL || notice.doi == record.doi)
				continue;
			const bool retraction = KindOf(notice.type) == UpdateKind::kRetraction;
			// (the work is named as retracted first: the notice can then have its plain title as name)
			if (retraction)
				RaiseStatusOfWork(reference, paper.doi, status);
			entry_ref noticeRef;
			const std::string title = (notice.label.empty() ? notice.type : notice.label) + ": " + paper.title;
			if (ReferenceFor(http, file, notice.doi, title, notice.date, &noticeRef) == B_OK) {
				if (retraction)
					NameAsNotice(&noticeRef);
				RelateNotice(noticeRef, *reference, notice);
			}
		}
		bool retracts = false;
		for (const Notice& update : record.updates) {
			const std::string status = StatusOf(update.type);
			if (reference == NULL || status.empty() || update.doi == record.doi)
				continue;
			entry_ref target;
			if (ReferenceFor(http, file, update.doi, update.doi, "", &target) != B_OK)
				continue;
			RelateNotice(*reference, target, update);
			RaiseStatusOfWork(&target, update.doi, status);
			retracts = retracts || KindOf(update.type) == UpdateKind::kRetraction;
			summary->about++;
		}
		if (retracts)
			NameAsNotice(reference);
	}

	if (summary->status.empty())
		return;
	spdlog::info("{}: {} ({})", file.name, summary->status, summary->date);
	RaiseStatus(file, summary->status);
	if (reference != NULL)
		RaiseStatusOfWork(reference, paper.doi, summary->status);
}

}	// namespace work
}	// namespace paperboy
