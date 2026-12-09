/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperDownloadDialog.h"

#include <vector>

#include <CheckBox.h>
#include <Message.h>
#include <UTF8.h>

#include <sen/SenStripeDialog.h>

#include "PaperSettingsForm.h"

namespace paperboy {

namespace {

enum {
	kMessageDownload = 'PBdl',
	kMessageCancel = 'PBcn',
	kMessageMore = 'PBmo'
};


class DownloadDialog : public sen::StripeDialog {
public:
	/** @param done released once, after @p download and @p remember are written */
	DownloadDialog(const std::string& question, const std::string& note, const std::function<void()>& moreInformation, BBitmap* logo, bool* download,
			bool* remember, sem_id done)
		:
		sen::StripeDialog("Download cited paper", logo),
		fMoreInformation(moreInformation),
		fDownload(download),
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
		fRemember->SetToolTip("Download: cited papers are downloaded from now on.\nCancel: they are never downloaded, only the link is kept.\n"
			"Can be changed in the SEN Settings, under SEN Paperboy.");

		BButton* cancel = new BButton("cancel", "Cancel", new BMessage(kMessageCancel));
		BButton* confirm = new BButton("download", "Download", new BMessage(kMessageDownload));
		confirm->MakeDefault(true);

		BGroupLayout* buttons = NULL;
		ContentLayout()->AddView(text);
		BLayoutBuilder::Group<>(ContentLayout())
			.Add(fRemember)
			.AddGroup(B_HORIZONTAL)
				.GetLayout(&buttons)
				.AddGlue()
				.Add(cancel)
				.Add(confirm)
			.End();
		if (fMoreInformation)
			buttons->AddView(buttons->CountItems() - 1, new BButton("more", "More information" B_UTF8_ELLIPSIS, new BMessage(kMessageMore)));
	}

	virtual void
	MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMessageDownload:
			case kMessageCancel:
				_Finish(message->what == kMessageDownload, true);
				PostMessage(B_QUIT_REQUESTED);
				break;
			case kMessageMore:
				// the plugin has no entry in the Deskbar: behind the browser the question could not be got back, so from now on it stays above
				SetFeel(B_FLOATING_ALL_WINDOW_FEEL);
				fMoreInformation();
				break;
			default:
				sen::StripeDialog::MessageReceived(message);
		}
	}

	virtual bool
	QuitRequested()
	{
		_Finish(false, false);	// (no effect after an answer)
		return true;
	}

private:
	/** @param decided a button said it, not the closing of the window */
	void
	_Finish(bool download, bool decided)
	{
		if (fFinished)
			return;
		fFinished = true;
		*fDownload = download;
		*fRememberAnswer = decided && fRemember->Value() == B_CONTROL_ON;
		release_sem(fDone);
	}

	BCheckBox*		fRemember;
	std::function<void()>	fMoreInformation;
	bool*			fDownload;
	bool*			fRememberAnswer;
	sem_id			fDone;
	bool			fFinished;
};

}	// namespace


bool
AskDownload(const std::string& title, const std::string& host, const std::function<void()>& moreInformation, BBitmap* logo, bool* remember)
{
	*remember = false;
	bool download = false;
	const sem_id done = create_sem(0, "paperboy download");
	if (done < B_OK) {
		delete logo;
		return download;
	}
	DownloadDialog* dialog = new DownloadDialog("Download '" + title + "' from " + host + "?",
		"The copy is saved in Publications of the Library. The links are kept with the Reference either way.", moreInformation, logo, &download,
		remember, done);
	dialog->ShowCentered();
	while (acquire_sem(done) == B_INTERRUPTED) {
	}
	delete_sem(done);
	return download;
}


status_t
RememberDownload(bool download)
{
	BMessage change;
	change.AddString("download", download ? "always" : "never");
	std::vector<std::string> refused;
	return SettingsProvider().Apply(change, &refused);
}

}	// namespace paperboy
