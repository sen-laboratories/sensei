/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file Myself.h
 * @brief The e-mail address of the user, for a plugin that has to say it (a service that asks for one).
 *
 * The user says who they are once, in the field *Myself* of the node *Plugins* of the settings of SEN: `Name <address>`, an address, or the name of a person, whose contact then says
 * the address.
 *
 *     const std::string address = sensei::EmailOf(sen::plugins::LoadSharedSettings().myself.String());		// "" if it is not known
 */

#include <string>

#include <Entry.h>
#include <Node.h>
#include <Query.h>
#include <String.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <sen/SenOntoPeople.h>
#include <sen/SenTrash.h>

#include "SettingsText.h"

namespace sensei {

namespace myself {

/** the address in the attribute @p address of the first file that has @p name in the attribute @p nameAttribute (and is of @p type, if one is given) */
inline std::string
AddressOfContact(const char* nameAttribute, const std::string& name, const char* type, const char* address)
{
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (!volume.KnowsQuery())
			continue;
		BQuery query;
		query.SetVolume(&volume);
		query.PushAttr(nameAttribute);
		query.PushString(name.c_str());
		query.PushOp(B_EQ);
		if (type != NULL) {
			query.PushAttr("BEOS:TYPE");
			query.PushString(type);
			query.PushOp(B_EQ);
			query.PushOp(B_AND);
		}
		if (query.Fetch() != B_OK)
			continue;
		entry_ref ref;
		while (query.GetNextRef(&ref) == B_OK) {
			BNode node(&ref);
			BString value;
			if (sen::trash::IsInTrash(ref) || node.ReadAttrString(address, &value) != B_OK)
				continue;
			value.Trim();
			if (value.StartsWith("mailto:"))
				value.Remove(0, 7);
			if (value.FindFirst('@') > 0)
				return value.String();
		}
	}
	return "";
}

}	// namespace myself

/** The e-mail address in a value of *Myself*, "" if it is not known. */
inline std::string
EmailOf(const std::string& myselfValue)
{
	const std::string value = settingstext::Trim(myselfValue);
	const size_t open = value.find('<');
	const size_t close = value.find('>');
	if (open != std::string::npos && close != std::string::npos && close > open)
		return settingstext::Trim(value.substr(open + 1, close - open - 1));
	if (value.find('@') != std::string::npos && value.find(' ') == std::string::npos)
		return value;
	if (value.empty())
		return "";
	// a name: the person (the entity of SEN), else the contact of Haiku
	std::string address = myself::AddressOfContact("name", value, sen::onto::people::mime::kPerson, sen::onto::people::attr::kMbox);
	if (address.empty())
		address = myself::AddressOfContact("META:name", value, NULL, "META:email");
	return address;
}

}	// namespace sensei
