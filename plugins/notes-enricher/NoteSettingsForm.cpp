/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "NoteSettingsForm.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include <Country.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Roster.h>

#include <location/Location.h>
#include <location/LocationClient.h>

#include <sen/SenContexts.h>
#include <sen/SenMessagePath.h>
#include <sen/SenNoteStyle.h>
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
/** a condition of a rule that always fits, as the menus of the table have it */
const char* const kAny = "*";
/** the fonts that the package journal-fonts brings: offered first where they are installed */
const char* const kSuggestedFonts[] = {"Courier Prime", "Patrick Hand", "Architects Daughter", "IBM Plex Sans", "Inter 18pt",
	"Atkinson Hyperlegible Next", "Atkinson Hyperlegible", "Clarity City", "Cormorant", "Lekton"};
/** the backgrounds that can be chosen for the text of an entry */
const struct { const char* color; const char* name; } kPapers[] = {{"#fbf7ee", "Paper"}, {"#f4ecd8", "Sepia"}, {"#eef6ee", "Mint"},
	{"#eef3fa", "Sky"}, {"#fbeff0", "Rose"}, {"#2b2b31", "Night"}};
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

/** the text of a template as the journal brought it, not the person's own copy; false for one that the person made */
bool
ShippedTemplate(const std::string& name, std::string* text)
{
	BPath own;
	NotesPath(&own, "templates");
	for (const std::string& folder : sen::note::TemplateFolders()) {
		if (own.InitCheck() == B_OK && folder != own.Path() && sen::note::ReadSmallFile(folder + "/" + name, text))
			return true;
	}
	return false;
}

sen::note::Style
StyleIn(const std::string& text)
{
	return sen::note::StyleOf(sen::note::Split(text).front);
}

/**
 * What is asked before all templates get the look of @p source: nothing as long as none of the others has a look that the person chose (one that differs from what
 * the journal brought) and that would be lost.
 */
std::string
ApplyStyleQuestion(const std::string& source, const std::vector<TemplateChoice>& templates)
{
	std::string text;
	ReadTemplate(source, &text);
	const sen::note::Style wanted = StyleIn(text);
	std::string lost;
	for (const TemplateChoice& each : templates) {
		if (each.name == source || !ReadTemplate(each.name, &text))
			continue;
		const sen::note::Style style = StyleIn(text);
		std::string shipped;
		const sen::note::Style standard = ShippedTemplate(each.name, &shipped) ? StyleIn(shipped) : sen::note::Style();
		if (!(style == standard) && !(style == wanted))
			lost += (lost.empty() ? "" : ", ") + sen::note::TemplateLabel(each.name);
	}
	if (lost.empty())
		return std::string();
	return "Give all templates the font, size and background of " + sen::note::TemplateLabel(source) + "?\n\nThe look that you chose for " + lost
		+ " is replaced.";
}

/** `family|style|size`, as the control of a font has it */
std::string
FontValue(const sen::note::Style& style)
{
	return style.font + "|" + style.face + "|" + (style.size > 0 ? std::to_string(style.size) : std::string());
}

void
AddPart(BMessage* row, const char* name, const std::string& value)
{
	BMessage part;
	part.AddString(form::kUpdateValue, value.c_str());
	row->AddMessage(name, &part);
}

/** stores the text of a template in the person's folder; one that came with the journal is copied there first */
status_t
WriteTemplate(const std::string& name, const std::string& text)
{
	BPath path;
	status_t status = NotesPath(&path, "templates") ? path.Append(name.c_str()) : B_ERROR;
	if (status == B_OK)
		status = MakeTemplate(name, "log");
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_WRITE_ONLY | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	return file.Write(text.data(), text.size()) == (ssize_t)text.size() ? B_OK : B_IO_ERROR;
}


/** changes the pattern of the names of the entries of a template (empty: the usual one of its kind) */
status_t
SetTemplateNaming(const std::string& name, const std::string& pattern, std::string* reason)
{
	std::string text;
	ReadTemplate(name, &text);
	const std::string kind = InfoOf(text).kind;
	const std::string wanted = st::Trim(pattern).empty() ? DefaultNaming(kind) : st::Trim(pattern);
	if (!ValidateNaming(wanted, reason))
		return B_BAD_VALUE;
	if (wanted == NamingOf(text, kind))
		return B_OK;
	sen::note::Document document = sen::note::Split(text);
	document.front = sen::note::SetProperty(document.front, "file_name", wanted);
	return WriteTemplate(name, sen::note::Join(document));
}


/** changes the pattern of the titles of the entries of a template (empty: the usual one of its kind) */
status_t
SetTemplateTitle(const std::string& name, const std::string& pattern, std::string* reason)
{
	std::string text;
	ReadTemplate(name, &text);
	const std::string wanted = st::Trim(pattern).empty() ? DefaultTitle(InfoOf(text).kind) : st::Trim(pattern);
	if (!ValidateTitle(wanted, reason))
		return B_BAD_VALUE;
	if (wanted == TitlePatternOf(text))
		return B_OK;
	sen::note::Document document = sen::note::Split(text);
	document.front = sen::note::SetProperty(document.front, "title", wanted);
	return WriteTemplate(name, sen::note::Join(document));
}


/** changes the look that a template says (null: that part stays) */
status_t
SetTemplateStyle(const std::string& name, const std::string* font, const std::string* paper)
{
	std::string text;
	ReadTemplate(name, &text);
	const sen::note::Style old = sen::note::StyleOf(sen::note::Split(text).front);
	sen::note::Style style = old;
	if (font != nullptr) {
		const size_t first = font->find('|');
		const size_t second = first == std::string::npos ? std::string::npos : font->find('|', first + 1);
		if (second == std::string::npos)
			return B_BAD_VALUE;
		style.font = font->substr(0, first);
		style.face = font->substr(first + 1, second - first - 1);
		style.size = atoi(font->c_str() + second + 1);
	}
	if (paper != nullptr) {
		int red, green, blue;
		style.background = sen::note::ParseColor(*paper, &red, &green, &blue) ? *paper : std::string();
	}
	if (style == old)
		return B_OK;
	sen::note::Document document = sen::note::Split(text);
	document.front = sen::note::SetStyle(document.front, style);
	return WriteTemplate(name, sen::note::Join(document));
}

void
ToMessage(const Settings& s, const std::function<std::string(const std::string&)>& sample, BMessage* message)
{
	message->MakeEmpty();
	// the templates: a row for each, in the order of the list. `about` and `edit` are what the fields below the list show for the selected row
	const std::vector<TemplateChoice> arranged = Arrange(s.templates, TemplateNames());
	for (const TemplateChoice& each : arranged) {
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
		AddPart(&row, "about", about);
		const sen::note::Style style = sen::note::StyleOf(sen::note::Split(text).front);
		AddPart(&row, "sample", sample ? sample(each.name) : text);
		AddPart(&row, "titling", TitlePatternOf(text));
		AddPart(&row, "naming", NamingOf(text, info.kind));
		AddPart(&row, "style", FontValue(style));
		AddPart(&row, "paper", style.background.empty() ? kAny : style.background);
		AddPart(&row, "apply_question", ApplyStyleQuestion(each.name, arranged));
		message->AddMessage("templates", &row);
	}
	message->AddString("about", "");
	message->AddBool("browse", false);
	std::string defaultName;
	sen::note::LoadTemplates(&defaultName);
	message->AddString("default_template", defaultName.c_str());
	const auto any = [](const std::string& value) { return value.empty() ? std::string(kAny) : value; };
	for (const sen::note::TemplateRule& each : s.rules) {
		BMessage row;
		row.AddString("template", each.templateName.c_str());
		row.AddString("when", any(each.when).c_str());
		row.AddString("context", any(each.context).c_str());
		row.AddString("place", any(each.place).c_str());
		message->AddMessage("rules", &row);
	}
	message->AddString("rules_note", "A rule only chooses the template. The entry is always saved in the journal of the current context.");
	message->AddBool("add_rule", false);
	message->AddBool("remove_rule", false);
	message->AddString("titling", "");
	message->AddString("naming", "");
	message->AddString("style", "||");
	message->AddString("paper", kAny);
	message->AddBool("preview", false);
	message->AddBool("apply_style", false);
	message->AddBool("front_matter", s.frontMatter);
	message->AddBool("tag_labels", s.tagLabels);
	message->AddBool("lowercase", s.lowercase);
	message->AddString("meta_block", s.metaBlock.empty() ? "none" : s.metaBlock.c_str());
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
	ToMessage(current, sample, settings);
	ToMessage(Settings(), sample, defaults);

	// (the location server Basho is not required by this plugin: places are offered only where it is installed)
	entry_ref locationServer;
	const bool hasLocation = be_roster->FindApp(LOCATION_SERVER_SIGNATURE, &locationServer) == B_OK;
	const bool hasPlaceRule = std::any_of(current.rules.begin(), current.rules.end(), [](const sen::note::TemplateRule& each) { return !each.place.empty(); });
	if (!hasLocation && hasPlaceRule)
		settings->ReplaceString("rules_note", "Basho is not installed, so a rule with a place never fits. The entry is always saved in the journal of the current context.");

	if (hasLocation && !fPlaceAsked) {
		fPlaceAsked = true;
		LocationClient client;
		BMessage fix;
		if (client.GetCurrent(&fix, 2000000, false, "city") == B_OK) {
			fCity = fix.GetString("city", "");
			fCountry = fix.GetString("country", "");
		}
	}

	schema->MakeEmpty();
	schema->AddInt32(form::kSchemaVersion, 1);
	int32 order = 0;

	// the list of the templates (as the lists of servers in other settings: a check box, a drag moves a row), and what follows the selected row: its description, the button
	BMessage list;
	list.AddString(form::kAttrLabel, "Templates available in the Journal menu:");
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

	// what follows the template that is selected in the list: the names of its entries and the look of their text
	const auto templateField = [schema, &order](const char* name, BMessage* field) {
		field->AddString(form::kAttrBindToUpdateMsg, kRowCommand);
		field->AddString(form::kAttrGroup, "Templates");
		field->AddInt32(form::kAttrOrder, order++);
		schema->AddMessage(name, field);
	};
	// (the title of an entry and the name of its file are two patterns: the person may want them apart)
	BMessage heading;
	heading.AddString(form::kAttrLabel, "Title pattern:");
	heading.AddString(form::kAttrHelp, "The title of the entries of this template. Placeholders: {{date}}, {{date:DD.MM.YYYY}}, {{kind}}, {{weekday}}, {{context}}. "
		"Usual: the word of the kind and the date, as in the file name.");
	templateField("titling", &heading);
	BMessage pattern;
	pattern.AddString(form::kAttrLabel, "File name pattern:");
	pattern.AddString(form::kAttrHelp, "The file names of the entries of this template, without .md. {{date}} is needed, also {{date:DD.MM.YYYY}}, {{kind}}, {{weekday}}, {{context}}. "
		"Usual: the word of the kind and the date, as in the title.");
	templateField("naming", &pattern);
	const char* const kStyleBox = "Template style";
	BMessage font;
	font.AddString(form::kAttrSubgroup, kStyleBox);
	font.AddString(form::kAttrLabel, "Font");
	font.AddString(form::kAttrHelp, "The font of the text of an entry. It is kept in the template, not used for its front matter.");
	font.AddString(form::kAttrKind, form::kKindFont);
	for (const char* each : kSuggestedFonts)
		font.AddString(form::kAttrChoices, each);
	templateField("style", &font);
	const auto choice = [](BMessage* column, const std::string& value, const std::string& label) {
		column->AddString(form::kAttrChoices, value.c_str());
		column->AddString(form::kAttrChoiceLabels, label.c_str());
	};
	BMessage paper;
	paper.AddString(form::kAttrSubgroup, kStyleBox);
	paper.AddString(form::kAttrLabel, "Background");
	paper.AddString(form::kAttrKind, form::kKindChoice);
	choice(&paper, kAny, "As usual");
	for (const auto& each : kPapers)
		choice(&paper, each.color, each.name);
	templateField("paper", &paper);
	BMessage previewButton;
	previewButton.AddString(form::kAttrLabel, "Preview");
	previewButton.AddString(form::kAttrHelp, "Shows an entry of the selected template with sample text, and follows what you change.");
	previewButton.AddString(form::kAttrKind, form::kKindPreview);
	previewButton.AddString(form::kAttrRowOf, "templates");
	previewButton.AddString(form::kAttrPreviewText, "sample");
	previewButton.AddString(form::kAttrPreviewFont, "style");
	previewButton.AddString(form::kAttrPreviewColor, "paper");
	previewButton.AddString(form::kAttrGroup, "Templates");
	previewButton.AddString(form::kAttrSubgroup, kStyleBox);
	previewButton.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("preview", &previewButton);
	BMessage applyStyle;
	applyStyle.AddString(form::kAttrLabel, "Apply to all");
	applyStyle.AddString(form::kAttrHelp, "Gives every template the font, size and background of the selected one.");
	applyStyle.AddString(form::kAttrKind, form::kKindButton);
	applyStyle.AddString(form::kAttrBeside, "preview");
	applyStyle.AddString(form::kAttrRowOf, "templates");
	applyStyle.AddString(form::kAttrConfirmText, "apply_question");
	applyStyle.AddString(form::kAttrGroup, "Templates");
	applyStyle.AddString(form::kAttrSubgroup, kStyleBox);
	applyStyle.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("apply_style", &applyStyle);

	BMessage fallback;
	fallback.AddString(form::kAttrLabel, "Default template");
	fallback.AddString(form::kAttrHelp, "The template of the entry that the Journal menu of the Deskbar itself opens, when no rule fits.");
	fallback.AddString(form::kAttrKind, form::kKindChoice);
	for (const std::string& name : TemplateNames()) {
		fallback.AddString(form::kAttrChoices, name.c_str());
		fallback.AddString(form::kAttrChoiceLabels, sen::note::TemplateLabel(name).c_str());
	}
	fallback.AddString(form::kAttrGroup, "Template selection");
	fallback.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("default_template", &fallback);

	// which template is taken at which time, in which context and where: a row for each rule, the first that fits wins
	BMessage rulesNote;
	rulesNote.AddString(form::kAttrLabel, "");
	rulesNote.AddString(form::kAttrKind, form::kKindNote);
	rulesNote.AddString(form::kAttrGroup, "Template selection");
	rulesNote.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("rules_note", &rulesNote);
	BMessage rules;
	rules.AddString(form::kAttrLabel, "Rules");
	rules.AddString(form::kAttrHelp, "Choosing Journal in the Deskbar takes the template of the first rule that fits at that moment, else the default template. Drag a row to move it.");
	rules.AddString(form::kAttrKind, form::kKindTable);
	rules.AddBool(form::kAttrReorderable, true);
	rules.AddString(form::kAttrNewButton, "add_rule");
	rules.AddString(form::kAttrDeleteButton, "remove_rule");
	rules.AddString(form::kAttrGroup, "Template selection");
	rules.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("rules", &rules);

	BMessage templateColumn, whenColumn, contextColumn, placeColumn;
	templateColumn.AddString(form::kAttrLabel, "Use template");
	for (const std::string& name : TemplateNames()) {
		templateColumn.AddString(form::kAttrChoices, name.c_str());
		templateColumn.AddString(form::kAttrChoiceLabels, sen::note::TemplateLabel(name).c_str());
	}
	whenColumn.AddString(form::kAttrLabel, "At time");
	choice(&whenColumn, kAny, "Any time");
	choice(&whenColumn, "morning", "Morning (5\xE2\x80\x93" "11)");
	choice(&whenColumn, "day", "Daytime (11\xE2\x80\x93" "17)");
	choice(&whenColumn, "evening", "Evening (17\xE2\x80\x93" "23)");
	choice(&whenColumn, "night", "Night (23\xE2\x80\x93" "5)");
	contextColumn.AddString(form::kAttrLabel, "In context");
	contextColumn.AddString(form::kAttrHelp, "The rule fits only while this is the current context.");
	choice(&contextColumn, kAny, "Any context");
	std::vector<std::string> contexts;
	std::string currentContext;
	sen::contexts::List(&contexts, &currentContext);
	for (const std::string& name : contexts)
		choice(&contextColumn, name, name);
	placeColumn.AddString(form::kAttrLabel, "At place");
	placeColumn.AddString(form::kAttrHelp, "The rule fits only while you are there. Your current city and country are offered, as the location server tells them.");
	choice(&placeColumn, kAny, "Anywhere");
	// (a rule that has a place already keeps its column, so that it can be changed)
	if (!hasLocation && !hasPlaceRule)
		placeColumn.AddBool(form::kAttrHidden, true);
	std::vector<std::string> places;
	const auto place = [&places](const std::string& value) {
		if (!value.empty() && std::find(places.begin(), places.end(), value) == places.end())
			places.push_back(value);
	};
	place(fCity);
	place(fCountry);
	for (const sen::note::TemplateRule& each : current.rules)
		place(each.place);
	for (const std::string& value : places) {
		// (a country is stored by its two letters)
		BString label(value.c_str());
		if (value.size() == 2) {
			BString name;
			if (BCountry(value.c_str()).GetName(name) == B_OK && !name.IsEmpty())
				label = name;
		}
		choice(&placeColumn, value, label.String());
	}
	const struct { const char* name; BMessage* column; } ruleColumns[] = {
		{"template", &templateColumn}, {"when", &whenColumn}, {"context", &contextColumn}, {"place", &placeColumn},
	};
	int32 ruleOrder = 0;
	for (const auto& each : ruleColumns) {
		each.column->AddInt32(form::kAttrOrder, ruleOrder++);
		schema->AddMessage((std::string("rules.") + each.name).c_str(), each.column);
	}

	BMessage addRule;
	addRule.AddString(form::kAttrLabel, "+");
	addRule.AddString(form::kAttrHelp, "Adds a rule.");
	addRule.AddString(form::kAttrKind, form::kKindButton);
	addRule.AddString(form::kAttrBeside, "rules");
	addRule.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("add_rule", &addRule);
	BMessage removeRule;
	removeRule.AddString(form::kAttrLabel, "\xE2\x88\x92");
	removeRule.AddString(form::kAttrHelp, "Removes the selected rule.");
	removeRule.AddString(form::kAttrKind, form::kKindButton);
	removeRule.AddString(form::kAttrBeside, "rules");
	removeRule.AddString(form::kAttrRowOf, "rules");
	removeRule.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("remove_rule", &removeRule);

	BMessage meta;
	meta.AddString(form::kAttrLabel, "Show front matter?");
	meta.AddString(form::kAttrHelp, "The properties at the top of a note (date, kind, tags) in the journal window: not at all, or a block labelled Meta that starts folded or open.");
	meta.AddString(form::kAttrKind, form::kKindChoice);
	const struct { const char* value; const char* label; } starts[] = {{"none", "Hide"}, {"folded", "Folded"}, {"open", "Open"}};
	for (const auto& each : starts) {
		meta.AddString(form::kAttrChoices, each.value);
		meta.AddString(form::kAttrChoiceLabels, each.label);
	}
	meta.AddString(form::kAttrGroup, "Journal window");
	meta.AddInt32(form::kAttrOrder, order++);
	schema->AddMessage("meta_block", &meta);

	const struct { const char* key; const char* label; const char* help; const char* enabledWhen; const char* group; } switches[] = {
		{"front_matter", "Store front matter in file attributes", "The date, kind, title and tags at the top of a note are stored as attributes of its file, where it has none yet.", nullptr, "Tags and attributes"},
		{"tag_labels", "Associate tags with Labels", "Each tag of an entry becomes a Label that the entry is related to.", nullptr, "Tags and attributes"},
		{"lowercase", "Use lowercase labels", "A tag is converted to lower case for its Label; the tags of the entry keep their case.", "tag_labels=true", "Tags and attributes"},
	};
	for (const auto& each : switches) {
		BMessage field;
		field.AddString(form::kAttrLabel, each.label);
		if (each.help != nullptr)
			field.AddString(form::kAttrHelp, each.help);
		if (each.enabledWhen != nullptr)
			field.AddString(form::kAttrEnabledWhen, each.enabledWhen);
		field.AddString(form::kAttrGroup, each.group);
		field.AddInt32(form::kAttrOrder, order++);
		schema->AddMessage(each.key, &field);
	}
}


/** a cell of a table by its row, `templates_02.use`: the row (-1: none) and what follows the dot */
static int
RowOf(const std::string& key, const std::string& table, std::string* column)
{
	const size_t dot = key.find('.');
	if (key.compare(0, table.size(), table) != 0 || dot == std::string::npos
		|| (dot != table.size() && key[table.size()] != '_'))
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
	std::vector<sen::note::TemplateRule> rules = current.rules;
	bool rulesChanged = false;
	const auto failed = [&first, refused](const std::string& key, status_t status) {
		refused->push_back(key);
		if (first == B_OK)
			first = status;
	};
	// (everything at once, after a revert: a table without rows is no field of the message)
	if (changes.HasBool("front_matter") && changes.HasMessage("templates") && !changes.HasMessage("rules")) {
		rulesChanged = !rules.empty();
		rules.clear();
	}

	char* name = nullptr;
	for (int32 i = 0; changes.GetInfo(B_ANY_TYPE, i, &name, nullptr, nullptr) == B_OK; i++) {
		const std::string key = name;
		// (what only follows the selected row)
		if (key == "about" || key == "rules_note" || key == "titling" || key == "naming" || key == "style" || key == "paper" || key == "preview" || key == "apply_style" || key == "remove_rule")
			continue;
		if (key == "add_rule") {
			bool pressed = false;
			std::string fallbackName;
			sen::note::LoadTemplates(&fallbackName);
			if (changes.FindBool(name, &pressed) == B_OK && pressed && !fallbackName.empty()) {
				rules.push_back({fallbackName, "", "", ""});
				rulesChanged = true;
			}
			continue;
		}
		if (key == "rules") {
			type_code type = 0;
			int32 count = 0;
			changes.GetInfo(name, &type, &count);
			const auto condition = [](const char* value) { return std::string(value) == kAny ? std::string() : std::string(value); };
			rules.clear();
			for (int32 row = 0; row < count; row++) {
				BMessage each;
				if (changes.FindMessage(name, row, &each) == B_OK) {
					rules.push_back({each.GetString("template", ""), condition(each.GetString("when", kAny)),
						condition(each.GetString("context", kAny)), condition(each.GetString("place", kAny))});
				}
			}
			rulesChanged = true;
			continue;
		}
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
				if (changes.FindMessage(name, row, &each) != B_OK)
					continue;
				const std::string file = each.GetString("file", "");
				list.push_back({file, each.GetBool("use", false)});
				// (a revert gives the names and the looks back, too)
				BMessage titling, naming, font, paper;
				if (each.FindMessage("titling", &titling) == B_OK) {
					std::string reason;
					const status_t status = SetTemplateTitle(file, titling.GetString(form::kUpdateValue, ""), &reason);
					if (status != B_OK)
						failed(key, status);
				}
				if (each.FindMessage("naming", &naming) == B_OK) {
					std::string reason;
					const status_t status = SetTemplateNaming(file, naming.GetString(form::kUpdateValue, ""), &reason);
					if (status != B_OK)
						failed(key, status);
				}
				if (each.FindMessage("style", &font) == B_OK && each.FindMessage("paper", &paper) == B_OK) {
					const std::string fontValue = font.GetString(form::kUpdateValue, "||");
					const std::string paperValue = paper.GetString(form::kUpdateValue, kAny);
					const status_t status = SetTemplateStyle(file, &fontValue, &paperValue);
					if (status != B_OK)
						failed(key, status);
				}
			}
			listChanged = true;
			continue;
		}
		std::string column;
		int row = RowOf(key, "rules", &column);
		if (row >= 0) {
			std::string value;
			bool pressed = false;
			if (row < (int)rules.size() && column == "remove_rule" && changes.FindBool(name, &pressed) == B_OK) {
				rules.erase(rules.begin() + row);
				rulesChanged = true;
			} else if (row < (int)rules.size() && changes.HasString(name)) {
				// (the name of the field is the path of the cell: it is not looked up as a path)
				value = changes.GetString(name, "");
				if (value == kAny)
					value.clear();
				sen::note::TemplateRule& rule = rules[row];
				if (column == "template" && !value.empty())
					rule.templateName = value;
				else if (column == "when")
					rule.when = value;
				else if (column == "context")
					rule.context = value;
				else if (column == "place")
					rule.place = value;
				else
					failed(key, B_BAD_VALUE);
				rulesChanged = true;
			} else {
				failed(key, B_BAD_VALUE);
			}
			continue;
		}
		row = RowOf(key, "templates", &column);
		if (row >= 0 && (column == "titling.value" || column == "naming.value" || column == "style.value" || column == "paper.value")) {
			if (row >= (int)before.size()) {
				failed(key, B_BAD_VALUE);
				continue;
			}
			const std::string& file = before[row].name;
			const std::string value = changes.GetString(name, "");
			status_t status = B_OK;
			std::string reason;
			if (!changes.HasString(name))
				status = B_BAD_VALUE;
			else if (column == "titling.value")
				status = SetTemplateTitle(file, value, &reason);
			else if (column == "naming.value")
				status = SetTemplateNaming(file, value, &reason);
			else
				status = column == "style.value" ? SetTemplateStyle(file, &value, nullptr) : SetTemplateStyle(file, nullptr, &value);
			if (status != B_OK)
				failed(reason.empty() ? key : key + " (" + reason + ")", status);
			continue;
		}
		if (row >= 0 && column == "apply_style") {
			bool pressed = false;
			if (row >= (int)before.size() || changes.FindBool(name, &pressed) != B_OK) {
				failed(key, B_BAD_VALUE);
			} else if (pressed) {
				std::string text;
				ReadTemplate(before[row].name, &text);
				const sen::note::Style style = StyleIn(text);
				const std::string font = FontValue(style);
				for (const TemplateChoice& each : before) {
					if (each.name == before[row].name)
						continue;
					const status_t status = SetTemplateStyle(each.name, &font, &style.background);
					if (status != B_OK)
						failed(key, status);
				}
			}
			continue;
		}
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
	if (rulesChanged)
		valid.push_back({"rules", sen::note::TemplateRulesLine(rules)});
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
