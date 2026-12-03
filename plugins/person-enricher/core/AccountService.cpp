/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#include "AccountService.h"

#include "Hunt.h"

#include <algorithm>
#include <cctype>

namespace robin {

namespace {

std::string
Lower(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return text;
}


std::string
Trim(const std::string& text)
{
	size_t start = 0, end = text.size();
	while (start < end && std::isspace((unsigned char)text[start]))
		start++;
	while (end > start && std::isspace((unsigned char)text[end - 1]))
		end--;
	return text.substr(start, end - start);
}


/** `@user:server.tld`: one `@` at the start, one `:` after a user without spaces, a server with a dot (and maybe a port) */
bool
IsMatrixId(const std::string& text)
{
	const std::string id = Trim(text);
	if (id.size() < 6 || id[0] != '@')
		return false;
	const size_t colon = id.find(':');
	if (colon == std::string::npos || colon < 2 || colon + 1 >= id.size() || id.find('@', 1) != std::string::npos)
		return false;
	const std::string server = id.substr(colon + 1);
	if (server.find('.') == std::string::npos || server.find_first_of(" \t/#?@") != std::string::npos)
		return false;
	return id.substr(1, colon - 1).find_first_of(" \t/") == std::string::npos;
}

/** `x.com/alice`: a host (with a dot, without `@`) and a path, without a scheme */
bool
LooksLikeAddress(const std::string& text)
{
	const std::string value = Trim(text);
	const size_t slash = value.find('/');
	if (slash == std::string::npos || slash == 0 || slash + 1 >= value.size() || value.find_first_of(" \t") != std::string::npos)
		return false;
	const std::string host = value.substr(0, slash);
	return host.find('.') != std::string::npos && host.find_first_of("@:") == std::string::npos && host.front() != '.' && host.back() != '.';
}


/** the home page of a service from what may be its name (`Bluesky`, as a list of values shows it) or its address without the scheme (`bsky.app`); else the text as it is */
std::string
ServiceIri(const std::string& service)
{
	std::string value = Trim(service);
	const std::string lower = Lower(value);
	if (lower == "bluesky")
		return "https://bsky.app";
	if (lower == "github")
		return "https://github.com";
	if (lower == "x" || lower == "twitter")
		return "https://x.com";
	if (lower == "matrix")
		return "https://matrix.org";
	if (!value.empty() && value.find("://") == std::string::npos && value.find('.') != std::string::npos && value.find_first_of(" \t@") == std::string::npos)
		value = "https://" + value;
	while (value.size() > 8 && value.back() == '/')
		value.pop_back();
	// (the names of the same service: the address that the rest of SEN compares with)
	const std::string host = Lower(value);
	if (host == "https://twitter.com" || host == "https://www.twitter.com" || host == "https://www.x.com" || host == "http://x.com" || host == "http://twitter.com")
		return "https://x.com";
	if (host == "https://www.github.com" || host == "http://github.com")
		return "https://github.com";
	if (host == "https://bsky.social" || host == "http://bsky.app")
		return "https://bsky.app";
	return value;
}

}	// namespace


AccountInfo
WireAccount(const std::string& name, const std::string& service)
{
	const std::string serviceIri = ServiceIri(service);
	const std::string host = Lower(serviceIri);
	// what the handle says by itself (a profile address, a handle of the Fediverse, a Matrix ID, a domain: Bluesky)
	const AccountInfo account = DescribeAccount(name);
	// no service: the handle tells it, if it can
	if (serviceIri.empty())
		return account;
	// a service was chosen (by hand, in the form): it is kept, whatever the handle looks like; the handle is fitted to it where it can be, else name and service stay as they are,
	// without a page (Shoji says that the handle does not look like one of the service)
	if (!account.Empty() && Lower(account.service) == host)
		return account;
	const Handle parsed = Hunter::ParseHandle(name);
	const bool ownService = name.find("://") != std::string::npos || LooksLikeAddress(name) || account.kind == "fediverse" || account.kind == "matrix";
	if (parsed.kind != Handle::kNone && !ownService) {
		if (host == "https://github.com")
			return DescribeAccount(parsed.user, "github");
		if (host == "https://x.com")
			return DescribeAccount(parsed.user, "x");
		if (host == "https://bsky.app")
			return DescribeAccount(parsed.user, "bluesky");
		if (host.compare(0, 8, "https://") == 0 && host.find('/', 8) == std::string::npos && host != "https://matrix.org" && parsed.kind == Handle::kPlain) {
			// a plain name on a server that is not one of the known services: an account of the Fediverse on that server (alice on https://mastodon.social)
			return DescribeAccount("@" + parsed.user + "@" + serviceIri.substr(8));
		}
	}
	AccountInfo kept;
	kept.name = Trim(name);
	kept.service = serviceIri;
	return kept;
}


AccountInfo
DescribeAccountUrl(const std::string& address)
{
	std::string rest = Trim(address);
	const size_t scheme = rest.find("://");
	if (scheme == std::string::npos || (Lower(rest.substr(0, scheme)) != "http" && Lower(rest.substr(0, scheme)) != "https"))
		return AccountInfo();
	rest.erase(0, scheme + 3);
	const size_t slash = rest.find('/');
	const std::string host = Lower(rest.substr(0, slash));
	std::string path = slash == std::string::npos ? std::string() : rest.substr(slash + 1);
	if (host == "matrix.to") {
		// (`matrix.to/#/@alice:matrix.org`)
		if (path.compare(0, 2, "#/") == 0)
			path.erase(0, 2);
		return IsMatrixId(path) ? DescribeAccount(path) : AccountInfo();
	}
	const size_t cut = path.find_first_of("?#");
	if (cut != std::string::npos)
		path.erase(cut);
	while (!path.empty() && path.back() == '/')
		path.pop_back();
	const size_t next = path.find('/');
	const std::string first = path.substr(0, next);
	const std::string second = next == std::string::npos ? std::string() : path.substr(next + 1);
	if (host == "github.com" || host == "www.github.com")
		return first.empty() ? AccountInfo() : DescribeAccount(first, "github");
	if (host == "x.com" || host == "twitter.com" || host == "www.twitter.com" || host == "mobile.twitter.com" || host == "www.x.com")
		return first.empty() ? AccountInfo() : DescribeAccount(first, "x");
	if (host == "bsky.app")
		return (first == "profile" && !second.empty()) ? DescribeAccount(second, "bluesky") : AccountInfo();
	// (a server of the Fediverse names a profile `/@alice`)
	if (first.size() > 1 && first[0] == '@' && first.find('@', 1) == std::string::npos && host.find('.') != std::string::npos)
		return DescribeAccount(first + "@" + host);
	return AccountInfo();
}


AccountInfo
DescribeAccount(const std::string& handle, const std::string& serviceHint)
{
	AccountInfo account;
	// the address of a profile (https://github.com/alice, https://bsky.app/profile/alice.bsky.social, https://mastodon.social/@alice, https://matrix.to/#/@alice:matrix.org)
	if (handle.find("://") != std::string::npos)
		return DescribeAccountUrl(handle);
	// and without its scheme, as people write it (x.com/alice, github.com/alice, mastodon.social/@alice)
	if (LooksLikeAddress(handle))
		return DescribeAccountUrl("https://" + Trim(handle));
	// a Matrix ID: `@alice:matrix.org` (the server after the colon; the people of Matrix do not write it without the `@`)
	if (IsMatrixId(handle)) {
		account.name = Trim(handle);
		account.service = "https://matrix.org";
		account.profile = "https://matrix.to/#/" + account.name;
		account.kind = "matrix";
		return account;
	}
	const Handle parsed = Hunter::ParseHandle(handle);
	// (a domain is a handle of Bluesky, unless the service was chosen: on GitHub or X the same text is the login, which the user knows better than the form)
	Handle::Kind kind = parsed.kind;
	if (kind == Handle::kDomain && (serviceHint == "github" || serviceHint == "x"))
		kind = Handle::kPlain;
	switch (kind) {
		case Handle::kFediverse:
			account.name = parsed.user + "@" + parsed.host;
			account.service = "https://" + parsed.host;
			account.profile = account.service + "/@" + parsed.user;
			account.kind = "fediverse";
			break;
		case Handle::kDomain:
			account.name = parsed.text;
			account.service = "https://bsky.app";
			account.profile = account.service + "/profile/" + parsed.text;
			break;
		case Handle::kPlain:
			account.name = parsed.text;
			if (serviceHint == "github") {
				account.service = "https://github.com";
				account.profile = account.service + "/" + parsed.text;
			} else if (serviceHint == "x") {
				account.service = "https://x.com";
				account.profile = account.service + "/" + parsed.text;
			} else if (serviceHint == "bluesky") {
				account.service = "https://bsky.app";
				account.profile = account.service + "/profile/" + parsed.text;
			}
			break;
		default:
			break;
	}
	return account;
}


std::string
ServiceLabel(const std::string& serviceIri)
{
	std::string host = serviceIri;
	const size_t scheme = host.find("://");
	if (scheme != std::string::npos)
		host.erase(0, scheme + 3);
	const size_t slash = host.find('/');
	if (slash != std::string::npos)
		host.erase(slash);
	host = Lower(host);
	if (host == "bsky.app")
		return "Bluesky";
	if (host == "github.com")
		return "GitHub";
	if (host == "x.com" || host == "twitter.com")
		return "X";
	if (host == "matrix.org")
		return "Matrix";
	return host;
}


bool
SameAccountName(const std::string& a, const std::string& b)
{
	if (IsMatrixId(a) || IsMatrixId(b))
		return IsMatrixId(a) && IsMatrixId(b) && Lower(Trim(a)) == Lower(Trim(b));
	const Handle first = Hunter::ParseHandle(a), second = Hunter::ParseHandle(b);
	if (first.kind == Handle::kNone || second.kind == Handle::kNone)
		return false;
	auto key = [](const Handle& handle) {
		return handle.kind == Handle::kFediverse ? Lower(handle.user) + "@" + handle.host : Lower(handle.user);
	};
	return key(first) == key(second);
}

}	// namespace robin
