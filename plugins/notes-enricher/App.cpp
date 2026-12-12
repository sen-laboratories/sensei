/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <stdio.h>
#include <fs_attr.h>
#include <string.h>
#include <time.h>

#include <string>
#include <vector>

#include <Alert.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locale.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Roster.h>

#include <DateFormat.h>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenAttributes.h>
#include <sen/SenLibrary.h>
#include <sen/SenMessages.h>
#include <sen/SenMimeTypes.h>
#include <sen/SenNote.h>
#include <sen/SenOntoJournal.h>
#include <sen/Sensei.h>

#include "../../common/Classification.h"
#include "../../common/EntityFile.h"

namespace journal = sen::onto::journal;

namespace {

const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.notes-enricher";
const char* kEditorSignature = "application/x-vnd.sen-labs.shoji";
const char* kNoteType = "text/markdown";
const off_t kMaxNoteSize = 8 * 1024 * 1024;

status_t
ReadText(const entry_ref& ref, std::string* text)
{
	BFile file(&ref, B_READ_ONLY);
	off_t size = 0;
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > kMaxNoteSize)
		return B_NO_MEMORY;
	text->assign(size, '\0');
	if (size > 0 && file.Read(&(*text)[0], size) != (ssize_t) size)
		return B_IO_ERROR;
	return B_OK;
}

/** midnight UTC of a day: how SEN stores a date without a time */
time_t
DateValue(const notes::Day& day)
{
	// (days_from_civil of Howard Hinnant; Haiku has no timegm)
	const int y = day.year - (day.month <= 2);
	const int era = (y >= 0 ? y : y - 399) / 400;
	const int yoe = y - era * 400;
	const int doy = (153 * (day.month + (day.month > 2 ? -3 : 9)) + 2) / 5 + day.day - 1;
	const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return (time_t) (era * 146097 + doe - 719468) * 86400;
}

/** the day and time of a moment in the time of the person */
notes::Day
LocalDay(time_t when)
{
	struct tm parts;
	localtime_r(&when, &parts);
	notes::Day day;
	day.year = parts.tm_year + 1900;
	day.month = parts.tm_mon + 1;
	day.day = parts.tm_mday;
	day.hour = parts.tm_hour;
	day.minute = parts.tm_min;
	day.weekday = parts.tm_wday;
	return day;
}

/** the names of the weekdays and months in the language of the person */
notes::Names
LocalNames()
{
	notes::Names names;
	BDateFormat format;
	for (int32 i = 0; i < 7; i++) {
		// (the weekdays of the Locale Kit count from Monday = 1; the name is appended to the string, so it is a new one each time)
		BString name;
		if (format.GetDayName(i == 0 ? 7 : i, name, B_FULL_DATE_FORMAT) == B_OK)
			names.weekdays[i] = name.String();
	}
	for (int32 i = 0; i < 12; i++) {
		BString name;
		if (format.GetMonthName(i + 1, name, B_FULL_DATE_FORMAT) == B_OK)
			names.months[i] = name.String();
	}
	return names;
}

bool
HasAttribute(BNode& node, const char* name)
{
	attr_info info;
	return node.GetAttrInfo(name, &info) == B_OK;
}

status_t
WriteString(BNode& node, const char* name, const std::string& value, type_code type = B_STRING_TYPE)
{
	const ssize_t written = node.WriteAttr(name, type, 0, value.c_str(), value.size() + 1);
	return written < 0 ? (status_t) written : B_OK;
}

bool
IsJournalEntry(BNode& node)
{
	BString type;
	return (node.ReadAttrString(sen::attr::kType, &type) == B_OK && type == journal::mime::kJournalEntry)
		|| (node.ReadAttrString("BEOS:TYPE", &type) == B_OK && type == journal::mime::kJournalEntry);
}

/** the text of the template of a kind: the file of the person if there is one (it is made with what comes with the plugin, so that it can be changed) */
std::string
TemplateText(const std::string& kind)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK || path.Append("sen/notes/templates") != B_OK)
		return notes::DefaultTemplate(kind);
	create_directory(path.Path(), 0755);
	if (path.Append(notes::TemplateFileName(kind).c_str()) != B_OK)
		return notes::DefaultTemplate(kind);

	entry_ref ref;
	std::string text;
	if (get_ref_for_path(path.Path(), &ref) == B_OK && BEntry(&ref).Exists() && ReadText(ref, &text) == B_OK)
		return text;

	text = notes::DefaultTemplate(kind);
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_FAIL_IF_EXISTS);
	if (file.InitCheck() == B_OK) {
		file.Write(text.data(), text.size());
		BNodeInfo(&file).SetType(kNoteType);
	}
	return text;
}

}	// namespace


App::App()
	:
	BApplication(kApplicationSignature),
	fExitCode(0),
	fHandled(false),
	fCommandLine(false)
{
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	const char* kind = "log";
	notes::Day day = LocalDay(time(NULL));
	bool today = false, open = true, sync = false;
	std::vector<const char*> files;
	for (int32 i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--today") == 0)
			today = true;
		else if (strcmp(argv[i], "--kind") == 0 && i + 1 < argc)
			kind = argv[++i];
		else if (strcmp(argv[i], "--date") == 0 && i + 1 < argc && notes::ParseDate(argv[i + 1], &day))
			today = true, i++;
		else if (strcmp(argv[i], "--no-open") == 0)
			open = false;
		else if (strcmp(argv[i], "--sync") == 0)
			sync = true;
		else if (argv[i][0] != '-')
			files.push_back(argv[i]);
		else
			today = sync = false, i = argc;
	}
	fCommandLine = true;
	fHandled = true;
	if (today && notes::IsKind(kind)) {
		struct tm parts = {};
		parts.tm_year = day.year - 1900;
		parts.tm_mon = day.month - 1;
		parts.tm_mday = day.day;
		parts.tm_hour = 12;
		parts.tm_isdst = -1;
		if (_OpenNote(kind, mktime(&parts), open) != B_OK)
			fExitCode = 1;
		return;
	}
	if (sync && !files.empty()) {
		for (const char* name : files) {
			BEntry entry(name, true);
			entry_ref ref;
			if (entry.GetRef(&ref) != B_OK || !entry.Exists() || _Sync(ref) != B_OK) {
				fprintf(stderr, "%s: not synced\n", name);
				fExitCode = 1;
			}
		}
		return;
	}
	printf("usage: SenNotes --today | --date YYYY-MM-DD [--kind log|reflection|plan] [--no-open]\n"
		"       SenNotes --sync note.md...\n");
	fExitCode = 1;
}


void
App::RefsReceived(BMessage* message)
{
	// the server, to enrich entries (the tags of an entry become its labels): it says `wipe`. Without it somebody opens a note, and the system chose this plugin as the
	// application of its type (it is the one that names the type): the note is shown
	fHandled = true;
	const bool enrich = message->HasBool("wipe");
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (!enrich)
			_Open(ref);
		else if (_Sync(ref) != B_OK)
			fExitCode = 1;
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
App::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case sensei::cmd::kDailyNote:
		{
			fHandled = true;
			const char* kind = message->GetString("kind", "log");
			const int64 when = message->GetInt64("date", (int64) time(NULL));
			if (_OpenNote(notes::IsKind(kind) ? kind : "log", (time_t) when, true) != B_OK)
				fExitCode = 1;
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		default:
			BApplication::MessageReceived(message);
	}
}


void
App::ReadyToRun()
{
	// (what a launch brings arrives before this: started with nothing, it opens today's entry)
	if (!fHandled && _OpenNote("log", time(NULL), true) != B_OK)
		fExitCode = 1;
	if (!fHandled || fCommandLine)
		PostMessage(B_QUIT_REQUESTED);
}


status_t
App::_OpenNote(const char* kind, time_t when, bool open)
{
	notes::Values values;
	values.day = LocalDay(when);
	values.names = LocalNames();
	values.kind = kind;
	BString longDate;
	if (BDateFormat().Format(longDate, when, B_FULL_DATE_FORMAT) >= 0)
		values.longDate = longDate.String();

	entry_ref folder;
	BString context;
	status_t status = sen::library::FolderFor(journal::mime::kJournalEntry, &folder, NULL, true, &context);
	if (status != B_OK) {
		fprintf(stderr, "no folder for journal entries: %s\n", strerror(status));
		BAlert* alert = new BAlert("Daily Note", "The journal folder could not be made. Is the SEN server running?", "OK");
		alert->Go(NULL);
		return status;
	}
	values.context = context.String();

	entry_ref note;
	status = _FindNote(folder, values, &note);
	if (status != B_OK)
		status = _MakeNote(folder, values, &note);
	if (status != B_OK) {
		fprintf(stderr, "the journal entry could not be made: %s\n", strerror(status));
		return status;
	}
	if (fCommandLine) {
		BPath path(&note);
		printf("%s\n", path.Path());
	}
	if (open)
		_Open(note);
	return B_OK;
}


status_t
App::_FindNote(const entry_ref& folder, const notes::Values& values, entry_ref* found)
{
	const std::string name = notes::FileName(values);
	BDirectory directory(&folder);
	BEntry entry(&directory, name.c_str());
	if (entry.Exists()) {
		BNode node(&entry);
		if (IsJournalEntry(node))
			return entry.GetRef(found);
	}
	// (a renamed one: an entry of the same day and kind)
	directory.Rewind();
	while (directory.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		time_t date = 0;
		struct tm parts;
		BString kind("log");
		if (!entry.IsFile() || !IsJournalEntry(node) || node.ReadAttr(journal::attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) != (ssize_t) sizeof(date)
			|| gmtime_r(&date, &parts) == NULL)
			continue;
		node.ReadAttrString(journal::attr::kEntryKind, &kind);
		if (parts.tm_year + 1900 == values.day.year && parts.tm_mon + 1 == values.day.month && parts.tm_mday == values.day.day && kind == values.kind.c_str())
			return entry.GetRef(found);
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
App::_MakeNote(const entry_ref& folder, notes::Values values, entry_ref* made)
{
	const std::string templateName = notes::TemplateFileName(values.kind);
	values.templateName = templateName;
	const std::string date = notes::FormatDate(values.day, "YYYY-MM-DD", values.names);
	values.title = values.kind == "log" ? date : (values.kind == "plan" ? "Plan " : "Looking back ") + date;
	const std::string text = notes::Expand(TemplateText(values.kind), values);

	// (another file that is no entry may have the name: it is left alone)
	BDirectory directory(&folder);
	std::string name = notes::FileName(values);
	BFile file;
	status_t status = directory.CreateFile(name.c_str(), &file, true);
	if (status == B_FILE_EXISTS) {
		name = date + " (" + values.kind + ").md";
		status = directory.CreateFile(name.c_str(), &file, true);
	}
	if (status != B_OK)
		return status;
	if (file.Write(text.data(), text.size()) != (ssize_t) text.size())
		return B_IO_ERROR;

	BEntry entry(&directory, name.c_str());
	status = entry.GetRef(made);
	BNode node(&entry);
	if (status == B_OK)
		status = BNodeInfo(&node).SetType(kNoteType);
	if (status == B_OK)
		status = WriteString(node, sen::attr::kType, journal::mime::kJournalEntry, B_MIME_STRING_TYPE);
	if (status != B_OK)
		return status;
	const time_t day = DateValue(values.day);
	node.WriteAttr(journal::attr::kDate, B_TIME_TYPE, 0, &day, sizeof(day));
	WriteString(node, journal::attr::kEntryKind, values.kind);
	WriteString(node, journal::attr::kTitle, values.title);
	WriteString(node, journal::attr::kTemplateUsed, templateName);
	sensei::ApplyStickyClassifications(*made);
	return B_OK;
}


status_t
App::_Sync(const entry_ref& file)
{
	BNode node(&file);
	status_t status = node.InitCheck();
	std::string text;
	if (status == B_OK)
		status = ReadText(file, &text);
	if (status != B_OK)
		return status;

	BString type;
	if (node.ReadAttrString("BEOS:TYPE", &type) != B_OK || type.IsEmpty())
		BNodeInfo(&node).SetType(kNoteType);
	if (node.ReadAttrString(sen::attr::kType, &type) != B_OK || type.IsEmpty())
		WriteString(node, sen::attr::kType, journal::mime::kJournalEntry, B_MIME_STRING_TYPE);

	// the relations of the tags are made again from the list: those that this plugin made go first (and only those)
	int32 removed = 0;
	BMessenger server(sen::kServerSignature);
	if (server.IsValid()) {
		BMessage request(sen::cmd::kRelationsRemoveMadeBy), reply;
		request.AddRef(sen::key::kSourceRef, &file);
		request.AddString("types", sen::mime::kAssociationRelation);
		if (server.SendMessage(&request, &reply, 10000000, 10000000) == B_OK)
			removed = reply.GetInt32(sen::key::kCount, 0);
	}

	// what the front matter says, where the file does not say it yet (attributes beat the content; after a first time the tags of the file count, also none)
	const auto fields = sen::note::Fields(sen::note::Split(text).front);
	const auto first = [&fields](std::initializer_list<const char*> keys) -> std::string {
		for (const char* key : keys) {
			const auto hit = fields.find(key);
			if (hit != fields.end() && !hit->second.empty())
				return hit->second.front();
		}
		return std::string();
	};
	notes::Day day;
	if (!HasAttribute(node, journal::attr::kDate) && notes::ParseDate(first({"date", "journal_date"}), &day)) {
		const time_t value = DateValue(day);
		node.WriteAttr(journal::attr::kDate, B_TIME_TYPE, 0, &value, sizeof(value));
	}
	const std::string kind = first({"kind", "entry_kind", "type"});
	if (!HasAttribute(node, journal::attr::kEntryKind) && notes::IsKind(kind))
		WriteString(node, journal::attr::kEntryKind, kind);
	const std::string title = first({"title"});
	if (!HasAttribute(node, journal::attr::kTitle) && !title.empty())
		WriteString(node, journal::attr::kTitle, title);
	std::vector<std::string> tags;
	for (const char* key : {"tags", "keywords"}) {
		const auto hit = fields.find(key);
		if (hit != fields.end())
			tags.insert(tags.end(), hit->second.begin(), hit->second.end());
	}
	// (tags of the front matter are taken once: when the list was emptied afterwards, the attribute stays, empty, so that they do not come back)
	if (!tags.empty() && !HasAttribute(node, journal::attr::kSubject))
		WriteString(node, journal::attr::kSubject, removed == 0 ? sen::note::JoinTags(sen::note::SplitTags(sen::note::JoinTags(tags))) : "");

	BString subject;
	node.ReadAttrString(journal::attr::kSubject, &subject);
	std::vector<std::string> labels = sen::note::SplitTags(subject.String());
	for (std::string& label : labels) {
		BString lower(label.c_str());
		lower.ToLower();
		label = lower.String();
	}
	if (!labels.empty()) {
		sensei::ClassificationMaker maker;
		const int32 linked = maker.Make(file, std::vector<std::string>(), labels);
		printf("%s: %d label(s)\n", file.name, (int) linked);
	}
	return B_OK;
}


void
App::_Open(const entry_ref& file)
{
	BMessage open(B_REFS_RECEIVED);
	open.AddRef("refs", &file);
	const status_t status = be_roster->Launch(kEditorSignature, &open);
	// (without Shoji, or if it cannot: whatever opens Markdown)
	if (status != B_OK && status != B_ALREADY_RUNNING)
		be_roster->Launch(&file);
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	App app;
	app.Run();
	return app.ExitCode();
}
