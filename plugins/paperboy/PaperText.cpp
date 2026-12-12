/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperText.h"

#include "PaperSettings.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>

#include <spdlog/spdlog.h>

extern "C" {
#include <mupdf/fitz.h>
}

namespace {

/** The fields of the document that authors and publishers put a DOI into. */
const char* const kInfoFields[] = {
	"info:Subject", "info:Keywords", "info:doi", "info:DOI", "info:Doi", "info:WPS-ARTICLEDOI", "info:prism:doi",
	"info:Identifier", "info:dc:identifier", "info:Description"
};

/** the text of the biggest lines that have a size worth looking at: names of journals are bigger, but sit in short lines */
constexpr int kMinHeadlineChars = 10;
constexpr int kMaxHeadlineLines = 4;
constexpr float kHeadlineTolerance = 0.92f;
constexpr float kMaxSaneFontSize = 80.0f;
/** a headline is bigger than the text of the page: where all text has one size, nothing is a headline (the first lines of such a page are text, not a title) */
constexpr float kHeadlineOverBody = 1.12f;

int
LineLength(const fz_stext_line* line)
{
	int count = 0;
	for (const fz_stext_char* ch = line->first_char; ch != NULL; ch = ch->next)
		count++;
	return count;
}

void
AppendLine(fz_context* ctx, fz_buffer* buffer, const fz_stext_line* line)
{
	for (const fz_stext_char* ch = line->first_char; ch != NULL; ch = ch->next)
		fz_append_rune(ctx, buffer, ch->c);
}

/**
 * Reads one page: its text into @p text, and (if @p headline is given) the title-like biggest text of it.
 * Plain C inside fz_try: MuPDF reports errors with longjmp, which would skip destructors.
 * @return 1 if the page was read, 0 if not
 */
/** the words of a page whose middle is inside a box: those under a link */
std::string
TextUnder(const fz_stext_page* page, fz_rect box)
{
	std::string text;
	for (const fz_stext_block* block = page->first_block; block != NULL; block = block->next) {
		if (block->type != FZ_STEXT_BLOCK_TEXT)
			continue;
		for (const fz_stext_line* line = block->u.t.first_line; line != NULL; line = line->next) {
			bool any = false;
			for (const fz_stext_char* at = line->first_char; at != NULL; at = at->next) {
				const float x = (at->quad.ul.x + at->quad.lr.x) / 2, y = (at->quad.ul.y + at->quad.lr.y) / 2;
				if (x < box.x0 || x > box.x1 || y < box.y0 || y > box.y1)
					continue;
				if (!any && !text.empty())
					text += ' ';
				any = true;
				char bytes[8];
				text.append(bytes, fz_runetochar(bytes, at->c));
			}
		}
	}
	return text;
}

int
ReadPage(fz_context* ctx, fz_document* doc, int number, fz_buffer* text, fz_buffer* headline, std::vector<paperboy::DocumentLink>* links)
{
	fz_page* page = NULL;
	fz_link* list = NULL;
	fz_stext_page* structured = NULL;
	fz_output* out = NULL;
	int ok = 1;

	fz_var(page);
	fz_var(list);
	fz_var(structured);
	fz_var(out);

	fz_try(ctx) {
		page = fz_load_page(ctx, doc, number);
		structured = fz_new_stext_page_from_page(ctx, page, NULL);

		out = fz_new_output_with_buffer(ctx, text);
		fz_print_stext_page_as_text(ctx, out, structured);
		fz_close_output(ctx, out);
		fz_append_byte(ctx, text, '\n');

		list = fz_load_links(ctx, page);
		for (fz_link* link = list; link != NULL; link = link->next) {
			if (link->uri != NULL && fz_is_external_link(ctx, link->uri))
				links->push_back({number + 1, link->uri, TextUnder(structured, link->rect)});
		}

		if (headline != NULL) {
			float biggest = 0;
			for (fz_stext_block* block = structured->first_block; block != NULL; block = block->next) {
				if (block->type != FZ_STEXT_BLOCK_TEXT)
					continue;
				for (fz_stext_line* line = block->u.t.first_line; line != NULL; line = line->next) {
					if (line->first_char != NULL && LineLength(line) >= kMinHeadlineChars
							&& line->first_char->size > biggest && line->first_char->size < kMaxSaneFontSize)
						biggest = line->first_char->size;
				}
			}
			// (the size that most of the characters of the page have is the size of its text)
			std::map<int, int> characters;
			for (fz_stext_block* block = structured->first_block; block != NULL; block = block->next) {
				if (block->type != FZ_STEXT_BLOCK_TEXT)
					continue;
				for (fz_stext_line* line = block->u.t.first_line; line != NULL; line = line->next) {
					if (line->first_char != NULL && line->first_char->size < kMaxSaneFontSize)
						characters[static_cast<int>(line->first_char->size * 2 + 0.5f)] += LineLength(line);
				}
			}
			float body = 0;
			int most = 0;
			for (const auto& entry : characters) {
				if (entry.second > most) {
					most = entry.second;
					body = entry.first / 2.0f;
				}
			}
			if (body > 0 && biggest < body * kHeadlineOverBody)
				biggest = 0;
			int lines = 0;
			for (fz_stext_block* block = structured->first_block; block != NULL && biggest > 0; block = block->next) {
				if (block->type != FZ_STEXT_BLOCK_TEXT)
					continue;
				for (fz_stext_line* line = block->u.t.first_line; line != NULL && lines < kMaxHeadlineLines; line = line->next) {
					if (line->first_char == NULL || line->first_char->size < biggest * kHeadlineTolerance
							|| line->first_char->size > kMaxSaneFontSize)
						continue;
					if (lines > 0)
						fz_append_byte(ctx, headline, ' ');
					AppendLine(ctx, headline, line);
					lines++;
				}
			}
		}
	}
	fz_always(ctx) {
		fz_drop_output(ctx, out);
		fz_drop_link(ctx, list);
		fz_drop_stext_page(ctx, structured);
		fz_drop_page(ctx, page);
	}
	fz_catch(ctx) {
		ok = 0;
	}
	return ok;
}

std::string
CopyBuffer(fz_context* ctx, fz_buffer* buffer)
{
	unsigned char* data = NULL;
	size_t size = fz_buffer_storage(ctx, buffer, &data);
	return std::string(reinterpret_cast<const char*>(data), size);
}

}	// namespace


status_t
ReadDocumentFacts(const std::string& path, int maxPages, DocumentFacts* facts)
{
	fz_context* ctx = fz_new_context(NULL, NULL, 64 * 1024 * 1024);
	if (ctx == NULL)
		return B_NO_MEMORY;

	fz_document* doc = NULL;
	int pageCount = 0;
	int needsPassword = 0;
	int opened = 0;
	char title[1024] = "";
	constexpr size_t kFieldCount = sizeof(kInfoFields) / sizeof(kInfoFields[0]);
	char fields[kFieldCount][2048];
	for (size_t i = 0; i < kFieldCount; i++)
		fields[i][0] = '\0';

	fz_var(doc);
	fz_var(pageCount);
	fz_var(needsPassword);
	fz_var(opened);

	fz_try(ctx) {
		fz_register_document_handlers(ctx);
		doc = fz_open_document(ctx, path.c_str());
		opened = 1;
		if (fz_needs_password(ctx, doc)) {
			needsPassword = 1;
		} else {
			// a book has no pages until it is laid out: use the size of a small page
			if (fz_is_document_reflowable(ctx, doc))
				fz_layout_document(ctx, doc, 480, 720, 11);
			pageCount = fz_count_pages(ctx, doc);
			if (fz_lookup_metadata(ctx, doc, "info:Title", title, sizeof(title)) < 0)
				title[0] = '\0';
			for (size_t i = 0; i < kFieldCount; i++) {
				if (fz_lookup_metadata(ctx, doc, kInfoFields[i], fields[i], sizeof(fields[i])) < 0)
					fields[i][0] = '\0';
			}
		}
	}
	fz_catch(ctx) {
		spdlog::warn("could not open {}: {}", path, fz_caught_message(ctx));
	}

	if (!opened || needsPassword) {
		fz_drop_document(ctx, doc);
		fz_drop_context(ctx);
		return needsPassword ? B_NOT_ALLOWED : B_BAD_DATA;
	}

	facts->pageCount = pageCount;
	facts->infoTitle = title;
	for (size_t i = 0; i < kFieldCount; i++) {
		if (fields[i][0] != '\0')
			facts->metadata.push_back(fields[i]);
	}

	int toRead = pageCount < maxPages ? pageCount : maxPages;
	for (int number = 0; number < toRead; number++) {
		fz_buffer* text = NULL;
		fz_buffer* headline = NULL;
		int ok = 0;
		fz_var(text);
		fz_var(headline);
		fz_var(ok);

		fz_try(ctx) {
			text = fz_new_buffer(ctx, 8192);
			headline = number == 0 ? fz_new_buffer(ctx, 256) : NULL;
			ok = ReadPage(ctx, doc, number, text, headline, &facts->links);
		}
		fz_catch(ctx) {
			ok = 0;
		}

		if (ok) {
			facts->pages.push_back(CopyBuffer(ctx, text));
			if (headline != NULL)
				facts->headline = CopyBuffer(ctx, headline);
		} else {
			facts->pages.push_back("");
			spdlog::debug("page {} of {} could not be read", number + 1, path);
		}
		fz_drop_buffer(ctx, headline);
		fz_drop_buffer(ctx, text);
	}

	fz_drop_document(ctx, doc);
	fz_drop_context(ctx);
	return B_OK;
}


namespace {

/**
 * The title page with the sheets of the document under it, as a stack that is stapled at the top left: the page is repeated @p layers times behind itself, each copy shifted
 * @p step pixels to the left and up, with a thin grey edge so that the sheets can be told apart. The result has a transparent background and is @p layers * @p step larger
 * than the page in both directions. @p page is RGB without alpha.
 */
fz_pixmap*
StapledStack(fz_context* ctx, fz_pixmap* page, int layers, int step)
{
	const int shift = layers * step;
	fz_pixmap* stack = fz_new_pixmap(ctx, fz_device_rgb(ctx), page->w + shift, page->h + shift, NULL, 1);
	fz_try(ctx) {
		fz_clear_pixmap(ctx, stack);
		for (int k = layers; k >= 0; k--) {
			// (k = layers is the sheet at the far top left, 0 the title page at the bottom right)
			const int x0 = (layers - k) * step;
			const int y0 = (layers - k) * step;
			for (int y = 0; y < page->h; y++) {
				unsigned char* to = stack->samples + (size_t)(y0 + y) * stack->stride + (size_t)x0 * 4;
				const unsigned char* from = page->samples + (size_t)y * page->stride;
				for (int x = 0; x < page->w; x++, to += 4, from += page->n) {
					const bool edge = x == 0 || y == 0 || x == page->w - 1 || y == page->h - 1;
					to[0] = edge ? 0x8a : from[0];
					to[1] = edge ? 0x8a : from[1];
					to[2] = edge ? 0x8a : from[2];
					to[3] = 0xff;
				}
			}
		}
	}
	fz_catch(ctx) {
		fz_drop_pixmap(ctx, stack);
		fz_rethrow(ctx);
	}
	return stack;
}

}	// namespace


status_t
RenderTitlePage(const std::string& path, int maxSide, std::string* png)
{
	fz_context* ctx = fz_new_context(NULL, NULL, 128 * 1024 * 1024);
	if (ctx == NULL)
		return B_NO_MEMORY;

	fz_document* doc = NULL;
	fz_page* page = NULL;
	fz_buffer* buffer = NULL;
	int state = 0;		// 1 opened, 2 needs a password, 3 rendered
	fz_var(doc);
	fz_var(page);
	fz_var(buffer);
	fz_var(state);

	fz_try(ctx) {
		fz_register_document_handlers(ctx);
		doc = fz_open_document(ctx, path.c_str());
		state = 1;
		if (fz_needs_password(ctx, doc)) {
			state = 2;
		} else {
			if (fz_is_document_reflowable(ctx, doc))
				fz_layout_document(ctx, doc, 480, 720, 11);
			if (fz_count_pages(ctx, doc) > 0) {
				page = fz_load_page(ctx, doc, 0);
				const fz_rect bounds = fz_bound_page(ctx, page);
				const float longer = fz_max(bounds.x1 - bounds.x0, bounds.y1 - bounds.y0);
				if (longer > 0) {
					// (the sheets under the page make the picture larger: the page is drawn smaller by as much, so that it stays within maxSide)
					const int layers = paperboy::StapleLayers(fz_count_pages(ctx, doc));
					const int step = layers > 0 ? std::max(2, maxSide / 120) : 0;
					const float scale = (maxSide - layers * step) / longer;
					fz_pixmap* pixmap = fz_new_pixmap_from_page(ctx, page, fz_scale(scale, scale), fz_device_rgb(ctx), 0);
					fz_try(ctx) {
						if (layers > 0) {
							fz_pixmap* stack = StapledStack(ctx, pixmap, layers, step);
							fz_try(ctx)
								buffer = fz_new_buffer_from_pixmap_as_png(ctx, stack, fz_default_color_params);
							fz_always(ctx)
								fz_drop_pixmap(ctx, stack);
							fz_catch(ctx)
								fz_rethrow(ctx);
						} else {
							buffer = fz_new_buffer_from_pixmap_as_png(ctx, pixmap, fz_default_color_params);
						}
					}
					fz_always(ctx)
						fz_drop_pixmap(ctx, pixmap);
					fz_catch(ctx)
						fz_rethrow(ctx);
					state = 3;
				}
			}
		}
	}
	fz_catch(ctx) {
		spdlog::warn("could not draw the first page of {}: {}", path, fz_caught_message(ctx));
		state = state == 2 ? 2 : 0;
	}

	if (state == 3) {
		unsigned char* data = NULL;
		const size_t size = fz_buffer_storage(ctx, buffer, &data);
		png->assign(reinterpret_cast<const char*>(data), size);
	}
	fz_drop_buffer(ctx, buffer);
	fz_drop_page(ctx, page);
	fz_drop_document(ctx, doc);
	fz_drop_context(ctx);
	return state == 3 ? B_OK : (state == 2 ? B_NOT_ALLOWED : B_BAD_DATA);
}


int
PageOfLabel(const std::string& path, const std::string& label)
{
	// a printed page that is far into a document is found by the labels, the load of a page is cheap but not free
	constexpr int kMaxLabelPages = 1500;
	if (label.empty())
		return 0;

	fz_context* ctx = fz_new_context(NULL, NULL, 128 * 1024 * 1024);
	if (ctx == NULL)
		return 0;

	fz_document* doc = NULL;
	int found = 0;
	int count = 0;
	fz_var(doc);
	fz_var(found);
	fz_var(count);

	fz_try(ctx) {
		fz_register_document_handlers(ctx);
		doc = fz_open_document(ctx, path.c_str());
		if (!fz_needs_password(ctx, doc) && !fz_is_document_reflowable(ctx, doc)) {
			count = fz_count_pages(ctx, doc);
			const int limit = count < kMaxLabelPages ? count : kMaxLabelPages;
			for (int index = 0; index < limit && found == 0; index++) {
				fz_page* page = fz_load_page(ctx, doc, index);
				char text[64] = "";
				fz_try(ctx)
					fz_page_label(ctx, page, text, sizeof(text));
				fz_always(ctx)
					fz_drop_page(ctx, page);
				fz_catch(ctx)
					fz_rethrow(ctx);
				if (label == text)
					found = index + 1;
			}
		}
	}
	fz_catch(ctx) {
		spdlog::warn("could not look for page {} in {}: {}", label, path, fz_caught_message(ctx));
		found = 0;
	}
	fz_drop_document(ctx, doc);
	fz_drop_context(ctx);

	if (found > 0)
		return found;
	// no label says it: the file is numbered from 1
	char* end = NULL;
	const long number = strtol(label.c_str(), &end, 10);
	return end != NULL && *end == '\0' && number >= 1 && number <= count ? static_cast<int>(number) : 0;
}
