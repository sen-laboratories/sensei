/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

// Tests of core/: no Haiku needed. Build and run with tests/run.sh (needs the nlohmann/json headers).

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "PaperAbstract.h"
#include "PaperAffiliations.h"
#include "PaperApi.h"
#include "PaperDate.h"
#include "PaperChoice.h"
#include "PaperCitations.h"
#include "PaperConfidence.h"
#include "PaperDoi.h"
#include "PaperIntents.h"
#include "PaperJson.h"
#include "PaperName.h"
#include "PaperPeople.h"
#include "PaperReferences.h"
#include "PaperSearch.h"
#include "PaperSettings.h"
#include "PaperSources.h"
#include "PaperString.h"
#include "PaperTerms.h"
#include "PaperTitle.h"
#include "PaperUpdates.h"

using namespace paperboy;

static int sFailures = 0;
static int sChecks = 0;

#define CHECK(condition) \
	do { \
		sChecks++; \
		if (!(condition)) { \
			sFailures++; \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
		} \
	} while (0)

#define CHECK_EQ(actual, expected) \
	do { \
		sChecks++; \
		std::string a_ = (actual), e_ = (expected); \
		if (a_ != e_) { \
			sFailures++; \
			std::printf("FAIL %s:%d: %s\n   got: '%s'\n   expected: '%s'\n", __FILE__, __LINE__, #actual, a_.c_str(), e_.c_str()); \
		} \
	} while (0)

static std::string sDataDir = "tests/data";

static std::string
ReadFixture(const char* name)
{
	std::ifstream file(sDataDir + "/" + name);
	std::stringstream buffer;
	buffer << file.rdbuf();
	if (buffer.str().empty())
		std::printf("fixture %s/%s is missing\n", sDataDir.c_str(), name);
	return buffer.str();
}


static void
TestDoi()
{
	CHECK_EQ(NormalizeDoi("10.1038/nature14539"), "10.1038/nature14539");
	CHECK_EQ(NormalizeDoi("https://doi.org/10.1016/J.ISPRSJPRS.2023.01.002"), "10.1016/j.isprsjprs.2023.01.002");
	CHECK_EQ(NormalizeDoi("http://dx.doi.org/10.1000/182."), "10.1000/182");
	CHECK_EQ(NormalizeDoi("doi:10.1007/s00134-020-06294-x"), "10.1007/s00134-020-06294-x");
	CHECK_EQ(NormalizeDoi("DOI: 10.1007/s00134-020-06294-x"), "10.1007/s00134-020-06294-x");
	CHECK_EQ(NormalizeDoi("urn:doi:10.1000/182"), "10.1000/182");
	CHECK_EQ(NormalizeDoi("  10.1002/(SICI)1097-4571(199806)49:8<693::AID-ASI4>3.0.CO;2-O "), "10.1002/(sici)1097-4571(199806)49:8");
	CHECK_EQ(NormalizeDoi("not a doi"), "");
	CHECK_EQ(NormalizeDoi("10.12/abc"), "");			// registrant code too short
	CHECK_EQ(NormalizeDoi("10.1234/"), "");				// no suffix
	CHECK_EQ(NormalizeDoi(""), "");

	// in running text
	std::string text =
		"Journal of Things, 2023.\nhttps://doi.org/10.1016/j.x.2023.01.002 0924-2716/(c) 2023.\n"
		"Cited by (see doi:10.1000/182), also 10.1038/nature14539, and again 10.1038/nature14539.\n"
		"Version 3.10.1 of the tool, ISBN 978-3-16-148410-0, page 10.5.";
	std::vector<std::string> dois = FindDois(text);
	CHECK(dois.size() == 3);
	if (dois.size() == 3) {
		CHECK_EQ(dois[0], "10.1016/j.x.2023.01.002");
		CHECK_EQ(dois[1], "10.1000/182");
		CHECK_EQ(dois[2], "10.1038/nature14539");
	}
	CHECK(FindDois("doi10.1016/j.cell.2020.01.001 follows").size() == 1);
	CHECK(FindDois("no numbers here").empty());
	CHECK(FindDois("a 210.1234/abc is no doi").empty());
	// a DOI broken at a line break is put together again; one that the text breaks off for good is none
	CHECK_EQ(FindDois("Aug. 2025. DOI: 10.48550/ar Xiv.2507.23181 .").front(), "10.48550/arxiv.2507.23181");
	CHECK_EQ(FindDois("in: Handbook, doi:10.1007/978- 3-540-92673-3_10.").front(), "10.1007/978-3-540-92673-3_10");
	CHECK_EQ(FindDois("doi:10.1109/ICSE.\n2019.00012").front(), "10.1109/icse.2019.00012");
	CHECK(FindDois("ISBN: 0-8186-8221-3, DOI:10.1109/CSSRE. ").empty());
	CHECK(FindDois("DOI:10.1109/CSSRE. 1997.").empty());
	CHECK(FindDois("DOI:10.1109/CSSRE. \n \nJournal Articles [8]").empty());
	CHECK(FindDois("doi:10.1007/978- and more").empty());
	CHECK(FindDois("https://doi.org/10.1145/_ and more").empty());
	CHECK(FindDois("(doi:10.1007/978-3-540-92673-3_10).").size() == 1);
	CHECK(ParseReferenceEntry("Cusick, J., & Fine, M., \"Guiding Reengineering with the Operational Profile\", 1997, ISBN: 0-8186-8221-3, DOI:10.1109/CSSRE.").doi.empty());

	// a long text must not overflow anything
	std::string big(2000000, 'x');
	big += " 10.1038/nature14539";
	CHECK(FindDois(big).size() == 1);

	// arXiv
	std::vector<std::string> ids = FindArxivIds("Preprint. arXiv:1706.03762v5 [cs.CL] 2 Aug 2023");
	CHECK(ids.size() == 1 && ids[0] == "1706.03762");
	ids = FindArxivIds("see https://arxiv.org/abs/2401.12345 and arXiv:hep-th/9901001v2");
	CHECK(ids.size() == 2);
	if (ids.size() == 2) {
		CHECK_EQ(ids[0], "2401.12345");
		CHECK_EQ(ids[1], "hep-th/9901001");
	}
	CHECK(FindArxivIds("arXiv: soon").empty());
	CHECK_EQ(ArxivDoi("1706.03762"), "10.48550/arxiv.1706.03762");
	CHECK_EQ(ArxivDoi(""), "");
}


static void
TestDate()
{
	CHECK(ParseDate("2015-05-26") == 1432598400);
	CHECK(ParseDate("2015-05") == 1430438400);
	CHECK(ParseDate("2015") == 1420070400);
	CHECK(ParseDate("2024-02-29") == 1709164800);
	CHECK(ParseDate("2023-02-29") == -1);
	CHECK(ParseDateEnd("2015") == 1451606399);			// 2015-12-31 23:59:59
	CHECK(ParseDateEnd("2024-02") == 1709251199);		// 2024-02-29 23:59:59
	CHECK(ParseDateEnd("2015-05-26") == 1432684799);
	CHECK(ParseDateEnd("2015-12") == 1451606399);
	CHECK(ParseDateEnd("soon") == -1);
	CHECK(ParseDate("2015-13-01") == -1);
	CHECK(ParseDate("26.05.2015") == -1);
	CHECK(ParseDate("2015-05-26T10:00:00") == -1);
	CHECK(ParseDate("") == -1);
	CHECK(ParseDate("abcd") == -1);
}


static void
TestAbstract()
{
	// "The dominant models are dominant" with a gap at position 4
	std::vector<InvertedWord> index = {
		{"The", {0}}, {"dominant", {1, 5}}, {"models", {2}}, {"are", {3}}, {"end", {6}}
	};
	CHECK_EQ(ReconstructAbstract(index), "The dominant models are dominant end");
	CHECK_EQ(ReconstructAbstract({}), "");
	CHECK_EQ(ReconstructAbstract({{"x", {}}}), "");
	// nonsense positions are ignored
	CHECK_EQ(ReconstructAbstract({{"a", {0}}, {"b", {999999999}}, {"c", {-3}}}), "a");
}


static void
TestJson()
{
	// OpenAlex, a closed journal paper without abstract but with a green copy
	Paper nature;
	CHECK(ParseOpenAlexWork(ReadFixture("openalex-nature.json"), &nature));
	CHECK_EQ(nature.doi, "10.1038/nature14539");
	CHECK_EQ(nature.openAlexId, "W2919115771");
	CHECK_EQ(nature.title, "Deep learning");
	CHECK_EQ(nature.date, "2015-05-26");
	CHECK(nature.year == 2015);
	CHECK_EQ(nature.type, "article");
	CHECK_EQ(nature.language, "en");
	CHECK_EQ(nature.venue, "Nature");
	CHECK(nature.abstract.empty());
	CHECK(nature.authors.size() == 3);
	if (!nature.authors.empty()) {
		CHECK_EQ(nature.authors[0].name, "Yann LeCun");
		CHECK_EQ(nature.authors[0].orcid, "0000-0002-1992-2684");
		CHECK(!nature.authors[0].affiliations.empty());
		if (!nature.authors[0].affiliations.empty()) {
			const Affiliation& home = nature.authors[0].affiliations[0];
			CHECK(!home.name.empty());
			CHECK_EQ(home.rorId, "01zbnvs85");
			CHECK_EQ(home.openAlexId, "I4210114444");
			CHECK_EQ(home.country, "US");
			CHECK_EQ(home.type, "company");
		}
	}
	CHECK(!nature.keywords.empty());
	CHECK_EQ(nature.keywords.empty() ? "" : nature.keywords[0], "deep learning");
	CHECK(nature.topics.size() <= 3);
	{
		// keywords and topics are kept apart: each is once in the subject, the topics first
		const std::vector<std::string> subject = SubjectTerms(nature);
		CHECK(subject.size() >= nature.keywords.size());
		if (!nature.topics.empty())
			CHECK_EQ(subject.front(), nature.topics.front());
	}
	CHECK(nature.citedByCount > 1000);
	CHECK(nature.referencedWorks.size() == 5);
	CHECK(nature.referencedWorks.empty() || nature.referencedWorks[0].rfind("W", 0) == 0);
	CHECK(nature.isOa);
	CHECK_EQ(nature.oaStatus, "green");
	CHECK(nature.BestLocation() != nullptr);
	if (nature.BestLocation()) {
		CHECK_EQ(nature.BestLocation()->landingUrl, "https://hal.science/hal-04206682");
		CHECK(nature.BestLocation()->isBest);
	}

	// Unpaywall replaces the locations and keeps what OpenAlex said about the work
	CHECK(ParseUnpaywall(ReadFixture("unpaywall-nature.json"), &nature));
	CHECK(nature.fromUnpaywall && nature.fromOpenAlex);
	CHECK(nature.isOa);
	CHECK_EQ(nature.oaStatus, "green");
	CHECK_EQ(nature.title, "Deep learning");
	CHECK(nature.BestLocation() != nullptr);
	if (nature.BestLocation()) {
		CHECK_EQ(nature.BestLocation()->source, "unpaywall");
		CHECK_EQ(nature.BestLocation()->version, "submittedVersion");
		CHECK_EQ(nature.BestLocation()->Url(), "https://hal.science/hal-04206682");
	}

	// OpenAlex, a preprint with abstract and a direct PDF link
	Paper preprint;
	CHECK(ParseOpenAlexWork(ReadFixture("openalex-preprint.json"), &preprint));
	CHECK_EQ(preprint.type, "preprint");
	CHECK(preprint.abstract.rfind("The dominant", 0) == 0);
	CHECK(preprint.abstract.size() > 500);
	CHECK(preprint.keywords.size() == 7);
	CHECK(preprint.isOa);
	CHECK_EQ(preprint.oaStatus, "gold");
	CHECK(preprint.BestLocation() != nullptr);
	if (preprint.BestLocation())
		CHECK_EQ(preprint.BestLocation()->pdfUrl, "https://langtaosha.org.cn/index.php/lts/preprint/download/10/108");

	// not JSON, not a work, not a DOI record
	Paper none;
	CHECK(!ParseOpenAlexWork("<!doctype html><title>404 Not Found</title>", &none));
	CHECK(!ParseOpenAlexWork("{\"error\": \"Not found\"}", &none));
	CHECK(!ParseOpenAlexWork("", &none));
	CHECK(!ParseUnpaywall("<!doctype html>", &none));
	CHECK(!ParseUnpaywall("{\"HTTP_status_code\": 404}", &none));
	// null fields do not throw
	CHECK(ParseOpenAlexWork("{\"id\":\"https://openalex.org/W1\",\"title\":null,\"doi\":null,\"authorships\":[{\"author\":null}],"
		"\"keywords\":null,\"abstract_inverted_index\":null,\"open_access\":null,\"best_oa_location\":null,\"locations\":null}", &none));
	CHECK(none.title.empty() && none.authors.empty() && !none.isOa);

	// lists: references and title search
	std::vector<Reference> batch = ParseOpenAlexList(ReadFixture("openalex-batch.json"));
	CHECK(batch.size() == 2);
	if (batch.size() == 2) {
		CHECK_EQ(batch[0].openAlexId, "W146900863");
		CHECK_EQ(batch[0].doi, "10.7551/mitpress/11474.003.0014");
		CHECK(batch[1].doi.empty());
		CHECK(batch[1].year == 2001);
	}
	std::vector<Reference> hits = ParseOpenAlexList(ReadFixture("openalex-search.json"));
	CHECK(hits.size() == 3);
	CHECK(hits.empty() || TitleSimilarity(hits[0].title, "Attention is all you need") > 0.99);
	CHECK(hits.size() < 2 || TitleSimilarity(hits[1].title, "Attention is all you need") < 0.8);
	CHECK(ParseOpenAlexList("garbage").empty());

	CHECK_EQ(ShortOpenAlexId("https://openalex.org/W42"), "W42");
	CHECK_EQ(ShortOpenAlexId("W42"), "W42");
}


static void
TestNames()
{
	CHECK_EQ(FamilyName("Yann LeCun"), "LeCun");
	CHECK_EQ(FamilyName("Doe, John"), "Doe");
	CHECK_EQ(FamilyName("J. R. R. Tolkien"), "Tolkien");
	CHECK_EQ(FamilyName("Plato"), "Plato");
	CHECK_EQ(FamilyName(""), "");

	// blanks stay, what is illegal or unloved goes
	CHECK_EQ(SanitizeForFileName("Semantic Integration of Biodiversity Data"), "Semantic Integration of Biodiversity Data");
	CHECK_EQ(SanitizeForFileName("FS2KG: From File Systems to Knowledge Graphs (Demo)"), "FS2KG - From File Systems to Knowledge Graphs (Demo)");
	CHECK_EQ(SanitizeForFileName("Is \"AI\" a fad? A/B <test> | or *not*"), "Is AI a fad A-B test or not");
	CHECK_EQ(SanitizeForFileName("  a   b \\ c  "), "a b c");
	CHECK_EQ(SanitizeForFileName("..hidden: -name."), "hidden - -name");
	CHECK_EQ(SanitizeForFileName("Über größere Räume"), "Über größere Räume");
	CHECK_EQ(SanitizeForFileName("Cats, dogs & it's 100% fine; really"), "Cats, dogs & it's 100% fine; really");
	CHECK_EQ(SanitizeForFileName("tab\tand\nnewline\x01here"), "tab and newlinehere");
	// with underscores
	CHECK_EQ(SanitizeForFileName("Semantic Integration: of \"Biodiversity\" Data?", 100, true), "Semantic_Integration_of_Biodiversity_Data");
	CHECK_EQ(SanitizeForFileName("  a / b \\ c  ", 100, true), "a_-_b_c");
	// cut at a word boundary, and never inside a UTF-8 sequence
	std::string cut = SanitizeForFileName("one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen", 30);
	CHECK(cut.size() <= 30);
	CHECK_EQ(cut, "one two three four five six");
	std::string umlauts = SanitizeForFileName("ääääääääääääääääääääää", 11);
	CHECK(umlauts.size() <= 11 && umlauts.size() % 2 == 0);
	CHECK(SanitizeForFileName(std::string(300, 'x')).size() <= 100);

	Paper paper;
	paper.title = "Semantic Integration of Biodiversity Data";
	paper.year = 2025;
	paper.doi = "10.1000/182";
	Author author;
	author.name = "Jane Doe";
	paper.authors.push_back(author);
	// the default: the title
	CHECK_EQ(BuildFileName(kDefaultNamePattern, paper, ".pdf"), "Semantic Integration of Biodiversity Data.pdf");
	CHECK_EQ(BuildFileName("", paper, ".epub"), "Semantic Integration of Biodiversity Data.epub");
	CHECK_EQ(BuildFileName("{year}_{first_author}_{title}", paper, ".pdf", true), "2025_Doe_Semantic_Integration_of_Biodiversity_Data.pdf");
	CHECK_EQ(BuildFileName("{year}_{first_author}_{title}", paper, ".pdf"), "2025_Doe_Semantic Integration of Biodiversity Data.pdf");
	CHECK_EQ(BuildFileName("{doi}", paper, ".pdf"), "10.1000_182.pdf");
	paper.authors.clear();
	CHECK_EQ(BuildFileName("{year}_{first_author}_{title}", paper, ".pdf", true), "2025_Semantic_Integration_of_Biodiversity_Data.pdf");
	paper.title = "A: B/C";
	CHECK_EQ(BuildFileName(kDefaultNamePattern, paper, ""), "A - B-C");
	paper.title.clear();
	CHECK_EQ(BuildFileName(kDefaultNamePattern, paper, ".pdf"), "");
	paper.title = "???";
	CHECK_EQ(BuildFileName(kDefaultNamePattern, paper, ".pdf"), "");
}


static void
TestSettings()
{
	Settings settings;
	CHECK(settings.unpaywall && settings.rename && !settings.overwrite && settings.maxPages == 3);
	CHECK_EQ(settings.renamePattern, "{title}");
	CHECK(!settings.renameUnderscores && settings.apiKey.empty());

	ParseSettings("# paperboy\nemail = reader@example.org   # for the polite pool\nrename = yes\nrename_pattern = {year}-{title}\n"
		"unpaywall = off\nmax_pages=5\nlocal_only = true\nrename_underscores = yes\napi_key = abc123\nbogus line\nunknown = 1\n", &settings);
	CHECK_EQ(settings.email, "reader@example.org");
	CHECK(settings.rename);
	CHECK(settings.renameUnderscores);
	CHECK_EQ(settings.apiKey, "abc123");
	CHECK_EQ(settings.renamePattern, "{year}-{title}");
	CHECK(!settings.unpaywall);
	CHECK(settings.maxPages == 5);
	CHECK(settings.localOnly);

	ParseSettings("email = not an address\nmax_pages = 500\nrename = maybe\napi_key = has space\n", &settings);
	CHECK_EQ(settings.apiKey, "abc123");
	CHECK_EQ(settings.email, "reader@example.org");
	CHECK(settings.maxPages == 5);
	CHECK(settings.rename);

	// the other sources: all on, each can be switched off
	CHECK(settings.semanticScholar && settings.dblp && settings.arxiv);
	ParseSettings("dblp = no\nsemantic_scholar = off\n", &settings);
	CHECK(!settings.dblp && !settings.semanticScholar && settings.arxiv);

	// the thumbnail of the title page: on by default
	CHECK(settings.thumbnail);
	ParseSettings("thumbnail = no\n", &settings);
	CHECK(!settings.thumbnail);
	CHECK(ValidateSetting("thumbnail", "yes") && !ValidateSetting("thumbnail", "maybe"));
	// its size: large (800 px, as it always was) unless the settings say small or medium
	CHECK(settings.thumbnailSize == "large" && ThumbnailSide(settings.thumbnailSize) == 800);
	ParseSettings("thumbnail_size = Medium\n", &settings);
	CHECK(settings.thumbnailSize == "medium" && ThumbnailSide("medium") == 640 && ThumbnailSide("small") == 320);
	ParseSettings("thumbnail_size = huge\n", &settings);
	CHECK(settings.thumbnailSize == "medium");
	CHECK(ValidateSetting("thumbnail_size", "small") && !ValidateSetting("thumbnail_size", "huge"));
	// cited works without an id are found by their title: on by default
	CHECK(settings.titleMatch);
	ParseSettings("title_match = no\n", &settings);
	CHECK(!settings.titleMatch);
	CHECK(ValidateSetting("title_match", "no") && !ValidateSetting("title_match", "sometimes"));

	// topics and labels from the classification and the keywords: on by default
	CHECK(settings.topics);
	ParseSettings("topics = no\n", &settings);
	CHECK(!settings.topics);
	CHECK(ValidateSetting("topics", "yes") && !ValidateSetting("topics", "some"));

	// a cited paper is downloaded only after asking, by default
	CHECK_EQ(settings.download, "ask");
	ParseSettings("download = never\n", &settings);
	CHECK_EQ(settings.download, "never");
	ParseSettings("download = perhaps\n", &settings);
	CHECK_EQ(settings.download, "never");	// (not a value: it stays)
	ParseSettings("download = always\n", &settings);
	CHECK_EQ(settings.download, "always");
	CHECK(ValidateSetting("download", "ask") && !ValidateSetting("download", "yes"));

	// the authors: all of them (the first ten) by default
	CHECK_EQ(settings.authors, "all");
	CHECK(settings.maxAuthors == 10);
	ParseSettings("authors = orcid\n", &settings);
	CHECK_EQ(settings.authors, "orcid");
	ParseSettings("authors = no\n", &settings);
	CHECK_EQ(settings.authors, "no");
	ParseSettings("authors = maybe\n", &settings);
	CHECK_EQ(settings.authors, "no");		// (not a value: it stays)
	ParseSettings("authors = all\n", &settings);
	CHECK_EQ(settings.authors, "all");
	CHECK(settings.affiliations);
	ParseSettings("affiliations = no\n", &settings);
	CHECK(!settings.affiliations);
	CHECK(ValidateSetting("affiliations", "yes") && !ValidateSetting("affiliations", "maybe"));

	// the most authors and asking which paper if several are found are settings of SEN that all plugins share, not of the file: the application sets them (see sen::plugins::LoadSharedSettings)
	CHECK(settings.choose);
	ParseSettings("choose = no\nmax_authors = 3\n", &settings);
	CHECK(settings.choose && settings.maxAuthors == 10);

	CHECK(LooksLikeEmail("a@b.org"));
	CHECK(!LooksLikeEmail("a@b"));
	CHECK(!LooksLikeEmail("@b.org"));
	CHECK(!LooksLikeEmail("a b@c.org"));
	CHECK(ParseBool("YES", false) && !ParseBool("No", true) && ParseBool("?", true));
}


static void
TestTitleAndApi()
{
	CHECK_EQ(NormalizeTitle("  Deep Learning: A Review!  "), "deep learning a review");
	CHECK(TitleSimilarity("Deep learning", "DEEP LEARNING.") > 0.99);
	CHECK(TitleSimilarity("Deep learning", "Shallow thinking") == 0);
	CHECK(TitleSimilarity("", "x") == 0);

	// a DOI of a later page is the paper of the file only if the first page says the title of that work
	CHECK(TitleIsIn("Preprint\nBERT: Pre-training of Deep\nBidirectional Transformers\nJacob Devlin", "BERT: Pre-training of deep bidirectional transformers"));
	CHECK(!TitleIsIn("A paper on language models\nLanguage models have grown (Devlin et al., 2019).", "BERT: Pre-training of deep bidirectional transformers"));
	CHECK(!TitleIsIn("on deep learning methods", "Deep learning"));
	CHECK(!TitleIsIn("the art of the matter", "art of the mat"));
	CHECK(!TitleIsIn("anything", ""));

	CHECK(LooksLikeTitle("Semantic Integration of Biodiversity Data"));
	CHECK(!LooksLikeTitle("Microsoft Word - draft_v3.docx"));
	CHECK(!LooksLikeTitle("paper.pdf"));
	CHECK(!LooksLikeTitle("Untitled"));
	CHECK(!LooksLikeTitle("Slide 1"));
	CHECK(!LooksLikeTitle("Introduction"));
	CHECK(!LooksLikeTitle("final version of the draft.tex"));
	CHECK(!LooksLikeTitle(""));

	CHECK_EQ(UrlEncode("a b&c/d"), "a%20b%26c%2Fd");
	CHECK_EQ(UrlEncode("a b/c", "/"), "a%20b/c");
	CHECK_EQ(OpenAlexWorkUrl("10.1038/nature14539", {}), "https://api.openalex.org/works/https://doi.org/10.1038/nature14539");
	CHECK_EQ(OpenAlexWorkUrl("10.1002/(sici)1097:8", {"me@example.org", ""}),
		"https://api.openalex.org/works/https://doi.org/10.1002/(sici)1097:8?mailto=me%40example.org");
	// (a paper that has no DOI is asked for by its id)
	CHECK_EQ(OpenAlexWorkByIdUrl("W4312206005", {}), "https://api.openalex.org/works/W4312206005");
	CHECK_EQ(OpenAlexWorkByIdUrl("W1", {"me@example.org", ""}), "https://api.openalex.org/works/W1?mailto=me%40example.org");
	CHECK_EQ(OpenAlexSearchUrl("Deep, learning | a: review", {}),
		"https://api.openalex.org/works?search=Deep%20%20learning%20%20%20a%20%20review&per-page=5&select=id,doi,title,publication_year,is_retracted");
	CHECK_EQ(OpenAlexBatchUrl({"W1", "W2"}, {}),
		"https://api.openalex.org/works?filter=openalex:W1%7CW2&per-page=2&select=id,doi,title,publication_year,is_retracted");
	std::vector<std::string> many;
	for (int i = 0; i < 80; i++)
		many.push_back("W" + std::to_string(i));
	CHECK(OpenAlexBatchUrl(many, {}).find("per-page=50") != std::string::npos);
	CHECK_EQ(OpenAlexWorkUrl("10.1/abc", {"me@example.org", "k3y"}),
		"https://api.openalex.org/works/https://doi.org/10.1/abc?mailto=me%40example.org&api_key=k3y");
	CHECK_EQ(OpenAlexSearchUrl("x", {"", "k3y"}), "https://api.openalex.org/works?search=x&per-page=5&select=id,doi,title,publication_year,is_retracted&api_key=k3y");
	CHECK_EQ(UnpaywallUrl("10.1038/nature14539", "me@example.org"), "https://api.unpaywall.org/v2/10.1038/nature14539?email=me%40example.org");
	CHECK_EQ(UserAgent(""), "paperboy/0.1 (SEN Labs; sen-labs.org)");
	CHECK_EQ(UserAgent("me@example.org"), "paperboy/0.1 (mailto:me@example.org)");
}


/** what later notices say of a work (the record of Crossref) */
static void
TestUpdates()
{
	CHECK_EQ(CrossrefWorkUrl("10.1016/s0140-6736(97)11096-0"), "https://api.crossref.org/works/10.1016/s0140-6736%2897%2911096-0");

	UpdateRecord work;
	CHECK(ParseCrossrefUpdates(ReadFixture("crossref-retracted.json"), &work));
	CHECK_EQ(work.doi, "10.1016/s0140-6736(97)11096-0");
	CHECK(work.title.find("Ileal-lymphoid-nodular") != std::string::npos);
	CHECK(work.updates.empty());
	CHECK(work.updatedBy.size() == 2u);
	if (work.updatedBy.size() != 2u)
		return;
	CHECK_EQ(work.updatedBy[0].type, "correction");
	CHECK_EQ(work.updatedBy[0].date, "2004-03-06");
	CHECK_EQ(work.updatedBy[1].doi, "10.1016/s0140-6736(10)60175-4");
	CHECK_EQ(work.updatedBy[1].type, "retraction");
	CHECK_EQ(work.updatedBy[1].label, "Retraction");
	CHECK_EQ(work.updatedBy[1].date, "2010-02-06");

	UpdateRecord notice;
	CHECK(ParseCrossrefUpdates(ReadFixture("crossref-notice.json"), &notice));
	CHECK(notice.updatedBy.empty());
	CHECK(notice.updates.size() == 1u);
	CHECK_EQ(notice.updates[0].doi, work.doi);
	CHECK(notice.year == 2010);

	// named twice (publisher and Retraction Watch) is once; types with a dash; a record without updates
	UpdateRecord twice;
	CHECK(ParseCrossrefUpdates(R"({"message":{"DOI":"10.1000/work","updated-by":[{"DOI":"10.1000/notice","type":"retraction"},{"DOI":"10.1000/NOTICE","type":"retraction"},)"
		R"({"DOI":"10.1000/concern","type":"expression-of-concern","updated":{"date-parts":[[2020]]}},{"type":"correction"}]}})", &twice));
	CHECK(twice.updatedBy.size() == 2u);
	if (twice.updatedBy.size() == 2u) {
		CHECK_EQ(twice.updatedBy[1].type, "expression_of_concern");
		CHECK_EQ(twice.updatedBy[1].date, "2020");
	}
	CHECK(!ParseCrossrefUpdates("Resource not found.", &twice));
	CHECK(!ParseCrossrefUpdates(R"({"message":{}})", &twice));

	CHECK(KindOf("withdrawal") == UpdateKind::kRetraction);
	CHECK(KindOf("erratum") == UpdateKind::kRevision);
	CHECK(KindOf("new_version") == UpdateKind::kSupersession);
	CHECK(KindOf("something") == UpdateKind::kOther);
	CHECK_EQ(StatusOf("partial_retraction"), "corrected");
	CHECK_EQ(StatusOf("expression_of_concern"), "expression of concern");
	CHECK_EQ(StatusOf("something"), "");
	CHECK(StatusRank("retracted") > StatusRank("expression of concern"));
	CHECK(StatusRank("expression of concern") > StatusRank("superseded"));
	CHECK(StatusRank("superseded") > StatusRank("corrected"));
	CHECK(StatusRank("corrected") > StatusRank(""));

	// the cited works: which can be asked about, and how the retracted ones are marked
	std::vector<CitedWork> cited(5);
	cited[0].entry.doi = "10.1000/bad-work";
	cited[1].entry.arxivId = "1706.03762";
	cited[2].entry.title = "no identifier";
	cited[3].entry.doi = "10.1000/bad-work";
	cited[4].entry.doi = "10.1000/a,b";
	const std::vector<std::string> dois = DoisToCheck(cited);
	CHECK(dois.size() == 2u);
	CHECK_EQ(dois.size() == 2u ? dois[1] : std::string(), "10.48550/arxiv.1706.03762");
	CHECK_EQ(OpenAlexRetractedUrl({"10.1000/a", "10.1000/b"}, {}),
		"https://api.openalex.org/works?filter=doi:10.1000%2Fa%7C10.1000%2Fb,is_retracted:true&per-page=2&select=id,doi");
	CHECK(MarkRetracted({"10.1000/bad-work"}, &cited) == 2u);
	CHECK(cited[0].retracted && cited[3].retracted && !cited[1].retracted && !cited[2].retracted);
	// the marks of publishers in titles
	for (const char* marked : {"RETRACTED: A study", "RETRACTED ARTICLE: A study", "RETRACTED CHAPTER: A study", "RETRACTED - A study", "RETRACTED\xE2\x80\x94" "A study",
			"[Retracted] A study", "[RETRACTED ARTICLE] A study", "(Retracted) A study", "[Retracted]: A study", "A study (Retracted)", "A study [retracted article]", "A study (retracted)"}) {
		CHECK(SaysRetracted(marked));
		CHECK_EQ(PlainTitle(marked), "A study");
		CHECK_EQ(RetractedName(marked), "A study (retracted)");
	}
	// ("Retracted:" is also how notices are named: stripped only where the work is known to be retracted)
	for (const char* notice : {"Retraction: A study", "Retraction\xE2\x80\x94" "A study", "Retraction - A study", "RETRACTION: A study", "Retraction Note: A study",
			"Retraction notice: A study", "Notice of Retraction: A study", "Retraction notice to \"A study\" [Journal 5 (2010) 1-2]",
			"Retraction notice to \xE2\x80\x9C" "A study\xE2\x80\x9D", "Retraction of: A study", "Retracted: A study", "Retraction: RETRACTED: A study"})
		CHECK_EQ(PlainNoticeTitle(notice), "A study");
	for (const char* title : {"Retraction of an interpretation", "Retraction watch and the record", "A study", "Retraction:", "Correction: A study", "Retractions: a survey"})
		CHECK_EQ(PlainNoticeTitle(title), title);
	CHECK(!SaysRetracted("Retracted: A study"));
	CHECK_EQ(PlainTitle("Retracted: A study"), "A study");
	for (const char* plain : {"Retracted science and the citation index", "Retracted articles: a survey", "Retracted-article analysis", "Retraction: A study",
			"Retraction\xE2\x80\x94" "A study", "A study of retracted articles", "Data (retracted and corrected) in journals", "RETRACTED", "(Retracted)", "A study (2001)"}) {
		CHECK(!SaysRetracted(plain));
		CHECK_EQ(PlainTitle(plain), plain);
	}
	const std::vector<Reference> listed = ParseOpenAlexList(R"({"results":[{"id":"https://openalex.org/W2","doi":"https://doi.org/10.1000/Bad-Work","is_retracted":true}]})");
	CHECK(listed.size() == 1u && listed[0].retracted && listed[0].doi == "10.1000/bad-work");
	const std::vector<Reference> marked = ParseOpenAlexList(R"({"results":[{"id":"https://openalex.org/W3","title":"RETRACTED ARTICLE: A study","is_retracted":false}]})");
	CHECK(marked.size() == 1u && marked[0].retracted && marked[0].title == "A study");
	Paper named;
	CHECK(ParseOpenAlexWork(R"({"id":"https://openalex.org/W1","title":"RETRACTED: A study","is_retracted":true})", &named));
	CHECK(named.retracted && named.title == "A study");
	named.authors.push_back({});
	named.authors.back().name = "Jane Doe";
	named.year = 2001;
	CHECK_EQ(BuildFileName("{title}_{first_author}_{year}", named, ".pdf", false), "A study (retracted)_Doe_2001.pdf");
	CHECK_EQ(BuildFileName("{title}", named, ".pdf", true), "A_study_(retracted).pdf");
	named.title = std::string(200, 'x');
	CHECK(BuildFileName("{title}", named, ".pdf", false).find(" (retracted).pdf") != std::string::npos);

	Paper retracted;
	CHECK(ParseOpenAlexWork(R"({"id":"https://openalex.org/W1","title":"x","is_retracted":true})", &retracted));
	CHECK(retracted.retracted);
}


/** the places that DOIs come from, and how hits are scored for the choice between several papers */
static void
TestChoice()
{
	CHECK_EQ(SourceOfDoi("10.48550/arxiv.1706.03762"), "arXiv");
	CHECK_EQ(SourceOfDoi("10.48550/ARXIV.1706.03762"), "arXiv");
	CHECK_EQ(SourceOfDoi("10.1101/2020.03.22.002386"), "bioRxiv/medRxiv");
	CHECK_EQ(SourceOfDoi("10.5281/zenodo.1234"), "Zenodo");
	CHECK_EQ(SourceOfDoi("10.1038/nature14539"), "Publisher");
	CHECK_EQ(SourceOfDoi("10.1038"), "Publisher");		// (no slash: the registrant alone)
	CHECK_EQ(SourceOfDoi(""), "");

	// the best is the one that is most like the title, then the one that the service ranked higher
	CHECK(ScoreHit(1.0, 3, 5, 2017) > ScoreHit(0.9, 0, 5, 2017));
	CHECK(ScoreHit(0.9, 0, 5, 2017) > ScoreHit(0.9, 2, 5, 2017));
	CHECK(ScoreHit(0.9, 2, 5, 2017) > ScoreHit(0.9, 2, 5, 0));		// (says its year)
	CHECK(ScoreHit(1.0, 0, 5, 2017) <= 1.0 + 1e-9);
	CHECK(ScoreHit(0.0, 4, 5, 0) >= 0.0);
	CHECK(ScoreHit(7.0, -3, 1, 0) <= 1.0 + 1e-9);				// (out of range is cut)
	CHECK(ScoreHit(-1.0, 99, 1, 0) >= 0.0);
}

static void
TestSources()
{
	// the addresses
	CHECK_EQ(ArxivIdUrl("1706.03762"), "https://export.arxiv.org/api/query?id_list=1706.03762&max_results=1");
	CHECK_EQ(ArxivIdUrl("hep-th/9901001"), "https://export.arxiv.org/api/query?id_list=hep-th/9901001&max_results=1");
	CHECK_EQ(ArxivSearchUrl("Deep \"learning\""), "https://export.arxiv.org/api/query?search_query=ti%3A%22Deep%20%20learning%20%22&max_results=5");
	CHECK(SemanticScholarSearchUrl("A b").find("paper/search?query=A%20b&limit=5&fields=title,year,") != std::string::npos);
	CHECK_EQ(DblpSearchUrl("A b"), "https://dblp.org/search/publ/api?q=A%20b&format=json&h=5");

	// arXiv: a search, with a title that the feed breaks into lines
	std::vector<Paper> papers;
	CHECK(ParseArxivFeed(ReadFixture("arxiv-search.xml"), &papers));
	CHECK(papers.size() == 2 || papers.size() == 1);
	CHECK(!papers.empty());
	if (!papers.empty()) {
		const Paper& paper = papers.front();
		CHECK_EQ(paper.title, "Attention Is All You Need");
		CHECK_EQ(paper.arxivId, "1706.03762");
		CHECK_EQ(paper.doi, "10.48550/arxiv.1706.03762");
		CHECK_EQ(paper.service, "arxiv");
		CHECK_EQ(paper.type, "preprint");
		CHECK_EQ(paper.date, "2017-06-12");
		CHECK(paper.year == 2017);
		CHECK(paper.authors.size() == 8);
		CHECK_EQ(paper.authors.front().name, "Ashish Vaswani");
		CHECK(paper.abstract.find("The dominant sequence transduction models") == 0);
		CHECK(paper.abstract.find('\n') == std::string::npos);
		// (the categories are the classification: topics, by their names)
		CHECK(paper.keywords.empty());
		CHECK(paper.topics.size() == 2);
		CHECK_EQ(paper.topics.front(), "Computation and Language");
		CHECK(paper.isOa);
		CHECK_EQ(paper.oaStatus, "green");
		CHECK(paper.locations.size() == 1);
		CHECK_EQ(paper.locations.front().pdfUrl, "https://arxiv.org/pdf/1706.03762v7");
		CHECK_EQ(paper.locations.front().landingUrl, "https://arxiv.org/abs/1706.03762");
		CHECK_EQ(paper.venue, "arXiv");
	}

	// arXiv: an old identifier, the journal reference and the DOI of the journal
	papers.clear();
	CHECK(ParseArxivFeed(ReadFixture("arxiv-id-old.xml"), &papers));
	CHECK(papers.size() == 1);
	if (papers.size() == 1) {
		CHECK_EQ(papers.front().arxivId, "hep-th/9711200");
		CHECK_EQ(papers.front().doi, "10.1023/a:1026654312961");
		CHECK_EQ(papers.front().venue, "Adv.Theor.Math.Phys.2:231-252,1998");
	}

	// arXiv: an answer that is no feed, and a feed without a paper (its only entry is an error)
	papers.clear();
	CHECK(!ParseArxivFeed("<html>Making sure you are not a bot</html>", &papers));
	CHECK(ParseArxivFeed("<feed><entry><id>http://arxiv.org/api/errors#incorrect_id_format</id><title>Error</title></entry></feed>", &papers));
	CHECK(papers.empty());
	papers.clear();
	CHECK(ParseArxivFeed("<feed><entry><id>http://arxiv.org/abs/2001.00001v2</id><title>A &amp; B &lt;C&gt; &#945;</title><author><name>X Y</name></author></entry></feed>", &papers));
	CHECK(papers.size() == 1);
	if (papers.size() == 1) {
		CHECK_EQ(papers.front().title, "A & B <C> \xCE\xB1");
		CHECK_EQ(papers.front().arxivId, "2001.00001");
	}

	// Semantic Scholar
	papers.clear();
	CHECK(ParseSemanticScholarSearch(ReadFixture("semanticscholar-search.json"), &papers));
	CHECK(papers.size() == 2);
	if (papers.size() == 2) {
		const Paper& open = papers[0];
		CHECK_EQ(open.title, "Attention is All you Need");
		CHECK_EQ(open.service, "semanticscholar");
		CHECK_EQ(open.arxivId, "1706.03762");
		CHECK_EQ(open.doi, "10.48550/arxiv.1706.03762");		// (the preprint has a DOI of DataCite)
		CHECK_EQ(open.type, "article");				// (the first of its types)
		CHECK_EQ(open.date, "2017-06-12");
		CHECK_EQ(open.venue, "Neural Information Processing Systems");
		CHECK(open.abstract.find('\n') == std::string::npos);
		CHECK(open.authors.size() == 2 && open.citedByCount == 150000);
		CHECK(open.isOa && open.oaStatus == "green" && open.locations.size() == 1);
		CHECK_EQ(open.locations.front().pdfUrl, "https://arxiv.org/pdf/1706.03762");

		const Paper& closed = papers[1];
		CHECK_EQ(closed.doi, "10.1007/978-3-031-12345-6_7");
		CHECK_EQ(closed.date, "2022");
		CHECK(!closed.isOa && closed.oaStatus == "closed" && closed.locations.empty());
		CHECK_EQ(closed.type, "proceedings-article");
		CHECK(closed.abstract.empty());
	}
	papers.clear();
	CHECK(!ParseSemanticScholarSearch("{\"message\": \"Too Many Requests.\", \"code\": \"429\"}", &papers));
	CHECK(!ParseSemanticScholarSearch("<html></html>", &papers));

	// DBLP
	papers.clear();
	CHECK(ParseDblpSearch(ReadFixture("dblp-search.json"), &papers));
	CHECK(papers.size() == 3);
	if (papers.size() == 3) {
		CHECK_EQ(papers[0].title, "Ontology-Mediated Neurosymbolic Constraint Acquisition");		// (no full stop)
		CHECK_EQ(papers[0].service, "dblp");
		CHECK_EQ(papers[0].type, "proceedings-article");
		CHECK_EQ(papers[0].venue, "ISWC (Workshops), NeSy");
		CHECK(papers[0].year == 2026);
		CHECK(papers[0].authors.size() == 2);
		CHECK_EQ(papers[0].authors[1].name, "Wei Wang");		// (DBLP's number for people of the same name is no part of it)
		CHECK_EQ(papers[0].doi, "10.1007/978-3-032-00000-0_1");
		CHECK(papers[0].isOa && papers[0].locations.size() == 1);
		CHECK_EQ(papers[0].locations.front().pdfUrl, "https://ceur-ws.org/Vol-9999/paper1.pdf");
		CHECK(papers[1].authors.size() == 1 && papers[1].authors.front().name == "Grace Single");		// (one author is no list)
		CHECK_EQ(papers[1].type, "article");
		CHECK(papers[1].doi.empty() && !papers[1].isOa && papers[1].oaStatus == "closed");
		CHECK_EQ(papers[2].type, "preprint");
	}
	papers.clear();
	CHECK(ParseDblpSearch(ReadFixture("dblp-none.json"), &papers));
	CHECK(papers.empty());
	CHECK(!ParseDblpSearch("<!doctype html><title>Making sure you're not a bot!</title>", &papers));
}


static void
TestPeople()
{
	CHECK_EQ(StripTags("<a href=\"//commons.wikimedia.org/wiki/User:X\" title=\"User:X\">Maryse &amp; Co</a>"), "Maryse & Co");
	CHECK_EQ(StripTags("plain  text"), "plain text");

	CHECK_EQ(OrcidUrl("0000-0002-9322-3515", "person"), "https://pub.orcid.org/v3.0/0000-0002-9322-3515/person");
	CHECK_EQ(WikidataSearchUrl("0000-0002-9322-3515"),
		"https://www.wikidata.org/w/api.php?action=query&list=search&srsearch=haswbstatement%3AP496%3D0000-0002-9322-3515&format=json");
	CHECK(WikidataEntityUrl("Q3572699").find("ids=Q3572699&props=claims%7Cdescriptions") != std::string::npos);
	CHECK(CommonsImageUrl("A b.jpg").find("titles=File%3AA%20b.jpg&prop=imageinfo") != std::string::npos);

	PersonData person;
	CHECK(ParseOrcidPerson(ReadFixture("orcid-person.json"), &person));
	CHECK_EQ(person.name, "Yoshua Bengio");
	CHECK_EQ(person.givenName, "Yoshua");
	CHECK_EQ(person.familyName, "Bengio");
	CHECK_EQ(person.orcid, "0000-0002-9322-3515");
	CHECK(person.biography.find("professeur titulaire") != std::string::npos);
	CHECK_EQ(person.homepage, "http://www.iro.umontreal.ca/~bengioy");
	CHECK(person.sameAs.size() == 1 && person.sameAs[0] == "https://orcid.org/0000-0002-9322-3515");
	CHECK(!ParseOrcidPerson("<html></html>", &person));
	CHECK(!ParseOrcidPerson("{\"error\": \"not found\"}", &person));

	CHECK(ParseOrcidEmployments(ReadFixture("orcid-employments.json"), &person));
	CHECK(person.jobTitle.find(", ") != std::string::npos);
	CHECK(person.jobTitle.find("Professeur titulaire") == 0);
	CHECK(person.jobTitle.find("Montr") != std::string::npos);
	CHECK(!ParseOrcidEmployments("[]", &person));
	CHECK(person.employments.size() == 1);
	if (!person.employments.empty()) {
		const Employment& job = person.employments[0];
		CHECK_EQ(job.rorId, "0161xgx34");
		CHECK_EQ(job.country, "CA");
		CHECK_EQ(job.role, "Professeur titulaire");
		CHECK_EQ(job.since, "1993-09-01");
		CHECK(job.until.empty());
		CHECK(job.department.find("DIRO") != std::string::npos);
	}
	CHECK_EQ(BareRorId("https://ror.org/04d836q62"), "04d836q62");
	CHECK_EQ(BareRorId(" ror.org/04d836q62 "), "04d836q62");
	CHECK(BareRorId("https://grid.ac/institutes/grid.5801.c").empty());
	CHECK(BareRorId("Q123").empty());

	std::string qid;
	CHECK(ParseWikidataSearch(ReadFixture("wikidata-search.json"), &qid));
	CHECK_EQ(qid, "Q3572699");
	CHECK(!ParseWikidataSearch("{\"query\":{\"search\":[]}}", &qid));
	CHECK(!ParseWikidataSearch("{\"query\":{\"search\":[{\"title\":\"Property:P496\"}]}}", &qid));

	CHECK(ParseWikidataEntity(ReadFixture("wikidata-entity.json"), "Q3572699", &person));
	CHECK_EQ(person.wikidataId, "Q3572699");
	CHECK_EQ(person.photoFile, "Yoshua Bengio 2019 cropped.jpg");
	CHECK_EQ(person.birthDate, "1964-03-05");
	CHECK(person.biography.find("professeur titulaire") != std::string::npos);		// (what the person says stays: Wikidata only fills what is missing)
	CHECK_EQ(person.homepage, "http://www.iro.umontreal.ca/~bengioy");
	CHECK(std::find(person.sameAs.begin(), person.sameAs.end(), "https://www.wikidata.org/wiki/Q3572699") != person.sameAs.end());
	CHECK(std::find(person.sameAs.begin(), person.sameAs.end(), "https://en.wikipedia.org/wiki/Yoshua_Bengio") != person.sameAs.end());
	CHECK(!ParseWikidataEntity(ReadFixture("wikidata-entity.json"), "Q1", &person));

	// without a biography at ORCID, the description of Wikidata is the one
	PersonData bare;
	CHECK(ParseWikidataEntity(ReadFixture("wikidata-entity.json"), "Q3572699", &bare));
	CHECK_EQ(bare.biography, "Canadian computer scientist (born 1964)");
	CHECK_EQ(bare.name, "Yoshua Bengio");

	CHECK(ParseCommonsImage(ReadFixture("commons-image.json"), &person));
	CHECK(person.photoUrl.find("https://thumb.wikimedia.org/") == 0);
	CHECK_EQ(person.photoLicense, "CC BY 4.0");
	CHECK_EQ(person.photoCredit, "Maryse Boyce");
	CHECK(person.photoPage.find("commons.wikimedia.org/wiki/File:") != std::string::npos);
	CHECK(!ParseCommonsImage("{\"query\":{\"pages\":{\"-1\":{\"title\":\"File:Nope.jpg\",\"missing\":\"\"}}}}", &person));
}


static void
TestTerms()
{
	// arXiv categories by name; one that is not known keeps its code
	CHECK_EQ(ArxivCategoryName("cs.CL"), "Computation and Language");
	CHECK_EQ(ArxivCategoryName("stat.ML"), "Statistics: Machine Learning");
	CHECK_EQ(ArxivCategoryName("cs.ZZ"), "cs.ZZ");

	// no blanks, none twice (as letters), the limit counts what is kept
	const std::vector<std::string> clean = CleanTerms({"  Deep   Learning ", "", "deep learning", "Neural networks", "Graphs"}, 2);
	CHECK(clean.size() == 2);
	if (clean.size() == 2) {
		CHECK_EQ(clean[0], "Deep Learning");
		CHECK_EQ(clean[1], "Neural networks");
	}
	CHECK(CleanTerms({"a", "b"}, 0).empty());

	// the classification: a keyword that is a topic, too, is the topic only; the limit counts per list
	{
		Paper classified;
		classified.topics = {"Deep Learning", "Graphs", "Third"};
		classified.keywords = {"deep  learning", "Kernels", "graphs", "More"};
		std::vector<std::string> topics, labels;
		ClassificationTerms(classified, 2, &topics, &labels);
		CHECK(topics.size() == 2);
		// (the limit is applied first: of "deep learning" and "Kernels", the first is the topic)
		CHECK(labels.size() == 1);
		if (labels.size() == 1)
			CHECK_EQ(labels[0], "Kernels");
	}

	// the subject: topics first, a keyword that is a topic is once
	Paper paper;
	paper.topics = {"Machine Learning", "Computation and Language"};
	paper.keywords = {"machine learning", "attention", "Transformers"};
	const std::vector<std::string> subject = SubjectTerms(paper);
	CHECK(subject.size() == 4);
	if (subject.size() == 4) {
		CHECK_EQ(subject[0], "Machine Learning");
		CHECK_EQ(subject[2], "attention");
	}
	CHECK(SubjectTerms(Paper()).empty());
}


static void
TestSettingsForm()
{
	std::string reason;
	CHECK(ValidateSetting("email", "reader@example.org"));
	CHECK(ValidateSetting("email", ""));						// (clears it)
	CHECK(!ValidateSetting("email", "no address", &reason) && !reason.empty());
	CHECK(ValidateSetting("api_key", "abc123"));
	CHECK(!ValidateSetting("api_key", "has space"));
	CHECK(!ValidateSetting("api_key", "a=b"));
	CHECK(!ValidateSetting("email", "a@b.c # comment"));		// (a # would end the line)
	CHECK(!ValidateSetting("max_authors", "10") && !ValidateSetting("choose", "yes"));		// (shared by all plugins now)
	CHECK(ValidateSetting("max_pages", "20") && !ValidateSetting("max_pages", "21"));
	CHECK(ValidateSetting("authors", "orcid") && ValidateSetting("authors", "ALL") && !ValidateSetting("authors", "maybe"));
	CHECK(ValidateSetting("rename", "yes") && ValidateSetting("rename", "off") && !ValidateSetting("rename", "maybe"));
	CHECK(!ValidateSetting("rename_pattern", ""));
	CHECK(ValidateSetting("rename_pattern", "{year}-{title}"));
	CHECK(!ValidateSetting("colour", "red", &reason) && reason == "no such setting");

	// what is written is what ParseSettings reads, and the rest of the file stays
	const std::string text = "# paperboy\nemail = old@example.org   # for the polite pool\nrename = yes\nunknown = kept\n";
	const std::string changed = UpdateSettingsText(text, {{"email", "new@example.org"}, {"rename", "no"}, {"max_pages", "5"}});
	CHECK(changed.find("# paperboy\n") == 0);
	CHECK(changed.find("email = new@example.org # for the polite pool\n") != std::string::npos);
	CHECK(changed.find("rename = no\n") != std::string::npos);
	CHECK(changed.find("unknown = kept\n") != std::string::npos);
	CHECK(changed.find("max_pages = 5\n") != std::string::npos);			// (a key without a line is added)
	Settings settings;
	ParseSettings(changed, &settings);
	CHECK(settings.email == "new@example.org" && !settings.rename && settings.maxPages == 5);
	// a text without a final line break, and an empty file
	CHECK(UpdateSettingsText("rename = yes", {{"rename", "no"}}) == "rename = no\n");
	CHECK(UpdateSettingsText("", {{"dblp", "no"}}) == "dblp = no\n");
	// a comment line that names a key is not the key
	CHECK(UpdateSettingsText("# email = x\n", {{"email", "a@b.c"}}) == "# email = x\nemail = a@b.c\n");
}

static void
TestAffiliations()
{
	auto place = [](const char* name, const char* ror, const char* country, const char* type) {
		Affiliation a;
		a.name = name;
		a.rorId = ror;
		a.country = country;
		a.type = type;
		return a;
	};
	auto job = [](const char* organization, const char* ror, const char* role, const char* since, const char* until) {
		Employment e;
		e.organization = organization;
		e.rorId = ror;
		e.role = role;
		e.since = since;
		e.until = until;
		return e;
	};

	// the paper names two institutions; one of them has no id, which is no institution
	std::vector<Affiliation> named = {place("Université de Montréal", "0161xgx34", "CA", "education"), place("Mila", "", "CA", "nonprofit"),
		place("Meta (United States)", "01zbnvs85", "US", "company")};
	std::vector<Stay> stays = PlanAffiliations(named, {});
	CHECK(stays.size() == 2);
	if (stays.size() == 2) {
		CHECK_EQ(stays[0].rorId, "0161xgx34");
		CHECK_EQ(stays[0].type, "Education");
		CHECK(stays[0].since.empty() && stays[0].until.empty() && !stays[0].fromEmployment && stays[0].namedByPaper);
		CHECK_EQ(stays[1].name, "Meta (United States)");
	}

	// ORCID dates an institution of the paper (two positions are two stays), adds where the person is now, and leaves the past elsewhere out
	std::vector<Employment> jobs = {job("Université de Montréal", "0161xgx34", "Assistant professor", "1993-09", "2001"),
		job("Université de Montréal", "0161xgx34", "Professeur titulaire", "2001", ""),
		job("Old Lab", "05tqq2q94", "Student", "1985", "1990"),
		job("Samsung", "04w3jy968", "Advisor", "2022-01-15", ""),
		job("No Register", "", "Guest", "2020", "")};
	jobs[1].department = "DIRO";
	stays = PlanAffiliations(named, jobs);
	CHECK(stays.size() == 4);		// two in Montreal, Meta without dates, Samsung (now)
	if (stays.size() == 4) {
		CHECK(stays[0].fromEmployment && stays[0].role == "Assistant professor" && stays[0].until == "2001");
		CHECK(stays[1].role == "Professeur titulaire" && stays[1].until.empty() && stays[1].note == "DIRO");
		CHECK(stays[0].namedByPaper && stays[1].namedByPaper && stays[2].namedByPaper && !stays[3].namedByPaper);		// (Samsung is where the person is now, not where the paper comes from)
		CHECK_EQ(stays[1].type, "Education");		// (what the paper knows of the institution stays)
		CHECK(!stays[2].fromEmployment && stays[2].rorId == "01zbnvs85");
		CHECK(stays[3].rorId == "04w3jy968" && stays[3].since == "2022-01-15" && stays[3].type.empty());
	}

	// the paper names no institution (a recent paper often has none at OpenAlex): the employments that cover the day of the paper are where it comes from
	std::vector<Employment> recent = {job("St. Poelten", "0123abc45", "Researcher", "2021-03", ""),
		job("Vienna", "0456def78", "Postdoc", "2019", "2026-12"),		// (over now, but it was the employer when the paper came out)
		job("Graz", "0789ghi12", "Student", "2015", "2020"),			// (over before the paper: not a stay)
		job("Linz", "0aaabbb34", "Guest", "2027", "")};					// (begins after the paper: where the person is now)
	stays = PlanAffiliations({}, recent, "2026-09-02");
	CHECK(stays.size() == 3);
	if (stays.size() == 3) {
		CHECK(stays[0].rorId == "0123abc45" && stays[0].heldAtPublication && stays[0].ProducedPaper() && !stays[0].namedByPaper);
		CHECK(stays[1].rorId == "0456def78" && stays[1].heldAtPublication && stays[1].until == "2026-12");
		CHECK(stays[2].rorId == "0aaabbb34" && !stays[2].heldAtPublication && !stays[2].ProducedPaper());
	}
	// (without a date of the paper the old rule holds: only where the person is now)
	stays = PlanAffiliations({}, recent);
	CHECK(stays.size() == 2 && !stays[0].heldAtPublication && !stays[1].heldAtPublication);
	// (a year says the whole year: a position that begins that year was held then)
	CHECK(PlanAffiliations({}, {job("X", "0xxxxxx00", "Fellow", "2026-11", "")}, "2026").size() == 1);
	CHECK(PlanAffiliations({}, {job("X", "0xxxxxx00", "Fellow", "2026-11", "")}, "2026")[0].heldAtPublication);

	// the same twice is once; nothing at all is nothing
	CHECK(PlanAffiliations({named[0], named[0]}, {}).size() == 1);
	CHECK(PlanAffiliations({}, {}).empty());
	CHECK(InstitutionTypeText("education") == "Education" && InstitutionTypeText("").empty());
}


static void
TestConfidence()
{
	// the paper names the institution (stated), an author's dated employment covers the day (dated), an open one only began before: the order of the evidence
	paperboy::Stay named, dated, open, undated, none;
	named.namedByPaper = true;
	dated.heldAtPublication = true; dated.since = "2019"; dated.until = "2026-12";
	open.heldAtPublication = true; open.since = "2021-03";
	undated.heldAtPublication = true;
	CHECK(ProductionEvidence(named, 1) > ProductionEvidence(dated, 1));
	CHECK(ProductionEvidence(dated, 1) > ProductionEvidence(open, 1));
	CHECK(ProductionEvidence(open, 1) > ProductionEvidence(undated, 1));
	CHECK(ProductionEvidence(none, 1) == 0);

	// the paper names it and a dated employment says so, too: two sources, surer than either
	paperboy::Stay both = named;
	both.heldAtPublication = true; both.since = "2019"; both.until = "2026-12";
	CHECK(ProductionEvidence(both, 1) > ProductionEvidence(named, 1));

	// two positions on the day: each is less sure than one alone would be
	CHECK(ProductionEvidence(dated, 2) < ProductionEvidence(dated, 1));
	CHECK(ProductionEvidence(dated, 3) < ProductionEvidence(dated, 2));
	CHECK(ProductionEvidence(named, 3) == ProductionEvidence(named, 1));		// (the paper says so: no sharing)

	// four authors of a paper are at the institution with a current position: surer than one, but not as sure as four independent witnesses
	const double one = ProductionConfidence({ProductionEvidence(open, 1)});
	const double four = ProductionConfidence(std::vector<double>(4, ProductionEvidence(open, 1)));
	CHECK(four > one && four < 0.95 && one < 0.6);
	CHECK(ProductionConfidence({}) == 0);

	// the person of a paper: by the ORCID iD surer than made from the entry, and that surer than a file of the same name
	CHECK(AuthorshipConfidence(PersonMatch::kByIdentifier) > AuthorshipConfidence(PersonMatch::kCreated));
	CHECK(AuthorshipConfidence(PersonMatch::kCreated) > AuthorshipConfidence(PersonMatch::kByNameOnly));
	CHECK(AuthorshipConfidence(PersonMatch::kByIdentifier) < 1.0);

	// an affiliation that ORCID and the paper both give: surer than either alone
	paperboy::Stay job;
	job.fromEmployment = true;
	paperboy::Stay agreed = job;
	agreed.namedByPaper = true;
	CHECK(AffiliationConfidence(agreed) > AffiliationConfidence(job) && AffiliationConfidence(job) == AffiliationConfidence(named));
	CHECK(AffiliationConfidence(none) == 0);
}


static std::vector<std::string>
Pages(const std::string& text)
{
	std::vector<std::string> pages;
	size_t start = 0;
	for (size_t i = 0; i <= text.size(); i++) {
		if (i == text.size() || text[i] == '\f') {
			pages.push_back(text.substr(start, i - start));
			start = i + 1;
		}
	}
	return pages;
}

/** the citations of one entry, in the order of the text */
static std::vector<paperboy::TextCitation>
CitationsOf(const paperboy::ParsedReferences& parsed, int entry)
{
	std::vector<paperboy::TextCitation> found;
	for (const paperboy::TextCitation& citation : parsed.citations) {
		if (citation.entry == entry)
			found.push_back(citation);
	}
	return found;
}

static int
IndexOfFamily(const paperboy::ParsedReferences& parsed, const char* family, int year = 0, const char* suffix = "")
{
	for (size_t i = 0; i < parsed.entries.size(); i++) {
		const paperboy::ReferenceEntry& entry = parsed.entries[i];
		if (!entry.authors.empty() && entry.authors[0] == family && (year == 0 || entry.year == year) && entry.yearSuffix == suffix)
			return (int) i;
	}
	return -1;
}

static void
TestPinpoints()
{
	using paperboy::ParsePinpoint;
	auto pin = ParsePinpoint("p. 46");
	CHECK(pin.pageStart == 46 && pin.pageEnd == 0 && !pin.openEnded && pin.section.empty());
	pin = ParsePinpoint("p46ff");
	CHECK(pin.pageStart == 46 && pin.pageEnd == 0 && pin.openEnded);
	pin = ParsePinpoint("p. 46ff.");
	CHECK(pin.pageStart == 46 && pin.openEnded);
	pin = ParsePinpoint("p. 46f");
	CHECK(pin.pageStart == 46 && pin.pageEnd == 47 && !pin.openEnded);
	pin = ParsePinpoint("pp. 45-67");
	CHECK(pin.pageStart == 45 && pin.pageEnd == 67);
	pin = ParsePinpoint("pp. 45\xE2\x80\x93" "67");
	CHECK(pin.pageStart == 45 && pin.pageEnd == 67);
	pin = ParsePinpoint("pp. 45--7");
	CHECK(pin.pageStart == 45 && pin.pageEnd == 47);			// (the end keeps the digits it leaves out)
	pin = ParsePinpoint("pp. 1234-45");
	CHECK(pin.pageStart == 1234 && pin.pageEnd == 1245);
	pin = ParsePinpoint("page 12 to 15");
	CHECK(pin.pageStart == 12 && pin.pageEnd == 15);
	pin = ParsePinpoint("S. 12 f.");
	CHECK(pin.pageStart == 12 && pin.pageEnd == 13);
	pin = ParsePinpoint("Seite 7 bis 9");
	CHECK(pin.pageStart == 7 && pin.pageEnd == 9);
	pin = ParsePinpoint("pp. 9-3");								// (an end before the start is no range)
	CHECK(pin.pageStart == 9 && pin.pageEnd == 0);

	pin = ParsePinpoint("Sec. 3.2");
	CHECK(pin.pageStart == 0 && pin.section == "Section 3.2");
	pin = ParsePinpoint("\xC2\xA7" "3");
	CHECK_EQ(pin.section, "\xC2\xA7" "3");
	pin = ParsePinpoint("Chapter 2");
	CHECK_EQ(pin.section, "Chapter 2");
	pin = ParsePinpoint("Fig. 3");
	CHECK_EQ(pin.section, "Figure 3");
	pin = ParsePinpoint("Kap. 4");
	CHECK_EQ(pin.section, "Chapter 4");
	pin = ParsePinpoint("p. 46, Section 3");
	CHECK(pin.pageStart == 46 && pin.section == "Section 3");

	// a bare number is a page only when the caller says so (after a year: "Smith 2010: 46")
	CHECK(ParsePinpoint("46").IsEmpty());
	CHECK(ParsePinpoint("46", true).pageStart == 46);
	CHECK(ParsePinpoint("see the appendix").IsEmpty());
	CHECK(ParsePinpoint("").IsEmpty());
	CHECK(ParsePinpoint("spaces 12").IsEmpty());					// ("spaces" is no page word)
}

static void
TestFoldName()
{
	using paperboy::FoldName;
	CHECK_EQ(FoldName("M\xC3\xBCller"), "muller");
	CHECK_EQ(FoldName("\xC5\x81ukasz Kaiser"), "lukasz kaiser");
	CHECK_EQ(FoldName("O'Brien"), "obrien");
	CHECK_EQ(FoldName("O\xE2\x80\x99" "Brien"), "obrien");
	CHECK_EQ(FoldName("Stra\xC3\x9F" "e"), "strasse");
	CHECK_EQ(FoldName("  van  der   Maaten, "), "van der maaten");
	CHECK_EQ(FoldName("\xC3\x98rsted"), "orsted");
	CHECK_EQ(FoldName("\xE6\x9D\x8E"), "\xE6\x9D\x8E");			// (other scripts stay)
}

/** works on the web: the addresses that citations give, and what a page says of itself */
static void
TestSearch()
{
	using namespace paperboy;
	CHECK_EQ(ContextDevSearchBody("An \"alien\" mind", "Pachocki"), "{\"numResults\":10,\"query\":\"\\\"An alien mind\\\" Pachocki\"}");
	CHECK_EQ(MarginaliaSearchUrl("R&D: -what now?", "M\xC3\xBCller"), "https://api2.marginalia-search.com/search?query=R%20D%20what%20now%20M%C3%BCller&count=10");

	const std::vector<SearchHit> hits = ParseSearchHits("{\"results\":[{\"url\":\"https://openai.com/index/an-alien-mind/\",\"title\":\"An Alien Mind | OpenAI\","
		"\"description\":\"Jakub Pachocki reflects\"},{\"url\":\"javascript:x\",\"title\":\"no\"},{\"title\":\"no address\"},7]}", kContextDev);
	CHECK(hits.size() == 1 && hits[0].snippet == "Jakub Pachocki reflects" && hits[0].provider == kContextDev);
	CHECK(ParseSearchHits("Daily Limit Exceeded", kMarginalia).empty());
	CHECK(ParseSearchHits("{\"results\":null}", kMarginalia).empty());

	// the title is a gate: the work, with or without the name of its site; not a page about it
	CHECK(HitHasTitle("An Alien Mind | OpenAI", "An alien mind"));
	CHECK(HitHasTitle("An Alien Mind", "An alien mind"));
	CHECK(HitHasTitle("An Alien Mind - By Jakub Pachocki, Chief Scientist at OpenAI | Listen", "An alien mind"));
	CHECK(!HitHasTitle("An Alien Mind: Jakub Pachocki Warns Us - by Zvi Mowshowitz", "An alien mind"));
	CHECK(!HitHasTitle("In \xE2\x80\x9C" "An Alien Mind,\xE2\x80\x9D OpenAI\xE2\x80\x99s Chief Urges Shared Safety Bars", "An alien mind"));
	CHECK(!HitHasTitle("Xeno-Interpretability: Investigating the Alien Minds of LLMs", "An alien mind"));
	CHECK(HitHasTitle("When AI builds itself | Anthropic", "When AI builds itself: Our progress toward recursive self-improvement"));
	CHECK(!HitHasTitle("Notes", "Notes: a very particular subtitle"));
	CHECK(!HitHasTitle("Anything", ""));

	CHECK(NamesAuthor("Pachocki", {"", "Jakub Pachocki reflects on AI"}));
	CHECK(!NamesAuthor("Wu", {"Wuwei Lin and others"}));
	CHECK(!NamesAuthor("", {"Anyone"}));

	CHECK_EQ(AddressKey("https://www.Example.org/a/b/?utm_source=x#top"), AddressKey("http://example.org/a/b"));
	CHECK(AddressKey("https://example.org/a") != AddressKey("https://example.org/A"));

	CHECK_EQ(WaybackFirstCaptureUrl("https://example.org/a b"),
		"https://web.archive.org/cdx/search/cdx?url=https%3A%2F%2Fexample.org%2Fa%20b&output=json&filter=statuscode:200&fl=timestamp&limit=1");
	CHECK_EQ(ParseFirstCapture("[[\"timestamp\"],\n[\"20260906171630\"]]"), "20260906171630");
	CHECK_EQ(ParseFirstCapture("[]"), "");
	CHECK_EQ(ParseFirstCapture("<html>busy</html>"), "");

	// the original was copied first; a page that was never copied after it; one from before the cited year last; one that does not name the author after all
	std::vector<WebCandidate> candidates(5);
	const struct { const char* url; bool author; const char* captured; } given[] = { {"wiki", true, ""}, {"commentary", true, "20260907071626"},
		{"other", true, "20190101000000"}, {"original", true, "20260906171630"}, {"stranger", false, "20260901000000"} };
	for (size_t i = 0; i < 5; i++) {
		candidates[i].page.url = given[i].url;
		candidates[i].namesAuthor = given[i].author;
		candidates[i].captured = given[i].captured;
		candidates[i].rank = (int) i;
	}
	OrderCandidates(&candidates, 2026);
	std::string order;
	for (const WebCandidate& candidate : candidates)
		order += candidate.page.url + " ";
	CHECK_EQ(order, "original commentary wiki other stranger ");

	Settings settings;
	ParseSettings("context_dev_key = ctxt_secret_Ab1+/=\nmarginalia_key = public\n", &settings);
	CHECK(settings.contextDevKey == "ctxt_secret_Ab1+/=" && settings.marginaliaKey == "public");
	ParseSettings("context_dev_key = has space\n", &settings);
	CHECK_EQ(settings.contextDevKey, "ctxt_secret_Ab1+/=");
	CHECK(ValidateSetting("marginalia_key", ""));
	CHECK(!ValidateSetting("marginalia_key", "a b"));
	CHECK(Settings().contextDevKey.empty() && Settings().marginaliaKey.empty());

	// a provider is asked if it is switched on; Marginalia also needs its key, Context.dev does not
	Settings asked;
	CHECK(!asked.AsksContextDev() && !asked.AsksMarginalia());
	ParseSettings("context_dev = yes\nmarginalia = yes\n", &asked);
	CHECK(asked.AsksContextDev() && !asked.AsksMarginalia());
	ParseSettings("marginalia_key = public\ncontext_dev = no\n", &asked);
	CHECK(!asked.AsksContextDev() && asked.AsksMarginalia());
	CHECK(ValidateSetting("context_dev", "true") && ValidateSetting("marginalia", "no") && !ValidateSetting("marginalia", "public"));
}


static void
TestWeb()
{
	CHECK_EQ(CitedAddress("J. Doe, A post, 2025. URL https://example.org/posts/a-post/."), "https://example.org/posts/a-post/");
	CHECK_EQ(CitedAddress("J. Doe, A post. URL: http: //link.springer.com/10.1007/978-3_10. doi:10.1007/978-3_10."), "http://link.springer.com/10.1007/978-3_10");
	CHECK_EQ(CitedAddress("A post (https://example.org/a_(b)), 2025."), "https://example.org/a_(b)");
	CHECK_EQ(CitedAddress("A post https://example.org/p?id=3&utm_source=x#top 2025."), "https://example.org/p?id=3");
	CHECK_EQ(CitedAddress("A paper. doi: https://doi.org/10.1126/science.aeg1895, https://arxiv.org/abs/2003.02320"), "");
	CHECK_EQ(CitedAddress("A post. https://example.org/a-very- long-address"), "");
	CHECK_EQ(ParseReferenceEntry("J. Doe, A post about things, 2025. URL https://example.org/post.").url, "https://example.org/post");

	// the links over the entries of a list
	ParsedReferences parsed;
	parsed.listPage = 3;
	parsed.entries = ParseReferenceList("[1] J. Pachocki, An alien mind, Sep. 2026.\n[2] A. Smith, Another matter entirely, 2025.\n[3] B. Roe, A third thing to read, 2024.\n");
	AttachLinks(parsed, {{3, "https://openai.com/index/an-alien-mind/", "An alien mind"},
		{3, "https://doi.org/10.1126/science.aam9744", "Another matter entirely"},
		{3, "https://arxiv.org/abs/2412.08905v2", "A third thing to read"},
		{3, "https://example.org/", "thing"},					// too short to tell
		{2, "https://example.org/body", "An alien mind"}});		// before the list
	CHECK_EQ(parsed.entries[0].url, "https://openai.com/index/an-alien-mind/");
	CHECK_EQ(parsed.entries[1].doi, "10.1126/science.aam9744");
	CHECK(parsed.entries[1].url.empty());
	CHECK_EQ(parsed.entries[2].arxivId, "2412.08905");
	// a link over a whole entry, its number included
	AttachLinks(parsed, {{4, "https://example.org/whole", "[2] A. Smith, Another matter entirely, 2025."},
		{4, "https://example.org/dotted", "3. B. Roe, A third thing to read, 2024."}});
	CHECK_EQ(parsed.entries[1].url, "https://example.org/whole");
	CHECK_EQ(parsed.entries[2].url, "https://example.org/dotted");

	// what a page declares
	WebPage page = ParseWebPage("<html lang=\"en-US\"><head><title>An Alien Mind | OpenAI</title>"
		"<meta property=\"og:title\" content=\"An Alien Mind\"><meta property=\"og:site_name\" content=\"OpenAI\">"
		"<meta name=\"description\" content=\"Jakub reflects &amp; calls for it&#x2019;s safeguards.\">"
		"<link rel=\"canonical\" href=\"https://openai.com/index/an-alien-mind/\">"
		"<script>var s = '<meta property=\"og:title\" content=\"Wrong\">';</script></head><body>text</body></html>",
		"https://www.openai.com/de-DE/index/an-alien-mind/?utm_source=x");
	CHECK_EQ(page.title, "An Alien Mind");
	CHECK_EQ(page.publisher, "OpenAI");
	CHECK_EQ(page.language, "en");
	CHECK_EQ(page.url, "https://openai.com/index/an-alien-mind/");
	CHECK_EQ(page.description, "Jakub reflects & calls for it\xE2\x80\x99s safeguards.");
	CHECK(page.authors.empty() && page.date.empty());
	CHECK(PageIsOf(page, "An alien mind"));
	CHECK(!PageIsOf(page, "An alien structure"));

	page = ParseWebPage("<head><script type='application/ld+json'>{\"@graph\":[{\"@type\":\"WebSite\",\"name\":\"S\"},{\"@type\":\"BlogPosting\",\"headline\":\"When AI builds itself\","
		"\"author\":[{\"@type\":\"Person\",\"name\":\"Marina Favaro\"},{\"name\":\"Jack Clark\"}],\"datePublished\":\"2026-06-04T10:00:00Z\",\"publisher\":{\"name\":\"A Lab\"}}]}</script>"
		"<link rel=canonical href=\"https://elsewhere.example.com/x\"></head>", "https://lab.example.org/when-ai");
	CHECK_EQ(page.title, "When AI builds itself");
	CHECK(page.authors.size() == 2 && page.authors[1] == "Jack Clark");
	CHECK_EQ(page.date, "2026-06-04");
	CHECK_EQ(page.publisher, "A Lab");
	CHECK_EQ(page.url, "https://lab.example.org/when-ai");		// (a page cannot move the work to another host)
	CHECK(PageIsOf(page, "When AI builds itself: our progress, and its implications"));

	page = ParseWebPage("<head><title>A report - The Site</title><meta property=\"og:site_name\" content=\"The Site\"><meta name=\"citation_doi\" content=\"10.5281/zenodo.123\"></head>",
		"https://example.org/r");
	CHECK_EQ(page.title, "A report");
	CHECK_EQ(page.doi, "10.5281/zenodo.123");
	CHECK(ParseWebPage("%PDF-1.7 ...", "https://example.org/x.pdf").title.empty());
	CHECK(ParseWebPage("<head><script type=\"application/ld+json\">{broken</script><meta property=\"og:title\" content=\"T\"", "https://example.org/").title == "T");

	// the page of an article of a journal (the tags of Open Research Europe, which is OJS), at the address that its DOI leads to
	page = ParseWebPage("<head><meta name=\"citation_title\" content=\"Carbon and nitrogen uptake\"/>"
		"<meta name=\"citation_doi\" content=\"10.12688/openreseurope.14983.2\"/>"
		"<meta name=\"citation_abstract_html_url\" content=\"https://ore.eu/article/view/276\"/>"
		"<meta name=\"citation_abstract\" xml:lang=\"en\" content=\"\n      \n        &lt;p&gt;Background: Mixotrophy is\n        widespread.&lt;/p&gt;&lt;p&gt;Methods: &lt;i&gt;none&lt;/i&gt;.&lt;/p&gt;\n   \"/>"
		"<meta name=\"citation_pdf_url\" content=\"https://ore.eu/article/download/276/1011\"/>"
		"<meta name=\"citation_reference\" content=\"Allen AE, Dupont CL, Obornik M, et al.: Evolution and metabolic significance of the urea cycle in photosynthetic diatoms. Nature. 2011; 473(7346): 203-207. https://pubmed.ncbi.nlm.nih.gov/21562560 https://doi.org/10.1038/nature10074\"/>"
		"<meta name=\"citation_reference\" content=\"Anderson OR: Radiolaria. Springer New York,1983. https://doi.org/10.1007/978-1-4612-5536-9\"/></head>",
		"https://ore.eu/article/view/276/version/506");
	CHECK_EQ(page.url, "https://ore.eu/article/view/276");
	CHECK_EQ(page.pdfUrl, "https://ore.eu/article/download/276/1011");
	CHECK_EQ(page.abstract, "Background: Mixotrophy is widespread.\n\nMethods: none.");
	CHECK_EQ(page.description, page.abstract);
	CHECK(page.references.size() == 2);
	if (page.references.size() == 2) {
		const ReferenceEntry first = ParseReferenceTag(page.references[0]);
		CHECK_EQ(first.doi, "10.1038/nature10074");
		CHECK(first.year == 2011);
		CHECK_EQ(first.title, "Evolution and metabolic significance of the urea cycle in photosynthetic diatoms");
		CHECK(!first.authors.empty() && first.authors[0] == "Allen");
		CHECK_EQ(ParseReferenceTag(page.references[1]).doi, "10.1007/978-1-4612-5536-9");
		CHECK_EQ(ParseReferenceTag(page.references[1]).title, "Radiolaria");
	}
	// the style of those lists in a PDF, too: names with initials, a colon, the title
	const ReferenceEntry colon = ParseReferenceEntry("Anderson OR, Swanberg NR, van der Berg P: An estimate of predation rate in E. coli: is it fast? Mar Biol. 1984; 78: 205-207.");
	CHECK_EQ(colon.title, "An estimate of predation rate in E. coli: is it fast?");
	CHECK(colon.authors.size() == 3 && colon.authors[0] == "Anderson" && colon.authors[2] == "van der Berg" && colon.year == 1984 && !colon.etAl);
	CHECK(ParseReferenceEntry("Lyndby NH, Bessette S: Amoebocytes facilitate assimilation. Proc Biol Sci. 2020; 287(1941): 20202393.").year == 2020);
	// (a colon in a title is none of those)
	CHECK_EQ(ParseReferenceEntry("Smith, J. (2010). Things: a survey. Journal of Things.").title, "Things: a survey");

	// a page of another site cannot move the work, whatever tag names the address
	CHECK_EQ(ParseWebPage("<head><meta name=\"citation_abstract_html_url\" content=\"https://other.example.com/x\"></head>", "https://example.org/a").url, "https://example.org/a");
	CHECK(ParseWebPage("<head><meta name=\"citation_pdf_url\" content=\"javascript:alert(1)\"></head>", "https://example.org/a").pdfUrl.empty());

	// the fields of a reference, as some publishers give them
	const ReferenceEntry fields = ParseReferenceTag("citation_journal_title=Nature; citation_title=Deep learning; citation_author=Y LeCun; citation_author=Bengio, Y; "
		"citation_volume=521; citation_publication_date=2015; citation_doi=10.1038/nature14539; citation_id=CR1");
	CHECK_EQ(fields.title, "Deep learning");
	CHECK(fields.authors.size() == 2 && fields.authors[0] == "LeCun" && fields.authors[1] == "Bengio");
	CHECK(fields.year == 2015);
	CHECK_EQ(fields.doi, "10.1038/nature14539");
	CHECK_EQ(fields.raw, "Y LeCun, Bengio, Y. Deep learning. Nature. 2015");

	// what the page adds to a paper that a source found
	Paper paper;
	paper.abstract = "From the source.";
	AddFromPage(page, &paper);
	CHECK_EQ(paper.abstract, "From the source.");
	CHECK(paper.locations.size() == 1 && paper.locations[0].pdfUrl == page.pdfUrl);
	AddFromPage(page, &paper);
	CHECK(paper.locations.size() == 1);
}


/** the words of scholarly citing: no names, no titles */
static void
TestNomenclature()
{
	// more authors, in the forms that there are
	for (const char* more : {"et al.", "et. al", "et alii", "& al.", "and others", "and 6 other authors", "and several others", "and colleagues", "and co-workers",
			"and collaborators", "u. a.", "und 3 weitere", "und andere"}) {
		const ReferenceEntry entry = ParseReferenceEntry(std::string("A. Vaswani, N. Shazeer ") + more + ", Attention is all you need, 2017.");
		CHECK_EQ(entry.title, "Attention is all you need");
		CHECK(entry.etAl && entry.authors.size() == 2);
	}
	CHECK_EQ(ParseReferenceEntry("Smith, J. (2010). Learning from others. Journal of Things.").title, "Learning from others");
	CHECK_EQ(ParseReferenceEntry("Smith, J. (2010). Trees and others. Journal of Botany.").title, "Trees and others");

	// signals lead a citation; "See" is a family name too
	for (const char* signal : {"cf.", "See also:", "See, e.g.,", "see", "But see", "Vgl.", "Siehe auch", "Compare"})
		CHECK_EQ(ParseReferenceEntry(std::string(signal) + " Vaswani, A. (2017). Attention is all you need. NeurIPS.").Label(), "Vaswani 2017");
	CHECK_EQ(ParseReferenceEntry("See, A., Liu, P. J., & Manning, C. D. (2017). Get to the point. ACL.").Label(), "See et al. 2017");
	CHECK_EQ(ParseReferenceEntry("See A, Liu PJ, Manning CD. Get to the point. ACL. 2017.").Label(), "See et al. 2017");
	CHECK_EQ(WithoutCitationSignals("See et al., 2017"), "See et al., 2017");
	CHECK_EQ(WithoutCitationSignals("see e.g. van der Maaten, 2009"), "van der Maaten, 2009");

	// in the place of the year
	for (const char* date : {"(n.d.)", "[n. d.]", "(in press)", "(forthcoming)", "(o. J.)"}) {
		const ReferenceEntry entry = ParseReferenceEntry(std::string("Smith, J. ") + date + ". A study of things. Journal of Things.");
		CHECK_EQ(entry.title, "A study of things");
		CHECK(entry.year == 0 && entry.authors.size() == 1);
	}

	// the dot of an abbreviation ends no title
	for (const char* title : {"Reasoning with cf. and related signals", "Heuristics, e.g. greedy search, for planning", "The map vs. the territory, i.e. what we see",
			"Fast approx. inference w.r.t. the posterior"})
		CHECK_EQ(ParseReferenceEntry(std::string("Smith, J. (2010). ") + title + ". Journal of Things.").title, title);

	// what an entry takes from one before it
	const std::vector<ReferenceEntry> list = ParseReferenceList(
		"[1] H. Mueller, The order of things, 2019.\n"
		"[2] Ibid., p. 45.\n"
		"[3] Idem, Another matter, 2020.\n"
		"[4] J. Doe, A study of things, 2001.\n"
		"[5] Doe, op. cit., p. 3.\n"
		"[6] Mueller, a. a. O., S. 12.\n");
	CHECK(list.size() == 6);
	if (list.size() == 6) {
		CHECK_EQ(list[1].title, "The order of things");
		CHECK_EQ(list[2].title, "Another matter");
		CHECK_EQ(list[2].Label(), "Mueller 2020");
		CHECK_EQ(list[4].title, "A study of things");
		CHECK(list[5].title.empty());			// two works of this author: which one is not guessed
	}
	ParsedReferences parsed;
	parsed.entries = list;
	CHECK(CitedWorks(parsed).size() == 3);
	CHECK(ParseReferenceList("[1] Ibid.\n[2] Ibid.\n").size() == 2);
	parsed.entries = ParseReferenceList("[1] Ibid.\n[2] Ibid.\n");
	CHECK(CitedWorks(parsed).empty());

	// names with accented initials and with the particle in the word
	ReferenceEntry name = ParseReferenceEntry("T. Trouillon, \xC3\x89. Gaussier, G. Bouchard, Complex embeddings for simple link prediction, in: Proceedings of ICML, 2016, pp. 2071-2080.");
	CHECK_EQ(name.title, "Complex embeddings for simple link prediction");
	CHECK(name.authors.size() == 3);
	name = ParseReferenceEntry("A. Hogan, C. d\xE2\x80\x99" "Amato, G. de Melo, Knowledge graphs, CoRR abs/2003.02320 (2020).");
	CHECK_EQ(name.title, "Knowledge graphs");
	CHECK(name.authors.size() == 3);

	// title, journal and volume parted by commas
	CHECK_EQ(ParseReferenceEntry("D. Vrandecic, M. Kroetzsch, Wikidata: a free collaborative knowledge base, Communications of the ACM 57 (2014) 78-85.").title,
		"Wikidata: a free collaborative knowledge base");
	CHECK_EQ(ParseReferenceEntry("A. Rossi, D. Barbosa, Link prediction: A comparative analysis, ACM Trans. Knowl. Discov. Data 15 (2021) 14:1-14:49.").title,
		"Link prediction: A comparative analysis");
	CHECK_EQ(ParseReferenceEntry("V. Lakshmanan, M. Munn, Machine learning design patterns: data, models, and MLOps, first edition ed., Reilly, Sebastopol, CA, 2020.").title,
		"Machine learning design patterns: data, models, and MLOps");
	// (a title that ends with a number, with the journal after a full stop, stays whole)
	CHECK_EQ(ParseReferenceEntry("Jane Doe. Planning, search, and the game of 2048. Journal of Games 5 (2015).").title, "Planning, search, and the game of 2048");

	// in the text
	const ParsedReferences text = ParseReferences({
		"As Vaswani and colleagues (2017) showed (see also See et al., 2017; cf. Doe & others, 2001).\n",
		"References\n"
		"Doe, J., Roe, K., & Poe, L. (2001). A study of things. Journal of Things.\n"
		"See, A., Liu, P. J., & Manning, C. D. (2017). Get to the point. ACL.\n"
		"Vaswani, A., Shazeer, N., & Parmar, N. (2017). Attention is all you need. NeurIPS.\n"});
	CHECK(text.entries.size() == 3);
	CHECK(text.citations.size() == 3);
}


static void
TestReferenceEntries()
{
	using paperboy::ParseReferenceEntry;
	auto entry = ParseReferenceEntry("Vaswani, A., Shazeer, N., & Polosukhin, I. (2017). Attention is all you need. arXiv:1706.03762v5");
	CHECK(entry.authors.size() == 3 && entry.authors[0] == "Vaswani" && entry.authors[2] == "Polosukhin");
	CHECK(entry.year == 2017 && entry.title == "Attention is all you need" && entry.arxivId == "1706.03762");

	entry = ParseReferenceEntry("Smith J, Jones K, Lee M, Brown T. Effect of treatment. N Engl J Med. 2010;363(5):123-30. doi:10.1056/NEJMoa1000001");
	CHECK(entry.authors.size() == 4 && entry.authors[0] == "Smith" && entry.authors[3] == "Brown");
	CHECK(entry.year == 2010 && entry.title == "Effect of treatment" && entry.doi == "10.1056/nejmoa1000001");

	entry = ParseReferenceEntry("Laurens van der Maaten and Geoffrey Hinton. 2008. Visualizing data using t-SNE. JMLR 9, 2579-2605.");
	CHECK(entry.authors.size() == 2 && entry.authors[0] == "van der Maaten" && entry.authors[1] == "Hinton");
	CHECK(entry.year == 2008 && entry.title == "Visualizing data using t-SNE");

	entry = ParseReferenceEntry("Garcia-Lopez A, et al. A study of metabolism. Nature. 2015;520:100-4.");
	CHECK(entry.authors.size() == 1 && entry.authors[0] == "Garcia-Lopez" && entry.etAl && entry.year == 2015);

	// a number in the title or an address is no year
	entry = ParseReferenceEntry("Doe, J. (2019). The 1984 problem. https://example.org/2005/report");
	CHECK(entry.year == 2019 && entry.title == "The 1984 problem");

	// words that stand for further authors belong to the authors, they are no title
	entry = ParseReferenceEntry("Gilad Mishne, David Carmel, Ronny Lempel, and others. 2005. Blocking Blog Spam with Language Model Disagreement.. In AIRWeb, Vol. 5. 1–6.");
	CHECK_EQ(entry.title, "Blocking Blog Spam with Language Model Disagreement");
	CHECK_EQ(entry.Label(), "Mishne et al. 2005");
	entry = ParseReferenceEntry("J. Lehmann, R. Isele, S. Auer, others, DBpedia–a large-scale, multilingual knowledge base extracted from Wikipedia, Semantic Web 6 (2015) 167–195.");
	CHECK(entry.title.rfind("DBpedia", 0) == 0);
	CHECK(entry.etAl);
	CHECK_EQ(ParseReferenceEntry("Jane Doe, John Roe and colleagues. 2020. A study of things. Nature.").title, "A study of things");
	CHECK_EQ(ParseReferenceEntry("Jane Doe, John Roe, and 12 others. 2020. A study of things. Nature.").title, "A study of things");
	CHECK_EQ(ParseReferenceEntry("J. Doe, J. Roe, and others, A study of things, Nature 5 (2020) 1–2.").title.substr(0, 17), "A study of things");
	// the last author with a part of the name in small letters
	CHECK_EQ(ParseReferenceEntry("Matthew E. Peters, Mark Neumann, Luke Zettlemoyer, and Wen tau Yih. Dissecting contextual word embeddings: Architecture and representation, 2018.").title.substr(0, 41),
		"Dissecting contextual word embeddings: Ar");
	// "and" in a title does not part it
	CHECK(ParseReferenceEntry("F. Ekaputra, S. Auer, Describing and organizing semantic web and machine learning systems in the swemls-kg (2023), URL: http://arxiv.org/abs/2303.15113").title
		.rfind("Describing and organizing semantic web", 0) == 0);
	// the title is what stands before "in:", also when it could be a name
	CHECK_EQ(ParseReferenceEntry("A. Gangemi, V. Presutti, Ontology Design Patterns, in: S. Staab, R. Studer (Eds.), Handbook on Ontologies, Springer, 2009, pp. 221–243.").title,
		"Ontology Design Patterns");
	// "Bam!" is the start of the title, not all of it
	CHECK_EQ(ParseReferenceEntry("Kevin Clark and Quoc V Le. Bam! born-again multi-task networks for natural language understanding. arXiv preprint arXiv:1907.04829, 2019.").title,
		"Bam! born-again multi-task networks for natural language understanding");
	CHECK_EQ(ParseReferenceEntry("Adam Roberts. How much can you pack into a language model? arXiv preprint arXiv:2002.08910, 2020.").title,
		"How much can you pack into a language model?");

	CHECK_EQ(ParseReferenceEntry("Smith, J. (2010a). T. J.").Label(), "Smith 2010a");
	CHECK_EQ(ParseReferenceEntry("Smith, J., & Jones, K. (2010). T. J.").Label(), "Smith and Jones 2010");
	CHECK_EQ(ParseReferenceEntry("Smith, J., Jones, K., & Lee, M. (2010). T. J.").Label(), "Smith et al. 2010");
}

static void
TestReferencesNumbered()
{
	auto ieee = paperboy::ParseReferences(Pages(ReadFixture("refs-ieee.txt")));
	CHECK(ieee.numbered && ieee.listPage == 3 && ieee.entries.size() == 6);
	if (ieee.entries.size() == 6) {
		CHECK(ieee.entries[0].number == 1 && ieee.entries[5].number == 6);
		CHECK(ieee.entries[0].authors.size() == 8 && ieee.entries[0].authors[0] == "Vaswani");
		CHECK(ieee.entries[0].year == 2017 && ieee.entries[0].title == "Attention is all you need");
		CHECK_EQ(ieee.entries[0].doi, "10.48550/arxiv.1706.03762");
		CHECK(ieee.entries[2].authors[0] == "He" && ieee.entries[2].year == 2016);
		CHECK_EQ(ieee.entries[4].arxivId, "1412.6980");
	}
	// [1], [2], [3], [4]-[6] and the pinpoints; [99] is not an entry
	CHECK(CitationsOf(ieee, 0).size() == 2u);
	auto first = CitationsOf(ieee, 0);
	CHECK(first.size() == 2 && first[0].pinpoint.IsEmpty() && first[1].pinpoint.pageStart == 46);
	CHECK(first.size() == 2 && first[0].page == 1 && first[0].marker == "[1]");
	auto second = CitationsOf(ieee, 1);
	CHECK(second.size() == 2 && second[1].pinpoint.section == "Section 3.2");
	CHECK(CitationsOf(ieee, 4).size() == 2u);						// [5] inside [4]-[6], and [5, pp. 45-67] on page 2
	auto fifth = CitationsOf(ieee, 4);
	CHECK(fifth.size() == 2 && fifth[1].page == 2 && fifth[1].pinpoint.pageStart == 45 && fifth[1].pinpoint.pageEnd == 67);
	CHECK(ieee.citations.size() == 10u);

	auto vancouver = paperboy::ParseReferences(Pages(ReadFixture("refs-vancouver.txt")));
	CHECK(vancouver.numbered && vancouver.entries.size() == 5);
	if (vancouver.entries.size() == 5) {
		CHECK(vancouver.entries[0].authors.size() == 4 && vancouver.entries[0].authors[0] == "Smith" && vancouver.entries[0].year == 2010);
		CHECK_EQ(vancouver.entries[0].title, "Effect of treatment on outcomes in a randomized trial");
		CHECK_EQ(vancouver.entries[0].doi, "10.1056/nejmoa1000001");
		CHECK(vancouver.entries[1].authors[0] == "M\xC3\xBCller" && vancouver.entries[2].etAl);
	}
	// [1,3] and [2, 4-5]; the "(1)" in the text is left out: where there are citations in brackets, a number in parentheses is an equation or a list
	CHECK(vancouver.citations.size() == 5u);
	// a document that cites in parentheses only (Science): (1), (2, 3), (4-6)
	auto science = paperboy::ParseReferences(Pages("Turing tested machines (1). Others agree (2, 3), and (4\xE2\x80\x93" "6) too. Year (1950) and (p. 3) are no citations.\n\fReferences\n1. A. M. Turing, Computing machinery. Mind 59, 433 (1950).\n2. B. J. Copeland, The Turing test. Minds 10, 519 (2000).\n3. G. Oppy, D. Dowe, The test. Enc. (2021).\n4. C. Jones, B. Bergen, Large models. PNAS 123, e1 (2026).\n5. S. Temtsin, D. Proudfoot, A rigorous test. arXiv:2501.17629 (2026).\n6. A. Rahimov, O. Zamler, More relevant. arXiv:2505.02558 (2025)\n"));
	CHECK(science.numbered && science.entries.size() == 6 && science.citations.size() == 6u);
	CHECK(!science.citations.empty() && science.citations[0].marker == "(1)");
	CHECK(!CitationsOf(vancouver, 0).empty() && !CitationsOf(vancouver, 2).empty() && !CitationsOf(vancouver, 4).empty());
}

static void
TestReferencesAuthorYear()
{
	auto apa = paperboy::ParseReferences(Pages(ReadFixture("refs-apa.txt")));
	CHECK(!apa.numbered && apa.listPage == 2 && apa.entries.size() == 8);
	const int brown = IndexOfFamily(apa, "Brown", 2020), devlin = IndexOfFamily(apa, "Devlin"), hochreiter = IndexOfFamily(apa, "Hochreiter");
	const int muller = IndexOfFamily(apa, "M\xC3\xBCller"), smithA = IndexOfFamily(apa, "Smith", 2010, "a"), smithB = IndexOfFamily(apa, "Smith", 2010, "b");
	const int sub = IndexOfFamily(apa, "Subramahmian"), vaswani = IndexOfFamily(apa, "Vaswani");
	CHECK(brown >= 0 && devlin >= 0 && hochreiter >= 0 && muller >= 0 && smithA >= 0 && smithB >= 0 && sub >= 0 && vaswani >= 0);
	if (brown < 0 || devlin < 0 || hochreiter < 0 || muller < 0 || smithA < 0 || smithB < 0 || sub < 0 || vaswani < 0)
		return;
	CHECK(apa.entries[brown].etAl && apa.entries[brown].title == "Language models are few-shot learners");
	CHECK_EQ(apa.entries[devlin].doi, "10.18653/v1/n19-1423");								// (not the one of the entry before: the wrapped lines belong to their own entry)
	CHECK(apa.entries[devlin].authors.size() == 4 && apa.entries[devlin].title.rfind("BERT:", 0) == 0);
	CHECK(apa.entries[hochreiter].authors.size() == 2 && apa.entries[hochreiter].year == 1997);
	CHECK_EQ(apa.entries[vaswani].arxivId, "1706.03762");
	CHECK(apa.entries[vaswani].authors.size() == 8);
	CHECK(apa.entries[sub].title.find("starts with a name") != std::string::npos);			// (the title wraps over lines)

	auto vas = CitationsOf(apa, vaswani);
	CHECK(vas.size() == 2 && vas[0].pinpoint.IsEmpty() && vas[1].pinpoint.pageStart == 5 && vas[1].pinpoint.pageEnd == 7);	// (Vaswani et al., 2017) and Vaswani et al. (2017, pp. 5-7)
	CHECK(CitationsOf(apa, devlin).size() == 1u);												// (Devlin, Chang, Lee, & Toutanova, 2019; see also ...)
	auto bro = CitationsOf(apa, brown);
	CHECK(bro.size() == 1 && bro[0].pinpoint.pageStart == 46);
	CHECK(CitationsOf(apa, hochreiter).size() == 1u);										// narrative: Hochreiter and Schmidhuber (1997)
	CHECK(CitationsOf(apa, smithA).size() == 1u);											// the letter tells the two Smiths apart
	CHECK(CitationsOf(apa, smithB).size() == 1u);
	auto mul = CitationsOf(apa, muller);
	CHECK(mul.size() == 1 && mul[0].pinpoint.pageStart == 33);								// (Müller, 2012: 33)
	// {Subramahmian, p46ff}: a name and a pinpoint, no year; the name is only one entry
	auto subs = CitationsOf(apa, sub);
	CHECK(subs.size() == 1 && subs[0].pinpoint.pageStart == 46 && subs[0].pinpoint.openEnded && subs[0].pinpoint.pageEnd == 0);
	CHECK(apa.citations.size() == 9u);														// "Unknown (2001)" is not listed: nothing is guessed

	auto chicago = paperboy::ParseReferences(Pages(ReadFixture("refs-chicago.txt")));
	CHECK(chicago.entries.size() == 3);
	if (chicago.entries.size() == 3) {
		CHECK(chicago.entries[0].authors.size() == 2 && chicago.entries[0].authors[0] == "Bornmann" && chicago.entries[0].authors[1] == "Daniel");
		CHECK_EQ(chicago.entries[1].title, "The meaning of the impact factor");
		CHECK(chicago.entries[2].year == 2005 && chicago.entries[2].doi == "10.1073/pnas.0507655102");
	}
	CHECK(chicago.citations.size() == 3u);
	auto hirsch = CitationsOf(chicago, 2);
	CHECK(hirsch.size() == 1 && hirsch[0].pinpoint.pageStart == 16569);						// Hirsch 2005: 16569

	auto acm = paperboy::ParseReferences(Pages(ReadFixture("refs-acm-de.txt")));
	CHECK(acm.entries.size() == 4);														// "Anhang" ends the list
	if (acm.entries.size() == 4) {
		CHECK_EQ(acm.entries[0].doi, "10.5555/3295222.3295349");								// (the address broken after a slash)
		CHECK(acm.entries[1].authors.size() == 2 && acm.entries[1].authors[0] == "Kaiser");
		CHECK_EQ(acm.entries[2].title, "Wie man Daten speichert");							// (a word hyphenated at the end of a line)
		CHECK(acm.entries[3].authors[0] == "Subramahmian");
	}
	auto kaiser = CitationsOf(acm, 1);
	CHECK(kaiser.size() == 1 && kaiser[0].pinpoint.IsEmpty());								// Łukasz Kaiser (2017)
	auto nowak = CitationsOf(acm, 2);
	CHECK(nowak.size() == 1 && nowak[0].pinpoint.pageStart == 12 && nowak[0].pinpoint.pageEnd == 13);	// (Nowak 2018, S. 12 f.)
	auto braces = CitationsOf(acm, 3);
	CHECK(braces.size() == 1 && braces[0].pinpoint.openEnded && braces[0].pinpoint.pageStart == 46);

	// no list, no entries: nothing is made up
	auto none = paperboy::ParseReferences(Pages("Some text\nwith no list at all (Smith, 2010).\n"));
	CHECK(none.entries.empty() && none.citations.empty() && none.listPage == 0);
	CHECK(paperboy::ParseReferences(std::vector<std::string>()).entries.empty());

	// two entries of one author and year without letters: a citation that fits both is left out
	auto twice = paperboy::ParseReferences(Pages(
		"Text with (Smith, 2010) and (Jones, 2011).\n\fReferences\nSmith, J. (2010). One thing. Journal A, 1, 1-2.\nSmith, J. (2010). Another thing. Journal B, 2, 3-4.\nJones, K. (2011). Third thing. Journal C, 5, 6-7.\n"));
	CHECK(twice.entries.size() == 3);
	CHECK(twice.citations.size() == 1u);
	CHECK(twice.citations.size() == 1 && twice.citations[0].entry == 2);
}


static void
TestCrossref()
{
	using namespace paperboy;
	CHECK(CrossrefBibliographicUrl("Vaswani").find("https://api.crossref.org/works?query.bibliographic=Vaswani&rows=5") == 0);
	const std::string body = R"({"status":"ok","message":{"items":[
		{"DOI":"10.5555/3295222.3295349","title":["Attention is all you need"],"issued":{"date-parts":[[2017,12,4]]},"author":[{"given":"Ashish","family":"Vaswani"},{"given":"Noam","family":"Shazeer"}]},
		{"DOI":"10.1000/OTHER","title":["Attention is all you need: a survey"],"issued":{"date-parts":[[2021]]},"author":[{"family":"Doe"}]},
		{"DOI":"10.1000/nottitle"},
		{"DOI":"10.1000/preprint","title":["Attention is all you need"],"issued":{"date-parts":[[2016]]},"author":[{"family":"Vaswani"}]}]}})";
	std::vector<CrossrefWork> works;
	CHECK(ParseCrossrefWorks(body, &works));
	CHECK(works.size() == 3);
	CHECK(works[0].doi == "10.5555/3295222.3295349" && works[0].year == 2017 && works[0].families.size() == 2);
	CHECK(!ParseCrossrefWorks("<html>", &works) && !ParseCrossrefWorks("{\"message\":{}}", &works));

	// the title, the year (one off at most) and the first author must fit
	// (the two Vaswani works have the same title and a year that fits: it is not told which is meant)
	CHECK(BestCrossrefMatch(works, "Attention is all you need", {"Vaswani"}, 2017) == -1);
	CHECK(BestCrossrefMatch(works, "Attention is all you need", {"Vaswani"}, 2018) == 0);		// 2017 is one off, 2016 is two off
	CHECK(BestCrossrefMatch(works, "Attention is all you need", {"Vaswani"}, 2015) == 2);
	CHECK(BestCrossrefMatch(works, "Attention Is All You Need.", {"Vaswani"}, 2019) == -1);
	CHECK(BestCrossrefMatch(works, "Attention is all you need", {"Smith"}, 2018) == -1);			// another first author
	CHECK(BestCrossrefMatch(works, "Attention is all you need", {"vaswani"}, 0) == -1);				// no year: two fit
	CHECK(BestCrossrefMatch(works, "Something else entirely", {}, 0) == -1);
	CHECK(BestCrossrefMatch(works, "", {}, 0) == -1);
}


static void
TestIntents()
{
	using namespace paperboy;
	CHECK_EQ(SemanticScholarPaperId("10.1038/NATURE14539", ""), "DOI:10.1038/nature14539");
	CHECK_EQ(SemanticScholarPaperId("10.48550/arXiv.1706.03762", ""), "ARXIV:1706.03762");
	CHECK_EQ(SemanticScholarPaperId("", "1706.03762"), "ARXIV:1706.03762");
	CHECK_EQ(SemanticScholarPaperId("", ""), "");
	CHECK(SemanticScholarReferencesUrl("ARXIV:1706.03762").find("/paper/ARXIV%3A1706.03762/references?fields=") != std::string::npos);
	CHECK(SemanticScholarReferencesUrl("ARXIV:1706.03762", 1000).find("&offset=1000") != std::string::npos);
	CHECK_EQ(CitoTermOfIntent("methodology"), "cito:usesMethodIn");
	CHECK_EQ(CitoTermOfIntent("Background"), "cito:obtainsBackgroundFrom");
	CHECK_EQ(CitoTermOfIntent("result"), "cito:usesConclusionsFrom");
	CHECK_EQ(CitoTermOfIntent("something else"), "");

	const std::string body = R"({"offset":0,"next":3,"data":[
		{"contexts":["x"],"isInfluential":true,"intents":["methodology","background","methodology","unknown"],
		 "citedPaper":{"paperId":"a","externalIds":{"DOI":"10.1000/ABC","ArXiv":"1705.04304"},"title":"A Deep Reinforced Model"}},
		{"isInfluential":false,"intents":[],"citedPaper":{"paperId":"b","externalIds":{"DOI":"10.1000/plain"},"title":"Plain citation"}},
		{"isInfluential":false,"intents":["result"],"citedPaper":{"paperId":"c","externalIds":{},"title":"Only a Title: With Punctuation!"}},
		{"isInfluential":true,"intents":[],"citedPaper":{"paperId":"d","externalIds":{},"title":"Twice"}},
		{"isInfluential":false,"intents":["background"],"citedPaper":{"paperId":"e","externalIds":{},"title":"Twice"}},
		{"intents":["background"],"citedPaper":null}]})";
	std::vector<CitationFacts> facts;
	int next = 0;
	CHECK(ParseSemanticScholarReferences(body, &facts, &next));
	CHECK(next == 3);
	// the one with no intent and no word on influence is no fact; "unknown" has no term; a null cited paper is skipped
	CHECK(facts.size() == 5);
	if (facts.size() == 5) {
		CHECK_EQ(facts[0].doi, "10.1000/abc");
		CHECK_EQ(facts[0].arxivId, "1705.04304");
		CHECK(facts[0].intents.size() == 2 && facts[0].intents[0] == "cito:usesMethodIn" && facts[0].intents[1] == "cito:obtainsBackgroundFrom");
		CHECK(facts[0].influential == 1 && facts[1].influential == 0 && facts[1].intents.empty());
	}
	CHECK(!ParseSemanticScholarReferences("<html>", &facts, &next));
	CHECK(!ParseSemanticScholarReferences("{\"error\":\"Too Many Requests\"}", &facts, &next));
	int last = 0;
	CHECK(ParseSemanticScholarReferences("{\"offset\":0,\"data\":[]}", &facts, &last) && last == -1);

	// the facts find their works: by DOI, else arXiv id, else (unambiguous) title
	auto work = [](const std::string& entry) {
		CitedWork w;
		w.entry = ParseReferenceEntry(entry);
		w.key = WorkKey(w.entry);
		w.places.push_back(CitationPlace());
		return w;
	};
	std::vector<CitedWork> works = {
		work("Paulus, R. (2018). A Deep Reinforced Model. doi:10.1000/abc"),
		work("Smith, J. (2017). Plain citation. doi:10.1000/plain"),
		work("Doe, J. (2016). Only a title: with punctuation. Journal 1, 2-3."),
		work("Roe, K. (2015). Twice. Journal 4, 5-6."),
		work("Nobody, N. (2014). Not in the list. Journal 7, 8-9."),
		work("Other, O. (2018). Cited by another DOI. arXiv:1705.04304"),
	};
	const size_t changed = ApplyCitationFacts(facts, &works);
	CHECK(changed == 4);
	CHECK(works[0].intents.size() == 2 && works[0].influential == 1);
	CHECK(works[1].intents.empty() && works[1].influential == 0);
	CHECK(works[2].intents.size() == 1 && works[2].intents[0] == "cito:usesConclusionsFrom" && works[2].influential == 0);
	CHECK(works[3].intents.empty() && works[3].influential == -1);			// the title is ambiguous
	CHECK(works[4].influential == -1);
	CHECK(works[5].intents.size() == 2);									// found by the arXiv id
}


static void
TestFullTextUrl()
{
	using namespace paperboy;
	Paper paper;
	CHECK_EQ(paper.FullTextUrl(), "");
	// the best location is only the page of the published version: the PDF of another copy is the full text
	Location page, preprint, accepted;
	page.landingUrl = "https://proceedings.example.org/abstract.html";
	page.version = "publishedVersion";
	preprint.pdfUrl = "https://arxiv.org/pdf/1706.03762";
	preprint.version = "submittedVersion";
	accepted.pdfUrl = "https://repository.example.org/accepted.pdf";
	accepted.version = "acceptedVersion";
	paper.locations = {page, preprint};
	CHECK_EQ(paper.FullTextUrl(), preprint.pdfUrl);
	paper.locations = {page, preprint, accepted};
	CHECK_EQ(paper.FullTextUrl(), accepted.pdfUrl);
	// the best location wins when it has a PDF
	paper.locations = {preprint, accepted};
	CHECK_EQ(paper.FullTextUrl(), preprint.pdfUrl);
	// no PDF at any location: arXiv, if the work is there
	paper.locations = {page};
	CHECK_EQ(paper.FullTextUrl(), "");
	paper.arxivId = "1706.03762";
	CHECK_EQ(paper.FullTextUrl(), "https://arxiv.org/pdf/1706.03762");
}


static void
TestSourcePage()
{
	Paper paper;
	CHECK_EQ(SourcePage(paper), "");
	paper.openAlexId = "W1";
	Location pdf;
	pdf.landingUrl = pdf.pdfUrl = "https://ceur-ws.org/Vol-1/paper1.pdf";
	paper.locations.push_back(pdf);
	// a landing page that is the file itself is no page about the paper
	CHECK_EQ(SourcePage(paper), "https://openalex.org/W1");
	Location page;
	page.landingUrl = "https://repository.example.org/item/7";
	paper.locations.push_back(page);
	CHECK_EQ(SourcePage(paper), "https://repository.example.org/item/7");
	paper.arxivId = "1706.03762";
	CHECK_EQ(SourcePage(paper), "https://arxiv.org/abs/1706.03762");
	paper.doi = "10.1/x";
	CHECK_EQ(SourcePage(paper), "https://doi.org/10.1/x");

	// the origin is the record at the service that told of the paper
	CHECK_EQ(RecordPage(paper), "");
	paper.service = "openalex";
	CHECK_EQ(RecordPage(paper), "https://openalex.org/W1");
	paper.service = "arxiv";
	CHECK_EQ(RecordPage(paper), "https://arxiv.org/abs/1706.03762");
	paper.service = "dblp";
	CHECK_EQ(RecordPage(paper), "https://doi.org/10.1/x");
}


void
TestCitedWorks()
{
	using namespace paperboy;
	CHECK_EQ(WorkKey(ParseReferenceEntry("Doe, J. (2019). A title. doi:10.1000/ABC1")), "doi:10.1000/abc1");
	CHECK_EQ(WorkKey(ParseReferenceEntry("Doe, J. (2019). A title. arXiv:1706.03762v2")), "arxiv:1706.03762");
	const std::string hashed = WorkKey(ParseReferenceEntry("Doe, J. (2019). A title. Journal 1, 2-3."));
	CHECK(hashed.rfind("ref:", 0) == 0 && hashed.size() == 4 + 16);
	// the same entry written a little differently (case, accents, spaces) is the same work
	CHECK_EQ(WorkKey(ParseReferenceEntry("DOE, J.  (2019).  A  Title. Journal 1, 2-3.")), hashed);
	CHECK(WorkKey(ParseReferenceEntry("Doe, J. (2020). A title. Journal 1, 2-3.")) != hashed);
	CHECK_EQ(WorkLabel(ParseReferenceEntry("Doe, J. (2019). A title. Journal 1, 2-3.")), "A title (Doe 2019)");
	// a title ends before the proceedings or the preprint server that follow it after a comma
	CHECK_EQ(ParseReferenceEntry("S. Doe, K. Roe, Glyphs for AI systems, in: F. Lorig (Eds.), Frontiers, IOS Press, 2024.").title, "Glyphs for AI systems");
	CHECK_EQ(ParseReferenceEntry("S. Bader, P. Hitzler, A structured survey, CoRR abs/cs/0511042 (2005).").title, "A structured survey");

	auto ieee = ParseReferences(Pages(ReadFixture("refs-ieee.txt")));
	auto works = CitedWorks(ieee);
	CHECK(works.size() == 6);
	if (works.size() == 6) {
		CHECK_EQ(works[0].key, "doi:10.48550/arxiv.1706.03762");
		CHECK(works[0].places.size() == 2 && works[0].places[0].marker == "[1]" && works[0].places[1].pinpoint.pageStart == 46);
		CHECK(works[0].places[0].page == 1);
		CHECK(works[5].places.size() == 1 && works[5].places[0].marker == "[6]");
	}
	// an entry that the text does not name has one place, with the number of the list
	auto vancouver = ParseReferences(Pages(ReadFixture("refs-vancouver.txt")));
	auto vworks = CitedWorks(vancouver);
	CHECK(vworks.size() == 5);
	// the cap
	CHECK(CitedWorks(ieee, 2).size() == 2);
	// a work that is named again without a new pinpoint is one citation
	auto again = CitedWorks(ParseReferences(Pages("Text [1] and [1] and [1, p. 3] and [1, p. 3].\n\fReferences\n[1] Doe, J. (2019). Same. doi:10.1/x\n[2] Roe, K. (2018). Other. doi:10.1/y\n[3] Poe, E. (2017). Third. doi:10.1/z\n")));
	CHECK(again.size() == 3 && again[0].places.size() == 2);
	// a work that the list has twice is one work
	auto twice = ParseReferences(Pages("Text [1].\n\fReferences\n[1] Doe, J. (2019). Same. doi:10.1/x\n[2] Doe, J. (2019). Same. doi:10.1/x\n[3] Roe, K. (2018). Other. doi:10.1/y\n"));
	auto tworks = CitedWorks(twice);
	CHECK(twice.entries.size() == 3 && tworks.size() == 2);
}


/** what real PDFs gave (MuPDF's text of the lists of several papers): the cases that the fixtures of the styles did not have */
static void
TestReferencesAsPdfsGiveThem()
{
	// a marker of its own line, zero width spaces after the numbers, a DOI broken inside a word, the back reference of LaTeX, a title with a year in it, an access date
	const std::string text =
		"References\n"
		"1.\xE2\x80\x8B A. M. Turing, Computing machinery and intelligence. Mind 59, 433\xE2\x80\x93" "460 (1950).\n"
		"2.\xE2\x80\x8B" "B. J. Copeland, The Turing test. Minds Mach. 10, 519\xE2\x80\x93" "539 (2000).\n"
		"[3]\n"
		"J. Evans, B. Bratton, and B. Ag\xC3\xBC" "era y Arcas, \xE2\x80\x9C" "Agentic AI and the next intelligence explosion,\xE2\x80\x9D Science, vol. 391, no. 6791, Mar. 2026. DOI: 10.1126/scienc\n"
		"e.aeg1895 (cit. on p. 2).\n"
		"[4]\n"
		"D. Kokotajlo, S. Alexander, and R. Dean, AI 2027, Apr. 2025 (cit. on p. 14).\n"
		"[5]\n"
		"G. Oppy, D. Dowe, The Turing test, in Stanford Encyclopedia of Philosophy. https://plato.stanford.edu/entries/turing-test/. Accessed 10 September 2026.\n";
	bool numbered = false;
	// (the first two are "1." lists, the others "[n]": the longer sequence wins, and the list is numbered either way)
	auto first = paperboy::ParseReferenceList("1.\xE2\x80\x8B A. M. Turing, Computing machinery and intelligence. Mind 59, 433\xE2\x80\x93" "460 (1950).\n2.\xE2\x80\x8B" "B. J. Copeland, The Turing test. Minds Mach. 10, 519\xE2\x80\x93" "539 (2000).\n", &numbered);
	CHECK(numbered && first.size() == 2);
	if (first.size() == 2) {
		CHECK(first[0].authors.size() == 1 && first[0].authors[0] == "Turing" && first[0].year == 1950 && first[0].title == "Computing machinery and intelligence");
		CHECK(first[1].authors[0] == "Copeland" && first[1].year == 2000);
	}

	std::string bracketed = text.substr(text.find("[3]"));
	for (const char* marker : {"[3]", "[4]", "[5]"}) {
		size_t at = bracketed.find(marker);
		bracketed.replace(at, 3, std::string("[") + (char) ('0' + (marker[1] - '3' + 1)) + "]");
	}
	auto entries = paperboy::ParseReferenceList(bracketed, &numbered);
	CHECK(entries.size() == 3 && entries[0].number == 1);
	if (entries.size() == 3) {
		CHECK(entries[0].authors.size() == 3 && entries[0].authors[0] == "Evans" && entries[0].authors[1] == "Bratton");
		CHECK_EQ(entries[0].title, "Agentic AI and the next intelligence explosion");
		CHECK_EQ(entries[0].doi, "10.1126/science.aeg1895");
		CHECK(entries[0].raw.find("cit.") == std::string::npos);
		CHECK(entries[1].year == 2025 && entries[1].title == "AI 2027");			// (the year at the end, the number in the title is no year)
		CHECK(entries[2].year == 0 && entries[2].authors.size() == 2);			// (10 September 2026 is the day it was read)
	}

	// the list of an ACL paper as MuPDF reads it (BERT, arXiv 1810.04805): names given name first, the year at the end of a line or alone on one, one name to a line, the pages
	// split after the dash ("1914–" and "1925.") - none of these years is a page, and every entry is its own
	const std::string acl =
		"Alan Akbik, Duncan Blythe, and Roland Vollgraf.\n2018. Contextual string embeddings for sequence\nlabeling. In Proceedings of the 27th International\nConference on Computational Linguistics, pages\n1638\xE2\x80\x93" "1649.\n"
		"Luisa Bentivogli,\nBernardo Magnini,\nIdo Dagan,\nHoa Trang Dang, and Danilo Giampiccolo. 2009.\nThe fifth PASCAL recognizing textual entailment\nchallenge. In TAC. NIST.\n"
		"Daniel Cer, Mona Diab, Eneko Agirre, Inigo Lopez-\nGazpio, and Lucia Specia. 2017.\nSemeval-2017\ntask 1: Semantic textual similarity. In Proceedings\nof the 11th International Workshop, pages 1\xE2\x80\x93" "14, Vancou-\nver, Canada.\n"
		"Z. Chen, H. Zhang, X. Zhang, and L. Zhao. 2018.\nQuora question pairs.\n"
		"Christopher Clark and Matt Gardner. 2018.\nSimple\nand effective multi-paragraph reading comprehen-\nsion. In ACL.\n"
		"Kevin Clark, Minh-Thang Luong, Christopher D Man-\nning, and Quoc Le. 2018.\nSemi-supervised se-\nquence modeling with cross-view training. In Pro-\nceedings of the 2018 Conference, pages 1914\xE2\x80\x93\n1925.\n";
	auto aclEntries = paperboy::ParseReferenceList(acl, &numbered);
	CHECK(!numbered && aclEntries.size() == 6);
	if (aclEntries.size() == 6) {
		const int years[] = {2018, 2009, 2017, 2018, 2018, 2018};
		const char* const families[] = {"Akbik", "Bentivogli", "Cer", "Chen", "Clark", "Clark"};
		for (size_t i = 0; i < 6; i++) {
			CHECK(aclEntries[i].year == years[i]);
			CHECK(!aclEntries[i].authors.empty() && aclEntries[i].authors[0] == families[i]);
		}
		CHECK(aclEntries[0].authors.size() == 3 && aclEntries[1].authors.size() == 5);
	}

	// the alpha style of GPT-3 (arXiv 2005.14165): "[ADG+16] Names. Title. ..." and the labels in the text, alone and in a group, with a pinpoint
	{
		const std::string labelled =
			"[ADG+16] Marcin Andrychowicz, Misha Denil, Sergio Gomez, Matthew W Hoffman, David Pfau, Tom Schaul,\n\nBrendan Shillingford, and Nando De Freitas. Learning to learn by gradient descent by gradient descent.\nIn Advances in neural information processing systems, pages 3981\xE2\x80\x93" "3989, 2016.\n"
			"[AI19] WeChat AI. Tr-mt (ensemble), December 2019.\n"
			"[BBDIW20] Su Lin Blodgett, Solon Barocas, Hal Daum\xC2\xB4" "e III, and Hanna Wallach. Language (technology) is power:\nA critical survey of bias in nlp. arXiv preprint arXiv:2005.14050, 2020.\n"
			"[BCFL13] Jonathan Berant, Andrew Chou, Roy Frostig, and Percy Liang. Semantic parsing on freebase from\nquestion-answer pairs. In Proceedings of EMNLP, pages 1533\xE2\x80\x93" "1544, 2013.\n";
		auto labelledEntries = paperboy::ParseReferenceList(labelled, &numbered);
		CHECK(!numbered && labelledEntries.size() == 4);
		if (labelledEntries.size() == 4) {
			CHECK_EQ(labelledEntries[0].label, "ADG+16");
			CHECK(labelledEntries[0].year == 2016 && labelledEntries[0].authors[0] == "Andrychowicz");
			CHECK(labelledEntries[0].title == "Learning to learn by gradient descent by gradient descent");
			CHECK(labelledEntries[1].year == 2019 && labelledEntries[1].title == "Tr-mt (ensemble)");
			CHECK(labelledEntries[2].arxivId == "2005.14050" && labelledEntries[3].year == 2013);
		}
		std::vector<std::string> pages = {
			"We follow earlier work [ADG+16] and others [BCFL13, p. 5; AI19]. A bracket [that is no label] and [12] stay out.\n",
			"Introduction ends.\n\fReferences\n" + labelled};
		// (the list is on the page of its heading: split the pages as the extractor gets them)
		pages[1] = "References\n" + labelled;
		paperboy::ParsedReferences parsedLabels = paperboy::ParseReferences(pages);
		CHECK(!parsedLabels.numbered && parsedLabels.entries.size() == 4);
		CHECK(parsedLabels.citations.size() == 3);
		if (parsedLabels.citations.size() == 3) {
			CHECK_EQ(parsedLabels.citations[0].marker, "[ADG+16]");
			CHECK(parsedLabels.citations[1].entry == 3 && parsedLabels.citations[1].pinpoint.pageStart == 5);
			CHECK_EQ(parsedLabels.citations[2].marker, "[AI19]");
		}
	}

	// "Jeff Z. HaoChen, Colin Wei, and Tengyu Ma. Title." has names with an initial that is no Vancouver block
	auto jeff = paperboy::ParseReferenceEntry("Jeff Z. HaoChen, Colin Wei, Adrien Gaidon, and Tengyu Ma. Provable guarantees for self-supervised deep learning with spectral contrastive loss. In NeurIPS, 2021.");
	CHECK(jeff.authors.size() == 4 && jeff.authors[0] == "HaoChen" && jeff.year == 2021 && jeff.title.rfind("Provable guarantees", 0) == 0);

	// "Horace B. Barlow. Title." is a name, not Vancouver initials; "Wang L. Short report." is
	auto names = paperboy::ParseReferenceEntry("Horace B. Barlow. Possible principles underlying the transformation of sensory messages. In Sensory Communication, pages 217-234. MIT Press, 1961.");
	CHECK(names.authors.size() == 1 && names.authors[0] == "Barlow" && names.year == 1961 && names.title == "Possible principles underlying the transformation of sensory messages");
	auto wang = paperboy::ParseReferenceEntry("Wang L. Short report. BMJ. 2016;352:i1.");
	CHECK(wang.authors.size() == 1 && wang.authors[0] == "Wang" && wang.title == "Short report");
}


int
main(int argc, char** argv)
{
	if (argc > 1)
		sDataDir = argv[1];

	TestConfidence();
	TestDoi();
	TestDate();
	TestAbstract();
	TestJson();
	TestNames();
	TestSettings();
	TestSettingsForm();
	TestTerms();
	TestTitleAndApi();
	TestChoice();
	TestSources();
	TestPeople();
	TestAffiliations();
	TestPinpoints();
	TestFoldName();
	TestReferenceEntries();
	TestNomenclature();
	TestWeb();
	TestSearch();
	TestReferencesNumbered();
	TestReferencesAuthorYear();
	TestSourcePage();
	TestFullTextUrl();
	TestCitedWorks();
	TestIntents();
	TestCrossref();
	TestUpdates();
	TestReferencesAsPdfsGiveThem();

	std::printf("%d checks, %d failed\n", sChecks, sFailures);
	return sFailures == 0 ? 0 : 1;
}
