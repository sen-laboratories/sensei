/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "Classification.h"

#include <Message.h>
#include <Messenger.h>

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <sen/SenContexts.h>
#include <sen/SenMessages.h>
#include <sen/SenMimeTypes.h>
#include <sen/SenOntoCore.h>

namespace sensei {

namespace {

/** the longest name of a classification (a file name) */
constexpr size_t kMaxNameBytes = 120;

/**
 * Asks the SEN server and waits for the answer. The server answers in a few milliseconds, but now and then it is busy for longer (a query for the identity of a new file runs over the volumes): a request
 * that is not answered in time is asked again once, with the same message (a relation that is there already is answered as done, so it can be asked twice).
 */
status_t
AskServer(BMessenger& server, BMessage* request, BMessage* answer)
{
	status_t result = B_ERROR;
	for (int attempt = 1; attempt <= 2; attempt++) {
		result = server.SendMessage(request, answer, 20000000, 20000000);
		if (result != B_TIMED_OUT && result != B_WOULD_BLOCK)
			break;
		if (attempt == 1)
			printf("the SEN server did not answer in 20 s, asking again\n");
	}
	return result;
}

}	// namespace


std::string
ClassificationFileName(const std::string& term)
{
	// blanks at the ends and in a row become one
	std::string name;
	bool blank = false;
	for (unsigned char c : term) {
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			blank = !name.empty();
			continue;
		}
		if (blank) {
			name += ' ';
			blank = false;
		}
		name += (c == '/') ? '-' : (char)c;
	}
	if (name.size() > kMaxNameBytes) {
		size_t end = kMaxNameBytes;
		while (end > 0 && ((unsigned char)name[end] & 0xC0) == 0x80)
			end--;		// (the first byte that is left out must start a character)
		name.resize(end);
		while (!name.empty() && name.back() == ' ')
			name.pop_back();
	}
	return name;
}


ClassificationMaker::ClassificationMaker()
{
	fTopics.type = sen::onto::core::mime::kTopic;
	fLabels.type = sen::onto::core::mime::kLabel;
	// the current context: a classification entity belongs to the context that it is made in (the default one is no place for them)
	std::vector<std::string> names;
	sen::contexts::List(&names, &fContext);
	// (an enrichment for particular contexts: what one of them has is used, a new one is made in the first)
	if (!sen::contexts::Targets().empty())
		fContext = sen::contexts::Targets().front();
}


int32
ClassificationMaker::Make(const entry_ref& file, const std::vector<std::string>& topics, const std::vector<std::string>& labels, const entry_ref* second)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return 0;		// the SEN server is not running: the terms are in the attributes, the entities are made by the next enrichment

	int32 associated = 0;
	_MakeAll(&fTopics, topics, &fTopicsMade, file, second, &associated);
	_MakeAll(&fLabels, labels, &fLabelsMade, file, second, &associated);
	return associated;
}


void
ClassificationMaker::_MakeAll(Known* known, const std::vector<std::string>& terms, int32* made, const entry_ref& file, const entry_ref* second, int32* associated)
{
	for (const std::string& term : terms) {
		entry_ref entity;
		bool created = false;
		status_t result = _FindOrCreate(known, term, &entity, &created);
		if (result != B_OK) {
			printf("could not make the %s '%s': %s\n", known == &fTopics ? "topic" : "label", term.c_str(), strerror(result));
			continue;
		}
		if (created)
			(*made)++;
		if (second != NULL && _Associate(*second, entity) == B_OK)
			(*associated)++;
		if (_Associate(file, entity) == B_OK)
			(*associated)++;
	}
}


status_t
ClassificationMaker::_FindOrCreate(Known* known, const std::string& term, entry_ref* found, bool* created)
{
	*created = false;
	const std::string name = ClassificationFileName(term);
	if (name.empty())
		return B_BAD_VALUE;

	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	// what is there: asked once for the type (a type without a folder has none: the server answers with an error then, which is no reason to stop)
	if (!known->loaded) {
		known->loaded = true;
		std::vector<std::string> contexts = sen::contexts::Targets();
		if (contexts.empty())
			contexts.push_back(fContext);
		for (const std::string& context : contexts) {
			BMessage find(sen::cmd::kClassificationFind), answer;
			find.AddString(sen::key::kType, known->type.c_str());
			find.AddString(sen::key::kContext, context.c_str());
			if (AskServer(server, &find, &answer) == B_OK && answer.GetInt32(sen::key::kResult, B_OK) == B_OK) {
				entry_ref ref;
				for (int32 index = 0; answer.FindRef("refs", index, &ref) == B_OK; index++)
					known->entities.push_back(ref);
			}
		}
	}
	for (const entry_ref& ref : known->entities) {
		if (strcasecmp(ref.name, name.c_str()) == 0) {
			*found = ref;
			return B_OK;
		}
	}

	BMessage add(sen::cmd::kClassificationAdd), answer;
	add.AddString(sen::key::kType, known->type.c_str());
	add.AddString(sen::key::kContext, fContext.c_str());
	add.AddString(sen::key::kName, name.c_str());
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	result = answer.GetInt32(sen::key::kResult, B_OK);
	if (result != B_OK)
		return result;
	result = answer.FindRef("refs", found);
	if (result == B_OK) {
		known->entities.push_back(*found);
		*created = true;
	}
	return result;
}


status_t
ClassificationMaker::_Associate(const entry_ref& source, const entry_ref& classification)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, sen::mime::kAssociationRelation);
	add.AddRef(sen::key::kSourceRef, &source);
	add.AddRef(sen::key::kTargetRef, &classification);
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		printf("the SEN server: %s\n", answer.GetString(sen::key::kDetail, "no association"));
		return B_ERROR;
	}
	return B_OK;
}

}	// namespace sensei
