/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2024-2026 SEN Labs e.U.
 */
#include <Entry.h>
#include <FindDirectory.h>
#include <Errors.h>
#include <StringList.h>
#include <fs_attr.h>
#include <NodeInfo.h>
#include <MimeType.h>
#include <Path.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <iostream>
#include <vector>

#include "App.h"
#include "../../common/AttrWriter.h"
#include "Authors.h"
#include "BookQuery.h"
#include "BookRanking.h"
#include "BookSubjects.h"
#include "OpenAlexBooks.h"
#include "../../common/SettingsText.h"
#include "../../common/ComposedText.h"
#include "../../common/Classification.h"
#include "../../common/Notice.h"
#include "../../common/ThumbnailUtil.h"
#include "../../common/FileList.h"
#include <sen/SenAbout.h>
#include <sen/SenList.h>
#include <sen/SenChoice.h>
#include <sen/SenPluginSettings.h>
#include <sen/SenProvenance.h>
#include <sen/Sen.h>
#include <sen/Sensei.h>

const char* kApplicationSignature = "application/x-vnd.sen-plugin.sen-labs.book-enricher";

// the most books that are asked for: the user chooses from these
static const char* const kMaxResults = "20";

App::App()
    :
    BApplication(kApplicationSignature),
    fDebugMode(false),
    fOverwrite(true),
    fAuto(false),
    fExitCode(0),
    fBaseEnricher(NULL),
    fMapper(new MappingUtil())
{
    // (what all plugins share is set in the settings of SEN; `--auto` wins over it for one run)
    const sen::plugins::SharedSettings shared = sen::plugins::LoadSharedSettings();
    fSettings.choose = shared.askIfSeveral;
    fSettings.maxAuthors = shared.maxEntities;
}

App::~App()
{
    delete fBaseEnricher;
    delete fMapper;
}

int main()
{
	App* app = new App();
    if (app->InitCheck() != B_OK) {
        delete app;
        return 1;
    }

	app->Run();

    int32 exitCode = app->ExitCode();
    delete app;
	return exitCode;
}

void App::ArgvReceived(int32 argc, char ** argv) {
    // sanity checks
    if (argc < 2) {
        PrintUsage();
        return;
    }

    // real argument parsing
    bool debug = false;
    bool wipe = false;
    bool automatic = false;
    BString inputPath;
    BString outputPath;

    for (int32 argIndex = 1; argIndex < argc; argIndex++) {   // last argument is always input file
        const char* arg = argv[argIndex];

        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            PrintUsage();
            return;
        } else if (strcmp(arg, "-d") == 0 || strcmp(arg, "--debug") == 0) {
            debug = true;
        } else if (strcmp(arg, "-w") == 0 || strcmp(arg, "--wipe") == 0) {
            wipe = true;
        } else if (strcmp(arg, "-a") == 0 || strcmp(arg, "--auto") == 0) {
            automatic = true;
        } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0) {
            if (argIndex + 1 >= argc) {
                PrintUsage("The option -o needs a file name.");
                return;
            }
            outputPath = argv[++argIndex];  // the next argument is its value
        } else if (arg[0] == '-') {
            BString errorMsg("unknown parameter ");
            errorMsg.Append(arg);
            PrintUsage(errorMsg.String());
            return;
        } else {
            inputPath = arg;
        }
    }

    if (inputPath.IsEmpty()) {
        PrintUsage("Missing input file." );
        return;
    }

    BMessage refsMsg(B_REFS_RECEIVED);
    BEntry inputEntry(inputPath.String());
    entry_ref ref;

    status_t result = inputEntry.InitCheck();
    if (result == B_OK)
        result = inputEntry.GetRef(&ref);
    if (result != B_OK) {
        BString errorMsg("cannot open ");
        errorMsg << inputPath << ": " << strerror(result);
        PrintUsage(errorMsg.String());
        return;
    }
    refsMsg.AddRef("refs", &ref);

    if (!outputPath.IsEmpty()) {
        BEntry outputEntry(outputPath.String());
        entry_ref outputRef;

        result = outputEntry.InitCheck();
        if (result == B_OK)
            result = outputEntry.GetRef(&outputRef);
        if (result != B_OK) {
            BString errorMsg("cannot use ");
            errorMsg << outputPath << " for the result: " << strerror(result);
            PrintUsage(errorMsg.String());
            return;
        }
        refsMsg.AddRef("outRefs", &outputRef);
    }

    if (debug) {
        refsMsg.AddBool("debug", true);
    }
    refsMsg.AddBool("wipe", wipe);     // (as the menu: only fill what is missing, unless asked to overwrite)
    if (automatic) {
        refsMsg.AddBool("auto", true);
    }

    RefsReceived(&refsMsg);
}

// (a notification, not a dialog: the plugin is not held up and nothing stays on the screen)
void App::ShowError(const char* message)
{
    sensei::Notify("SEN Book Enricher", "Book not enriched", message, false);
}

void App::RefsReceived(BMessage *message)
{
    // (a list of files, as one request: each as if it had been asked for alone, FileList.h. The reply of a file is also what is written to it: each has its own)
    BMessage reply(sensei::cmd::kResult);
    const status_t result = sensei::ForEachFile(*message, [this, &reply](BMessage& one) {
        BMessage found(sensei::cmd::kResult);
        const status_t status = Enrich(&one, &found);
        if (status == B_CANCELED)
            printf("cancelled, nothing was changed.\n");
        else if (status == B_OK && !fAuto)
            sensei::Notify("SEN Book Enricher", BString("Book enriched (") << fSource << ")", fEnrichedRef.name, true, &fEnrichedRef);   // (a script that asked for --auto does not need to be told)
        reply = found;
        return status;
    });
    if (result != B_OK && result != B_CANCELED)
        fExitCode = 1;

    reply.AddInt32(sensei::key::kResult, result);
    reply.AddString(sen::key::kDetail, strerror(result));

    printf("reply message:\n");
    reply.PrintToStream();

    sensei::AnswerIfWaiting(*message, reply);

    Quit();
}

/**
 * The work of the plugin: look the book up, write what was found to the attributes of the file, fetch the cover as the thumbnail, and
 * make the author (as far as OpenLibrary knows it). The result is that of the BOOK: that the author could not be found does not undo it.
 */
status_t App::Enrich(BMessage *message, BMessage *reply)
{
    entry_ref ref;

    if (message->FindRef("refs", &ref) != B_OK) {
        ShowError("Failed to resolve input file.");
        return B_BAD_VALUE;
    }

    fDebugMode = message->GetBool("debug", false);
    // the action decides what is replaced ("wipe": Enrich (Overwrite), the Shift key of the menu); the command line wins over the settings for one run
    fOverwrite = message->GetBool("wipe", true);
    fAuto = message->GetBool("auto", !fSettings.choose);

    if (!fAuto)     // (the lookup takes a while: say that it has begun; a script that asked for --auto is not told, as at the end)
        sensei::NotifyStarted("SEN Book Enricher", "Enriching book", ref.name);

    delete fBaseEnricher;
    fBaseEnricher = new BaseEnricher(&ref, fMapper);

    // set up global mapping table (all Strings because it's only about names, not values!)
    fMapper->AddAlias(sen::onto::books::attr::kIsbn, "isbn");
    fMapper->AddAlias(sen::onto::books::attr::kCreator, "author_name");
    fMapper->AddAlias(sen::onto::books::attr::kLanguage, "language");
    fMapper->AddAlias(sen::onto::books::attr::kPublisher, "publisher");
    fMapper->AddAlias(sen::onto::books::attr::kBookFormat, "format");
    fMapper->AddAlias(sen::onto::books::attr::kSubject, "subject");
    fMapper->AddAlias(sen::onto::books::attr::kBookClass, "lcc");
    fMapper->AddAlias(sen::onto::books::attr::kNumberOfPages, "number_of_pages_median");
    fMapper->AddAlias(sen::onto::books::attr::kTitle, "title");
    fMapper->AddAlias(sensei::key::kName, "title");    // add file name as fallback if the title is empty
    fMapper->AddAlias(sen::onto::books::attr::kDate, "publish_year");
    // the work at OpenLibrary: the ids that other sources know it by lead from here to its relations (an adaptation, see the plugin Hashi)
    fMapper->AddAlias(sen::onto::books::attr::kSameAs, "openlibrary_work_url");

    // keep these for later to save another lookup query for relations
    fMapper->AddAlias(OPENLIBRARY_API_AUTHOR_KEY, "author_key");
    fMapper->AddAlias(OPENLIBRARY_API_COVER_KEY, "cover_i");

    fOrigin.clear();    // (of the book before this one in a batch)
    status_t result = FetchBookMetadata(&ref, reply);

    if (result == B_CANCELED)
        return result;
    if (result == B_ENTRY_NOT_FOUND) {
        BString text("Neither OpenLibrary nor OpenAlex has a book called \"");
        text << fWanted << "\". Set the title of the file (dc:title), or name the file after the book.";
        ShowError(text.String());
        return result;
    }
    if (result != B_OK) {
        ShowError("Failed to look up metadata.");
        return result;
    }
    if (fDebugMode) {
        printf("BERT: metadata reply:\n");
        reply->PrintToStream();
    }

    // write back enriched result
    entry_ref resultRef, outRef;
    result = message->FindRef("outRefs", &outRef);
    if (result != B_OK) {
        resultRef = ref;
    } else {
        // create empty output file for result metadata in attributes
        BFile outputFile(&outRef, B_CREATE_FILE | B_READ_WRITE);
        outputFile.Sync();  // ensure file is created so we can access up-to-date attributes below

        // ensure all input attributes are writte to new file
        fOverwrite = true;

        BNode node(&outRef);
        BNodeInfo nodeInfo(&node);

        // always ensure to set correct file type
        result = nodeInfo.SetType(BOOK_MIME_TYPE);
        if (result != B_OK) {
            ShowError("Failed to create book.");
            return result;
        }
        resultRef = outRef;
    }

    // (the file is renamed after its title if it had none: resultRef follows it)
    result = fMapper->MapMsgToAttrs(reply, &resultRef, fOverwrite);
    if (result != B_OK) {
        ShowError("Failed to write back metadata.");
        return result;
    }
    fEnrichedRef = resultRef;
    {
        BNode node(&resultRef);
        sensei::AttrWriter writer(node);
        // (addresses are only ever added to those of the file, also when nothing else is overwritten)
        BString addresses;
        if (!fOverwrite && reply->FindString(sen::onto::books::attr::kSameAs, &addresses) == B_OK)
            writer.String(sen::onto::books::attr::kSameAs, addresses.String());
        result = writer.Finish(fOrigin.c_str());
    }
    if (result != B_OK) {
        ShowError("Failed to write back metadata.");
        return result;
    }
    status_t bookResult = B_OK;

    // fetch cover image
    const char* coverId = reply->GetString(OPENLIBRARY_API_COVER_KEY);
    attr_info thumbnail;
    if (!fOverwrite && BNode(&resultRef).GetAttrInfo("Media:Thumbnail", &thumbnail) == B_OK) {
        printf("the file has a picture, which stays.\n");
    } else if (coverId != NULL) {
        std::string coverImage;

        result = FetchCover(coverId, &coverImage);
        if (result == B_OK && coverImage.length() > 0) {
            printf("successfully retrieved cover image, writing to thumbnail...\n");

            result = WriteThumbnail(&resultRef, coverImage);
            if (result == B_OK)
                printf("Cover image written to thumbnail successfully.\n");
            else
                printf("error writing thumbnail to file %s: %s\n", resultRef.name, strerror(result));
        } else {
            printf("error fetching cover image, skipping.\n");
        }
    } else {
        printf("could not get cover image ID from result, skipping.\n");
    }

    printf("All Book data retrieved successfully, done.\n");

    // the authors: each one a person next to the book, with its photo as the thumbnail, and related to the book (see Authors.h)
    if (!sen::plugins::ExtractEntitiesIntoFiles()) {
        printf("entities are kept in the attributes (the settings of SEN), no people made for the authors.\n");
    } else if (fAuthorNames.IsEmpty() && fAuthorKeys.IsEmpty()) {
        printf("no author in the result, skipping.\n");
    } else {
        // (OpenAlex names the authors without a key of OpenLibrary: they are made from the name alone)
        while (fAuthorKeys.CountStrings() < fAuthorNames.CountStrings())
            fAuthorKeys.Add("");
        // (the settings limit the list: the keys and the names stay in the same order)
        while (fAuthorKeys.CountStrings() > fSettings.maxAuthors) {
            fAuthorKeys.Remove(fAuthorKeys.CountStrings() - 1);
            if (fAuthorNames.CountStrings() > fAuthorKeys.CountStrings())
                fAuthorNames.Remove(fAuthorNames.CountStrings() - 1);
        }
        AuthorMaker authors(fBaseEnricher, fOverwrite, fDebugMode);
        int32 made = authors.MakeAuthors(resultRef, fAuthorKeys, fAuthorNames);
        printf("%d of %d authors made.\n", (int) made, (int) fAuthorKeys.CountStrings());
    }

    // the subjects: the plain terms of the catalogue are Topic entities that the book is associated with (the entities of the papers and movies about the same topic are the same)
    if (sen::plugins::ExtractEntitiesIntoFiles() && !fSubjects.empty()) {
        const std::vector<std::string> topics = bert::TopicSubjects(fSubjects, fSettings.maxAuthors > 0 ? (size_t) fSettings.maxAuthors : 0);
        if (!topics.empty()) {
            sensei::ClassificationMaker classes;
            const int32 associated = classes.Make(resultRef, topics, std::vector<std::string>());
            printf("%d topics (%d new) of %d subjects.\n", (int) associated, (int) classes.TopicsMade(), (int) fSubjects.size());
        }
    }

    return bookResult;
}

/**
 * Chooses one of the books that OpenLibrary found. One is taken, for several the user is asked in a window (sen::ChooseCandidate), the best first;
 * with --auto the best is taken without asking.
 * @param books the answers: messages with the keys "0", "1"...
 * @param wanted the title that was asked for
 * @param chosen the key of the book
 * @return B_OK, B_ENTRY_NOT_FOUND if there is no book, B_CANCELED if the user did not choose
 */
status_t App::ChooseBook(const BMessage& books, const BString& wanted, int32* chosen)
{
    // the answers that can be read, with how good they are
    std::vector<int32> keys;
    std::vector<sen::Candidate> candidates;
    const int32 count = books.CountNames(B_MESSAGE_TYPE);

    for (int32 i = 0; i < count; i++) {
        BString key;
        key << i;
        BMessage doc;
        if (books.FindMessage(key.String(), &doc) != B_OK)
            continue;
        keys.push_back(i);
        candidates.push_back(DescribeBook(doc, ScoreBook(doc, doc.GetInt32("sen:rank", i), doc.GetInt32("sen:count", count), wanted)));
    }

    if (candidates.empty())
        return B_ENTRY_NOT_FOUND;

    // which of them have the title that was asked for (an answer of another book is no help, however well OpenLibrary ranks it)
    std::vector<bool> matches;
    size_t matching = 0;
    for (int32 key : keys) {
        BString index;
        index << key;
        BMessage doc;
        const bool matched = books.FindMessage(index.String(), &doc) == B_OK && TitleMatches(doc, wanted);
        matches.push_back(matched);
        if (matched)
            matching++;
    }

    // the best one (the first of the best, which is the one that OpenLibrary ranks higher)
    size_t best = candidates.size();
    for (size_t i = 0; i < candidates.size(); i++) {
        if (fAuto && !matches[i])
            continue;
        if (best == candidates.size() || candidates[i].score > candidates[best].score)
            best = i;
    }

    if (fAuto) {
        if (best == candidates.size()) {
            printf("got %zu books, none of them with the title '%s'.\n", candidates.size(), wanted.String());
            return B_ENTRY_NOT_FOUND;
        }
        printf("got %zu books, taking the best: '%s'.\n", candidates.size(), candidates[best].title.String());
        *chosen = keys[best];
        return B_OK;
    }

    // one answer, and it is the book that was asked for: nothing to ask
    if (candidates.size() == 1 && matching == 1) {
        *chosen = keys[0];
        return B_OK;
    }

    printf("got %zu books, asking the user...\n", candidates.size());
    const int32 picked = sen::ChooseCandidate("Choose a book", "Several books were found. Which one is yours?", candidates,
        sen::LoadPluginLogo(kApplicationSignature));
    if (picked < 0)
        return B_CANCELED;

    *chosen = keys[picked];
    return B_OK;
}

namespace {

std::vector<std::string>
StringsOf(const BMessage& message, const char* name)
{
    std::vector<std::string> values;
    const char* value = NULL;
    for (int32 index = 0; message.FindString(name, index, &value) == B_OK; index++)
        values.push_back(value);
    return values;
}


/** the values of the file for an attribute that is a list */
std::vector<std::string>
ListOf(const BMessage& attributes, const char* name)
{
    return sen::list::Split(attributes.GetString(name, ""), ',');
}


/** of the lists of all editions only what is certain (see bert::OfOneEdition()) */
void
KeepOneEdition(BMessage* book, const BMessage& attributes)
{
    struct Field {
        const char* name;       ///< in the answer
        const char* attribute;  ///< of the file
        size_t      most;       ///< the values that one edition can have (an ISBN-10 and an ISBN-13)
    };
    static const Field kFields[] = {
        {"isbn", sen::onto::books::attr::kIsbn, 2},
        {"publisher", sen::onto::books::attr::kPublisher, 1},
        {"format", sen::onto::books::attr::kBookFormat, 1},
        {"language", sen::onto::books::attr::kLanguage, 1},
    };
    for (const Field& field : kFields) {
        std::vector<std::string> known = ListOf(attributes, field.attribute);
        if (strcmp(field.name, "language") == 0) {
            for (std::string& language : known)
                language = bert::CatalogueLanguage(language);
        }
        const std::vector<std::string> kept = bert::OfOneEdition(StringsOf(*book, field.name), known, field.most);
        book->RemoveName(field.name);
        for (const std::string& value : kept)
            book->AddString(field.name, value.c_str());
    }
    // (one call number of the many, the one that OpenLibrary sorts by)
    const std::vector<std::string> classes = StringsOf(*book, "lcc");
    if (!classes.empty()) {
        const std::string one = book->GetString("lcc_sort", classes.front().c_str());
        book->RemoveName("lcc");
        book->AddString("lcc", one.c_str());
    }
}

}   // namespace

status_t App::FetchBookMetadata(const entry_ref* ref, BMessage *resultMsg)
{
    status_t result;

    // gather attributes from ref to map and use as search params
    BMessage inputAttrsMsg;
    result = fMapper->MapAttrsToMsg(ref, &inputAttrsMsg);
    if (result != B_OK) {
        printf("error reading the attributes of the file: %s\n", strerror(result));
        return result;
    }
    // (what an earlier lookup wrote may have accented letters as two characters; the name of the file is left as it is)
    const BString originalName(inputAttrsMsg.GetString(sensei::key::kName, ""));
    sensei::ComposeStrings(&inputAttrsMsg);
    inputAttrsMsg.ReplaceString(sensei::key::kName, originalName);
    if (fDebugMode) {
        printf("input msg from attrs:\n");
        inputAttrsMsg.PrintToStream();
    }

    BMessage paramsMsg;
    result = fBaseEnricher->MapAttrsToServiceParams(&inputAttrsMsg, &paramsMsg);
    if (result != B_OK) {
        printf("error mapping attributes to lookup parameters, aborting.\n");
        return result;
    }

    // What an earlier lookup wrote to the file and only OpenLibrary knows (the keys of the authors, the cover, the class, the number of pages, the year) is the
    // answer, not the question: OpenLibrary takes each parameter as a filter, and a book that has been enriched once would find nothing.
    const char* const kAnswers[] = {"author_key", "cover_i", "lcc", "number_of_pages_median", "publish_year"};
    for (const char* answer : kAnswers)
        paramsMsg.RemoveName(answer);

    // what is asked for: the title, to compare the answers with it
    BString wanted(paramsMsg.GetString("title", ""));
    fWanted = wanted;

    // if the title was taken from the file name, we need to send it as a defined API query parameter "q"
    // because it may contain anything from author name to book title to year
    if (paramsMsg.HasString("title") && inputAttrsMsg.GetString(sen::onto::books::attr::kTitle, "")[0] == '\0') {
        const BString title(paramsMsg.GetString("title", ""));
        printf("sending file name '%s' as query param 'q'.\n", title.String());
        paramsMsg.RemoveName("title");
        paramsMsg.AddString("q", bert::FreeQuery(title.String()).c_str());
    }

    // OpenLibrary's own forms: the title without the subtitle, the author as `author` (what it does not know as a parameter it ignores), the language in three letters
    if (paramsMsg.HasString("title")) {
        const std::string title = bert::MainTitle(paramsMsg.GetString("title", ""));
        paramsMsg.ReplaceString("title", title.c_str());
    }
    if (paramsMsg.HasString("author_name")) {
        const BString author(paramsMsg.GetString("author_name", ""));
        paramsMsg.RemoveName("author_name");
        paramsMsg.AddString("author", author);
    }
    const std::string askedAuthor(paramsMsg.GetString("author", ""));
    if (paramsMsg.HasString("language")) {
        const std::string language = bert::CatalogueLanguage(paramsMsg.GetString("language", ""));
        paramsMsg.RemoveName("language");
        if (!language.empty())
            paramsMsg.AddString("language", language.c_str());
    }

    // add advanced fields to result, esp. ISBN, number of pages and lcc classification
    paramsMsg.AddString("fields", "*");
    paramsMsg.AddString("limit", kMaxResults);

    if (fDebugMode) {
        printf("service params msg:\n");
        paramsMsg.PrintToStream();
    }

    BUrl queryUrl(API_BASE_URL "search.json", true);
    BMessage queryResult;

    // (if OpenLibrary cannot be asked, OpenAlex may still know the book: its error counts only if there is no book at all)
    status_t openLibrary = fBaseEnricher->FetchByHttpQuery(queryUrl, &paramsMsg, &queryResult);

    // Everything but the title narrows the search, and all of it must match. A file keeps what an earlier lookup wrote (the subjects are many), or what belonged to
    // another book before the file was renamed: one value that OpenLibrary does not list is enough for no answer at all, which is hard to understand. So, if there
    // is none: ask again without the subjects, the publisher and the format; and, if there is still none, with the title alone (the first answer is checked against it).
    BMessage books;
    const char* const kStages[][4] = {{"subject", "publisher", "format", NULL}, {"isbn", "author", "language", NULL}};
    for (const auto& stage : kStages) {
        if (openLibrary != B_OK || (queryResult.FindMessage("docs", &books) == B_OK && books.CountNames(B_ANY_TYPE) > 0))
            break;
        bool narrowed = false;
        for (const char* name : stage) {
            if (name != NULL)
                narrowed = (paramsMsg.RemoveName(name) == B_OK) || narrowed;
        }
        if (!narrowed)
            continue;
        printf("no answer for all of the attributes of the file, asking again without %s...\n", stage[0]);
        queryResult.MakeEmpty();
        openLibrary = fBaseEnricher->FetchByHttpQuery(queryUrl, &paramsMsg, &queryResult);
    }

    // The last resort: the name of the file, as a free query (it may hold the title, the author, the year...), as when the file has no title at all. The answers are
    // compared with it, too.
    const BString fileName(inputAttrsMsg.GetString(sensei::key::kName, ""));
    if (openLibrary == B_OK && !(queryResult.FindMessage("docs", &books) == B_OK && books.CountNames(B_ANY_TYPE) > 0) && !fileName.IsEmpty()) {
        printf("still no answer, asking for the name of the file '%s'.\n", fileName.String());
        BMessage nameParams;
        nameParams.AddString("q", bert::FreeQuery(fileName.String()).c_str());
        nameParams.AddString("fields", "*");
        nameParams.AddString("limit", kMaxResults);
        queryResult.MakeEmpty();
        openLibrary = fBaseEnricher->FetchByHttpQuery(queryUrl, &nameParams, &queryResult);
        wanted = fileName;
        fWanted = fileName;
    }

    sensei::ComposeStrings(&queryResult);

    // get docs
    books.MakeEmpty();
    if (openLibrary != B_OK)
        printf("OpenLibrary could not be asked: %s\n", strerror(openLibrary));
    else if (queryResult.FindMessage("docs", &books) != B_OK && fDebugMode)
        queryResult.PrintToStream();   // print result msg as is for debugging purposes

    // OpenAlex has many books of university presses and scholarly editions that OpenLibrary lacks
    AddOpenAlexBooks((wanted.IsEmpty() ? fileName : wanted).String(), askedAuthor, &books);
    if (books.CountNames(B_MESSAGE_TYPE) == 0 && openLibrary != B_OK)
        return openLibrary;
    if (fDebugMode) {
        printf("received results:\n");
        books.PrintToStream();
    }

    // one book, or the one that the user chooses
    int32 chosen = 0;
    result = ChooseBook(books, wanted, &chosen);
    if (result != B_OK)
        return result;

    // map back result fields to attributes from input ref and write back to return *message
    BMessage bookFound;
    BString chosenKey;
    chosenKey << chosen;
    result = books.FindMessage(chosenKey.String(), &bookFound);
    if (result != B_OK) {
        printf("could not read the chosen book %d: %s\n", (int) chosen, strerror(result));
        return result;
    }
    if (fDebugMode) {
        printf("book result:\n");
        bookFound.PrintToStream();
    }

    BMessage resultBook;

    // convert map values to arrays, they are always indexed by number!
    // TODO: automate this when keys are numbers and values are strings
    BStringList valueMapKeys;
    valueMapKeys.Add("author_name");
    valueMapKeys.Add("author_key");
    valueMapKeys.Add("publisher");
    valueMapKeys.Add("publish_year");
    valueMapKeys.Add("language");
    valueMapKeys.Add("format");
    valueMapKeys.Add("isbn");
    valueMapKeys.Add("lcc");
    valueMapKeys.Add("subject");

    BaseEnricher::ConvertMessageMapsToArray(&bookFound, &resultBook, &valueMapKeys);
    fSource = bookFound.GetString("sen:source", "OpenLibrary");

    // OpenLibrary answers for the work, with the values of all its editions: what is of one edition is written only if it is certain (else the file keeps what it has)
    KeepOneEdition(&resultBook, inputAttrsMsg);
    double firstYear;
    if (bookFound.FindDouble("first_publish_year", &firstYear) == B_OK) {
        resultBook.RemoveName("publish_year");
        resultBook.AddDouble("publish_year", firstYear);
    }
    // (the answer has the title without the subtitle: a title of the file that says the same, with more, stays)
    const char* const fileTitle = inputAttrsMsg.GetString(sen::onto::books::attr::kTitle, "");
    if (fileTitle[0] != '\0' && bert::SameBook(fileTitle, "", 0, resultBook.GetString("title", ""), "", 0))
        resultBook.ReplaceString("title", fileTitle);

    // `dc:language` has two letter codes, OpenLibrary answers with three
    std::vector<std::string> languages;
    const char* language = NULL;
    for (int32 index = 0; resultBook.FindString("language", index, &language) == B_OK; index++) {
        const std::string tag = bert::LanguageTag(language);
        if (std::find(languages.begin(), languages.end(), tag) == languages.end())
            languages.push_back(tag);
    }
    if (!languages.empty()) {
        resultBook.RemoveName("language");
        for (const std::string& tag : languages)
            resultBook.AddString("language", tag.c_str());
    }

    // the authors as OpenLibrary has them (the keys and the names in the same order): the attributes of the book keep only the first key, the
    // authors are made from these, see Authors.h
    fAuthorKeys.MakeEmpty();
    fAuthorNames.MakeEmpty();
    const char* authorValue;
    for (int32 index = 0; resultBook.FindString("author_key", index, &authorValue) == B_OK; index++)
        fAuthorKeys.Add(authorValue);
    for (int32 index = 0; resultBook.FindString("author_name", index, &authorValue) == B_OK; index++)
        fAuthorNames.Add(authorValue);
    // (the search answers with the key of the work, /works/OL45883W)
    std::vector<std::string> links;
    const char* workKey = NULL;
    if (resultBook.FindString("key", &workKey) == B_OK && workKey != NULL && strncmp(workKey, "/works/OL", 9) == 0) {
        BString workUrl("https://openlibrary.org");
        workUrl << workKey;
        links.push_back(workUrl.String());
    }
    // (the addresses at OpenAlex: the work and its DOI)
    for (const char* field : {"sen:openalex", "sen:doi"}) {
        const char* link = bookFound.GetString(field, "");
        if (link[0] != '\0')
            links.push_back(link);
    }
    // (the record that the data is taken from: the work, not the page of the DOI, which is only an identifier)
    if (!links.empty() && links.front() != bookFound.GetString("sen:doi", ""))
        fOrigin = links.front();
    for (const std::string& link : links)      // (one value each: the attribute joins them as a list)
        resultBook.AddString("openlibrary_work_url", link.c_str());
    fSubjects.clear();
    for (int32 index = 0; resultBook.FindString("subject", index, &authorValue) == B_OK; index++)
        fSubjects.push_back(authorValue);

	if (!fOverwrite) {
	   // use input attributes as base for result so they get updated and type converted below
	   // todo: we need to merge same values here!
	   resultMsg->Append(inputAttrsMsg);
	}

    result = fBaseEnricher->MapServiceParamsToAttrs(&resultBook, resultMsg);
    if (result != B_OK) {
        printf("error mapping back result: %s\n", strerror(result));
        return result;
    }
    // the addresses that the file has (the Wikidata item that Hashi works with) stay: the one of OpenLibrary is added to them, whatever replaces the other attributes
    const char* knownAddresses = inputAttrsMsg.GetString(sen::onto::books::attr::kSameAs, "");
    if (knownAddresses[0] != '\0') {
        std::vector<std::string> addresses;
        for (const std::string& part : sen::list::Split(knownAddresses, ',')) {
            for (const std::string& address : sen::list::Split(part, ';'))
                addresses.push_back(address);
        }
        for (const std::string& address : links) {
            if (std::find(addresses.begin(), addresses.end(), address) == addresses.end())
                addresses.push_back(address);
        }
        resultMsg->RemoveName(sen::onto::books::attr::kSameAs);
        resultMsg->AddString(sen::onto::books::attr::kSameAs, sen::list::Join(addresses, ',').c_str());
    }
    if (fDebugMode) {
        printf("Got attribute result message:\n");
        resultMsg->PrintToStream();
    }

    // update empty or default file name if we may overwrite
    // todo: find a better (i.e. translation safe!) way to determine the default file name
    if (fOverwrite) {
    	// update empty file name with title if exists
    	BString fileName = inputAttrsMsg.GetString(sensei::key::kName, "");
    	if (fileName.Trim().IsEmpty() || fileName == "New Book") {
    		BString title = resultMsg->GetString(sen::onto::books::attr::kTitle, "");
    		if (!title.IsEmpty()) {
    			resultMsg->AddString(sensei::key::kName, title);
    		}
    	}
    }
    return B_OK;
}

namespace {

/** a list as the answers have it: a message with the keys "0", "1"... */
void
AddList(BMessage* doc, const char* name, const std::vector<std::string>& values)
{
    BMessage list;
    for (size_t i = 0; i < values.size(); i++)
        list.AddString(std::to_string(i).c_str(), values[i].c_str());
    if (!values.empty())
        doc->AddMessage(name, &list);
}


std::string
FirstOf(const BMessage& doc, const char* name)
{
    BMessage list;
    return doc.FindMessage(name, &list) == B_OK ? std::string(list.GetString("0", "")) : std::string();
}


/** what OpenAlex is given of the user: the address and the key of Paperboy, which asks OpenAlex as well */
void
OpenAlexAccess(std::string* email, std::string* apiKey)
{
    BPath path;
    if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK || path.Append("sen/paperboy.settings") != B_OK)
        return;
    std::ifstream file(path.Path());
    std::stringstream text;
    text << file.rdbuf();
    for (const auto& pair : sensei::settingstext::Pairs(text.str())) {
        if (pair.first == "email")
            *email = pair.second;
        else if (pair.first == "api_key")
            *apiKey = pair.second;
    }
}

}   // namespace

void App::AddOpenAlexBooks(const std::string& title, const std::string& author, BMessage* books)
{
    const std::string main = bert::MainTitle(title);
    if (main.empty())
        return;
    std::string email, apiKey;
    OpenAlexAccess(&email, &apiKey);

    // with the author first (a title alone has many books), without if there is none
    std::vector<bert::OpenAlexBook> found;
    for (const std::string& who : {author, std::string()}) {
        const std::string address = bert::OpenAlexBooksUrl(main, who, email, apiKey);
        std::string body;
        const status_t status = fBaseEnricher->FetchRemoteContent(BUrl(address.c_str(), false), &body);
        if (status != B_OK) {
            printf("OpenAlex could not be asked: %s\n", strerror(status));
            break;
        }
        found = bert::ParseOpenAlexBooks(body);
        if (!found.empty() || who.empty())
            break;
    }

    // what OpenLibrary knows comes first and gains what only OpenAlex has; the rest follows as answers of their own
    const int32 known = books->CountNames(B_MESSAGE_TYPE);
    for (int32 i = 0; i < known; i++) {
        const std::string key = std::to_string(i);
        BMessage doc;
        if (books->FindMessage(key.c_str(), &doc) != B_OK)
            continue;
        doc.AddInt32("sen:rank", i);        // (its place among the answers of its own service)
        doc.AddInt32("sen:count", known);
        books->ReplaceMessage(key.c_str(), &doc);
    }
    int32 count = known;
    for (size_t index = 0; index < found.size(); index++) {
        const bert::OpenAlexBook& book = found[index];
        const std::string first = book.authors.empty() ? std::string() : book.authors.front();
        bool merged = false;
        for (int32 i = 0; i < count && !merged; i++) {
            const std::string key = std::to_string(i);
            BMessage doc;
            if (books->FindMessage(key.c_str(), &doc) != B_OK
                    || !bert::SameBook(doc.GetString("title", ""), FirstOf(doc, "author_name"), (int) doc.GetDouble("first_publish_year", 0), book.title, first, book.year))
                continue;
            merged = true;
            if (i >= known || doc.HasString("sen:openalex"))
                break;  // (a second entry of OpenAlex for a book that is there)
            if (!doc.HasMessage("publisher") && !book.publisher.empty())
                AddList(&doc, "publisher", {book.publisher});
            if (!doc.HasMessage("language") && !book.language.empty())
                AddList(&doc, "language", {book.language});
            doc.AddString("sen:openalex", book.id.c_str());
            if (!book.doi.empty())
                doc.AddString("sen:doi", book.doi.c_str());
            doc.RemoveName("sen:source");
            doc.AddString("sen:source", "OpenLibrary, OpenAlex");
            books->ReplaceMessage(key.c_str(), &doc);
        }
        if (merged)
            continue;
        BMessage doc;
        doc.AddString("title", book.title.c_str());
        AddList(&doc, "author_name", book.authors);
        if (book.year > 0) {
            doc.AddDouble("first_publish_year", book.year);
            BMessage years;
            years.AddDouble("0", book.year);
            doc.AddMessage("publish_year", &years);
        }
        if (!book.publisher.empty())
            AddList(&doc, "publisher", {book.publisher});
        if (!book.language.empty())
            AddList(&doc, "language", {book.language});
        doc.AddString("sen:source", "OpenAlex");
        doc.AddString("sen:openalex", book.id.c_str());
        if (!book.doi.empty())
            doc.AddString("sen:doi", book.doi.c_str());
        doc.AddInt32("citations", book.citations);
        doc.AddInt32("sen:rank", (int32) index);
        doc.AddInt32("sen:count", (int32) found.size());
        books->AddMessage(std::to_string(count).c_str(), &doc);
        count++;
    }
}

status_t App::FetchCover(const char* coverId, std::string* coverImage)
{
    BUrl queryUrl;
    BMessage queryParams;
    queryParams.AddString("coverId", coverId);
    queryParams.AddString("size", "M");

    status_t result = fBaseEnricher->CreateHttpApiUrl(API_COVER_URL, &queryParams, &queryUrl);
    if (result != B_OK) {
        printf("error in constructing service call: %s\n", strerror(result));
        return result;
    }

    result = fBaseEnricher->FetchRemoteContent(queryUrl, coverImage);
    if (result != B_OK) {
        printf("error executing remote service call: %s\n", strerror(result));
        return result;
    }

    return B_OK;
}

void App::PrintUsage(const char* errorMsg)
{
    if (errorMsg) {
        std::cerr << "error: " << errorMsg << std::endl;
        fExitCode = 1;
    }
    std::cout << "Usage: bert [-d] [-w] [-a] [-o <output file>] <input file>" << std::endl;
    std::cout << "retrieves book metadata from online sources, currently OpenLibrary.org and OpenAlex.org." << std::endl;
    std::cout << "  -a, --auto    if there are several books, take the best without asking" << std::endl;
    std::cout << "  -d, --debug   print the messages" << std::endl;
    std::cout << "  -w, --wipe    replace attributes that the file has" << std::endl;
    std::cout << "  -o, --output  write the result to this file" << std::endl;
    Quit();
}


void
App::AboutRequested()
{
	sen::ShowAbout();
}
