/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "NoteSettingsForm.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Roster.h>

#include <sen/SenMessagePath.h>
#include <sen/SenNoteTemplates.h>

#include "../../common/SettingsText.h"
#include "core/NoteTemplate.h"

namespace form = sen::settings::form;
namespace st = sensei::settingstext;

namespace notes {

using sen::note::ReadTemplate;
using sen::note::TemplateNames;

namespace {

// the command of the message that the list of the templates sends when another row is selected (SenSettingsForm.h, master and detail)
const char* const kRowCommand = "TPrw";
const off_t kMaxTextSize = 1024 * 1024;
std::mutex sFileLock;

bool
NotesPath(BPath* path, const char* below)
{
	return find_directory(B_USER_SETTINGS_DIRECTORY, path, true) == B_OK && path->Append("sen/notes") == B_OK && path->Append(below) == B_OK;
}

bool
ReadFileText(const char* path, std::string* text)
{
	BFile file(path, B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size < 0 || size > kMaxTextSize)
		return false;
	text->assign(size, '\0');
	return size == 0 || file.Read(&(*text)[0], size) == size;
}

/** a copy of the template in the person's folder, to be changed there */
status_t
MakeTemplate(const std::string& name, const std::string& kind)
{
	BPath folder, path;
	if (!NotesPath(&folder, "templates"))
		return B_ERROR;
	create_directory(folder.Path(), 0755);
	path = folder;
	status_t status = path.Append(name.c_str());
	if (status != B_OK)
		return status;
	std::string text;
	if (!ReadTemplate(name, &text))
		text = DefaultTemplate(kind);
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_FAIL_IF_EXISTS);
	if (file.InitCheck() == B_FILE_EXISTS)
		return B_OK;
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	if (file.Write(text.data(), text.size()) != (ssize_t)text.size())
		return B_IO_ERROR;
	return BNodeInfo(&file).SetType("text/markdown");
}

/** the folder of the person's own templates in the file manager */
status_t
OpenTemplateFolder()
{
	BPath folder;
	if (!NotesPath(&folder, "templates"))
		return B_ERROR;
	status_t status = create_directory(folder.Path(), 0755);
	entry_ref ref;
	if (status == B_OK)
		status = get_ref_for_path(folder.Path(), &ref);
	if (status == B_OK)
		status = be_roster->Launch(&ref);
	return status == B_ALREADY_RUNNING ? B_OK : status;
}

/** `https://www.example.org/a/b` -> `example.org` */
std::string
Host(const std::string& url)
{
	const size_t start = url.find("://") + 3;
	std::string host = url.substr(start, url.find('/', start) - start);
	return host.compare(0, 4, "www.") == 0 ? host.substr(4) : host;
}

void
ToMessage(const Settings& s, BMessage* message)
{
	message->MakeEmpty();
	// the templates: a row for each, in the order of the list. `about` and `edit` are what the fields below the list show for the selected row
	for (const TemplateChoice& each : Arrange(s.templates, TemplateNames())) {
		std::string text;
		ReadTemplate(each.name, &text);
		const TemplateInfo info = InfoOf(text);
		const bool web = info.source.compare(0, 8, "https://") == 0 || info.source.compare(0, 7, "http://") == 0;
		std::string about = info.description;
		if (!web && !info.source.empty())
			about += (about.empty() ? "Source: " : " Source: ") + info.source;
		BMessage row;
		row.AddBool("use", each.use);
		row.AddString("name", sen::note::TemplateLabel(each.name).c_str());
		row.AddString("kind", info.kind.c_str());
		row.AddString("source", web ? info.source.c_str() : "");
		row.AddString("file", each.name.c_str());
		BMessage detail;
		detail.AddString(form::kUpdateValue, about.c_str());
		row.AddMessage("about", &detail);
		message->AddMessage("templates", &row);
	}
	message->AddString("about", "");
	message->AddBool("browse", false);
	std::string defaultName;
	sen::note::LoadTemplates(&defaultName);
	message->AddString("default_template", defaultName.c_str());
	message->AddString("file_name", s.fileName.c_str());
	message->AddBool("front_matter", s.frontMatter);
	message->AddBool("tag_labels", s.tagLabels);
	message->AddBool("lowercase", s.lowercase);
}

}	// namespace


void
LoadSettings(Settings* settings)
{
	BPath path;
	std::string text;
	if (NotesPath(&path, "notes.settings") && ReadFileText(path.Path(), &text))
		ParseSettings(text, settings);
}


std::string
TemplateText(const std::string& kind, const Settings& settings, std::string* name)
{
	for (const TemplateChoice& each : Arrange(settings.templates, TemplateNames())) {
		std::string text;
		if (!each.use || !ReadTemplate(each.name, &text) || InfoOf(text).kind != kind)
			continue;
		if (name != nullptr)
			*name = each.name;
		return text;
	}
	if (name != nullptr)
		name->clear();
	return DefaultTemplate(kind);
}


void
SettingsProvider::Describe(BMessage* settings, BMessage* schema, BMessage* defaults)
{
	Settings current;
	LoadSettings(&current);
	ToMessage(current, settings);
	ToMessage(Settings(), defaults);

	schema->MakeEmpty();
	schema->AddInt32(form::kSchemaVersion, 1);
	int32 order = 0;

	// the list of the templates (as the lists of servers in other settings: a check box, a drag moves a row), and what follows the selected row: its description, the button
	BMessage list;
	list.AddString(form::kAttrLabel, "In the Journal menu");
	list.AddString(form::kAttrHelp, "The checked templates are in the Journal menu of the Deskbar; a kind takes the first of them. Click a name to edit it, drag a row to move it.");
	list.AddString(form::kAttrGroup, "Templates");
	list.AddString(form::kAttrKind, form::kKindTable);
	list.AddBool(form::kAttrReorderable, true);
	list.AddString(form::kAttrUpdateMsg, kRowCommand);
	list.AddBool(form::kAttrSelectFirst, true);
	list.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("templates", &list);
	const struct { const char* name; const char* label; bool readOnly; bool hidden; } columns[] = {
		{"use", "Use", false, false}, {"name", "Template", true, false}, {"kind", "Kind", true, false}, {"source", "Source", true, false},
		{"file", "", true, true},
	};
	int32 columnOrder = 0;
	for (const auto& column : columns) {
		BMessage attributes;
		if (column.label[0] != '\0')
			attributes.AddString(form::kAttrLabel, column.label);
		if (column.readOnly)
			attributes.AddBool(form::kAttrReadOnly, true);
		if (column.hidden)
			attributes.AddBool(form::kAttrHidden, true);
		if (std::string(column.name) == "source")
			attributes.AddString(form::kAttrKind, form::kKindLink);
		if (std::string(column.name) == "name") {
			// (a click on the name opens the template)
			attributes.AddString(form::kAttrKind, form::kKindLink);
			attributes.AddBool(form::kAttrAction, true);
			attributes.AddString(form::kAttrHelp, "Edit this template.");
		}
		attributes.AddInt32(form::kAttrOrder, columnOrder++);
		schema->AddMessage((std::string("templates.") + column.name).c_str(), &attributes);
	}
	BMessage browse;
	browse.AddString(form::kAttrLabel, "Browse" "\xE2\x80\xA6");
	browse.AddString(form::kAttrHelp, "Opens the folder of your own templates.");
	browse.AddString(form::kAttrKind, form::kKindButton);
	browse.AddString(form::kAttrIcon, "application/x-vnd.Be-directory");
	browse.AddString(form::kAttrBeside, "templates");
	browse.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("browse", &browse);
	BMessage about;
	about.AddString(form::kAttrLabel, "");
	about.AddString(form::kAttrKind, form::kKindNote);
	about.AddString(form::kAttrBindToUpdateMsg, kRowCommand);
	about.AddString(form::kAttrGroup, "Templates");
	about.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("about", &about);

	BMessage fallback;
	fallback.AddString(form::kAttrLabel, "Default template");
	fallback.AddString(form::kAttrHelp, "The template of the entry that the Journal menu of the Deskbar itself opens.");
	fallback.AddString(form::kAttrKind, form::kKindChoice);
	for (const std::string& name : TemplateNames()) {
		fallback.AddString(form::kAttrChoices, name.c_str());
		fallback.AddString(form::kAttrChoiceLabels, sen::note::TemplateLabel(name).c_str());
	}
	fallback.AddString(form::kAttrGroup, "Template selection");
	fallback.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("default_template", &fallback);

	BMessage pattern;
	pattern.AddString(form::kAttrLabel, "File names");
	pattern.AddString(form::kAttrHelp, "Placeholders: {{date}}, {{date:DD.MM.YYYY}}, {{kind}}, {{weekday}}, {{context}}. Reflections and plans get their kind added.");
	pattern.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("file_name", &pattern);

	const struct { const char* key; const char* label; const char* help; const char* enabledWhen; } switches[] = {
		{"front_matter", "Fill attributes from front matter", "Date, kind, title and tags that a note says at its top are taken where the file has none yet.", nullptr},
		{"tag_labels", "Make labels from tags", "Each tag of an entry is a label that it is related to.", nullptr},
		{"lowercase", "Labels in lower case", nullptr, "tag_labels=true"},
	};
	for (const auto& each : switches) {
		BMessage field;
		field.AddString(form::kAttrLabel, each.label);
		if (each.help != nullptr)
			field.AddString(form::kAttrHelp, each.help);
		if (each.enabledWhen != nullptr)
			field.AddString(form::kAttrEnabledWhen, each.enabledWhen);
		field.AddString(form::kAttrGroup, "Tags and front matter");
		field.AddInt32(form::kAttrOrder, order++);
		schema->AddMessage(each.key, &field);
	}
}


/** a cell of the list by its row, `templates_02.use`: the row (-1: none) and what follows the dot */
static int
RowOf(const std::string& key, std::string* column)
{
	const size_t dot = key.find('.');
	if (key.compare(0, 9, "templates") != 0 || dot == std::string::npos)
		return -1;
	*column = key.substr(dot + 1);
	const size_t underscore = key.find('_');
	return underscore == std::string::npos || underscore > dot ? 0 : atoi(key.substr(underscore + 1, dot - underscore - 1).c_str());
}


status_t
SettingsProvider::Apply(const BMessage& changes, std::vector<std::string>* refused)
{
	std::vector<std::pair<std::string, std::string>> valid;
	status_t first = B_OK;
	Settings current;
	LoadSettings(&current);
	// (the list as the window has it: a row is named by its place in it)
	std::vector<TemplateChoice> list = Arrange(current.templates, TemplateNames());
	const std::vector<TemplateChoice> before = list;
	bool listChanged = false;

	char* name = nullptr;
	for (int32 i = 0; changes.GetInfo(B_ANY_TYPE, i, &name, nullptr, nullptr) == B_OK; i++) {
		const std::string key = name;
		// (what only follows the selected row)
		if (key == "about")
			continue;
		if (key == "browse") {
			bool pressed = false;
			if (changes.FindBool(name, &pressed) == B_OK && pressed) {
				const status_t status = OpenTemplateFolder();
				if (status != B_OK) {
					refused->push_back(key);
					first = status;
				}
			}
			continue;
		}
		if (key == "templates") {
			// the whole list: a row was moved, or the settings were reverted
			type_code type = 0;
			int32 count = 0;
			changes.GetInfo(name, &type, &count);
			list.clear();
			for (int32 row = 0; row < count; row++) {
				BMessage each;
				if (changes.FindMessage(name, row, &each) == B_OK)
					list.push_back({each.GetString("file", ""), each.GetBool("use", false)});
			}
			listChanged = true;
			continue;
		}
		std::string column;
		const int row = RowOf(key, &column);
		if (row >= 0) {
			bool set = false;
			if (row >= (int)before.size() || changes.FindBool(name, &set) != B_OK || (column != "use" && column != "name")) {
				refused->push_back(key);
				if (first == B_OK)
					first = B_BAD_VALUE;
				continue;
			}
			if (column == "use") {
				list[row].use = set;
				listChanged = true;
			} else if (set) {
				// the name was clicked: the template is opened (a copy of the person's own, which counts from now on), nothing is stored
				const std::string& file = before[row].name;
				BPath path;
				entry_ref ref;
				status_t status = NotesPath(&path, "templates") ? path.Append(file.c_str()) : B_ERROR;
				if (status == B_OK)
					status = MakeTemplate(file, "log");
				if (status == B_OK)
					status = get_ref_for_path(path.Path(), &ref);
				if (status == B_OK)
					status = be_roster->Launch(&ref);
				if (status != B_OK && status != B_ALREADY_RUNNING) {
					refused->push_back(key);
					first = status;
				}
			}
			continue;
		}
		std::string text, why;
		if (sen::settings::GetText(changes, key, &text) != B_OK || !ValidateSetting(key, text, &why)) {
			refused->push_back(why.empty() ? key : key + " (" + why + ")");
			if (first == B_OK)
				first = why.empty() ? B_NAME_NOT_FOUND : B_BAD_VALUE;
			continue;
		}
		if (key == "front_matter" || key == "tag_labels" || key == "lowercase")
			text = st::ParseBool(text, false) ? "yes" : "no";
		valid.push_back({key, st::Trim(text)});
	}
	if (listChanged)
		valid.push_back({"templates", TemplatesLine(list)});
	if (valid.empty())
		return first;

	std::lock_guard<std::mutex> lock(sFileLock);
	BPath path, folder;
	if (!NotesPath(&path, "notes.settings"))
		return B_ERROR;
	if (path.GetParent(&folder) == B_OK)
		create_directory(folder.Path(), 0755);
	std::string old;
	ReadFileText(path.Path(), &old);
	const std::string text = st::Update(old, valid);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	status_t result = file.InitCheck();
	if (result == B_OK && file.Write(text.data(), text.size()) != (ssize_t)text.size())
		result = B_IO_ERROR;
	return result != B_OK ? result : first;
}

}	// namespace notes
