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
 * a Matrix ID (`@alice:matrix.org`) is an account at Matrix, whatever its server; the address of a profile says it, too; a plain name (`alice`) is a login of the service that @p serviceHint names (`github`, `x`, `bluesky`), else the service is not known; with the hint `github` or `x` a domain is a login, too.
 * @return an empty AccountInfo for something that is not a handle
 */
AccountInfo DescribeAccount(const std::string& handle, const std::string& serviceHint = std::string());

/**
 * What an Account file says once its handle or its service was changed by hand (the form of Shoji): the account of the handle @p name on the service @p service, with the page of the
 * profile made from both. The service may be its home page (`https://bsky.app`), its name as the list of values shows it (`Bluesky`) or the address of a server of the Fediverse
 * (`https://mastodon.social`, then `alice` is `alice@mastodon.social`). The service, once given, is kept (the user chose it): a handle whose form names another service
 * (`@alice@mastodon.social`, `@alice:matrix.org`, `x.com/alice`) or an unknown service keeps the name and the service, without a page. Without a service the handle tells it
 * (DescribeAccount()). Empty only without a service, for a name that is no handle.
 */
AccountInfo WireAccount(const std::string& name, const std::string& service);

/** The same for the address of a profile (`https://github.com/alice`, `https://bsky.app/profile/alice.bsky.social`, `https://mastodon.social/@alice`, `https://matrix.to/#/@alice:matrix.org`); DescribeAccount() takes it without the scheme, too (`x.com/alice`). */
AccountInfo DescribeAccountUrl(const std::string& address);

/**
 * What people call the service: `Bluesky` for `https://bsky.app`, `GitHub` for `https://github.com`, `X` for `https://x.com`, `Matrix` for `https://matrix.org`, else the host of the IRI (a server of the Fediverse: `mastodon.social`). Empty for an
 * empty IRI. It names the file of an account (`Alice Smith (Bluesky)`).
 */
std::string ServiceLabel(const std::string& serviceIri);

/** Whether two handles are the same account name (case does not count, nor a leading `@`). */
bool SameAccountName(const std::string& a, const std::string& b);

}	// namespace robin
