/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperWebPicture.h"

#include <stdint.h>
#include <string.h>
#include <strings.h>

#include <OS.h>

#include <curl/curl.h>
#include <plutobook.hpp>
#include <spdlog/spdlog.h>

#include "PaperWeb.h"

namespace paperboy {

namespace {

/** the window that the page is laid out for, in CSS pixels: a small desktop screen, upright */
constexpr float kWindowWidth = 1024;
constexpr float kWindowHeight = 1280;
constexpr long kSecondsPerResource = 10;
/** after this, what the page has not loaded yet is left out: a preview of most of a page is better than a long wait */
constexpr bigtime_t kPatience = 15000000;
constexpr size_t kMaxResourceBytes = 16 * 1024 * 1024;
/** content that is wider than the window is made smaller until it fits (the default of PlutoBook, said here because the picture depends on it) */
constexpr char kStyle[] = "@page { -pluto-shrink-to-fit: auto; }";

size_t
Take(char* data, size_t size, size_t count, void* closure)
{
	std::string* body = static_cast<std::string*>(closure);
	if (body->size() + size * count > kMaxResourceBytes)
		return 0;		// (ends the transfer)
	body->append(data, size * count);
	return size * count;
}

/**
 * Fetches what a page is made of over one connection per server, kept open. PlutoBook's own fetcher opens a new one for every style sheet, font and picture, which takes most of the
 * time of a page. Only the web is asked: a page cannot take a file of this computer into its picture.
 */
class Fetcher : public plutobook::ResourceFetcher {
public:
	Fetcher()
		:
		fHandle(curl_easy_init()),
		fDeadline(system_time() + kPatience)
	{
	}

	~Fetcher() override
	{
		if (fHandle != NULL)
			curl_easy_cleanup(fHandle);
	}

	plutobook::ResourceData fetchUrl(const std::string& url) override
	{
		// (what is written into the address itself needs no connection)
		if (strncasecmp(url.c_str(), "data:", 5) == 0)
			return plutobook::defaultResourceFetcher()->fetchUrl(url);
		if (fHandle == NULL || !IsWebAddress(url) || system_time() > fDeadline)
			return plutobook::ResourceData();

		std::string body;
		curl_easy_setopt(fHandle, CURLOPT_URL, url.c_str());
		curl_easy_setopt(fHandle, CURLOPT_WRITEFUNCTION, Take);
		curl_easy_setopt(fHandle, CURLOPT_WRITEDATA, &body);
		curl_easy_setopt(fHandle, CURLOPT_USERAGENT, "PlutoBook/" PLUTOBOOK_VERSION_STRING);
		curl_easy_setopt(fHandle, CURLOPT_ACCEPT_ENCODING, "");
		curl_easy_setopt(fHandle, CURLOPT_FAILONERROR, 1L);
		curl_easy_setopt(fHandle, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(fHandle, CURLOPT_MAXREDIRS, 10L);
		curl_easy_setopt(fHandle, CURLOPT_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(fHandle, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(fHandle, CURLOPT_TIMEOUT, kSecondsPerResource);
		const CURLcode result = curl_easy_perform(fHandle);
		if (result != CURLE_OK) {
			spdlog::debug("not loaded: {}: {}", url, curl_easy_strerror(result));
			return plutobook::ResourceData();
		}

		// "text/html; charset=utf-8"
		char* header = NULL;
		curl_easy_getinfo(fHandle, CURLINFO_CONTENT_TYPE, &header);
		const std::string type = header != NULL ? header : "";
		std::string charset;
		const size_t at = type.find("charset=");
		if (at != std::string::npos) {
			for (size_t i = at + 8; i < type.size() && type[i] != ';' && type[i] != ' '; i++) {
				if (type[i] != '"')
					charset += type[i];
			}
		}
		return plutobook::ResourceData(body.data(), body.size(), type.substr(0, type.find_first_of("; ")), charset);
	}

private:
	CURL*		fHandle;
	bigtime_t	fDeadline;
};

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

	Fetcher fetcher;
	plutobook::Book book(plutobook::PageSize(kWindowWidth * plutobook::units::px, kWindowHeight * plutobook::units::px), plutobook::PageMargins::None,
		plutobook::MediaType::Screen);
	book.setCustomResourceFetcher(&fetcher);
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
