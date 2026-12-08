/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

#include <SupportDefs.h>

class BBitmap;

namespace paperboy {

/** What is done with the free copy of a cited paper. */
enum DownloadAnswer {
	kDoNothing,		///< cancelled
	kKeepLink,		///< no download: its page is opened, if it has one
	kDownload
};

/**
 * Asks whether the copy is downloaded, and waits for the answer. A BAlert has no check box, so this is the dialog with the stripe that SEN has.
 * @param hasPage the paper has a page to open instead; the button says so
 * @param logo the picture of the plugin for the stripe (taken over), NULL for none
 * @param remember set if the answer is to be kept for the next time (never for a cancel)
 */
DownloadAnswer	AskDownload(const std::string& title, const std::string& host, bool hasPage, BBitmap* logo, bool* remember);

/** the value of the setting `download` that an answer stands for: always, never, or ask for a cancel */
const char*		DownloadSetting(DownloadAnswer answer);

/** keeps the answer as the setting `download` in the settings file; a cancel changes nothing */
status_t		RememberDownload(DownloadAnswer answer);

}	// namespace paperboy
