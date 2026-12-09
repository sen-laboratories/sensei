/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "App.h"

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <NodeInfo.h>
#include <String.h>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenAttributes.h>
#include <sen/SenList.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoPapers.h>
#include <sen/Sensei.h>

#include "../../common/OpenTarget.h"
#include "../../common/RelationTarget.h"
#include "BibWorks.h"

namespace papers = sen::onto::papers;

namespace {

const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.habibi";
// who makes the Reference of a work that is opened: it makes those of cited works already, from the same properties
const char* kReferenceMaker = "application/x-vnd.sen-plugin.sen-labs.paperboy";
const char* kBibTexType = "text/x-bibtex";
// the kind of the relation Contains that a bibliography has to its works (dcterms:references): "lists", and "listed in" from the work
const char* kKind = "lists";
const char kListSeparator = ',';
const off_t kMaxFileSize = 32 * 1024 * 1024;

status_t
ReadBibliography(const entry_ref& ref, std::vector<habibi::Entry>* entries)
{
	BFile file(&ref, B_READ_ONLY);
	off_t size = 0;
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > kMaxFileSize)
		return B_NO_MEMORY;
	std::string text(size, '\0');
	if (size > 0 && file.Read(&text[0], size) != (ssize_t) size)
		return B_IO_ERROR;
	if (!habibi::LooksLikeBibTex(text.substr(0, 16384)))
		return B_ENTRY_NOT_FOUND;
	*entries = habibi::Parse(text);
	return entries->empty() ? B_ENTRY_NOT_FOUND : B_OK;
}

/** The file says what it is: its semantic type. A file without a type of Haiku gets that of BibTeX first (one that has one keeps it). */
status_t
SetTypes(const entry_ref& ref)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH];
	if (info.GetType(type) != B_OK || type[0] == '\0')
		info.SetType(kBibTexType);
	BString current;
	if (node.ReadAttrString(sen::attr::kType, &current) == B_OK && !current.IsEmpty())
		return B_OK;
	const char* bibliography = papers::mime::kBibliography;
	const ssize_t written = node.WriteAttr(sen::attr::kType, B_MIME_STRING_TYPE, 0, bibliography, strlen(bibliography) + 1);
	return written > 0 ? B_OK : (status_t) written;
}

/**
 * The items of one level of the answer to the server: parallel fields, every field with a value for every item. One field after the other: a message keeps the values of a field
 * together, and adding to any field but the last one moves all that comes after it (seconds, for thousands of works).
 */
BMessage
WorkItems(const std::vector<habibi::Work>& works)
{
	BMessage items(sensei::cmd::kResult);
	const auto add = [&items, &works](const char* name, auto value) {
		for (const habibi::Work& work : works)
			items.AddString(name, std::string(value(work)).c_str());
	};
	using habibi::Work;
	add(sensei::key::kLabel, [](const Work& work) { return work.Label(); });
	add(sensei::key::kItemId, [](const Work&) { return ""; });
	add(sensei::key::kTo, [](const Work&) { return sensei::to::kSelf; });
	// (the label of an item is the one of the work, above; "lists" is what the relation to its Reference is called, from its kind)
	add(sen::attr::kRelationKind, [](const Work&) { return kKind; });
	// what the item stands for, and who makes it
	add(sen::conf::kMaterialiseAs, [](const Work&) { return papers::mime::kReference; });
	add(sen::conf::kMaterialiseBy, [](const Work&) { return kReferenceMaker; });
	// what the entry says of the work: the Reference is made from it
	add(papers::attr::kTitle, [](const Work& work) { return work.title; });
	add(papers::attr::kCreator, [](const Work& work) { return sen::list::Join(work.authors, kListSeparator); });
	add(papers::attr::kIdentifier, [](const Work& work) { return work.doi; });
	add(papers::attr::kArxivId, [](const Work& work) { return work.arxivId; });
	add(papers::attr::kUrl, [](const Work& work) { return work.url; });
	add(papers::attr::kVenue, [](const Work& work) { return work.venue; });
	add(papers::attr::kBibliographicCitation, [](const Work& work) { return work.citation; });
	for (const Work& work : works)
		items.AddInt32(papers::attr::kRelYear, work.year);
	const BMessage noChildren;
	for (size_t i = 0; i < works.size(); i++)
		items.AddMessage(sensei::key::kItem, &noChildren);
	return items;
}

}	// namespace


App::App()
	:
	BApplication(kApplicationSignature),
	fExitCode(0),
	fPrint(false)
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
	uint32 what = sensei::cmd::kExtract;
	std::vector<const char*> files;
	for (int32 i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--identify") == 0)
			what = sensei::cmd::kIdentify;
		else if (strcmp(argv[i], "--extract") == 0)
			what = sensei::cmd::kExtract;
		else if (argv[i][0] != '-')
			files.push_back(argv[i]);
		else
			files.clear(), i = argc;
	}
	if (files.empty()) {
		printf("usage: SenHabibi [--extract | --identify] file.bib...\n"
			"  --extract    print the works that a bibliography lists, as the SEN server gets them (default)\n"
			"  --identify   set the semantic type of a BibTeX file\n");
		fExitCode = 1;
		Quit();
		return;
	}
	fPrint = true;
	for (const char* name : files) {
		BEntry entry(name, true);
		entry_ref ref;
		if (entry.GetRef(&ref) != B_OK || !entry.Exists()) {
			fprintf(stderr, "%s: no such file\n", name);
			fExitCode = 1;
			continue;
		}
		BMessage message(what);
		message.AddRef("refs", &ref);
		message.AddBool(sen::conf::kSelf, true);
		_Handle(&message);
	}
	Quit();
}


void
App::RefsReceived(BMessage* message)
{
	// the server asks for what a file contains with SEN:self; a double click on the file of a relation opens its target
	entry_ref first;
	if (!message->HasBool(sen::conf::kSelf) && message->FindRef("refs", &first) == B_OK) {
		bool found = true;
		const entry_ref target = sensei::RelationTarget(first, &found);
		if (message->HasMessage(sen::key::kRelationProperties) || !(target == first)) {
			if (found)
				sensei::OpenTarget(target);
			Quit();
			return;
		}
	}
	_Handle(message);
	Quit();
}


void
App::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case sensei::cmd::kIdentify:
		case sensei::cmd::kExtract:
			_Handle(message);
			Quit();		// (a plugin is a multiple launch application that ends when it has answered)
			break;
		default:
			BApplication::MessageReceived(message);
	}
}


void
App::_Handle(BMessage* message)
{
	BMessage reply(sensei::cmd::kResult);
	entry_ref ref;
	status_t result = message->FindRef("refs", &ref);
	if (result == B_OK) {
		if (message->what == sensei::cmd::kIdentify)
			result = _Identify(ref, &reply);
		else if (message->GetBool(sen::conf::kSelf, false))
			result = _Extract(ref, &reply);
		// (outgoing relations are not asked of an extractor)
	}
	reply.AddInt32(sensei::key::kResult, result);
	reply.AddString(sen::key::kDetail, strerror(result));
	if (result != B_OK) {
		fprintf(stderr, "%s: %s\n", ref.name != NULL ? ref.name : "?", strerror(result));
		fExitCode = 1;
	}
	if (!fPrint)
		message->SendReply(&reply, this);
}


status_t
App::_Identify(const entry_ref& file, BMessage* reply)
{
	std::vector<habibi::Entry> entries;
	status_t status = ReadBibliography(file, &entries);
	if (status == B_OK)
		status = SetTypes(file);
	if (status != B_OK)
		return status;
	reply->AddString(sensei::key::kSemanticType, papers::mime::kBibliography);
	if (fPrint)
		printf("%s: a bibliography of %zu works\n", file.name, entries.size());
	return B_OK;
}


status_t
App::_Extract(const entry_ref& file, BMessage* reply)
{
	std::vector<habibi::Entry> entries;
	status_t status = ReadBibliography(file, &entries);
	if (status != B_OK)
		return status;
	SetTypes(file);

	const std::vector<habibi::Group> groups = habibi::Grouped(entries);
	BMessage root(sensei::cmd::kResult);
	if (groups.size() == 1 && groups.front().label.empty()) {
		root = WorkItems(groups.front().works);
	} else {
		// a level of groups, each with its works
		for (const habibi::Group& group : groups)
			root.AddString(sensei::key::kLabel, group.label.c_str());
		for (size_t i = 0; i < groups.size(); i++)
			root.AddString(sensei::key::kItemId, "");
		for (size_t i = 0; i < groups.size(); i++)
			root.AddString(sensei::key::kTo, sensei::to::kSelf);
		for (size_t i = 0; i < groups.size(); i++)
			root.AddString(sen::attr::kRelationKind, kKind);
		// (the works last: they are the large part)
		for (const habibi::Group& group : groups) {
			const BMessage works = WorkItems(group.works);
			root.AddMessage(sensei::key::kItem, &works);
		}
	}
	reply->AddMessage(sensei::key::kItem, &root);
	reply->AddString(sensei::key::kItemId, "");
	reply->AddString(sensei::key::kTo, sensei::to::kSelf);

	if (fPrint) {
		printf("%s lists %zu works\n", file.name, entries.size());
		for (const habibi::Group& group : groups) {
			if (!group.label.empty())
				printf("  %s (%zu)\n", group.label.c_str(), group.works.size());
			else
				for (const habibi::Work& work : group.works)
					printf("  %s\n", work.Label().c_str());
		}
	}
	return B_OK;
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	App app;
	app.Run();
	return app.ExitCode();
}
