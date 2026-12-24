/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PersonWriter.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <String.h>
#include <TypeConstants.h>
#include <fs_attr.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <cstring>

#include <sen/Sen.h>
#include <sen/SenList.h>
#include <sen/SenOntoPeople.h>
#include <sen/SenProvenance.h>

#include "../../common/ImageScale.h"
#include "../../common/ThumbnailUtil.h"
#include "ListSeparator.h"
#include "../../common/AttrWriter.h"
#include "PersonAccounts.h"
#include "StatusStore.h"

namespace robin {

namespace {

bool
HasAttr(BNode& node, const char* attribute)
{
	attr_info info;
	return node.GetAttrInfo(attribute, &info) == B_OK && info.size > 0;
}

void
PutString(sensei::AttrWriter& file, const char* attribute, const std::string& value, bool overwrite)
{
	if (value.empty() || (!overwrite && HasAttr(file.Node(), attribute)))
		return;
	file.String(attribute, value);
}

void
PutList(sensei::AttrWriter& file, const char* attribute, const std::vector<std::string>& values, bool overwrite)
{
	if (values.empty())
		return;
	const char separator = ListSeparatorOf(sen::onto::people::mime::kPerson, attribute);
	std::vector<std::string> current;
	BString existing;
	if (file.Node().ReadAttrString(attribute, &existing) == B_OK && !existing.IsEmpty())
		current = SplitValues(existing.String(), separator);

	for (const auto& val : values) {
		if (std::find(current.begin(), current.end(), val) == current.end())
			current.push_back(val);
	}
	std::string joined = sen::list::Join(current, separator);
	file.String(attribute, joined);
}

/** whether the file is a person of the People application of Haiku (the stock type): the one whose attribute META:name the People window and its columns show */
bool
IsStockPerson(BNode& node)
{
	char mime[B_MIME_TYPE_LENGTH];
	return BNodeInfo(&node).GetType(mime) == B_OK && strcmp(mime, sen::onto::people::mime::kPeoplePerson) == 0;
}

/**
 * The attribute of the People application beside the one of SEN (`META:name` for `foaf:name`): put where it is empty, so that the columns of People show what the enrichment found. What the file has
 * there is never replaced, except the spelling of a name that the user just agreed to correct (it was the old one: the same name in two places).
 */
void
MirrorBe(sensei::AttrWriter& file, const char* attribute, const std::string& value, const std::string& previous)
{
	if (value.empty())
		return;
	BString current;
	const bool has = file.Node().ReadAttrString(attribute, &current) == B_OK && !current.IsEmpty();
	if (!has || (!previous.empty() && current == previous.c_str()))
		PutString(file, attribute, value, true);
}

} // namespace


status_t
ReadPerson(const entry_ref& file, PersonProfile* profile)
{
	if (profile == nullptr)
		return B_BAD_VALUE;

	BNode node(&file);
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;

	BString str;
	// Name: foaf:name or META:name
	if (node.ReadAttrString(sen::onto::people::attr::kName, &str) == B_OK && !str.IsEmpty())
		profile->name = str.String();
	else if (node.ReadAttrString(sen::onto::people::attr::kBeName, &str) == B_OK && !str.IsEmpty())
		profile->name = str.String();
	else
		profile->name = file.name;

	// Given / Family / Nick
	if (node.ReadAttrString(sen::onto::people::attr::kGivenName, &str) == B_OK)
		profile->givenName = str.String();
	if (node.ReadAttrString(sen::onto::people::attr::kFamilyName, &str) == B_OK)
		profile->familyName = str.String();
	// (the handle is the name of an account that the person holds; the Nickname, META:nickname, is a short name of the person and not searched for)
	const std::vector<AccountInfo> accounts = ReadAccounts(file);
	if (!accounts.empty())
		profile->nick = accounts.front().name;

	// Email: foaf:mbox or META:email
	if (node.ReadAttrString(sen::onto::people::attr::kMbox, &str) == B_OK && !str.IsEmpty())
		profile->mbox = str.String();
	else if (node.ReadAttrString(sen::onto::people::attr::kBeEmail, &str) == B_OK && !str.IsEmpty())
		profile->mbox = str.String();

	// Homepage / URL
	if (node.ReadAttrString(sen::onto::people::attr::kHomepage, &str) == B_OK && !str.IsEmpty())
		profile->homepage = str.String();
	else if (node.ReadAttrString(sen::onto::people::attr::kBeUrl, &str) == B_OK && !str.IsEmpty())
		profile->homepage = str.String();

	// Job Title / Company
	if (node.ReadAttrString(sen::onto::people::attr::kJobTitle, &str) == B_OK && !str.IsEmpty())
		profile->jobTitle = str.String();
	if (node.ReadAttrString(sen::onto::people::attr::kWorksFor, &str) == B_OK && !str.IsEmpty())
		profile->company = str.String();
	else if (node.ReadAttrString(sen::onto::people::attr::kBeCompany, &str) == B_OK && !str.IsEmpty())
		profile->company = str.String();
	if (node.ReadAttrString(sen::onto::people::attr::kLocation, &str) == B_OK && !str.IsEmpty())
		profile->location = str.String();
	if (node.ReadAttrString(sen::onto::people::attr::kOrcid, &str) == B_OK && !str.IsEmpty())
		profile->orcid = str.String();

	// Bio
	if (node.ReadAttrString(sen::onto::people::attr::kDescription, &str) == B_OK)
		profile->bio = str.String();

	// Same As list
	if (node.ReadAttrString(sen::onto::people::attr::kSameAs, &str) == B_OK && !str.IsEmpty()) {
		char sep = ListSeparatorOf(sen::onto::people::mime::kPerson, sen::onto::people::attr::kSameAs);
		profile->sameAs = SplitValues(str.String(), sep);
	}

	// Feed (foaf:weblog; an early version of Robin wrote it as schema:feed)
	if (node.ReadAttrString(sen::onto::people::attr::kFeed, &str) == B_OK && !str.IsEmpty())
		profile->feedUrl = str.String();
	else if (node.ReadAttrString("schema:feed", &str) == B_OK && !str.IsEmpty())
		profile->feedUrl = str.String();

	// Status
	if (node.ReadAttrString(sen::onto::people::attr::kStatus, &str) == B_OK)
		profile->latestStatus = str.String();

	return B_OK;
}


status_t
WriteStatusAttributes(const entry_ref& file, const PersonProfile& profile)
{
	BNode node(&file);
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;
	namespace attr = sen::onto::people::attr;
	sensei::AttrWriter writer(node);

	// the latest status, and when it was posted (not when it was found: a status that was written a year ago says so)
	if (!profile.latestStatus.empty()) {
		PutString(writer, attr::kStatus, profile.latestStatus, true);
		if (profile.statusEpoch > 0) {
			const time_t posted = (time_t)profile.statusEpoch;
			writer.Time(attr::kStatusDate, posted);
		} else {
			node.RemoveAttr(attr::kStatusDate);
		}
	}
	PutString(writer, attr::kFeed, profile.feedUrl, false);
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish();
}


status_t
WritePerson(const entry_ref& file, const PersonProfile& profile, bool overwrite, const Settings& settings)
{
	BNode node(&file);
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;

	namespace attr = sen::onto::people::attr;
	sensei::AttrWriter writer(node);

	// (a name that the user agreed to correct replaces the stored one, with its parts)
	PutString(writer, attr::kName, profile.name, overwrite || profile.replaceName);
	PutString(writer, attr::kGivenName, profile.givenName, overwrite || profile.replaceName);
	PutString(writer, attr::kFamilyName, profile.familyName, overwrite || profile.replaceName);
	// the account that was found (or typed) is an Account of the person: a file of its own (name, service, page) that the person holds
	if (!profile.nick.empty()) {
		const AccountInfo account = DescribeAccount(profile.nick, profile.nickService);
		bool held = false;
		for (const AccountInfo& known : ReadAccounts(file))
			held = held || SameAccountName(known.name, account.name);
		if (!account.Empty() && !held) {
			// (a file of its own: what fails there is told and does not fail the person)
			const status_t holding = HoldAccount(file, account);
			if (holding != B_OK)
				fprintf(stderr, "%s: could not add the account %s: %s\n", file.name, account.name.c_str(), strerror(holding));
		}
	}
	// the files of the stock People application have their own attributes for them, which its window shows: filled beside ours (as the setting says: the contacts of People, or all people files)
	if (settings.bePeople == "all" || (settings.bePeople == "legacy" && IsStockPerson(node))) {
		MirrorBe(writer, attr::kBeName, profile.name, profile.replaceName ? profile.previousName : std::string());
	}
	PutString(writer, attr::kMbox, profile.mbox, overwrite);
	PutString(writer, attr::kHomepage, profile.homepage, overwrite);
	PutString(writer, attr::kJobTitle, profile.jobTitle, overwrite);
	PutString(writer, attr::kWorksFor, profile.company, overwrite);
	PutString(writer, attr::kLocation, profile.location, overwrite);
	PutString(writer, attr::kOrcid, profile.orcid, overwrite);
	PutString(writer, attr::kDescription, profile.bio, overwrite);

	if (!profile.sameAs.empty())
		PutList(writer, attr::kSameAs, profile.sameAs, overwrite);

	if (!profile.feedUrl.empty())
		PutString(writer, attr::kFeed, profile.feedUrl, overwrite);

	writer.Keep("the status", WriteStatusAttributes(file, profile));

	// The photo, as the thumbnail (if the settings want it): made smaller if it is larger than the size that the settings give
	if (profile.HasAvatar() && settings.photo) {
		attr_info info;
		if (overwrite || node.GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) != B_OK || info.size <= 0) {
			std::string image;
			if (ScaleImage(profile.avatarData, settings.photoSize, &image) != B_OK)
				image = profile.avatarData;		// (what no translator reads is kept as it is: the thumbnail may still be shown)
			if (WriteThumbnail(&file, image) == B_OK) {
				PutString(writer, attr::kImage, profile.avatarUrl, true);
				PutString(writer, attr::kPhotoCredit, profile.avatarCredit, true);
				if (!profile.avatarLicense.empty())
					PutString(writer, attr::kPhotoLicense, profile.avatarLicense, true);
			}
		}
	}

	// Semantic type: ensure it is entity/x-vnd.sen-labs.entity.person
	if (!HasAttr(node, sen::attr::kType)) {
		std::string type = sen::onto::people::mime::kPerson;
		writer.String(sen::attr::kType, type);
	}

	// The posts themselves are Markdown files in the cache (see StatusStore.h), which the relation *status* shows
	if (!profile.recentPosts.empty()) {
		// (files of their own in the cache: what fails there does not fail the person)
		const status_t posts = WriteStatusPosts(file, profile);
		if (posts != B_OK)
			fprintf(stderr, "%s: could not write the status posts: %s\n", file.name, strerror(posts));
	}

	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish(profile.origin.c_str());
}


} // namespace robin
