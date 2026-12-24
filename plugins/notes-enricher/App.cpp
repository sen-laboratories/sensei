/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <stdio.h>
#include <fs_attr.h>
#include <string.h>
#include <time.h>

#include <algorithm>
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

#include <location/LocationClient.h>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenAttributes.h>
#include <sen/SenLibrary.h>
#include <sen/SenMessages.h>
#include <sen/SenMimeTypes.h>
#include <sen/SenChoice.h>
#include <sen/SenContexts.h>
#include <sen/SenNote.h>
#include <sen/SenNoteTemplates.h>
#include <sen/SenOntoJournal.h>
#include <sen/Sensei.h>
#include <sen/SenProvenance.h>

#include "../../common/AttrWriter.h"
#include "../../common/Classification.h"
#include "../../common/EntityFile.h"
#include "../../common/FileList.h"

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

bool
IsJournalEntry(BNode& node)
{
	BString type;
	return (node.ReadAttrString(sen::attr::kType, &type) == B_OK && type == journal::mime::kJournalEntry)
		|| (node.ReadAttrString("BEOS:TYPE", &type) == B_OK && type == journal::mime::kJournalEntry);
}

/** what a template is filled with for a day and kind: the names, the date in full, the current context */
notes::Values
ValuesFor(const notes::Day& day, const std::string& kind)
{
	notes::Values values;
	values.day = day;
	values.names = LocalNames();
	values.kind = kind;
	struct tm parts = {};
	parts.tm_year = day.year - 1900;
	parts.tm_mon = day.month - 1;
	parts.tm_mday = day.day;
	parts.tm_hour = 12;
	parts.tm_isdst = -1;
	BString longDate;
	if (BDateFormat().Format(longDate, mktime(&parts), B_FULL_DATE_FORMAT) >= 0)
		values.longDate = longDate.String();
	values.title = notes::AutoTitle(values);
	return values;
}

/** the template of the first rule of the settings that fits now; empty without one */
std::string
TemplateByRules(const std::vector<sen::note::Template>& templates)
{
	const std::vector<sen::note::TemplateRule> rules = sen::note::LoadTemplateRules();
	if (rules.empty())
		return std::string();
	sen::note::Moment moment;
	moment.hour = LocalDay(time(NULL)).hour;
	std::vector<std::string> contexts;
	sen::contexts::List(&contexts, &moment.context);
	// (where the machine is, is asked for only if a rule wants to know)
	if (std::any_of(rules.begin(), rules.end(), [](const sen::note::TemplateRule& each) { return !each.place.empty(); })) {
		LocationClient client;
		BMessage fix;
		if (client.GetCurrent(&fix, 2000000, false, "city") == B_OK) {
			moment.city = fix.GetString("city", "");
			moment.country = fix.GetString("country", "");
		}
	}
	return sen::note::TemplateByRules(rules, templates, moment);
}

/** the pattern of the name of an entry: that of its template */
std::string
PatternFor(const notes::Values& values)
{
	std::string text;
	if (!values.templateName.empty())
		sen::note::ReadTemplate(values.templateName, &text);
	return notes::NamingOf(text, values.kind);
}

}	// namespace


App::App()
	:
	BApplication(kApplicationSignature),
	fExitCode(0),
	fHandled(false),
	fCommandLine(false)
{
	fSettingsProvider.sample = [this](const std::string& name) { return _Sample(name); };
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	const char* kind = "";
	const char* templateName = "";
	notes::Day day = LocalDay(time(NULL));
	bool today = false, open = true, sync = false;
	std::vector<const char*> files;
	for (int32 i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--today") == 0)
			today = true;
		else if (strcmp(argv[i], "--kind") == 0 && i + 1 < argc)
			kind = argv[++i];
		else if (strcmp(argv[i], "--template") == 0 && i + 1 < argc)
			templateName = argv[++i];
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
	if (today && (kind[0] == '\0' || notes::IsKind(kind))) {
		struct tm parts = {};
		parts.tm_year = day.year - 1900;
		parts.tm_mon = day.month - 1;
		parts.tm_mday = day.day;
		parts.tm_hour = 12;
		parts.tm_isdst = -1;
		if (_OpenNote(kind, templateName, mktime(&parts), open) != B_OK)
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
	printf("usage: SenNotes --today | --date YYYY-MM-DD [--kind log|reflection|plan|spark | --template name.md] [--no-open]\n"
		"       SenNotes --sync note.md...\n");
	fExitCode = 1;
}


void
App::Pulse()
{
	if (fSession.Expired())
		PostMessage(B_QUIT_REQUESTED);
}


void
App::RefsReceived(BMessage* message)
{
	// the server, to enrich entries (the tags of an entry become its labels): it says `wipe`. Without it somebody opens a note, and the system chose this plugin as the
	// application of its type (it is the one that names the type): the note is shown
	fHandled = true;
	const bool enrich = message->HasBool("wipe");
	if (enrich) {
		const status_t result = sensei::ForEachFile(*message, [this](BMessage& one) -> status_t {
			entry_ref file;
			const status_t found = one.FindRef("refs", &file);
			return found == B_OK ? _Sync(file) : found;
		});
		if (result != B_OK)
			fExitCode = 1;
	} else {
		entry_ref ref;
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
			_Open(ref);
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
App::MessageReceived(BMessage* message)
{
	// the settings window of SEN (or Shoji) asks for the settings and sends the changes; the instance that is started for it ends with the session
	if (fSession.Handle(message, &fSettingsProvider, kApplicationSignature)) {
		fHandled = true;
		if (fSession.IsEnded())
			PostMessage(B_QUIT_REQUESTED);
		else
			SetPulseRate(5000000);
		return;
	}
	switch (message->what) {
		case sensei::cmd::kNoteTemplate:
		case sensei::cmd::kNoteMoved:
			fHandled = true;
			_Answer(message);
			PostMessage(B_QUIT_REQUESTED);
			break;
		case sensei::cmd::kDailyNote:
		{
			fHandled = true;
			// (the Journal item of the SEN menu: itself the default template, its items one of theirs)
			const char* kind = message->GetString("kind", "");
			const int64 when = message->GetInt64("date", (int64) time(NULL));
			if (_OpenNote(notes::IsKind(kind) ? kind : "", message->GetString("template", ""), (time_t) when, true) != B_OK)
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
	if (!fHandled && _OpenNote("", "", time(NULL), true) != B_OK)
		fExitCode = 1;
	if (!fHandled || fCommandLine)
		PostMessage(B_QUIT_REQUESTED);
}


status_t
App::_OpenNote(const char* kind, const char* templateName, time_t when, bool open)
{
	// the template that the entry is made with, and the kind that goes with it
	std::string defaultName;
	const std::vector<sen::note::Template> templates = sen::note::LoadTemplates(&defaultName);
	// (asked for neither a template nor a kind: a rule may say which one fits now)
	if (templateName[0] == '\0' && kind[0] == '\0') {
		const std::string byRule = TemplateByRules(templates);
		if (!byRule.empty())
			defaultName = byRule;
	}
	const sen::note::Template* chosen = NULL;
	for (const sen::note::Template& each : templates) {
		if (templateName[0] != '\0' ? each.name == templateName
				: (kind[0] != '\0' ? each.use && each.kind == kind : each.name == defaultName)) {
			chosen = &each;
			break;
		}
	}
	if (chosen == NULL && templateName[0] != '\0')
		return B_NAME_NOT_FOUND;
	const std::string entryKind = chosen != NULL ? chosen->kind : (kind[0] != '\0' ? kind : "log");

	notes::Values values = ValuesFor(LocalDay(when), entryKind);
	values.templateName = chosen != NULL ? chosen->name : std::string();
	const notes::Day now = LocalDay(time(NULL));
	values.day.hour = now.hour;
	values.day.minute = now.minute;

	entry_ref folder;
	BString context;
	status_t status = sen::library::FolderFor(journal::mime::kJournalEntry, &folder, NULL, true, &context);
	if (status != B_OK) {
		fprintf(stderr, "no folder for journal entries: %s\n", strerror(status));
		BAlert* alert = new BAlert("Add Journal Entry", "The journal folder could not be made. Is the SEN server running?", "OK");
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
	const std::string name = notes::FileName(values, PatternFor(values));
	BDirectory directory(&folder);

	// the day and kind that an entry has; one without a date is taken to be what its name says
	// (and the template: a day may have an entry of each; one that does not say its template counts for its kind)
	const auto matches = [&values](BEntry& entry, bool named) -> bool {
		BNode node(&entry);
		if (!entry.IsFile() || !IsJournalEntry(node))
			return false;
		time_t date = 0;
		struct tm parts;
		BString kind("log");
		node.ReadAttrString(journal::attr::kEntryKind, &kind);
		BString used;
		node.ReadAttrString(journal::attr::kTemplateUsed, &used);
		if (!used.IsEmpty() && !values.templateName.empty() && used != values.templateName.c_str())
			return false;
		if (node.ReadAttr(journal::attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) != (ssize_t) sizeof(date) || gmtime_r(&date, &parts) == NULL)
			return named;
		return parts.tm_year + 1900 == values.day.year && parts.tm_mon + 1 == values.day.month && parts.tm_mday == values.day.day && kind == values.kind.c_str();
	};

	// (the one of the usual name first; a note whose date was changed keeps its name and is not the entry of that day any more)
	BEntry entry(&directory, name.c_str());
	if (entry.Exists() && matches(entry, true))
		return entry.GetRef(found);
	directory.Rewind();
	while (directory.GetNextEntry(&entry) == B_OK) {
		if (matches(entry, false))
			return entry.GetRef(found);
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
App::_MakeNote(const entry_ref& folder, notes::Values values, entry_ref* made)
{
	std::string templateText;
	const std::string templateName = values.templateName;
	if (templateName.empty() || !sen::note::ReadTemplate(templateName, &templateText))
		templateText = notes::DefaultTemplate(values.kind);
	values.title = notes::TitleFor(templateText, values);
	const std::string text = notes::Render(templateText, values);

	// (another file may have the name, a note of another day or no note: it is left alone and a number is added)
	BDirectory directory(&folder);
	const std::string wanted = notes::FileName(values, PatternFor(values));
	std::string name = wanted;
	BFile file;
	status_t status = directory.CreateFile(name.c_str(), &file, true);
	for (int number = 2; status == B_FILE_EXISTS && number < 100; number++) {
		name = wanted.substr(0, wanted.size() - 3) + " " + std::to_string(number) + ".md";
		status = directory.CreateFile(name.c_str(), &file, true);
	}
	if (status != B_OK)
		return status;
	if (file.Write(text.data(), text.size()) != (ssize_t) text.size())
		return B_IO_ERROR;

	BEntry entry(&directory, name.c_str());
	status = entry.GetRef(made);
	if (status != B_OK)
		return status;
	BNode node(&entry);
	sensei::AttrWriter writer(node);
	writer.Type(kNoteType);
	writer.String(sen::attr::kType, journal::mime::kJournalEntry, B_MIME_STRING_TYPE);
	writer.Time(journal::attr::kDate, DateValue(values.day));
	writer.String(journal::attr::kEntryKind, values.kind);
	writer.String(journal::attr::kTitle, values.title);
	writer.String(journal::attr::kTemplateUsed, templateName);
	// (a note without its day and kind would not be found again: that is a failure)
	if (writer.Status() != B_OK)
		return writer.Status();
	sensei::ApplyStickyClassifications(*made);
	// (the tags that the template says are the tags of the new entry, and its labels)
	_Sync(*made);
	return B_OK;
}


std::string
App::_Sample(const std::string& templateName)
{
	// (articles 18, 19 and 24 of the Universal Declaration of Human Rights)
	static const char* const kSample =
		"Everyone has the right to freedom of thought, conscience and religion; this right includes freedom to change his religion or belief, "
		"and freedom, either alone or in community with others and in public or private, to manifest his religion or belief in teaching, "
		"practice, worship and observance.\n\n"
		"Everyone has the right to freedom of opinion and expression; this right includes freedom to hold opinions without interference and "
		"to seek, receive and impart information and ideas through any media and regardless of frontiers.\n\n"
		"Everyone has the right to rest and leisure, including reasonable limitation of working hours and periodic holidays with pay.";

	std::string templateText;
	if (!sen::note::ReadTemplate(templateName, &templateText))
		return std::string();
	notes::Values values = ValuesFor(LocalDay(time(NULL)), notes::InfoOf(templateText).kind);
	values.templateName = templateName;
	values.title = notes::TitleFor(templateText, values);
	return notes::WithSample(notes::Render(templateText, values), kSample);
}


/** the tags of the front matter of a note, as one text */
static std::string
TagsOf(const std::string& note)
{
	for (const sen::note::Property& property : sen::note::Properties(sen::note::Split(note).front)) {
		if (property.key == "tags")
			return property.value;
	}
	return std::string();
}


void
App::_Answer(BMessage* message)
{
	BMessenger target;
	if (message->FindMessenger("reply_to", &target) != B_OK)
		return;
	BMessage answer(sensei::cmd::kNoteAnswer);
	answer.AddInt32("request", message->what);

	const std::string text = message->GetString("text", "");
	const std::string kind = message->GetString("kind", "log");
	const std::string fromKind = message->GetString("fromKind", kind.c_str());
	notes::Day day, fromDay;
	status_t result = notes::ParseDate(message->GetString("date", ""), &day) ? B_OK : B_BAD_VALUE;
	if (!notes::ParseDate(message->GetString("fromDate", ""), &fromDay))
		fromDay = day;

	if (result == B_OK) {
		notes::Settings settings;
		notes::LoadSettings(&settings);
		notes::Values values = ValuesFor(day, notes::IsKind(kind) ? kind : "log");
		notes::Values from = ValuesFor(fromDay, notes::IsKind(fromKind) ? fromKind : "log");
		entry_ref folder;
		BString context;
		if (sen::library::FolderFor(journal::mime::kJournalEntry, &folder, NULL, false, &context) == B_OK)
			values.context = from.context = context.String();
		const std::string title = message->GetString("title", "");

		// (the title of each is what its template says; a title that was made that way, or by the date alone, follows: one of the person's own stays)
		std::string templateName = message->GetString("template", "");
		if (message->what == sensei::cmd::kNoteTemplate && templateName.empty())
			result = _ChooseTemplate(values.kind, &templateName);
		std::string wanted;
		if (templateName.empty() || !sen::note::ReadTemplate(templateName, &wanted))
			wanted = notes::TemplateText(values.kind, settings, &templateName);
		// (the lines of the template that the note was made with are not text of the person)
		std::string old;
		from.templateName = message->GetString("fromTemplate", "");
		if (from.templateName.empty() || !sen::note::ReadTemplate(from.templateName, &old))
			old = notes::TemplateText(from.kind, settings, &from.templateName);
		values.templateName = templateName;
		from.title = notes::TitleFor(old, from);
		values.title = notes::TitleFor(wanted, values);
		const bool automatic = title.empty() || title == from.title || title == notes::AutoTitle(from);

		if (result != B_OK) {
			// (the choice was cancelled)
		} else if (message->what == sensei::cmd::kNoteTemplate) {
			const notes::Day now = LocalDay(time(NULL));
			values.day.hour = now.hour;
			values.day.minute = now.minute;
			if (!automatic)
				values.title = from.title = title;
			const std::string applied = notes::ApplyTemplate(text, old, from, wanted, values);
			answer.AddString("text", applied.c_str());
			answer.AddString("template", templateName.c_str());
			// (what the template made of title and tags is in the attributes too: they follow)
			if (!title.empty() && automatic && values.title != title)
				answer.AddString("title", values.title.c_str());
			const std::string tags = TagsOf(applied);
			if (!tags.empty() && tags != TagsOf(text))
				answer.AddString("tags", tags.c_str());
		} else {
			// only what was made automatically follows: a title or a name of the person's own stays
			if (!title.empty() && automatic && values.title != title)
				answer.AddString("title", values.title.c_str());
			const std::string name = message->GetString("name", "");
			const std::string newName = notes::FileName(values, PatternFor(values));
			if (name == notes::FileName(from, PatternFor(from)) && newName != name)
				answer.AddString("name", newName.c_str());
			const std::string moved = notes::MoveHeading(text, from, values);
			if (moved != text)
				answer.AddString("text", moved.c_str());
		}
	}
	answer.AddInt32("result", result);
	target.SendMessage(&answer, (BHandler*) NULL, 2000000);
}


/** the template of @p kind that the person takes; with only one in use (or none) there is nothing to ask and @p name stays empty */
status_t
App::_ChooseTemplate(const std::string& kind, std::string* name)
{
	std::vector<std::string> names;
	std::vector<sen::Candidate> candidates;
	for (const sen::note::Template& each : sen::note::LoadTemplates()) {
		if (!each.use || each.kind != kind)
			continue;
		sen::Candidate candidate;
		candidate.title = sen::note::TemplateLabel(each.name).c_str();
		// (what it is for, and on the next line what it was made after)
		const size_t inspired = each.description.find(" (");
		candidate.subtitle = each.description.substr(0, inspired).c_str();
		if (inspired != std::string::npos)
			candidate.detail = each.description.substr(inspired + 2, each.description.find(')', inspired) - inspired - 2).c_str();
		candidate.score = -1;
		candidates.push_back(candidate);
		names.push_back(each.name);
	}
	if (candidates.size() < 2)
		return B_OK;
	const char* prompt = kind == "reflection" ? "Templates for a reflection"
		: (kind == "plan" ? "Templates for a plan" : (kind == "spark" ? "Templates for a spark" : "Templates for a log"));
	const int32 chosen = sen::ChooseCandidate("Choose a template", prompt, candidates);
	if (chosen < 0)
		return B_CANCELED;
	*name = names[chosen];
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

	sensei::AttrWriter writer(node);
	BString type;
	if (node.ReadAttrString("BEOS:TYPE", &type) != B_OK || type.IsEmpty())
		writer.Type(kNoteType);
	if (node.ReadAttrString(sen::attr::kType, &type) != B_OK || type.IsEmpty())
		writer.String(sen::attr::kType, journal::mime::kJournalEntry, B_MIME_STRING_TYPE);

	notes::Settings settings;
	notes::LoadSettings(&settings);

	// the relations of the tags are made again from the list: those that this plugin made go first (and only those)
	int32 removed = 0;
	BMessenger server(sen::kServerSignature);
	if (settings.tagLabels && server.IsValid()) {
		BMessage request(sen::cmd::kRelationsRemoveMadeBy), reply;
		request.AddRef(sen::key::kSourceRef, &file);
		request.AddString("types", sen::mime::kAssociationRelation);
		if (server.SendMessage(&request, &reply, 10000000, 10000000) == B_OK)
			removed = reply.GetInt32(sen::key::kCount, 0);
	}

	// what the front matter says, where the file does not say it yet (attributes beat the content; after a first time the tags of the file count, also none)
	const auto fields = sen::note::Fields(settings.frontMatter ? sen::note::Split(text).front : std::string());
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
		writer.Time(journal::attr::kDate, DateValue(day));
	}
	const std::string kind = first({"kind", "entry_kind", "type"});
	if (!HasAttribute(node, journal::attr::kEntryKind) && notes::IsKind(kind))
		writer.String(journal::attr::kEntryKind, kind);
	const std::string title = first({"title"});
	if (!HasAttribute(node, journal::attr::kTitle) && !title.empty())
		writer.String(journal::attr::kTitle, title);
	std::vector<std::string> tags;
	for (const char* key : {"tags", "keywords"}) {
		const auto hit = fields.find(key);
		if (hit != fields.end())
			tags.insert(tags.end(), hit->second.begin(), hit->second.end());
	}
	// (tags of the front matter are taken once: when the list was emptied afterwards, the attribute stays, empty, so that they do not come back)
	if (!tags.empty() && !HasAttribute(node, journal::attr::kSubject))
		writer.String(journal::attr::kSubject, removed == 0 ? sen::note::JoinTags(sen::note::SplitTags(sen::note::JoinTags(tags))) : "");

	BString subject;
	node.ReadAttrString(journal::attr::kSubject, &subject);
	std::vector<std::string> labels = sen::note::SplitTags(subject.String());
	if (settings.lowercase) {
		for (std::string& label : labels) {
			BString lower(label.c_str());
			lower.ToLower();
			label = lower.String();
		}
	}
	if (settings.tagLabels && !labels.empty()) {
		sensei::ClassificationMaker maker;
		const int32 linked = maker.Make(file, std::vector<std::string>(), labels);
		fprintf(stderr, "%s: %d label(s)\n", file.name, (int) linked);
	}
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish();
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
