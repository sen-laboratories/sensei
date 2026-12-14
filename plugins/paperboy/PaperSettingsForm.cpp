/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperSettingsForm.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <sen/SenMessagePath.h>
#include <sen/SenSettingsForm.h>

#include "PaperSettings.h"

namespace form = sen::settings::form;

namespace paperboy {

namespace {

/** the file with the settings, next to those of SEN */
const char* const kSettingsFile = "sen/paperboy.settings";

enum FieldType {
	kBool,
	kNumber,
	kText
};

/** One setting: the key of the file (the name of the field), its type, and what the form shows. */
struct Field {
	const char*	key;
	FieldType	type;
	const char*	label;
	const char*	help;
};

const Field kFields[] = {
	// Looking papers up
	{"email", kText, "E-mail address", "Unpaywall and OpenAlex ask who you are. Unpaywall needs an address. Empty: that of your own contact (Myself)."},
	{"api_key", kText, "OpenAlex key", "Free, from openalex.org/settings/api. Without one all requests share a small daily budget."},
	{"title_search", kBool, "Look a paper up by its title if there is no DOI", ""},
	{"semantic_scholar", kBool, "Ask Semantic Scholar if OpenAlex does not know the paper", ""},
	{"dblp", kBool, "Ask DBLP if OpenAlex does not know the paper", ""},
	{"arxiv", kBool, "Ask arXiv if OpenAlex does not know the paper", "A paper whose document names an arXiv identifier is looked up there first."},
	{"unpaywall", kBool, "Ask Unpaywall for the open access status", "Needs an address; else the data of OpenAlex is used."},
	{"max_pages", kNumber, "Pages to search for a DOI", "Of the beginning of the document."},
	// Web search for cited essays and posts
	{"context_dev", kBool, "Context.dev search", "Web search for cited essays and posts that no index knows: the title and the first author are sent. Context.dev may keep searches and train with them."},
	{"context_dev_key", kText, "Context.dev key", "Without a key the search works, with a smaller allowance."},
	{"marginalia", kBool, "Marginalia search", "The same at the search engine for small and independent sites. It can be switched on once there is a key."},
	{"marginalia_key", kText, "Marginalia key", "Free for non-commercial use, by e-mail. public is the shared key for trying it out, often used up."},
	// The file
	{"overwrite", kBool, "Replace what the file already has", "Off: only the missing attributes are filled."},
	{"rename", kBool, "Rename the file after the paper", "The names of papers say nothing (the numbers of a conference)."},
	{"rename_pattern", kText, "Name pattern", "Tokens: {year} {first_author} {title} {doi}, for example {year}_{first_author}_{title}."},
	{"rename_underscores", kBool, "Underscores instead of blanks in the new name", ""},
	{"thumbnail", kBool, "A preview as the thumbnail", "The title page of a paper, or the web page of a web publication. A thumbnail that the file has stays."},
	{"thumbnail_size", kText, "Size of the thumbnail", "The longer side of the picture. Sheets that show behind the title page say how long the document is. A thumbnail that is there is made again with Replace what the file already has."},
	// Entries made for a paper
	{"reference", kBool, "Make the Reference of a paper", "The work that the file is a publication of (an entity in the Library); the institutions of the paper are related to it."},
	{"check_updates", kBool, "Check for retractions and corrections", "Crossref, with the findings of Retraction Watch, is asked about the DOI of the paper; a notice becomes a Reference related to the work. Cited works that were retracted are marked (OpenAlex)."},
	{"authors", kText, "Authors become people", "The authors of an enriched paper are made files next to it, with the Authorship relation."},
	{"affiliations", kBool, "Institutions of the authors", "The institutions that the paper and ORCID name for an author become institution files, and the person is affiliated with them (only those with a ROR id)."},
	{"topics", kBool, "Topics and labels", "The classification of a paper (topics, categories) becomes Topic entities, its keywords Label entities; the paper and its Reference are associated with them."},
	// Citations
	{"download", kText, "Download cited papers", "When a cited paper that is not on this computer is opened. Its links are kept with the Reference in any case; without a download its page opens in the browser."},
	{"title_match", kBool, "Find cited works by their title", "A cited work without a DOI or arXiv id is the file on this computer with the same title, a year that is the same or one off, and the same first author."},
	{"intents", kBool, "Why a paper cites a work (Semantic Scholar)", "The citations get the intents (background, method, result) and whether Semantic Scholar counts them as influential."},
	{"local_only", kBool, "Extraction: only cited papers that are on this computer", ""},
};

/** The boxes of the form: each begins with the field that is named here and goes to the next one. */
const struct {
	const char* first;
	const char* title;
} kGroups[] = {
	{"email", "Looking papers up"},
	{"context_dev", "Web search for cited essays and posts"},
	{"overwrite", "The file"},
	{"reference", "Entries made for a paper"},
	{"download", "Citations"},
};


/** A service with an API key: whether the key is optional decides what the form says and whether the service can be switched on without one. */
struct KeyService {
	const char*	key;			///< the field of the key
	const char*	toggle;			///< the switch of the service; nullptr: the service is always asked
	const char*	button;			///< the button that opens the page where a key is made
	bool		keyOptional;
	const char*	signUp;
};

const KeyService kKeyServices[] = {
	{"api_key", nullptr, "api_key_get", true, "https://openalex.org/settings/api"},
	{"context_dev_key", "context_dev", "context_dev_key_get", true, "https://www.context.dev/signup"},
	{"marginalia_key", "marginalia", "marginalia_key_get", false, "https://about.marginalia-search.com/article/api/"},
};


const Field*
FindField(const std::string& key)
{
	for (const Field& field : kFields) {
		if (key == field.key)
			return &field;
	}
	return nullptr;
}


bool
SettingsPath(BPath* path)
{
	return find_directory(B_USER_SETTINGS_DIRECTORY, path, true) == B_OK && path->Append(kSettingsFile) == B_OK;
}


std::string
ReadFileText()
{
	BPath path;
	if (!SettingsPath(&path))
		return std::string();
	BFile file(path.Path(), B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0 || size > 64 * 1024)
		return std::string();
	std::string text(size, '\0');
	return file.Read(&text[0], size) == size ? text : std::string();
}


/** the settings as a message: the field of every setting, in its type */
void
ToMessage(const Settings& s, BMessage* message)
{
	message->MakeEmpty();
	message->AddString("email", s.email.c_str());
	message->AddString("api_key", s.apiKey.c_str());
	message->AddBool("context_dev", s.AsksContextDev());
	message->AddString("context_dev_key", s.contextDevKey.c_str());
	message->AddBool("marginalia", s.AsksMarginalia());		// (without its key the switch shows off, whatever the file says)
	message->AddString("marginalia_key", s.marginaliaKey.c_str());
	message->AddBool("unpaywall", s.unpaywall);
	message->AddBool("title_search", s.titleSearch);
	message->AddBool("semantic_scholar", s.semanticScholar);
	message->AddBool("dblp", s.dblp);
	message->AddBool("arxiv", s.arxiv);
	message->AddBool("overwrite", s.overwrite);
	message->AddBool("rename", s.rename);
	message->AddString("rename_pattern", s.renamePattern.c_str());
	message->AddBool("rename_underscores", s.renameUnderscores);
	message->AddString("authors", s.authors.c_str());
	message->AddString("download", s.download.c_str());
	message->AddBool("affiliations", s.affiliations);
	message->AddBool("reference", s.reference);
	message->AddBool("check_updates", s.checkUpdates);
	message->AddBool("topics", s.topics);
	message->AddBool("intents", s.intents);
	message->AddBool("title_match", s.titleMatch);
	message->AddBool("thumbnail", s.thumbnail);
	message->AddString("thumbnail_size", s.thumbnailSize.c_str());
	message->AddInt32("max_pages", s.maxPages);
	message->AddBool("local_only", s.localOnly);
	// (the buttons are no settings, they are never stored)
	for (const KeyService& service : kKeyServices)
		message->AddBool(service.button, false);
}

}	// namespace


void
SettingsProvider::Describe(BMessage* settings, BMessage* schema, BMessage* defaults)
{
	Settings current;
	ParseSettings(ReadFileText(), &current);
	ToMessage(current, settings);
	ToMessage(Settings(), defaults);

	schema->MakeEmpty();
	schema->AddInt32(form::kSchemaVersion, 1);
	int32 order = 0;
	const char* group = "";
	for (const Field& field : kFields) {
		BMessage attributes;
		const std::string key = field.key;
		for (const auto& each : kGroups) {
			if (key == each.first)
				group = each.title;
		}
		attributes.AddString(form::kAttrGroup, group);
		const KeyService* service = nullptr;
		for (const KeyService& each : kKeyServices) {
			if (key == each.key || (each.toggle != nullptr && key == each.toggle))
				service = &each;
		}
		// the label that is seen says whether the key is needed: that of the switch, or that of the key of a service that has none
		std::string label = field.label;
		if (service != nullptr && key == (service->toggle != nullptr ? service->toggle : service->key))
			label += std::string(service->toggle != nullptr ? " (key " : " (") + (service->keyOptional ? "optional)" : "required)");
		attributes.AddString(form::kAttrLabel, label.c_str());
		if (field.help[0] != '\0')
			attributes.AddString(form::kAttrHelp, field.help);
		attributes.AddInt32(form::kAttrOrder, order++);
		if (service != nullptr && key == service->key) {
			attributes.AddString(form::kAttrKind, form::kKindSecret);
			if (service->toggle != nullptr)
				attributes.AddString(form::kAttrBeside, service->toggle);
		} else if (service != nullptr && !service->keyOptional) {
			// (it can be switched on when there is a key, and switched off whenever it is on)
			attributes.AddString(form::kAttrEnabledWhen, (std::string(service->key) + "!=|" + service->toggle + "=true").c_str());
		} else if (key == "download") {
			attributes.AddString(form::kAttrKind, form::kKindChoice);
			attributes.AddString(form::kAttrChoices, "ask");
			attributes.AddString(form::kAttrChoices, "always");
			attributes.AddString(form::kAttrChoices, "never");
			attributes.AddString(form::kAttrChoiceLabels, "Ask first");
			attributes.AddString(form::kAttrChoiceLabels, "Download automatically");
			attributes.AddString(form::kAttrChoiceLabels, "Never, only keep the link");
		} else if (key == "thumbnail_size") {
			attributes.AddString(form::kAttrKind, form::kKindChoice);
			attributes.AddString(form::kAttrChoices, "small");
			attributes.AddString(form::kAttrChoices, "medium");
			attributes.AddString(form::kAttrChoices, "large");
			attributes.AddString(form::kAttrChoiceLabels, "Small (320 px)");
			attributes.AddString(form::kAttrChoiceLabels, "Medium (640 px)");
			attributes.AddString(form::kAttrChoiceLabels, "Large (800 px)");
		} else if (key == "authors") {
			attributes.AddString(form::kAttrKind, form::kKindChoice);
			attributes.AddString(form::kAttrChoices, "all");
			attributes.AddString(form::kAttrChoices, "orcid");
			attributes.AddString(form::kAttrChoices, "no");
			attributes.AddString(form::kAttrChoiceLabels, "All of the first authors");
			attributes.AddString(form::kAttrChoiceLabels, "Only those with an ORCID iD");
			attributes.AddString(form::kAttrChoiceLabels, "None");
		} else if (key == "max_pages") {
			attributes.AddDouble(form::kAttrMin, 1);
			attributes.AddDouble(form::kAttrMax, 20);
		}
		schema->AddMessage(field.key, &attributes);
		if (service != nullptr && key == service->key) {
			BMessage button;
			button.AddString(form::kAttrLabel, "Get key" "\xE2\x80\xA6");
			button.AddString(form::kAttrHelp, "Opens the page where a key is made (it takes new users to the sign-up).");
			button.AddString(form::kAttrKind, form::kKindButton);
			button.AddString(form::kAttrBeside, service->key);
			button.AddString(form::kAttrLink, service->signUp);
			schema->AddMessage(service->button, &button);
		}
	}
}


status_t
SettingsProvider::Apply(const BMessage& changes, std::vector<std::string>* refused)
{
	std::vector<std::pair<std::string, std::string>> valid;
	status_t first = B_OK;

	char* name = nullptr;
	type_code type = 0;
	for (int32 i = 0; changes.GetInfo(B_ANY_TYPE, i, &name, &type, nullptr) == B_OK; i++) {
		const std::string key = name;
		bool isButton = false;
		for (const KeyService& service : kKeyServices)
			isButton = isButton || key == service.button;
		if (isButton)		// (the whole message comes back after Revert and Defaults, with the buttons in it)
			continue;
		const Field* field = FindField(key);
		std::string text, why;
		// (the field is read by its name, which is a key of the file: no dots, no index)
		if (field == nullptr || sen::settings::GetText(changes, key, &text) != B_OK || !ValidateSetting(key, text, &why)) {
			refused->push_back(why.empty() ? key : key + " (" + why + ")");
			if (first == B_OK)
				first = field == nullptr ? B_NAME_NOT_FOUND : B_BAD_VALUE;
			continue;
		}
		if (field->type == kBool)
			text = ParseBool(text, false) ? "yes" : "no";
		valid.push_back({key, text});
	}
	if (valid.empty())
		return first;

	BPath path;
	if (!SettingsPath(&path))
		return B_ERROR;
	BPath folder;
	if (path.GetParent(&folder) == B_OK)
		create_directory(folder.Path(), 0755);

	const std::string text = UpdateSettingsText(ReadFileText(), valid);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	status_t result = file.InitCheck();
	if (result == B_OK && file.Write(text.data(), text.size()) != (ssize_t)text.size())
		result = B_IO_ERROR;
	return result != B_OK ? result : first;
}

}	// namespace paperboy
