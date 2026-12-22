/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
// The filter for the subjects of OpenLibrary, with what OpenLibrary really answers for three books (no Haiku needed).
#include <stdio.h>

#include <string>
#include <vector>

#include "../BookQuery.h"
#include "../BookSubjects.h"
#include "../OpenAlexBooks.h"
#include "../../../common/UrlQuery.h"

static int sFailed = 0;
static int sChecks = 0;

#define CHECK(condition) do { sChecks++; if (!(condition)) { sFailed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static bool
Same(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
	if (a == b)
		return true;
	printf("  got:");
	for (const std::string& s : a)
		printf(" [%s]", s.c_str());
	printf("\n");
	return false;
}

int
main()
{
	using namespace bert;

	// Dune (22 subjects)
	const std::vector<std::string> dune = {"Dune (Imaginary place)", "Fiction", "Fiction, science fiction, general", "Dune (imaginary place), fiction", "New York Times reviewed",
		"Science fiction", "Science-fiction", "American literature", "nyt:mass-market-monthly=2021-11-07", "New York Times bestseller", "award:nebula_award=novel",
		"nyt:trade-fiction-paperback=2021-11-07", "Hugo Award Winner", "award:hugo_award=1966", "award:hugo_award=novel", "American Science fiction", "Long Now Manual for Civilization",
		"Ecology", "Fantasy fiction", "Large type books", "Dune (Lieu imaginaire)", "Romans, nouvelles"};
	CHECK(Same(TopicSubjects(dune, 10), {"Fiction", "Science fiction", "American literature", "American Science fiction", "Ecology", "Fantasy fiction"}));
	// the limit counts what is kept
	CHECK(Same(TopicSubjects(dune, 2), {"Fiction", "Science fiction"}));
	CHECK(TopicSubjects(dune, 0).empty());

	// The Pragmatic Programmer: shelf marks, other languages
	const std::vector<std::string> pragmatic = {"Computer programming", "Vocational education", "Projectmanagement", "Métodos ágeis", "Programmeren (computers)", "Beroepskwalificaties",
		"Engenharia de programas", "Qa76.6 .h857 1999", "005.1"};
	CHECK(Same(TopicSubjects(pragmatic, 10), {"Computer programming", "Vocational education", "Projectmanagement", "Beroepskwalificaties", "Engenharia de programas"}));

	// Pride and Prejudice (the start of 95): BISAC strings, characters, reading levels, headings in other languages
	const std::vector<std::string> pride = {"Fiction, Romance, Historical, Regency", "British and Irish fiction (fictional works by one author)", "Brothers and sisters", "Courtship", "Drama",
		"English fiction", "young ladies", "Roman anglais", "Reading level-grade 7", "Large type books", "Austen, jane, 1775-1817", "Elizabeth Bennet (Fictitious character)",
		"Художественная литература -- Великобритания", "Great britain, social life and customs, fiction", "Social life and customs", "Coloring books", "Emoticons"};
	CHECK(Same(TopicSubjects(pride, 10), {"Brothers and sisters", "Courtship", "Drama", "English fiction", "Young ladies", "Roman anglais", "Social life and customs", "Emoticons"}));

	// blanks, the same subject twice
	CHECK(Same(TopicSubjects({"  Space   opera ", "space opera", "SPACE-OPERA", ""}, 5), {"Space opera"}));
	// a sentence is no term
	CHECK(TopicSubjects({std::string(80, 'a')}, 5).empty());

	// the query: the title without its subtitle, the language in three letters, no operators in a free query
	const std::string otlet = "Trait\xc3\xa9 de documentation : le livre sur le livre, th\xc3\xa9orie et pratique";
	CHECK(MainTitle(otlet) == "Trait\xc3\xa9 de documentation");
	CHECK(MainTitle("Emma: A novel") == "Emma");
	CHECK(MainTitle("The Art of Doing Science and Engineering - Learning to Learn") == "The Art of Doing Science and Engineering");
	CHECK(MainTitle("Dune") == "Dune");
	CHECK(MainTitle("Jean-Paul Sartre") == "Jean-Paul Sartre");
	CHECK(MainTitle("C: the reference") == "C: the reference");		// (too short to ask for alone)
	CHECK(CatalogueLanguage("fr") == "fre" && CatalogueLanguage("FR") == "fre" && CatalogueLanguage("fr-BE") == "fre");
	CHECK(CatalogueLanguage("de") == "ger" && CatalogueLanguage("en") == "eng" && CatalogueLanguage("fre") == "fre");
	CHECK(CatalogueLanguage("xx").empty() && CatalogueLanguage("").empty());
	CHECK(FreeQuery("Trait\xc3\xa9 de documentation - le livre (1934)") == "Trait\xc3\xa9 de documentation le livre 1934");
	CHECK(FreeQuery("Jean-Paul: a life") == "Jean-Paul a life");

	// the other three letter codes of the standard, and back to two letters
	CHECK(CatalogueLanguage("fra") == "fre" && CatalogueLanguage("deu") == "ger" && CatalogueLanguage("ger") == "ger");
	CHECK(LanguageTag("fre") == "fr" && LanguageTag("fra") == "fr" && LanguageTag("fr") == "fr" && LanguageTag("eng") == "en" && LanguageTag("tlh") == "tlh");

	// the same book at two services
	CHECK(SameBook(otlet, "Paul Otlet", 1934, "Trait\xc3\xa9 de documentation", "Otlet, Paul", 1934));
	CHECK(SameBook("Dune", "", 0, "Dune", "Frank Herbert", 1965));
	CHECK(!SameBook(otlet, "Paul Otlet", 1934, otlet, "Paul Otlet", 2021));		// (another edition)
	CHECK(!SameBook("Dune", "Frank Herbert", 1965, "Dune", "Brian Kane", 1965));
	CHECK(!SameBook("Dune", "Frank Herbert", 1965, "Dune Messiah", "Frank Herbert", 1965));

	// a search answers for a work: what is of one edition only if it is certain
	typedef std::vector<std::string> Values;
	const Values isbns = {"0141439513", "9780141439518", "1463683685", "1984248197"};
	CHECK(OfOneEdition(isbns, {}, 2).empty());
	CHECK(OfOneEdition(isbns, {"9780141439518"}, 2) == Values{"9780141439518"});
	CHECK(OfOneEdition(isbns, {"nonsense"}, 2).empty());
	CHECK(OfOneEdition(isbns, isbns, 2).empty());		// (the file has them all from an earlier lookup: that confirms nothing)
	CHECK(OfOneEdition({"0141439513", "9780141439518"}, {}, 2).size() == 2);
	CHECK(OfOneEdition({"fre"}, {"ger"}, 1) == Values{"fre"});

	// what goes into an address: the bytes of letters outside of ASCII, too
	CHECK(sensei::EncodeQueryValue("Trait\xc3\xa9 & co") == "Trait%C3%A9%20%26%20co");
	const std::string address = OpenAlexBooksUrl("Trait\xc3\xa9, de: documentation", "Paul Otlet", "", "");
	CHECK(address.find("title.search:Trait%C3%A9%20%20de%20%20documentation,type:book,raw_author_name.search:Paul%20Otlet&") != std::string::npos);
	CHECK(address.find("mailto") == std::string::npos && address.find("api_key") == std::string::npos);
	CHECK(OpenAlexBooksUrl("Dune", "", "a@b.org", "k").find("&mailto=a%40b.org&api_key=k") != std::string::npos);

	// an answer of OpenAlex (shortened): a repository is no publisher, an e-book platform is named like one
	const std::vector<OpenAlexBook> books = ParseOpenAlexBooks(R"({"results":[
		{"id":"https://openalex.org/W1","doi":null,"display_name":"Traite","publication_year":1934,"language":"fr","cited_by_count":525,
			"authorships":[{"author":{"display_name":"Paul Otlet"}}],"primary_location":{"source":{"type":"repository","display_name":"A Repository","host_organization_name":"A University"}}},
		{"id":"https://openalex.org/W2","doi":"https://doi.org/10.1/x","display_name":"Le livre","publication_year":2015,"language":"fr",
			"authorships":[],"primary_location":{"source":{"type":"ebook platform","display_name":"Les Impressions Nouvelles eBooks","host_organization_name":null}}},
		{"id":"https://openalex.org/W3","display_name":"A series","primary_location":{"source":{"type":"book series","display_name":"Studies","host_organization_name":"MIT Press"}}},
		{"id":"https://openalex.org/W4","display_name":null}]})");
	CHECK(books.size() == 3);
	CHECK(books.size() == 3 && books[0].publisher.empty() && books[0].year == 1934 && books[0].citations == 525 && books[0].authors.size() == 1 && books[0].doi.empty());
	CHECK(books.size() == 3 && books[1].publisher == "Les Impressions Nouvelles" && books[1].doi == "https://doi.org/10.1/x");
	CHECK(books.size() == 3 && books[2].publisher == "MIT Press" && books[2].year == 0);
	CHECK(ParseOpenAlexBooks("not json").empty() && ParseOpenAlexBooks("{}").empty());

	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed == 0 ? 0 : 1;
}
