/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

namespace sensei {

/**
 * A value of a query as it goes into an address: every byte that is not a letter, a digit or one of `-._~` as %XX. (BUrl::UrlEncode() of Haiku garbles the letters outside of
 * ASCII, "Traité" finds nothing: see sento docs/haiku-issues.md, 11.) Plain C++.
 */
inline std::string
EncodeQueryValue(const std::string& text)
{
	static const char* const kHex = "0123456789ABCDEF";
	std::string out;
	for (const char character : text) {
		const unsigned char c = static_cast<unsigned char>(character);
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
			out += character;
		} else {
			out += '%';
			out += kHex[c >> 4];
			out += kHex[c & 15];
		}
	}
	return out;
}

}	// namespace sensei
