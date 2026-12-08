/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperDownloadDialog.h"

#include <vector>

#include <CheckBox.h>
#include <Message.h>

#include <sen/SenStripeDialog.h>

#include "PaperSettingsForm.h"

namespace paperboy {

namespace {

enum {
	kMessageDownload = 'PBdl',
	kMessageKeepLink = 'PBkl'
};


class DownloadDialog : public sen::StripeDialog {
public:
	/** @param done released once, after @p answer and @p remember are written */
	DownloadDialog(const std::string& question, const std::string& note, bool hasPage, BBitmap* logo, DownloadAnswer* answer, bool* remember, sem_id done)
		:
		sen::StripeDialog("Download cited paper", logo),
		fAnswer(answer),
		fRememberAnswer(remember),
		fDone(done),
		fFinished(false)
	{
		// Alt+Q would quit the application that waits for the answer: here it closes the window, which is a cancel
		RemoveShortcut('Q', B_COMMAND_KEY);
		AddShortcut('Q', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));

		// the question, wrapped to the width of the dialog (a title can be long), and below it what happens
		const float width = be_plain_font->StringWidth("M") * 34;
		BTextView* text = new BTextView(BRect(0, 0, width, 100), "text", BRect(0, 0, width, 100), B_FOLLOW_NONE, B_WILL_DRAW);
		text->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		text->SetWordWrap(true);
		text->MakeEditable(false);
		text->MakeSelectable(false);
		text->SetStylable(true);
		text->SetText((question + "\n\n" + note).c_str());
		BFont bold(be_bold_font);
		text->SetFontAndColor(0, (int32) question.size(), &bold, B_FONT_ALL);
		const float height = text->TextHeight(0, text->CountLines() - 1);
		text->SetExplicitMinSize(BSize(width, height));
		text->SetExplicitMaxSize(BSize(width, height));

		fRemember = new BCheckBox("remember", "Remember decision", NULL);
		fRemember->SetToolTip("Can be changed in the SEN Settings, under SEN Paperboy.");

		BButton* cancel = new BButton("cancel", "Cancel", new BMessage(B_QUIT_REQUESTED));
		BButton* keep = new BButton("keep", hasPage ? "Open page" : "Keep link", new BMessage(kMessageKeepLink));
		BButton* download = new BButton("download", "Download", new BMessage(kMessageDownload));
		download->MakeDefault(true);

		ContentLayout()->AddView(text);
		BLayoutBuilder::Group<>(ContentLayout())
			.Add(fRemember)
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancel)
				.Add(keep)
				.Add(download)
			.End();
	}

	virtual void
	MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMessageDownload:
			case kMessageKeepLink:
				_Finish(message->what == kMessageDownload ? kDownload : kKeepLink);
				PostMessage(B_QUIT_REQUESTED);
				break;
			default:
				sen::StripeDialog::MessageReceived(message);
		}
	}

	virtual bool
	QuitRequested()
	{
		_Finish(kDoNothing);	// (no effect after an answer)
		return true;
	}

private:
	void
	_Finish(DownloadAnswer answer)
	{
		if (fFinished)
			return;
		fFinished = true;
		*fAnswer = answer;
		*fRememberAnswer = answer != kDoNothing && fRemember->Value() == B_CONTROL_ON;
		release_sem(fDone);
	}

	BCheckBox*		fRemember;
	DownloadAnswer*	fAnswer;
	bool*			fRememberAnswer;
	sem_id			fDone;
	bool			fFinished;
};

}	// namespace


DownloadAnswer
AskDownload(const std::string& title, const std::string& host, bool hasPage, BBitmap* logo, bool* remember)
{
	*remember = false;
	DownloadAnswer answer = kDoNothing;
	const sem_id done = create_sem(0, "paperboy download");
	if (done < B_OK) {
		delete logo;
		return answer;
	}
	DownloadDialog* dialog = new DownloadDialog("Download '" + title + "' from " + host + "?",
		"The copy is saved in Publications of the Library. The links are kept with the Reference either way.", hasPage, logo, &answer, remember, done);
	dialog->ShowCentered();
	while (acquire_sem(done) == B_INTERRUPTED) {
	}
	delete_sem(done);
	return answer;
}


const char*
DownloadSetting(DownloadAnswer answer)
{
	if (answer == kDownload)
		return "always";
	return answer == kKeepLink ? "never" : "ask";
}


status_t
RememberDownload(DownloadAnswer answer)
{
	if (answer == kDoNothing)
		return B_OK;
	BMessage change;
	change.AddString("download", DownloadSetting(answer));
	std::vector<std::string> refused;
	return SettingsProvider().Apply(change, &refused);
}

}	// namespace paperboy
