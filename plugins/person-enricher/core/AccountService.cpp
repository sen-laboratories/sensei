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

}	// namespace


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
	// a Matrix ID: `@alice:matrix.org` (the server after the colon; the people of Matrix do not write it without the `@`)
	if (IsMatrixId(handle)) {
		account.name = Trim(handle);
		account.service = "https://matrix.org";
		account.profile = "https://matrix.to/#/" + account.name;
		account.kind = "matrix";
		return account;
	}
	const Handle parsed = Hunter::ParseHandle(handle);
	switch (parsed.kind) {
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
