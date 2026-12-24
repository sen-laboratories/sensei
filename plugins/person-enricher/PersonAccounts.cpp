/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "PersonAccounts.h"
#include "../../common/AttrWriter.h"

#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <String.h>
#include <fs_attr.h>

#include <stdio.h>
#include <string.h>

#include <sen/Sen.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoPeople.h>
#include <sen/SenProvenance.h>

#include "../../common/EntityFile.h"
#include "core/ServiceIcons.h"

namespace robin {

namespace people = sen::onto::people;

namespace {

/** the attribute of a file that holds the relations of the type: `SEN:REL:x-vnd.sen-labs.relation.person.account` */
BString
RelationAttribute(const char* relationType)
{
	BString type(relationType);
	type.RemoveFirst("relation/");
	BString attribute(sen::attr::kRelationPrefix);
	attribute << type;
	return attribute;
}


std::string
ReadString(BNode& node, const char* attribute)
{
	BString value;
	return node.ReadAttrString(attribute, &value) == B_OK ? std::string(value.String()) : std::string();
}


void
WriteIfEmpty(sensei::AttrWriter& file, const char* attribute, const std::string& value)
{
	attr_info info;
	if (value.empty() || file.Node().GetAttrInfo(attribute, &info) == B_OK)
		return;
	file.String(attribute, value);
}


void
WriteOrRemove(sensei::AttrWriter& file, const char* attribute, const std::string& value)
{
	if (value.empty()) {
		file.Node().RemoveAttr(attribute);
		return;
	}
	if (ReadString(file.Node(), attribute) != value)
		file.String(attribute, value);
}


/** whether the file has no icon of its own: none, or one of the services that Robin put there */
bool
HasServiceIconOnly(BNode& node)
{
	attr_info info;
	if (node.GetAttrInfo("BEOS:ICON", &info) != B_OK)
		return true;
	if (info.size <= 0 || info.size > 64 * 1024)
		return false;
	std::vector<char> icon((size_t)info.size);
	if (node.ReadAttr("BEOS:ICON", B_VECTOR_ICON_TYPE, 0, icon.data(), icon.size()) != info.size)
		return false;
	for (const std::string service : { "https://bsky.app", "https://github.com", "https://matrix.org", "https://x.com" }) {
		size_t size = 0;
		const unsigned char* known = ServiceIcon(service, &size);
		if (known != NULL && size == icon.size() && memcmp(known, icon.data(), size) == 0)
			return true;
	}
	AccountInfo fediverse;
	fediverse.kind = "fediverse";
	size_t size = 0;
	const unsigned char* mastodon = AccountIcon(fediverse, &size);
	return mastodon != NULL && size == icon.size() && memcmp(mastodon, icon.data(), size) == 0;
}

}	// namespace


bool
IsAccountFile(const entry_ref& file)
{
	BNode node(&file);
	if (node.InitCheck() != B_OK)
		return false;
	char type[B_MIME_TYPE_LENGTH];
	if (BNodeInfo(&node).GetType(type) == B_OK && strcmp(type, people::mime::kAccount) == 0)
		return true;
	return ReadString(node, sen::attr::kType) == people::mime::kAccount;
}


status_t
WireAccountFile(const entry_ref& file)
{
	BNode node(&file);
	if (node.InitCheck() != B_OK)
		return node.InitCheck();
	const std::string name = ReadString(node, people::attr::kAccountName);
	const std::string service = ReadString(node, people::attr::kAccountService);
	const AccountInfo account = WireAccount(name, service);
	// (no handle yet, or none that can be told: the file stays as the user left it)
	if (account.Empty())
		return B_BAD_VALUE;
	sensei::AttrWriter writer(node);
	WriteOrRemove(writer, people::attr::kAccountName, account.name);
	WriteOrRemove(writer, people::attr::kAccountService, account.service);
	// a page that cannot be made from the handle and the service any more would be the page of the account before the change
	WriteOrRemove(writer, people::attr::kAccountProfile, account.profile);
	// the logo of the service, unless the file has an icon of its own
	if (HasServiceIconOnly(node)) {
		size_t size = 0;
		const unsigned char* icon = AccountIcon(account, &size);
		if (icon != NULL)
			writer.Write("BEOS:ICON", B_VECTOR_ICON_TYPE, icon, size);
		else
			node.RemoveAttr("BEOS:ICON");
	}
	const status_t written = writer.Finish();
	node.Sync();
	return written;
}


std::vector<AccountInfo>
ReadAccounts(const entry_ref& person)
{
	std::vector<AccountInfo> accounts;
	BNode node(&person);
	const BString attribute = RelationAttribute(people::mime::kHoldsAccount);
	attr_info info;
	if (node.InitCheck() != B_OK || node.GetAttrInfo(attribute.String(), &info) != B_OK || info.size <= 0)
		return accounts;
	char* buffer = new char[info.size];
	BMessage relations;
	const bool read = node.ReadAttr(attribute.String(), info.type, 0, buffer, info.size) == info.size && relations.Unflatten(buffer) == B_OK;
	delete[] buffer;
	if (!read)
		return accounts;

	BMessenger server(sen::kServerSignature);
	char* targetId;
	type_code type;
	int32 count;
	for (int32 i = 0; relations.GetInfo(B_MESSAGE_TYPE, i, &targetId, &type, &count) == B_OK; i++) {
		BMessage ask(sen::cmd::kQueryRefForId), reply;
		ask.AddString(sen::attr::kId, targetId);
		entry_ref ref;
		if (!server.IsValid() || server.SendMessage(&ask, &reply, 5000000, 5000000) != B_OK || reply.FindRef("ref", &ref) != B_OK)
			continue;
		BNode accountNode(&ref);
		if (accountNode.InitCheck() != B_OK)
			continue;
		AccountInfo account;
		account.name = ReadString(accountNode, people::attr::kAccountName);
		account.service = ReadString(accountNode, people::attr::kAccountService);
		account.profile = ReadString(accountNode, people::attr::kAccountProfile);
		if (!account.Empty())
			accounts.push_back(account);
	}
	return accounts;
}


status_t
HoldAccount(const entry_ref& person, const AccountInfo& account)
{
	if (account.Empty())
		return B_BAD_VALUE;

	// The file is beside the person, in the folder of the Library that the person is in, and named after the person and the service: `Alice Smith (Bluesky)`. A second account of the
	// person on the same service is `Alice Smith (Bluesky) (alice2.bsky.social)`. (The file of an earlier run is found again by that name and its account name.)
	std::string name = person.name;
	const std::string service = ServiceLabel(account.service);
	if (!service.empty())
		name += " (" + service + ")";

	entry_ref folder;
	BEntry personEntry(&person), parentEntry;
	if (personEntry.InitCheck() != B_OK || personEntry.GetParent(&parentEntry) != B_OK || parentEntry.GetRef(&folder) != B_OK)
		return B_ERROR;

	entry_ref file;
	bool created = false;
	status_t result = sensei::FindOrCreateEntityFile(person, people::mime::kAccount, name.c_str(), account.name.c_str(),
		[&account](BNode& node) {
			return SameAccountName(ReadString(node, people::attr::kAccountName), account.name);
		}, &file, &created, &folder);
	if (result != B_OK)
		return result;

	BNode node(&file);
	if (node.InitCheck() == B_OK) {
		sensei::AttrWriter writer(node);
		WriteIfEmpty(writer, people::attr::kAccountName, account.name);
		WriteIfEmpty(writer, people::attr::kAccountService, account.service);
		WriteIfEmpty(writer, people::attr::kAccountProfile, account.profile);
		// (the file has the icon of its service, unless it has one of its own)
		size_t iconSize = 0;
		const unsigned char* icon = AccountIcon(account, &iconSize);
		attr_info iconInfo;
		if (icon != NULL && node.GetAttrInfo("BEOS:ICON", &iconInfo) != B_OK)
			writer.Write("BEOS:ICON", B_VECTOR_ICON_TYPE, icon, iconSize);
		result = writer.Finish();
		node.Sync();
		if (result != B_OK)
			return result;
	}

	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;
	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, people::mime::kHoldsAccount);
	add.AddRef(sen::key::kSourceRef, &person);
	add.AddRef(sen::key::kTargetRef, &file);
	result = server.SendMessage(&add, &answer, 10000000, 10000000);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		fprintf(stderr, "Robin: the SEN server: %s\n", answer.GetString(sen::key::kDetail, "no relation"));
		return B_ERROR;
	}
	return B_OK;
}

}	// namespace robin
