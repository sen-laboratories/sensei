/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

// The question before a download (PaperDownloadDialog.cpp): every button and the check box, and what is remembered. Haiku only; the window shows for a moment, and the
// settings file of paperboy is changed for a moment (it is put back):
//   g++ -std=c++20 -Wall -Wno-multichar -I/boot/home/config/non-packaged/develop/headers -I. -Icore tests/DownloadDialogTest.cpp PaperDownloadDialog.cpp
//       PaperSettingsForm.cpp core/PaperSettings.cpp -o /tmp/download-dialog-test -lbe -ltranslation && /tmp/download-dialog-test

#include <Application.h>
#include <CheckBox.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Window.h>

#include <stdio.h>
#include <string.h>
#include <string>

#include "PaperDownloadDialog.h"

using namespace paperboy;

static int sChecks = 0;
static int sFailures = 0;

#define CHECK(condition) \
	do { \
		sChecks++; \
		if (!(condition)) { \
			sFailures++; \
			printf("failed (line %d): %s\n", __LINE__, #condition); \
		} \
	} while (false)


struct Question {
	bool			hasPage;
	DownloadAnswer	answer;
	bool			remember;
};


static int32
Ask(void* data)
{
	Question* question = (Question*) data;
	question->answer = AskDownload("A paper with a title that is long enough to be wrapped over more than one line of the dialog", "example.org",
		question->hasPage, NULL, &question->remember);
	return 0;
}


static BWindow*
FindDialog()
{
	for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++) {
		if (strcmp(window->Title(), "Download cited paper") == 0)
			return window;
	}
	return NULL;
}


static BWindow*
Dialog()
{
	for (int tries = 0; tries < 100; tries++) {
		BWindow* window = FindDialog();
		if (window != NULL && !window->IsHidden())
			return window;
		snooze(100000);
	}
	return NULL;
}


/** asks, presses a button (by its message) with the check box set or not, and returns what the caller of the dialog gets */
static Question
Press(uint32 what, bool tick, bool hasPage)
{
	Question question = {hasPage, kDoNothing, false};
	const thread_id thread = spawn_thread(Ask, "ask", B_NORMAL_PRIORITY, &question);
	resume_thread(thread);
	BWindow* window = Dialog();
	CHECK(window != NULL);
	if (window != NULL && window->Lock()) {
		if (BCheckBox* box = dynamic_cast<BCheckBox*>(window->FindView("remember")))
			box->SetValue(tick ? B_CONTROL_ON : B_CONTROL_OFF);
		window->PostMessage(what);
		window->Unlock();
	}
	status_t ignored;
	wait_for_thread(thread, &ignored);
	// (the answer comes before the window is gone: the next question must not meet the old one)
	while (FindDialog() != NULL)
		snooze(50000);
	return question;
}


static std::string
ReadSettings(const BPath& path)
{
	BFile file(path.Path(), B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0)
		return std::string();
	std::string text(size, '\0');
	return file.Read(&text[0], size) == size ? text : std::string();
}


static int32
RunChecks(void*)
{
	Question question = Press('PBdl', false, true);
	CHECK(question.answer == kDownload && !question.remember);
	question = Press('PBdl', true, true);
	CHECK(question.answer == kDownload && question.remember);
	question = Press('PBkl', true, true);
	CHECK(question.answer == kKeepLink && question.remember);
	question = Press('PBkl', false, false);
	CHECK(question.answer == kKeepLink && !question.remember);
	// a cancel is never remembered
	question = Press(B_QUIT_REQUESTED, true, true);
	CHECK(question.answer == kDoNothing && !question.remember);

	CHECK(strcmp(DownloadSetting(kDownload), "always") == 0);
	CHECK(strcmp(DownloadSetting(kKeepLink), "never") == 0);
	CHECK(strcmp(DownloadSetting(kDoNothing), "ask") == 0);

	BPath path;
	find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	path.Append("sen/paperboy.settings");
	const std::string before = ReadSettings(path);
	CHECK(RememberDownload(kDownload) == B_OK && ReadSettings(path).find("download = always\n") != std::string::npos);
	CHECK(RememberDownload(kKeepLink) == B_OK && ReadSettings(path).find("download = never\n") != std::string::npos);
	CHECK(RememberDownload(kDoNothing) == B_OK && ReadSettings(path).find("download = never\n") != std::string::npos);
	{
		BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
		file.Write(before.data(), before.size());
	}
	CHECK(ReadSettings(path) == before);

	printf("%d checks, %d failure(s)\n", sChecks, sFailures);
	be_app->PostMessage(B_QUIT_REQUESTED);
	return 0;
}


class TestApplication : public BApplication {
public:
	TestApplication()
		:
		BApplication("application/x-vnd.sen-labs.test-download-dialog")
	{
	}

	virtual void
	ReadyToRun()
	{
		resume_thread(spawn_thread(RunChecks, "run", B_NORMAL_PRIORITY, NULL));
	}
};


int
main()
{
	TestApplication application;
	application.Run();
	return sFailures == 0 ? 0 : 1;
}
