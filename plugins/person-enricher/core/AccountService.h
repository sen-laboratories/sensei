/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

namespace robin {

/**
 * An account of a person on a service on the net, as the Account entity (FOAF OnlineAccount) has it: the name of the account (foaf:accountName), the home page of the service
 * (foaf:accountServiceHomepage) and the page of the account (foaf:accountProfilePage). Plain C++.
 */
struct AccountInfo {
	std::string name;		///< `alice.bsky.social`, `alice@mastodon.social`, `alice`
	std::string service;	///< `https://bsky.app`, `https://mastodon.social`, `https://github.com`; empty if it cannot be told
	std::string profile;	///< `https://bsky.app/profile/alice.bsky.social`; empty if it cannot be told
	std::string kind;		///< `fediverse` for a handle on a server of the Fediverse, `matrix` for a Matrix ID, else empty (what the form of the handle says; not stored)

	bool Empty() const { return name.empty(); }
};

/**
 * What a handle is an account of. The form says it for a Fediverse handle (`@user@host`: the server is the service) and a domain (Bluesky: `alice.bsky.social`, `sen-labs.org`);
 * a Matrix ID (`@alice:matrix.org`) is an account at Matrix, whatever its server; the address of a profile says it, too; a plain name (`alice`) is a login of the service that @p serviceHint names (`github`, `x`, `bluesky`), else the service is not known.
 * @return an empty AccountInfo for something that is not a handle
 */
AccountInfo DescribeAccount(const std::string& handle, const std::string& serviceHint = std::string());

/** The same for the address of a profile (`https://github.com/alice`, `https://bsky.app/profile/alice.bsky.social`, `https://mastodon.social/@alice`, `https://matrix.to/#/@alice:matrix.org`). */
AccountInfo DescribeAccountUrl(const std::string& address);

/**
 * What people call the service: `Bluesky` for `https://bsky.app`, `GitHub` for `https://github.com`, `X` for `https://x.com`, `Matrix` for `https://matrix.org`, else the host of the IRI (a server of the Fediverse: `mastodon.social`). Empty for an
 * empty IRI. It names the file of an account (`Alice Smith (Bluesky)`).
 */
std::string ServiceLabel(const std::string& serviceIri);

/** Whether two handles are the same account name (case does not count, nor a leading `@`). */
bool SameAccountName(const std::string& a, const std::string& b);

}	// namespace robin
