/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

/** Tests of the templates of journal entries (core/NoteTemplate.h). Plain C++, no Haiku API. */

#include <stdio.h>

#include <string>

#include "NoteSettings.h"
#include "NoteTemplate.h"

static int sChecks = 0, sFailed = 0;

#define CHECK_STR(a, b) \
	do { \
		sChecks++; \
		const std::string left = (a), right = (b); \
		if (left != right) { \
			sFailed++; \
			printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, left.c_str(), right.c_str()); \
		} \
	} while (0)
#define CHECK(condition) CHECK_STR((condition) ? "true" : "false", "true")

int
main()
{
	notes::Values values;
	CHECK(notes::ParseDate("2026-12-12T10:00", &values.day));
	CHECK(values.day.weekday == 6);		// a Saturday
	values.day.hour = 9;
	values.day.minute = 5;
	values.context = "SEN";
	values.title = "2026-12-12";

	CHECK_STR(notes::Expand("{{date}} {{time}} {{weekday}} {{dayofweek}}", values), "2026-12-12 09:05 Saturday Saturday");
	CHECK_STR(notes::Expand("{{date:D MMMM YYYY}}, {{date:ddd DD.MM.YY}} {{time:H:mm}}", values), "12 December 2026, Sat 12.12.26 9:05");
	CHECK_STR(notes::Expand("# {{title}} ({{context}}, {{kind}})", values), "# 2026-12-12 (SEN, log)");
	// (what is not known and what is not closed stay as they are)
	CHECK_STR(notes::Expand("{{mood}} and {{date", values), "{{mood}} and {{date");

	CHECK_STR(notes::FileName(values), "Log 2026-12-12.md");
	values.kind = "plan";
	CHECK_STR(notes::FileName(values), "Plan 2026-12-12.md");
	CHECK_STR(notes::TemplateFileName("log"), "log-productivity.md");
	CHECK_STR(notes::TemplateFileName("reflection"), "reflection-evening.md");
	CHECK_STR(notes::TemplateFileName("spark"), "creative-thought.md");
	CHECK(notes::IsKind("spark"));
	CHECK_STR(notes::DefaultNaming("spark"), "Thought {{date}}");
	CHECK(!notes::DefaultTemplate("spark").empty());
	CHECK_STR(notes::Render(notes::DefaultTemplate("log"), values), "# Saturday, 12 December 2026\n\n");
	values.longDate = "Samstag, 12. Dezember 2026";
	CHECK_STR(notes::Expand("{{longdate}}", values), "Samstag, 12. Dezember 2026");
	CHECK(!notes::IsKind("diary"));
	notes::Day day;
	CHECK(!notes::ParseDate("tomorrow", &day));
	CHECK(!notes::ParseDate("2026-13-01", &day));

	// names from a pattern, titles
	values.kind = "log";
	CHECK_STR(notes::FileName(values, "Journal {{date:DD.MM.YYYY}}"), "Journal 12.12.2026.md");
	values.kind = "plan";
	CHECK_STR(notes::FileName(values, "{{kind}} {{date}}"), "plan 2026-12-12.md");
	CHECK_STR(notes::AutoTitle(values), "Plan 2026-12-12");
	// (the pattern that is given is the whole name)
	CHECK_STR(notes::FileName(values, "Week {{date}}"), "Week 2026-12-12.md");

	// the pattern of a template: its own for its kind, else the usual one of the kind
	CHECK_STR(notes::DefaultNaming("log"), "Log {{date}}");
	CHECK_STR(notes::DefaultNaming("reflection"), "Reflection {{date}}");
	// (the file name and the title are alike until the person says otherwise, and have no dash and no parentheses)
	for (const char* kind : {"log", "reflection", "plan", "spark"}) {
		CHECK_STR(notes::DefaultTitle(kind), notes::DefaultNaming(kind));
		values.kind = kind;
		CHECK_STR(notes::FileName(values), notes::AutoTitle(values) + ".md");
		CHECK(notes::DefaultNaming(kind).find_first_of("()") == std::string::npos && notes::DefaultNaming(kind).find("\xE2\x80\x94") == std::string::npos);
	}
	values.kind = "plan";
	const std::string named = "---\nkind: plan\nfile_name: \"Week {{date}}\"\n---\nx\n";
	CHECK_STR(notes::NamingOf(named, "plan"), "Week {{date}}");
	CHECK_STR(notes::NamingOf(named, "log"), "Log {{date}}");
	CHECK_STR(notes::NamingOf("---\nkind: plan\nfile_name: a/{{date}}\n---\n", "plan"), "Plan {{date}}");
	CHECK_STR(notes::NamingOf("", "plan"), "Plan {{date}}");
	// the pattern of the titles, kept apart from that of the file names
	CHECK_STR(notes::TitlePatternOf("---\nkind: plan\ntitle: \"Week {{date}}\"\nfile_name: \"W {{date}}\"\n---\nx\n"), "Week {{date}}");
	CHECK_STR(notes::TitlePatternOf("---\nkind: spark\n---\nx\n"), "Thought {{date}}");
	CHECK_STR(notes::TitlePatternOf(""), "Log {{date}}");
	CHECK(notes::ValidateTitle("Week {{date}}, no. 3", nullptr) && !notes::ValidateTitle("Say \"hi\"", nullptr) && !notes::ValidateTitle("a\nb", nullptr));
	// (it is about the template: a note does not get it)
	CHECK(notes::Render(named, values).find("file_name") == std::string::npos);

	// a template applied: the new one, then what was written; the unchanged lines of the old one stay behind
	values.longDate.clear();
	notes::Values log = values, plan = values;
	log.kind = "log";
	const std::string daily = notes::DefaultTemplate("log"), planned = notes::DefaultTemplate("plan"), back = notes::DefaultTemplate("reflection");
	const std::string heading = "# Saturday, 12 December 2026";
	const std::string untouched = notes::Render(daily, log);
	CHECK_STR(untouched, heading + "\n\n");
	CHECK_STR(notes::WrittenText(untouched, daily, log), "");
	CHECK_STR(notes::WrittenText(heading + "\n\nFirst.\n\nSecond.\n", daily, log), "First.\n\nSecond.");
	CHECK_STR(notes::WrittenText("Changed\n\ntext\n", daily, log), "Changed\n\ntext");
	CHECK_STR(notes::ApplyTemplate(untouched, daily, log, planned, plan), "# Plan: Saturday, 12 December 2026\n\n## Goals\n\n- \n\n## Notes\n\n");
	CHECK_STR(notes::ApplyTemplate("---\nmood: good\n---\n" + heading + "\n\nText.\n", daily, log, back, plan),
		"---\nmood: good\n---\n# Looking back: Saturday, 12 December 2026\n\n## What happened\n\n## What I learned\n\nText.\n");
	// (the front matter of the template is added, not over that of the note)
	CHECK_STR(notes::ApplyTemplate("---\nmood: good\n---\nText.\n", "# X\n", log, "---\nmood: bad\nplace:\n---\n# Y\n", plan),
		"---\nmood: good\nplace:\n---\n# Y\n\nText.\n");
	// (a section with something in it keeps its heading; empty ones go with the template)
	const std::string reflected = notes::Render(back, log);
	CHECK_STR(notes::WrittenText(reflected + "Sleep more.\n", back, log), "## What I learned\n\nSleep more.");
	const std::string goals = "# Plan: Saturday, 12 December 2026\n\n## Goals\n\n- buy milk\n\n## Notes\n\n";
	CHECK_STR(notes::WrittenText(goals, planned, log), "## Goals\n\n- buy milk");
	CHECK_STR(notes::WrittenText(notes::Render(planned, log), planned, log), "");

	notes::Values later = log;
	CHECK(notes::ParseDate("2026-12-10", &later.day));
	CHECK_STR(notes::MoveHeading(heading + "\n\nSaturday, 12 December 2026 stays.\n", log, later),
		"# Thursday, 10 December 2026\n\nSaturday, 12 December 2026 stays.\n");
	CHECK_STR(notes::MoveHeading("# Notes of 2026-12-12\n", log, later), "# Notes of 2026-12-10\n");
	CHECK_STR(notes::MoveHeading("# Mine\n", log, later), "# Mine\n");

	// what is about the template stays with it; the title, kind and tags go into the note
	const std::string thought = "---\ntitle: \"Thought - {{date:YYYY-MM-DD}}\"\ndate: \"{{date:YYYY-MM-DD}}\"\nkind: spark\ntags: journal, creative\n"
		"description: \"For open notes (loose: structure).\"\nprov:used: \"https://example.org/templates/a\"\n---\n\n# {{date:YYYY-MM-DD}}\n\n## Spark\n- \n";
	CHECK_STR(notes::InfoOf(thought).description, "For open notes (loose: structure).");
	CHECK_STR(notes::InfoOf(thought).source, "https://example.org/templates/a");
	CHECK_STR(notes::TitleFor(thought, log), "Thought - 2026-12-12");
	CHECK_STR(notes::TitleFor("# no front matter\n", log), "Log 2026-12-12");

	const std::string note = notes::Render(thought, log);
	CHECK(note.find("description") == std::string::npos);
	CHECK(note.find("prov:used") == std::string::npos);
	CHECK(note.find("\ntags: journal, creative\n") != std::string::npos);
	CHECK(note.find("\nkind: log\n") != std::string::npos);
	CHECK(note.find("# 2026-12-12\n") != std::string::npos);
	CHECK_STR(notes::WrittenText(note.substr(note.find("\n\n") + 1), thought, log), "");

	// (title and tags that are as the old template made them follow the new one; the person's own stay)
	const std::string daily2 = "---\ntitle: \"Log {{date:YYYY-MM-DD}}\"\nkind: log\ntags: journal, log\n---\n# Log\n";
	const std::string evening = "---\ntitle: \"Reflection {{date:YYYY-MM-DD}}\"\nkind: reflection\ntags: journal, reflection\n---\n# Back\n";
	notes::Values reflect = log;
	reflect.kind = "reflection";
	const std::string followed = notes::ApplyTemplate("---\ntitle: \"Log 2026-12-12\"\nkind: log\ntags: journal, log\n---\n# Log\n", daily2, log, evening, reflect);
	CHECK(followed.find("Reflection 2026-12-12") != std::string::npos);
	CHECK(followed.find("tags: [journal, reflection]\n") != std::string::npos);
	const std::string kept = notes::ApplyTemplate("---\ntitle: Mine\nkind: log\ntags: journal, log, garden\n---\n# Log\n", daily2, log, evening, reflect);
	CHECK(kept.find("title: Mine\n") != std::string::npos);
	CHECK(kept.find("tags: journal, log, garden\n") != std::string::npos);

	// applied to a note: its own front matter stays, the kind follows, nothing about the template comes along
	const std::string applied = notes::ApplyTemplate("---\nkind: log\nmood: good\n---\nText.\n", "# x\n", log, thought, plan);
	CHECK(applied.find("description") == std::string::npos);
	CHECK(applied.find("prov:used") == std::string::npos);
	CHECK(applied.find("\nkind: plan\n") != std::string::npos);
	CHECK(applied.find("\nmood: good\n") != std::string::npos);
	CHECK(applied.find("Text.\n") != std::string::npos);

	// the style of a template goes into the note, and follows another template unless it was made the note's own
	const std::string typed = "---\nkind: log\nstyle: { font: \"Courier Prime\", size: 13 }\n---\n# Log\n";
	const std::string written = "---\nkind: reflection\nstyle: { font: \"Patrick Hand\" }\n---\n# Back\n";
	CHECK(notes::Render(typed, log).find("\nstyle: { font: \"Courier Prime\", size: 13 }\n") != std::string::npos);
	CHECK(notes::ApplyTemplate(notes::Render(typed, log), typed, log, written, reflect).find("\nstyle: { font: \"Patrick Hand\" }\n") != std::string::npos);
	CHECK(notes::ApplyTemplate(notes::Render(typed, log), typed, log, evening, reflect).find("style:") == std::string::npos);
	const std::string own = "---\nkind: log\nstyle: { font: \"Lekton\" }\n---\n# Log\n";
	CHECK(notes::ApplyTemplate(own, typed, log, written, reflect).find("\"Lekton\"") != std::string::npos);
	CHECK_STR(notes::WithSample("---\nkind: log\n---\n# Log\n\n## More\n", "Sample.\n"), "---\nkind: log\n---\n# Log\n\nSample.\n\n\n## More\n");
	CHECK_STR(notes::WithSample("text\n", "Sample."), "Sample.\n\ntext\n");

	notes::Settings settings;
	CHECK(notes::Settings().rules.size() == 4);
	notes::ParseSettings("rules =\n", &settings);
	CHECK(settings.rules.empty());
	notes::ParseSettings("rules = plan-day.md|morning|| ;; log-productivity.md||Work|AT\n", &settings);
	CHECK(settings.rules.size() == 2);
	CHECK_STR(settings.rules[1].context, "Work");
	notes::ParseSettings("templates = week.md, -plan-day.md, log-productivity.md, ../x\ntag_labels = no\n", &settings);
	CHECK_STR(notes::TemplatesLine(settings.templates), "week.md, -plan-day.md, log-productivity.md");
	// (what is stored keeps its order and mark; a template that is not there goes, a new one comes unchecked, one of the journal that was not named comes checked)
	const std::vector<std::string> there = {"plan-day.md", "creative-thought.md", "log-productivity.md", "reflection-evening.md"};
	CHECK_STR(notes::TemplatesLine(notes::Arrange(settings.templates, there)),
		"-plan-day.md, log-productivity.md, reflection-evening.md, creative-thought.md");
	CHECK_STR(notes::TemplatesLine(notes::Arrange({}, there)), "log-productivity.md, reflection-evening.md, plan-day.md, creative-thought.md");
	CHECK_STR(notes::InfoOf("---\nkind: plan\n---\n").kind, "plan");
	CHECK_STR(notes::InfoOf("# x\n").kind, "log");
	notes::ParseSettings("default_template = plan-day.md\ndefault_template = ../x.md\n", &settings);
	CHECK_STR(settings.defaultTemplate, "plan-day.md");
	CHECK(!settings.tagLabels);
	CHECK(settings.lowercase);
	CHECK_STR(settings.metaBlock, "");
	notes::ParseSettings("meta_block = open\n", &settings);
	CHECK_STR(settings.metaBlock, "open");
	notes::ParseSettings("meta_block = none\n", &settings);
	CHECK_STR(settings.metaBlock, "");
	CHECK(notes::ValidateSetting("meta_block", "folded", nullptr));
	CHECK(!notes::ValidateSetting("meta_block", "yes", nullptr));
	std::string reason;
	CHECK(!notes::ValidateNaming("a/{{date}}", &reason));
	CHECK(!notes::ValidateNaming("journal", &reason));
	CHECK(notes::ValidateNaming("{{date}} journal", &reason));
	CHECK(!notes::ValidateSetting("mood", "good", &reason));

	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed == 0 ? 0 : 1;
}
