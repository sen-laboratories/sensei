/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <functional>
#include <string>

#include <SupportDefs.h>

class BBitmap;

namespace paperboy {

/**
 * Asks whether the free copy of a cited paper is downloaded, and waits for the answer. A BAlert has no check box, so this is the dialog with the stripe that SEN has.
 * @param moreInformation opens what there is to read about the paper (its page); the dialog stays open, above the other windows, so that the answer can be given after
 *                        reading. Empty: there is no such button
 * @param logo the picture of the plugin for the stripe (taken over), NULL for none
 * @param remember set if the answer is to be kept for the next time (only for the buttons Download and Cancel: closing the window is no decision)
 * @return true to download
 */
bool		AskDownload(const std::string& title, const std::string& host, const std::function<void()>& moreInformation, BBitmap* logo, bool* remember);

/** keeps the decision as the setting `download` in the settings file: always, or never */
status_t	RememberDownload(bool download);

}	// namespace paperboy
