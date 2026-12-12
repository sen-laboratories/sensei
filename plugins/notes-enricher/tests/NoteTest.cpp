/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

/** Tests of the templates of journal entries (core/NoteTemplate.h). Plain C++, no Haiku API. */

#include <stdio.h>

#include <string>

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

	CHECK_STR(notes::FileName(values), "2026-12-12.md");
	values.kind = "plan";
	CHECK_STR(notes::FileName(values), "2026-12-12 (plan).md");
	CHECK_STR(notes::TemplateFileName("log"), "daily.md");
	CHECK_STR(notes::TemplateFileName("reflection"), "reflection.md");
	CHECK_STR(notes::Expand(notes::DefaultTemplate("log"), values), "# Saturday, 12 December 2026\n\n");
	values.longDate = "Samstag, 12. Dezember 2026";
	CHECK_STR(notes::Expand("{{longdate}}", values), "Samstag, 12. Dezember 2026");
	CHECK(!notes::IsKind("diary"));
	notes::Day day;
	CHECK(!notes::ParseDate("tomorrow", &day));
	CHECK(!notes::ParseDate("2026-13-01", &day));

	printf("%d checks, %d failed\n", sChecks, sFailed);
	return sFailed == 0 ? 0 : 1;
}
