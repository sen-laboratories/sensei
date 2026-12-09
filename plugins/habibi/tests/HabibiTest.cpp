/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
// The reader of BibTeX and what it makes of the entries. Plain C++: sh tests/run.sh

#include <cstdio>
#include <string>

#include "BibTex.h"
#include "BibWorks.h"

using namespace habibi;

static int sChecks = 0, sFailed = 0;

#define CHECK(condition) do { sChecks++; if (!(condition)) { sFailed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define CHECK_EQ(actual, expected) do { sChecks++; const std::string a_ = (actual), e_ = (expected); \
	if (a_ != e_) { sFailed++; printf("FAIL %s:%d: %s\n   got: '%s'\n   expected: '%s'\n", __FILE__, __LINE__, #actual, a_.c_str(), e_.c_str()); } } while (0)


static void
TestLatex()
{
	CHECK_EQ(PlainText("{\\'E}cole Polytechnique"), "École Polytechnique");
	CHECK_EQ(PlainText("M{\\\"u}ller, J\\\"{u}rgen and G\\\"odel"), "Müller, Jürgen and Gödel");
	CHECK_EQ(PlainText("Fran\\c{c}ois \\v{S}t\\v epa\\'{n} {\\L}ukasz Ren\\'e Mu\\~noz"), "François Štěpań Łukasz René Muñoz");
	CHECK_EQ(PlainText("Bj{\\o}rn Stra{\\ss}e na\\\"{\\i}ve"), "Bjørn Straße naïve");
	CHECK_EQ(PlainText("Hypertext \\& Hypermedia: 50\\% of {DNA}"), "Hypertext & Hypermedia: 50% of DNA");
	CHECK_EQ(PlainText("pages 12--15 --- or so~here"), "pages 12–15 — or so here");
	CHECK_EQ(PlainText("\\emph{Emphasis} and \\textit{more}  \n  blanks"), "Emphasis and more blanks");
	CHECK_EQ(PlainText("Where's \\@wally?"), "Where's @wally?");
	CHECK_EQ(PlainText("The $k$-means"), "The k-means");
}


static void
TestParser()
{
	const std::string file =
		"% created 2026\n"
		"Some text, with an address: someone@example.org\n"
		"@comment{ @article{no, title={Not me}} }\n"
		"@preamble{ \"\\newcommand{\\x}{y}\" }\n"
		"@string{acm = \"Association for Computing Machinery\"}\n"
		"@String(proc = {Proceedings of } # acm)\n"
		"@inproceedings{10.1145/317426.317427,\n"
		"    author = {Nelson, Theodore H.},\n"
		"    title = {All for One and One for All},\n"
		"    booktitle = proc # { Hypertext},\n"
		"    publisher = acm,\n"
		"    year = 1987, month = nov,\n"
		"    doi = {10.1145/317426.317427}\n"
		"}\n"
		"@ARTICLE(second, Title = \"A {\"}quoted{\"} title\", YEAR = {1990},)\n"
		"@book{broken, title = {never closed\n"
		"@misc{after, title={Still read}}\n";
	const std::vector<Entry> entries = Parse(file);
	CHECK(entries.size() == 3);
	if (entries.size() != 3)
		return;
	CHECK_EQ(entries[0].type, "inproceedings");
	CHECK_EQ(entries[0].key, "10.1145/317426.317427");
	CHECK_EQ(entries[0].Text("booktitle"), "Proceedings of Association for Computing Machinery Hypertext");
	CHECK_EQ(entries[0].Text("publisher"), "Association for Computing Machinery");
	CHECK_EQ(entries[0].Text("year"), "1987");
	CHECK_EQ(entries[0].Text("month"), "November");
	CHECK_EQ(entries[1].type, "article");
	CHECK_EQ(entries[1].Text("title"), "A \"quoted\" title");
	CHECK_EQ(entries[2].key, "after");

	CHECK(LooksLikeBibTex("% a comment\n\n@article{x,"));
	CHECK(LooksLikeBibTex("\xEF\xBB\xBF@string{a = \"b\"}"));
	CHECK(!LooksLikeBibTex("Dear all, @article{x,"));
	CHECK(!LooksLikeBibTex("@media (max-width: 10px) {"));
	CHECK(!LooksLikeBibTex(""));
}


static void
TestWorks()
{
	std::string family;
	bool etAl = false;
	std::vector<std::string> names = SplitNames("Nelson, Theodore H. and Ludwig van Beethoven and van der Maaten, Laurens and {Barnes and Noble} and Ford, Jr., Henry and others", &family, &etAl);
	CHECK(names.size() == 5 && etAl);
	if (names.size() == 5) {
		CHECK_EQ(names[0], "Theodore H. Nelson");
		CHECK_EQ(names[1], "Ludwig van Beethoven");
		CHECK_EQ(names[2], "Laurens van der Maaten");
		CHECK_EQ(names[3], "Barnes and Noble");
		CHECK_EQ(names[4], "Henry Ford Jr.");
	}
	CHECK_EQ(family, "Nelson");

	Work work = WorkOf(Parse("@article{k, author={Smith, John and Doe, Jane}, title={On {Things}}, subtitle={A Survey}, journal={J. Things}, year={2020},\n"
		" doi={https://doi.org/10.1000/ABC\\_1}, url={https://doi.org/10.1000/abc_1}}").front());
	CHECK_EQ(work.title, "On Things: A Survey");
	CHECK_EQ(work.doi, "10.1000/abc_1");
	CHECK_EQ(work.url, "");
	CHECK(work.year == 2020);
	CHECK_EQ(work.Label(), "On Things: A Survey (Smith and Doe 2020)");
	CHECK_EQ(work.citation, "John Smith, Jane Doe. On Things: A Survey. J. Things. 2020");

	work = WorkOf(Parse("@misc{k, title={Attention}, author={Vaswani, Ashish and others}, eprint={1706.03762v5}, archivePrefix={arXiv}, date={2017-06-12}}").front());
	CHECK_EQ(work.arxivId, "1706.03762");
	CHECK(work.year == 2017);
	CHECK_EQ(work.Label(), "Attention (Vaswani et al. 2017)");
	CHECK_EQ(WorkOf(Parse("@article{k, journal={arXiv preprint arXiv:2003.02320}}").front()).arxivId, "2003.02320");
	CHECK_EQ(WorkOf(Parse("@misc{k, howpublished={\\url{https://example.org/a_post}}}").front()).url, "https://example.org/a_post");
	CHECK_EQ(WorkOf(Parse("@misc{k, doi={}}").front()).doi, "");
	CHECK_EQ(WorkOf(Parse("@misc{onlyakey, year={2000}}").front()).Label(), "onlyakey");
}


static void
TestGroups()
{
	// a short list is shown as it is
	std::vector<Group> groups = Grouped(Parse("@misc{a, title={A}}\n@misc{b, title={B}}"));
	CHECK(groups.size() == 1 && groups[0].label.empty() && groups[0].works.size() == 2);
	CHECK(Grouped({}).empty());

	// conferences: one group for each, the volume first
	std::string file;
	for (int year : {1989, 1987}) {
		const std::string y = std::to_string(year);
		for (int i = 0; i < 5; i++)
			file += "@inproceedings{p" + y + std::to_string(i) + ", title={P}, booktitle={Conference on Hypertext}, series={HT '" + y.substr(2) + "}, year={" + y
				+ "}, doi={10.1145/" + y + "." + std::to_string(i) + "}}\n";
		file += "@proceedings{v" + y + ", title={The Volume}, year={" + y + "}, doi={10.1145/" + y + "}}\n";
	}
	file += "@book{lonely, title={A Book}, year={2001}}\n";
	groups = Grouped(Parse(file), 5);
	CHECK(groups.size() == 3);
	if (groups.size() == 3) {
		CHECK_EQ(groups[0].label, "HT '87");
		CHECK_EQ(groups[1].label, "HT '89");
		CHECK_EQ(groups[2].label, "Other");
		CHECK(groups[0].works.size() == 6);
		CHECK_EQ(groups[0].works.front().type, "proceedings");
	}

	// a collection of articles from everywhere: by year
	file.clear();
	for (int i = 0; i < 8; i++)
		file += "@article{a" + std::to_string(i) + ", title={T}, journal={Journal " + std::to_string(i) + "}, year={" + std::to_string(2000 + i % 2) + "}}\n";
	file += "@misc{undated, title={U}}\n";
	groups = Grouped(Parse(file), 5);
	CHECK(groups.size() == 3);
	if (groups.size() == 3) {
		CHECK_EQ(groups[0].label, "2000");
		CHECK_EQ(groups[1].label, "2001");
		CHECK_EQ(groups[2].label, "Without a year");
	}
}


int
main()
{
	TestLatex();
	TestParser();
	TestWorks();
	TestGroups();
	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed > 0 ? 1 : 0;
}
