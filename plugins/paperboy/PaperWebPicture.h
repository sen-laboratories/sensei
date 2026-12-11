/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

#include <SupportDefs.h>

namespace paperboy {

/**
 * The first screen of a web page as a PNG, upright like the title page of a paper: what the bookmark of a web publication shows as its thumbnail. The page is fetched with its style
 * sheets and pictures and drawn by PlutoBook, which runs no JavaScript.
 *
 * @param address an http or https address
 * @param maxSide the height of the picture in pixels (the width is four fifths of it)
 * @return B_OK, B_BAD_VALUE if it is no web address, B_ERROR if the page cannot be loaded or drawn, B_ENTRY_NOT_FOUND if the picture would be empty (a page that only a script fills)
 */
status_t RenderWebPage(const std::string& address, int maxSide, std::string* png);

}	// namespace paperboy
