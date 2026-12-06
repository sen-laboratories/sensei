/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperClasses.h"

#include <Messenger.h>
#include <String.h>

#include <algorithm>
#include <string.h>
#include <strings.h>

#include <sen/SenContexts.h>
#include <sen/SenMessages.h>
#include <sen/SenMimeTypes.h>
#include <sen/SenOntoCore.h>
#include <spdlog/spdlog.h>

#include "PaperServer.h"
#include "PaperString.h"
#include "PaperTerms.h"

using namespace paperboy;

namespace {

/** the longest name of a classification (a file name) */
constexpr size_t kMaxNameBytes = 120;

/** the name of the file of a term: a file name cannot hold a path */
std::string
FileNameOf(const std::string& term)
{
	std::string name = TruncateUtf8(SqueezeBlanks(term), kMaxNameBytes);
	for (char& c : name) {
		if (c == '/')
			c = '-';
	}
	return name;
}

}	// namespace


ClassificationMaker::ClassificationMaker()
{
	fTopics.type = sen::onto::core::mime::kTopic;
	fLabels.type = sen::onto::core::mime::kLabel;
	// the current context: a classification entity belongs to the context that it is made in (the default one is no place for them)
	std::vector<std::string> names;
	sen::contexts::List(&names, &fContext);
}


int32
ClassificationMaker::Make(const entry_ref& file, const Paper& paper, const entry_ref* work, int32 maxTerms)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return 0;		// the SEN server is not running: the terms are in dc:subject, the entities are made by the next enrichment

	const size_t limit = maxTerms > 0 ? (size_t)maxTerms : 0;
	// (a keyword that is a topic, too, is the topic: the more specific entity wins)
	std::vector<std::string> topics = CleanTerms(paper.topics, limit);
	std::vector<std::string> labels = CleanTerms(paper.keywords, limit);
	labels.erase(std::remove_if(labels.begin(), labels.end(), [&](const std::string& label) {
		for (const std::string& topic : topics) {
			if (strcasecmp(topic.c_str(), label.c_str()) == 0)
				return true;
		}
		return false;
	}), labels.end());

	int32 associated = 0;
	auto make = [&](Known* known, const std::vector<std::string>& terms, int32* made) {
		for (const std::string& term : terms) {
			entry_ref entity;
			bool created = false;
			status_t result = _FindOrCreate(known->type.c_str(), term, &entity, &created);
			if (result != B_OK) {
				spdlog::warn("could not make the {} '{}': {}", known == &fTopics ? "topic" : "label", term, strerror(result));
				continue;
			}
			if (created)
				(*made)++;
			if (work != NULL && _Associate(*work, entity) == B_OK)
				associated++;
			if (_Associate(file, entity) == B_OK)
				associated++;
		}
	};
	make(&fTopics, topics, &fTopicsMade);
	make(&fLabels, labels, &fLabelsMade);
	return associated;
}


status_t
ClassificationMaker::_FindOrCreate(const char* type, const std::string& term, entry_ref* found, bool* created)
{
	*created = false;
	const std::string name = FileNameOf(term);
	if (name.empty())
		return B_BAD_VALUE;

	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	// what is there: asked once for the type (a type without a folder has none: the server answers with an error then, which is no reason to stop)
	Known* known = strcmp(type, fTopics.type.c_str()) == 0 ? &fTopics : &fLabels;
	if (!known->loaded) {
		known->loaded = true;
		BMessage find(sen::cmd::kClassificationFind), answer;
		find.AddString(sen::key::kType, type);
		find.AddString(sen::key::kContext, fContext.c_str());
		if (AskServer(server, &find, &answer) == B_OK && answer.GetInt32(sen::key::kResult, B_OK) == B_OK) {
			entry_ref ref;
			for (int32 index = 0; answer.FindRef("refs", index, &ref) == B_OK; index++)
				known->entities.push_back(ref);
		}
	}
	for (const entry_ref& ref : known->entities) {
		if (strcasecmp(ref.name, name.c_str()) == 0) {
			*found = ref;
			return B_OK;
		}
	}

	BMessage add(sen::cmd::kClassificationAdd), answer;
	add.AddString(sen::key::kType, type);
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
		spdlog::warn("the SEN server: {}", answer.GetString(sen::key::kDetail, "no association"));
		return B_ERROR;
	}
	return B_OK;
}
