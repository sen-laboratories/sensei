/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file FileList.h
 * @brief A request for a list of files: they are done one after the other, and with `SEN:quiet` without anything on the screen (header only).
 *
 *     void App::RefsReceived(BMessage* message) {
 *         sensei::ForEachFile(*message, [this](BMessage& one) { BMessage reply; return Enrich(&one, &reply); });
 *
 * The plugin is one process for the whole list, so it can keep to the limits of a service (so many requests in a minute) across the files.
 */

#include <Entry.h>
#include <Message.h>
#include <Messenger.h>

#include <functional>
#include <string.h>

#include <sen/SenContexts.h>
#include <sen/SenMessages.h>
#include <sen/Sensei.h>

#include "Notice.h"

namespace sensei {

/** What a plugin asks for while it enriches (the enrichment of what it made) is done as it was asked itself: for the same contexts, and as quietly. */
inline void
PassOn(BMessage& request)
{
	sen::contexts::AddTargets(request);
	if (QuietFlag())
		request.AddBool(sen::key::kQuiet, true);
}

/**
 * The answer at the end of an enrichment, only for a sender who waits for it (a synchronous request). The server starts an enricher and does not wait: an answer would
 * arrive there as a message that it does not know. Who wants the results names a messenger (sensei::key::kReplyTo) and is told each file, see ForEachFile().
 */
inline void
AnswerIfWaiting(BMessage& request, BMessage& reply)
{
	if (request.IsSourceWaiting())
		request.SendReply(&reply);
}

/**
 * Calls @p work for each file of `refs`, with a copy of the request that has that file alone. A quiet request silences the notifications and takes the best match of a
 * search (`auto`). What is made of the files goes into the contexts that the request names (kContext), else into the current one. If the request names a messenger (sensei::key::kReplyTo), it is told the result of every file as soon as it is there.
 * @return B_OK, or the result of the last file that failed; without a file the result of @p work for the request as it is
 */
inline status_t
ForEachFile(const BMessage& request, const std::function<status_t(BMessage& one)>& work)
{
	const bool quiet = request.GetBool(sen::key::kQuiet, false);
	if (quiet)
		SetQuiet(true);
	BMessenger reportTo;
	request.FindMessenger(sensei::key::kReplyTo, &reportTo);
	std::vector<std::string>& targets = sen::contexts::Targets();
	targets.clear();
	const char* context;
	for (int32 index = 0; request.FindString(sen::key::kContext, index, &context) == B_OK; index++)
		targets.push_back(context);

	entry_ref ref;
	if (request.FindRef("refs", &ref) != B_OK) {
		BMessage one(request);
		return work(one);
	}
	status_t last = B_OK;
	for (int32 index = 0; request.FindRef("refs", index, &ref) == B_OK; index++) {
		BMessage one(request);
		one.RemoveName("refs");
		one.AddRef("refs", &ref);
		if (quiet) {
			one.RemoveName("auto");
			one.AddBool("auto", true);
		}
		const status_t result = work(one);
		if (result != B_OK && result != B_CANCELED)
			last = result;
		if (reportTo.IsValid()) {
			BMessage report(sensei::cmd::kResult);
			report.AddRef("refs", &ref);
			report.AddInt32(sensei::key::kResult, result);
			report.AddString(sen::key::kDetail, strerror(result));
			reportTo.SendMessage(&report, static_cast<BHandler*>(NULL), 1000000);
		}
	}
	return last;
}

}	// namespace sensei
