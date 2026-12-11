/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWebPicture.h"

#include <stdint.h>
#include <string.h>

#include <plutobook.hpp>
#include <spdlog/spdlog.h>

#include "PaperWeb.h"

namespace paperboy {

namespace {

/** the window that the page is laid out for, in CSS pixels: a small desktop screen, upright */
constexpr float kWindowWidth = 1024;
constexpr float kWindowHeight = 1280;
constexpr int kSecondsPerResource = 10;
/** content that is wider than the window is made smaller until it fits (the default of PlutoBook, said here because the picture depends on it) */
constexpr char kStyle[] = "@page { -pluto-shrink-to-fit: auto; }";

plutobook_stream_status_t
Append(void* closure, const char* data, unsigned int length)
{
	static_cast<std::string*>(closure)->append(data, length);
	return PLUTOBOOK_STREAM_STATUS_SUCCESS;
}

/** whether (almost) all of the picture has one colour */
bool
IsBlank(const plutobook::ImageCanvas& canvas)
{
	const uint8_t* data = canvas.data();
	if (data == NULL)
		return true;
	const int width = canvas.width(), height = canvas.height(), stride = canvas.stride();
	uint32_t background = 0;
	memcpy(&background, data + (height - 1) * stride, sizeof(background));
	int looked = 0, other = 0;
	for (int y = 0; y < height; y += 3) {
		for (int x = 0; x < width; x += 3) {
			uint32_t pixel;
			memcpy(&pixel, data + y * stride + x * 4, sizeof(pixel));
			looked++;
			if (pixel != background)
				other++;
		}
	}
	return other < looked / 200;
}

}	// namespace


status_t
RenderWebPage(const std::string& address, int maxSide, std::string* png)
{
	if (!IsWebAddress(address) || maxSide <= 0)
		return B_BAD_VALUE;

	plutobook::defaultResourceFetcher()->setTimeout(kSecondsPerResource);
	plutobook::Book book(plutobook::PageSize(kWindowWidth * plutobook::units::px, kWindowHeight * plutobook::units::px), plutobook::PageMargins::None,
		plutobook::MediaType::Screen);
	if (!book.loadUrl(address, kStyle)) {
		spdlog::warn("could not load {}: {}", address, plutobook_get_error_message());
		return B_ERROR;
	}

	// (a page is drawn in CSS pixels)
	const float scale = maxSide / kWindowHeight;
	plutobook::ImageCanvas canvas(static_cast<int>(kWindowWidth * scale), maxSide);
	canvas.clearSurface(1, 1, 1, 1);
	canvas.scale(scale, scale);
	book.renderPage(canvas, 0);
	canvas.flush();
	if (IsBlank(canvas))
		return B_ENTRY_NOT_FOUND;

	png->clear();
	return canvas.writeToPng(Append, png) && !png->empty() ? B_OK : B_ERROR;
}

}	// namespace paperboy
