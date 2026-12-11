/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
// The filter for the subjects of OpenLibrary, with what OpenLibrary really answers for three books (no Haiku needed).
#include <stdio.h>

#include <string>
#include <vector>

#include "../BookSubjects.h"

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

	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed == 0 ? 0 : 1;
}
