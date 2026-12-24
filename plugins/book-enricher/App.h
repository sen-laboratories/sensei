/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2025-2026 SEN Labs e.U.
 */
#pragma once

#include <Application.h>
#include <Entry.h>
#include <String.h>
#include <StringList.h>
#include <sen/SenOntoBooks.h>

#include <string>

#include "../../common/BaseEnricher.h"
#include "BertSettings.h"

#define BOOK_MIME_TYPE          sen::onto::books::mime::kBook

#define API_BASE_URL            "https://openlibrary.org/"
#define API_AUTHORS_URL         API_BASE_URL "authors/$id.json"
#define API_AUTHOR_IMG_URL      "https://covers.openlibrary.org/a/id/$photoId-$size.jpg"
#define API_COVER_URL           "https://covers.openlibrary.org/b/id/$coverId-$size.jpg"

#define OPENLIBRARY_API_AUTHOR_KEY  "OPENLIB:author_keys"
#define OPENLIBRARY_API_COVER_KEY   "OPENLIB:cover_key"

class App : public BApplication
{
public:
	virtual void	AboutRequested();
                        App();
	virtual			    ~App();
	virtual void        RefsReceived(BMessage* message);
    virtual void        ArgvReceived(int32 argc, char ** argv);

    /** the exit code of the program: 0, or 1 if something went wrong (a cancelled choice is no error) */
    int32               ExitCode() const { return fExitCode; }

    /**
     * call lookup service with params in message. If it finds more than one book, the user chooses (see ChooseBook()).
     * @return B_OK, B_CANCELED if the user did not choose, B_ENTRY_NOT_FOUND if there is no such book, or the error of the lookup
     */
    status_t            FetchBookMetadata(const entry_ref* ref, BMessage *resultMsg);

private:
    status_t            Enrich(BMessage* message, BMessage* reply);

    // query handling
    status_t            ChooseBook(const BMessage& books, const BString& wanted, int32* chosen);
    status_t            FetchCover(const char* coverId, std::string* coverImage);
    // puts the books of OpenAlex to those of OpenLibrary: what both know becomes one answer
    void                AddOpenAlexBooks(const std::string& title, const std::string& author, BMessage* books);

    void                ShowError(const char* message);
    void                PrintUsage(const char* errorMsg = NULL);

    bool                fDebugMode;
    bool                fOverwrite;
    bool                fAuto;          // take the best book without asking
    BString             fWanted;        // the title that the last lookup asked for (for the message when nothing is found)
    BString             fSource;        // where the book that was taken comes from (OpenLibrary, OpenAlex or both)
    std::string         fOrigin;        // the record at the service that the book was taken from
    BStringList         fAuthorKeys;    // the authors of the book that was found (OpenLibrary keys, and the names in the same order)
    BStringList         fAuthorNames;
    std::vector<std::string> fSubjects;     // the subjects of the book that was found, as OpenLibrary lists them (the topics are made of these, see BookSubjects.h)
    entry_ref           fEnrichedRef;   // the file that was enriched, as it is called now (it may have been renamed after its title)
    int32               fExitCode;
    bert::Settings      fSettings;          // the settings of SEN that all plugins share; the options of the command line win for one run

    BaseEnricher*       fBaseEnricher;
    MappingUtil*        fMapper;
};
