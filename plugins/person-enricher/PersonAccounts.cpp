/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "PersonAccounts.h"

#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <fs_attr.h>

#include <stdio.h>

#include <sen/Sen.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoPeople.h>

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
WriteIfEmpty(BNode& node, const char* attribute, const std::string& value)
{
	attr_info info;
	if (value.empty() || node.GetAttrInfo(attribute, &info) == B_OK)
		return;
	node.WriteAttr(attribute, B_STRING_TYPE, 0, value.c_str(), value.size() + 1);
}

}	// namespace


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
		WriteIfEmpty(node, people::attr::kAccountName, account.name);
		WriteIfEmpty(node, people::attr::kAccountService, account.service);
		WriteIfEmpty(node, people::attr::kAccountProfile, account.profile);
		// (the file has the icon of its service, unless it has one of its own)
		size_t iconSize = 0;
		const unsigned char* icon = AccountIcon(account, &iconSize);
		attr_info iconInfo;
		if (icon != NULL && node.GetAttrInfo("BEOS:ICON", &iconInfo) != B_OK)
			node.WriteAttr("BEOS:ICON", B_VECTOR_ICON_TYPE, 0, icon, iconSize);
		node.Sync();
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
