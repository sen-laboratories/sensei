/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "Paperboy.h"
#include "../../common/AttrWriter.h"

#include <algorithm>
#include <cctype>
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Node.h>
#include <NodeInfo.h>
#include <fs_attr.h>
#include <Path.h>
#include <String.h>
#include <Url.h>

#include <Application.h>
#include <Roster.h>

#include <sen/Sen.h>
#include <sen/SenAbout.h>
#include <sen/SenChoice.h>
#include <sen/SenLibrary.h>
#include <sen/SenList.h>
#include <sen/SenOntoPapers.h>
#include <sen/SenPluginSettings.h>
#include <sen/SenSocketHttp.h>
#include <sen/Sensei.h>
#include <sen/SenProvenance.h>
#include <spdlog/spdlog.h>

#include "../../common/Classification.h"
#include "PaperApi.h"
#include "PaperAuthors.h"
#include "PaperChoice.h"
#include "PaperCitationItems.h"
#include "PaperDoi.h"
#include "PaperDownloadDialog.h"
#include "PaperIntents.h"
#include "PaperJson.h"
#include "PaperKeys.h"
#include "PaperName.h"
#include "PaperReferences.h"
#include "PaperSearch.h"
#include "PaperSources.h"
#include "PaperStore.h"
#include "PaperString.h"
#include "PaperTerms.h"
#include "PaperText.h"
#include "PaperTitle.h"
#include "PaperWebPicture.h"
#include "PaperWork.h"
#include "PaperNotices.h"
#include "PaperUpdates.h"
#include "../../common/ThumbnailUtil.h"

using namespace paperboy;

namespace {

/** the folder of a Library where the files of publications are */

/** the references of one paper that are looked up: the citations of a handbook can number thousands */
constexpr size_t kMaxReferences = 300;
/** how many pages of a document are read for its reference list (a book or a thesis has hundreds), and how many works are taken from the list */
constexpr int kCitationPages = 1500;
constexpr size_t kMaxCitedWorks = 1000;
/** a title that is sent to the search is a title, not a paragraph of the document: it leaves the computer */
constexpr size_t kMaxSearchTitleLength = 250;
/** a hit of the title search must be this like the title of the document */
constexpr double kMinTitleSimilarity = 0.85;
/** pages of a web search that are read */
constexpr size_t kMaxWebCandidates = 5;
// how long to wait for a web page, and for each part of it
constexpr bigtime_t kPageTimeout = 20 * 1000000LL;
/** DOIs from the pages after the first one: only the first few, they are most likely cited papers */
constexpr size_t kMaxLaterDois = 2;

/** "Paper enriched (OpenAlex)": the headline says where the data comes from */
std::string
EnrichedTitle(const char* what, const Paper& paper)
{
	const char* const kServiceLabels[][2] = {{"openalex", "OpenAlex"}, {service::kArxiv, "arXiv"}, {service::kSemanticScholar, "Semantic Scholar"},
		{service::kDblp, "DBLP"}};
	for (const auto& label : kServiceLabels) {
		if (paper.service == label[0])
			return std::string(what) + " (" + label[1] + ")";
	}
	return what;
}


void
AddCandidate(std::vector<std::pair<std::string, const char*>>* list, const std::string& doi, const char* source)
{
	if (doi.empty())
		return;
	for (const auto& entry : *list) {
		if (entry.first == doi)
			return;
	}
	list->push_back({doi, source});
}

/** one line: runs of blanks and line breaks become one blank */
std::string
OneLine(const std::string& text)
{
	std::string out;
	bool blank = true;
	for (unsigned char c : text) {
		if (std::isspace(c)) {
			if (!blank)
				out += ' ';
			blank = true;
		} else {
			out += (char) c;
			blank = false;
		}
	}
	if (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out;
}

/** what a notice says of the work, as the first sentence of a summary; "" if there is none */
std::string
NoticeWarning(const work::NoticeSummary& notices)
{
	if (notices.status.empty())
		return std::string();
	const char* what = notices.status == "retracted" ? "was retracted" : notices.status == "superseded" ? "has a newer version"
		: notices.status == "corrected" ? "was corrected" : "has an expression of concern";
	return std::string("This work ") + what + (notices.date.empty() ? std::string() : " (" + notices.date + ")") + ". ";
}


/** why the services could not be asked, for people */
std::string
Unreachable(status_t status)
{
	switch (status) {
		case B_BUSY:
			return "OpenAlex asks to slow down, or the free daily budget of this computer's address is used up. A free key "
				"(openalex.org/settings/api) in the settings of Paperboy (api_key) gives a budget of your own.";
		case B_NOT_ALLOWED:
			return "OpenAlex refused the request: check the api_key in the settings of Paperboy.";
		default:
			return std::string("The services could not be reached: ") + strerror(status);
	}
}

/** the extension of a file name with its dot (".pdf"), "" if it has none that looks like one */
std::string
Extension(const char* name)
{
	const char* dot = strrchr(name, '.');
	return (dot != NULL && dot != name && strlen(dot) <= 6) ? dot : "";
}

}	// namespace


Paperboy::Paperboy(const Settings& settings)
	:
	fSettings(settings),
	fAccess{settings.email, settings.apiKey},
	fHttp(UserAgent(settings.email))
{
}


std::vector<Paperboy::Candidate>
Paperboy::_Candidates(const entry_ref& file, DocumentFacts* facts, bool* factsRead)
{
	*factsRead = false;
	std::vector<std::pair<std::string, const char*>> found;

	BNode node(&file);
	std::string stored = store::StoredDoi(node);
	if (!stored.empty()) {
		AddCandidate(&found, stored, source::kAttribute);
	} else {
		BPath path(&file);
		status_t status = ReadDocumentFacts(path.Path(), fSettings.maxPages, facts);
		if (status == B_OK) {
			*factsRead = true;
			for (const std::string& field : facts->metadata) {
				for (const std::string& doi : FindDois(field))
					AddCandidate(&found, doi, source::kMetadata);
			}
			if (!facts->pages.empty()) {
				for (const std::string& doi : FindDois(facts->pages.front()))
					AddCandidate(&found, doi, source::kFirstPage);
				for (const std::string& id : FindArxivIds(facts->pages.front()))
					AddCandidate(&found, ArxivDoi(id), source::kArxiv);
			}
			size_t later = 0;
			for (size_t page = 1; page < facts->pages.size() && later < kMaxLaterDois; page++) {
				for (const std::string& doi : FindDois(facts->pages[page])) {
					if (later++ < kMaxLaterDois)
						AddCandidate(&found, doi, source::kLaterPage);
				}
			}
		} else {
			spdlog::warn("could not read {}: {}", file.name, strerror(status));
		}
	}

	std::vector<Candidate> candidates;
	for (const auto& entry : found)
		candidates.push_back({entry.first, entry.second});
	return candidates;
}


status_t
Paperboy::_LookUp(const std::string& doi, Paper* paper, bool withAccess)
{
	std::string body;
	status_t status = fHttp.Get(OpenAlexWorkUrl(doi, fAccess), &body);
	if (status != B_OK)
		return status;
	if (!ParseOpenAlexWork(body, paper))
		return B_BAD_DATA;
	if (paper->doi.empty())
		paper->doi = doi;

	if (withAccess && fSettings.unpaywall) {
		if (fSettings.email.empty()) {
			spdlog::info("no e-mail address in the settings: the open access data of OpenAlex is used (Unpaywall asks for one)");
		} else {
			status = fHttp.Get(UnpaywallUrl(paper->doi, fSettings.email), &body);
			if (status == B_OK) {
				if (!ParseUnpaywall(body, paper))
					spdlog::warn("Unpaywall answered with something that is not a DOI record");
			} else if (status == B_ENTRY_NOT_FOUND) {
				spdlog::info("Unpaywall does not know {} (only DOIs of Crossref), keeping the data of OpenAlex", paper->doi);
			} else {
				spdlog::warn("Unpaywall could not be asked: {}", strerror(status));
			}
		}
	}
	return B_OK;
}


status_t
Paperboy::_LookUpById(const std::string& openAlexId, Paper* paper)
{
	std::string body;
	status_t status = fHttp.Get(OpenAlexWorkByIdUrl(openAlexId, fAccess), &body);
	if (status != B_OK)
		return status;
	return ParseOpenAlexWork(body, paper) ? B_OK : B_BAD_DATA;
}


status_t
Paperboy::_FindByTitle(const DocumentFacts& facts, Reference* chosen)
{
	std::vector<std::string> titles;
	for (const std::string& title : { facts.infoTitle, facts.headline }) {
		if (LooksLikeTitle(title) && title.size() <= kMaxSearchTitleLength)
			titles.push_back(title);
	}

	// every hit that is like the title (once; a paper without a DOI is known by its id), with how good it is; the first title that finds any is the one
	struct Match {
		Reference	hit;
		double		score;
	};
	std::vector<Match> matches;
	std::set<std::string> seen;
	for (const std::string& title : titles) {
		std::string body;
		if (fHttp.Get(OpenAlexSearchUrl(title, fAccess), &body) != B_OK)
			continue;
		const std::vector<Reference> hits = ParseOpenAlexList(body);
		for (size_t rank = 0; rank < hits.size(); rank++) {
			const Reference& hit = hits[rank];
			const std::string& key = hit.doi.empty() ? hit.openAlexId : hit.doi;
			const double similarity = TitleSimilarity(title, hit.title);
			if (similarity < kMinTitleSimilarity || !seen.insert(key).second)
				continue;
			spdlog::info("title '{}' matches '{}' ({})", title, hit.title, key);
			matches.push_back({hit, ScoreHit(similarity, (int) rank, (int) hits.size(), hit.year)});
		}
		if (!matches.empty())
			break;
	}
	if (matches.empty())
		return B_ENTRY_NOT_FOUND;

	size_t best = 0;
	for (size_t i = 1; i < matches.size(); i++) {
		if (matches[i].score > matches[best].score)
			best = i;
	}
	if (matches.size() == 1 || !fSettings.choose) {
		*chosen = matches[best].hit;
		return B_OK;
	}

	// several papers have this title: the user says which one is it
	std::vector<sen::Candidate> candidates;
	for (const Match& match : matches) {
		sen::Candidate candidate;
		candidate.title = match.hit.title.empty() ? "(no title)" : match.hit.title.c_str();
		if (match.hit.year > 0)
			candidate.subtitle << match.hit.year;
		if (!match.hit.doi.empty())
			candidate.detail << "DOI " << match.hit.doi.c_str();
		else
			candidate.detail << "OpenAlex " << match.hit.openAlexId.c_str();
		candidate.source = match.hit.doi.empty() ? "OpenAlex" : SourceOfDoi(match.hit.doi).c_str();
		candidate.score = (float) match.score;
		candidates.push_back(candidate);
	}

	const int32 picked = _AskWhich(candidates);
	if (picked < 0 || picked >= (int32) matches.size())
		return B_CANCELED;

	*chosen = matches[picked].hit;
	spdlog::info("the user chose {}", chosen->doi.empty() ? chosen->openAlexId : chosen->doi);
	return B_OK;
}


int32
Paperboy::_AskWhich(const std::vector<sen::Candidate>& candidates, const char* title, const char* prompt)
{
	return sen::ChooseCandidate(title, prompt, candidates, _Logo());
}


BBitmap*
Paperboy::_Logo()
{
	app_info info;
	if (be_app == NULL || be_app->GetAppInfo(&info) != B_OK)
		return NULL;
	return sen::LoadPluginLogo(info.signature);
}


status_t
Paperboy::_SearchWeb(const std::string& title, const std::vector<std::string>& families, int year, Paper* paper, WebPage* page, std::string* providers,
	std::string* problems)
{
	// (the family name: the last word of how the first author is written)
	std::string family = families.empty() ? "" : families.front();
	if (const size_t blank = family.rfind(' '); blank != std::string::npos)
		family.erase(0, blank + 1);

	// the search is asked without the address of the user
	HttpClient web(UserAgent(""));
	HttpOptions options;
	options.maxAttempts = 1;
	options.networkRetries = 1;

	std::vector<SearchHit> hits;
	auto take = [&](const char* provider, status_t status, const std::string& body) {
		if (status == B_NOT_ALLOWED) {
			*problems += std::string(" ") + provider + " refused the key.";
		} else if (status == B_BUSY) {
			*problems += std::string(" ") + provider + " has no requests left for now.";
		} else if (status != B_OK) {
			*problems += std::string(" ") + provider + " did not answer (" + strerror(status) + ").";
		} else {
			const std::vector<SearchHit> found = ParseSearchHits(body, provider);
			spdlog::info("{}: {} hits for '{}'", provider, found.size(), title);
			hits.insert(hits.end(), found.begin(), found.end());
		}
	};
	if (fSettings.AsksContextDev()) {
		HttpOptions search = options;
		const std::string request = ContextDevSearchBody(title, family);
		search.post = &request;
		if (!fSettings.contextDevKey.empty()) {
			search.keyHeader = "Authorization";
			search.key = "Bearer " + fSettings.contextDevKey;
		}
		std::string body;
		const status_t status = web.Get(kContextDevSearchUrl, &body, search);
		take(kContextDev, status, body);
	}
	if (fSettings.AsksMarginalia()) {
		HttpOptions search = options;
		search.keyHeader = "API-Key";
		search.key = fSettings.marginaliaKey;
		std::string body;
		const status_t status = web.Get(MarginaliaSearchUrl(title, family), &body, search);
		take(kMarginalia, status, body);
	}

	// only what has the cited title; the same page from both is one
	std::vector<SearchHit> titled;
	std::map<std::string, size_t> known;
	for (const SearchHit& hit : hits) {
		if (!HitHasTitle(hit.title, title))
			continue;
		const auto [at, added] = known.insert({AddressKey(hit.url), titled.size()});
		if (added)
			titled.push_back(hit);
		else if (titled[at->second].provider.find(hit.provider) == std::string::npos)
			titled[at->second].provider += ", " + hit.provider;
	}
	spdlog::info("{} of {} hits have the title", titled.size(), hits.size());

	// a hit that is an identifier is the paper itself, if its author is the cited one
	for (const SearchHit& hit : titled) {
		if (!IsIdentifierAddress(hit.url))
			continue;
		std::vector<std::string> dois = FindDois(hit.url);
		if (dois.empty() && HostOf(hit.url) == "arxiv.org") {
			const std::vector<std::string> ids = FindArxivIds("arXiv:" + hit.url.substr(hit.url.rfind('/') + 1));
			if (!ids.empty())
				dois.push_back(ArxivDoi(ids.front()));
		}
		Paper found;
		if (dois.empty() || _LookUp(dois.front(), &found, true) != B_OK)
			continue;
		std::vector<std::string> authors;
		for (const Author& author : found.authors)
			authors.push_back(author.name);
		if (NamesAuthor(family, authors)) {
			*paper = found;
			*providers = hit.provider;
			return B_OK;
		}
	}

	// the pages themselves: what they say of themselves has to fit
	HttpOptions html;
	html.accept = "text/html";
	html.maxAttempts = 1;
	html.networkRetries = 0;
	std::vector<WebCandidate> candidates;
	std::set<std::string> pages;
	for (size_t rank = 0; rank < titled.size() && candidates.size() < kMaxWebCandidates; rank++) {
		const SearchHit& hit = titled[rank];
		if (IsIdentifierAddress(hit.url))
			continue;
		std::string body;
		const status_t status = web.Get(hit.url, &body, html);
		if (status != B_OK) {
			spdlog::info("{} could not be read: {}", hit.url, strerror(status));
			continue;
		}
		WebCandidate candidate;
		candidate.page = ParseWebPage(body, hit.url);
		if (candidate.page.title.empty() || !PageIsOf(candidate.page, title) || !pages.insert(AddressKey(candidate.page.url)).second)
			continue;
		const int pageYear = atoi(candidate.page.date.c_str());
		if (year > 0 && pageYear > 0 && std::abs(pageYear - year) > 1)
			continue;
		std::vector<std::string> texts = candidate.page.authors;
		texts.insert(texts.end(), {candidate.page.description, hit.title, hit.snippet});
		candidate.namesAuthor = NamesAuthor(family, texts);
		candidate.providers = hit.provider;
		candidate.rank = (int) rank;
		candidates.push_back(candidate);
	}
	if (candidates.empty())
		return B_ENTRY_NOT_FOUND;

	auto chosen = [&](const WebCandidate& candidate) {
		*page = candidate.page;
		*providers = candidate.providers;
		return B_OK;
	};
	if (candidates.size() == 1 && candidates.front().namesAuthor)
		return chosen(candidates.front());

	// several: the Wayback Machine says which was there first (only the addresses of the hits are sent to it)
	if (candidates.size() > 1) {
		for (WebCandidate& candidate : candidates) {
			std::string body;
			if (web.Get(WaybackFirstCaptureUrl(candidate.page.url), &body, options) == B_OK)
				candidate.captured = ParseFirstCapture(body);
		}
		OrderCandidates(&candidates, year);
	}
	for (const WebCandidate& candidate : candidates)
		spdlog::info("candidate {} (names the author: {}, first copy: {})", candidate.page.url, candidate.namesAuthor, candidate.captured.empty() ? "none" : candidate.captured);

	if (!fSettings.choose)
		return candidates.front().namesAuthor ? chosen(candidates.front()) : B_ENTRY_NOT_FOUND;

	std::vector<sen::Candidate> rows;
	for (size_t i = 0; i < candidates.size(); i++) {
		const WebCandidate& candidate = candidates[i];
		sen::Candidate row;
		row.title = candidate.page.title.c_str();
		row.subtitle = HostOf(candidate.page.url).c_str();
		if (candidate.captured.size() >= 8) {
			row.subtitle << " - first archived " << candidate.captured.substr(0, 4).c_str() << "-" << candidate.captured.substr(4, 2).c_str() << "-"
				<< candidate.captured.substr(6, 2).c_str();
		}
		row.detail = candidate.page.url.c_str();
		row.source = candidate.providers.c_str();
		row.score = 1.0f - (float) i / (candidates.size() + 1);
		rows.push_back(row);
	}
	const int32 picked = _AskWhich(rows, "Choose a page", candidates.size() > 1 ? "Several pages have this title. Which one is the cited work?" : "Is this the cited work?");
	if (picked < 0 || picked >= (int32) candidates.size())
		return B_CANCELED;
	return chosen(candidates[picked]);
}


status_t
Paperboy::_FindElsewhere(const DocumentFacts& facts, bool factsRead, const std::vector<std::string>& arxivIds, Paper* found, const char** how)
{
	// each of them says how often it can be asked (arXiv: one request in three seconds), and they are asked once: a source that does not answer is skipped
	HttpOptions arxivOptions;
	arxivOptions.minInterval = 3000000;
	arxivOptions.accept = "application/atom+xml";
	arxivOptions.maxAttempts = 1;
	HttpOptions jsonOptions;
	jsonOptions.minInterval = 1000000;
	jsonOptions.maxAttempts = 1;

	// the identifier that the document names: that is the paper
	if (fSettings.arxiv) {
		for (const std::string& id : arxivIds) {
			std::string body;
			std::vector<Paper> papers;
			const status_t status = fHttp.Get(ArxivIdUrl(id), &body, arxivOptions);
			if (status == B_OK && ParseArxivFeed(body, &papers) && !papers.empty()) {
				*found = papers.front();
				*how = source::kArxiv;
				spdlog::info("arXiv knows {}: '{}'", id, found->title);
				return B_OK;
			}
			if (status != B_OK && status != B_ENTRY_NOT_FOUND)
				spdlog::info("arXiv did not answer for {}: {}", id, strerror(status));
		}
	}

	if (!fSettings.titleSearch || !factsRead)
		return B_ENTRY_NOT_FOUND;

	std::vector<std::string> titles;
	for (const std::string& title : { facts.infoTitle, facts.headline }) {
		if (LooksLikeTitle(title) && title.size() <= kMaxSearchTitleLength)
			titles.push_back(title);
	}
	if (titles.empty())
		return B_ENTRY_NOT_FOUND;

	struct Service {
		const char*		name;
		const char*		label;
		bool			enabled;
		std::string		(*address)(const std::string&);
		bool			(*parse)(const std::string&, std::vector<Paper>*);
		HttpOptions		options;
	};
	const Service services[] = {
		{service::kSemanticScholar, "Semantic Scholar", fSettings.semanticScholar, SemanticScholarSearchUrl, ParseSemanticScholarSearch, jsonOptions},
		{service::kDblp, "DBLP", fSettings.dblp, DblpSearchUrl, ParseDblpSearch, jsonOptions},
		{service::kArxiv, "arXiv", fSettings.arxiv, ArxivSearchUrl, ParseArxivFeed, arxivOptions},
	};

	struct Match {
		Paper	paper;
		double	score;
	};
	for (const Service& source : services) {
		if (!source.enabled)
			continue;

		std::vector<Match> matches;
		std::set<std::string> seen;
		for (const std::string& title : titles) {
			std::string body;
			const status_t status = fHttp.Get(source.address(title), &body, source.options);
			if (status == B_ENTRY_NOT_FOUND)
				continue;
			if (status != B_OK) {
				spdlog::info("{} did not answer: {}", source.label, strerror(status));
				break;
			}
			std::vector<Paper> hits;
			if (!source.parse(body, &hits)) {
				// (a page that wants proof of being no bot, an answer that says "too many requests")
				spdlog::info("{} answered with something that is no list of papers", source.label);
				break;
			}
			for (size_t rank = 0; rank < hits.size(); rank++) {
				const Paper& hit = hits[rank];
				const double similarity = TitleSimilarity(title, hit.title);
				const std::string key = !hit.doi.empty() ? hit.doi : (!hit.arxivId.empty() ? hit.arxivId : NormalizeTitle(hit.title));
				if (similarity < kMinTitleSimilarity || !seen.insert(key).second)
					continue;
				spdlog::info("title '{}' matches '{}' at {}", title, hit.title, source.label);
				matches.push_back({hit, ScoreHit(similarity, (int) rank, (int) hits.size(), hit.year)});
			}
			if (!matches.empty())
				break;
		}
		if (matches.empty())
			continue;

		size_t best = 0;
		for (size_t i = 1; i < matches.size(); i++) {
			if (matches[i].score > matches[best].score)
				best = i;
		}
		if (matches.size() > 1 && fSettings.choose) {
			std::vector<sen::Candidate> candidates;
			for (const Match& match : matches) {
				sen::Candidate candidate;
				candidate.title = match.paper.title.c_str();
				if (match.paper.year > 0)
					candidate.subtitle << match.paper.year;
				if (!match.paper.venue.empty())
					candidate.subtitle << (candidate.subtitle.IsEmpty() ? "" : " - ") << match.paper.venue.c_str();
				if (!match.paper.doi.empty())
					candidate.detail << "DOI " << match.paper.doi.c_str();
				else if (!match.paper.arxivId.empty())
					candidate.detail << "arXiv " << match.paper.arxivId.c_str();
				candidate.source = source.label;
				candidate.score = (float) match.score;
				candidates.push_back(candidate);
			}
			const int32 picked = _AskWhich(candidates);
			if (picked < 0 || picked >= (int32) matches.size())
				return B_CANCELED;
			best = (size_t) picked;
		}
		*found = matches[best].paper;
		*how = source::kTitle;
		return B_OK;
	}
	return B_ENTRY_NOT_FOUND;
}


void
Paperboy::_FetchReferences(const Paper& paper, std::vector<Reference>* references)
{
	std::vector<std::string> ids = paper.referencedWorks;
	if (ids.size() > kMaxReferences) {
		spdlog::info("{} cites {} works, the first {} are looked up", paper.doi, ids.size(), kMaxReferences);
		ids.resize(kMaxReferences);
	}

	std::vector<Reference> known;
	for (size_t start = 0; start < ids.size(); start += kBatchSize) {
		std::vector<std::string> batch(ids.begin() + start, ids.begin() + std::min(ids.size(), start + kBatchSize));
		std::string body;
		status_t status = fHttp.Get(OpenAlexBatchUrl(batch, fAccess), &body);
		if (status != B_OK) {
			spdlog::warn("could not look up the cited works: {}", strerror(status));
			break;
		}
		for (const Reference& reference : ParseOpenAlexList(body))
			known.push_back(reference);
	}

	// in the order of the paper, a work that the service did not return stays with its id alone
	for (const std::string& id : ids) {
		auto hit = std::find_if(known.begin(), known.end(), [&](const Reference& r) { return r.openAlexId == id; });
		if (hit != known.end()) {
			references->push_back(*hit);
		} else {
			Reference reference;
			reference.openAlexId = id;
			references->push_back(reference);
		}
	}
}


/** the signature of the plugin, as in Resources.rdef */
static constexpr char kPluginSignature[] = "application/x-vnd.sen-plugin.sen-labs.paperboy";


static bool
HasThumbnail(const entry_ref& file)
{
	attr_info info;
	return BNode(&file).GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) == B_OK && info.size > 0;
}


status_t
Paperboy::MakeThumbnail(const entry_ref& file, bool replace)
{
	const bool wanted = fSettings.thumbnail;
	fSettings.thumbnail = true;
	bool done = false;
	if (store::IsReference(file)) {
		const std::vector<entry_ref> publications = work::PublicationsOf(file);
		for (const entry_ref& publication : publications) {
			_WritePageCount(publication, replace);
			_WriteThumbnail(publication, replace);
		}
		// the one of the best publication (a file before the bookmark of the page), else of any that has one
		const int best = work::PreferredPublication(publications);
		if (best >= 0 && HasThumbnail(publications[best]))
			_ShareThumbnail(publications[best], file, replace);
		else {
			for (const entry_ref& publication : publications) {
				if (HasThumbnail(publication)) {
					_ShareThumbnail(publication, file, replace);
					break;
				}
			}
		}
		done = HasThumbnail(file);
	} else {
		_WritePageCount(file, replace);
		done = _WriteThumbnail(file, replace) || (!replace && HasThumbnail(file));
	}
	fSettings.thumbnail = wanted;
	return done ? B_OK : B_ERROR;
}


void
Paperboy::_WritePageCount(const entry_ref& file, bool replace)
{
	BNode node(&file);
	attr_info info;
	if (node.InitCheck() != B_OK || (!replace && node.GetAttrInfo(sen::onto::papers::attr::kNumberOfPages, &info) == B_OK))
		return;
	BPath path(&file);
	const int32 pages = CountPages(path.Path());
	if (pages > 0) {
		sensei::AttrWriter writer(node);
		writer.Int32(sen::onto::papers::attr::kNumberOfPages, pages);
		writer.Finish();
	}
}


bool
Paperboy::_WriteThumbnail(const entry_ref& file, bool replace)
{
	if (!fSettings.thumbnail)
		return false;
	BNode node(&file);
	attr_info info;
	if (node.InitCheck() != B_OK || (!replace && node.GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) == B_OK && info.size > 0))
		return false;
	// 800 pixels on the longer side by default: the file manager scales it down for its icons, and the picture that a click in Shoji enlarges can still be read, without making the file much larger
	const int side = ThumbnailSide(fSettings.thumbnailSize);
	BPath path(&file);
	std::string png;
	const std::string address = work::BookmarkAddress(file);
	if (!address.empty()) {
		if (fSettings.localOnly || RenderWebPage(address, side, &png) != B_OK)
			return false;
	} else if (RenderTitlePage(path.Path(), side, &png) != B_OK || png.empty())
		return false;
	const status_t status = WriteThumbnail(&file, png);
	if (status != B_OK)
		spdlog::warn("could not write the thumbnail of {}: {}", file.name, strerror(status));
	return status == B_OK;
}


void
Paperboy::_ShareThumbnail(const entry_ref& from, const entry_ref& to, bool replace)
{
	BNode source(&from), target(&to);
	attr_info info;
	// (the Reference shows the number of pages of its publication, as it shows its picture)
	int32 pages = 0;
	if (source.ReadAttr(sen::onto::papers::attr::kNumberOfPages, B_INT32_TYPE, 0, &pages, sizeof(pages)) == (ssize_t)sizeof(pages)
			&& (replace || target.GetAttrInfo(sen::onto::papers::attr::kNumberOfPages, &info) != B_OK))
		sensei::AttrWriter(target).Int32(sen::onto::papers::attr::kNumberOfPages, pages);
	if (!fSettings.thumbnail || source.GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) != B_OK || info.size <= 0 || info.size > 4 * 1024 * 1024)
		return;
	attr_info has;
	if (!replace && target.GetAttrInfo(THUMBNAIL_ATTR_NAME, &has) == B_OK && has.size > 0)
		return;
	std::string image(info.size, '\0');
	if (source.ReadAttr(THUMBNAIL_ATTR_NAME, info.type, 0, &image[0], info.size) == info.size)
		WriteThumbnail(&to, image);
}


bool
Paperboy::_Rename(entry_ref* file, const Paper& paper)
{
	std::string name = BuildFileName(fSettings.renamePattern, paper, Extension(file->name), fSettings.renameUnderscores);
	if (name.empty() || name == file->name)
		return false;

	BEntry entry(file);
	std::string extension = Extension(name.c_str());
	std::string stem = name.substr(0, name.size() - extension.size());
	const char* separator = fSettings.renameUnderscores ? "_" : " ";
	for (int attempt = 1; attempt <= 9; attempt++) {
		std::string candidate = attempt == 1 ? name : stem + separator + std::to_string(attempt) + extension;
		if (candidate == file->name)
			return false;
		status_t status = entry.Rename(candidate.c_str(), false);
		if (status == B_OK) {
			entry.GetRef(file);
			spdlog::info("renamed to {}", candidate);
			return true;
		}
		if (status != B_FILE_EXISTS) {
			spdlog::warn("could not rename {} to {}: {}", file->name, candidate, strerror(status));
			return false;
		}
	}
	return false;
}


std::string
Paperboy::_DocumentTitle(const DocumentFacts& facts) const
{
	for (const std::string& candidate : { facts.infoTitle, facts.headline }) {
		std::string title = OneLine(candidate);
		if (LooksLikeTitle(title) && title.size() <= kMaxSearchTitleLength)
			return title;
	}
	return "";
}


status_t
Paperboy::PrintText(const entry_ref& file)
{
	DocumentFacts facts;
	BPath path(&file);
	status_t status = ReadDocumentFacts(path.Path(), kCitationPages, &facts);
	if (status != B_OK) {
		std::fprintf(stderr, "could not read %s: %s\n", file.name, strerror(status));
		return status;
	}
	for (size_t i = 0; i < facts.pages.size(); i++)
		std::printf("%s%s", i > 0 ? "\f" : "", facts.pages[i].c_str());
	return B_OK;
}


status_t
Paperboy::PrintFacts(const entry_ref& file)
{
	DocumentFacts facts;
	BPath path(&file);
	status_t status = ReadDocumentFacts(path.Path(), fSettings.maxPages, &facts);
	if (status != B_OK) {
		std::printf("could not read %s: %s\n", file.name, strerror(status));
		return status;
	}
	std::printf("pages: %d\ntitle field: %s\nheadline: %s\n", facts.pageCount, facts.infoTitle.c_str(), facts.headline.c_str());
	for (const std::string& field : facts.metadata)
		std::printf("field: %s\n", field.c_str());
	std::printf("document title: %s\n", _DocumentTitle(facts).c_str());
	for (const std::string& doi : (facts.pages.empty() ? std::vector<std::string>() : FindDois(facts.pages.front())))
		std::printf("DOI on the first page: %s\n", doi.c_str());
	if (!facts.pages.empty())
		std::printf("--- first page (start)\n%s\n", facts.pages.front().substr(0, 1500).c_str());
	return B_OK;
}


status_t
Paperboy::Identify(const entry_ref& file, BMessage* reply)
{
	// (a Reference is the work already, its type is not the one of a file of a paper)
	if (store::IsReference(file))
		return B_ENTRY_NOT_FOUND;
	DocumentFacts facts;
	bool factsRead;
	std::vector<Candidate> candidates = _Candidates(file, &facts, &factsRead);

	// a DOI that the file itself states says "paper"; one that turns up on later pages is more likely a citation
	for (const Candidate& candidate : candidates) {
		if (std::string(candidate.source) == source::kLaterPage)
			continue;
		status_t status = store::SetSemanticType(file);
		if (status != B_OK)
			return status;
		reply->AddString(sensei::key::kSemanticType, kSemanticType);
		reply->AddString(attr::kIdentifier, candidate.doi.c_str());
		spdlog::info("{} is a paper: {} ({})", file.name, candidate.doi, candidate.source);
		return B_OK;
	}
	spdlog::info("{} has no DOI of its own", file.name);
	return B_ENTRY_NOT_FOUND;
}


bool
Paperboy::NeedsEnrichment(const entry_ref& file)
{
	if (fSettings.localOnly || store::IsReference(file))
		return false;
	// (what the plugin has found out of a file is in its state: a file that was looked up, found or not, is not looked up again on its own)
	BNode node(&file);
	attr_info info;
	return node.InitCheck() == B_OK && node.GetAttrInfo(attr::kState, &info) != B_OK;
}


status_t
Paperboy::Enrich(entry_ref* file, BMessage* reply, bool wipe)
{
	fSummary.clear();
	fSummaryTitle = "Paper not enriched";
	const bool overwrite = wipe || fSettings.overwrite;
	if (store::IsReference(*file))
		return EnrichReference(file, reply, overwrite);

	DocumentFacts facts;
	bool factsRead;
	std::vector<Candidate> candidates = _Candidates(*file, &facts, &factsRead);

	Paper paper;
	std::string doiSource;
	bool found = false;
	for (const Candidate& candidate : candidates) {
		Paper attempt;
		status_t status = _LookUp(candidate.doi, &attempt, true);
		// a DOI of a later page is most often that of a cited work: it is the paper of the file only if the first page says its title
		if (status == B_OK && std::string(candidate.source) == source::kLaterPage
			&& (facts.pages.empty() || !TitleIsIn(facts.pages.front(), attempt.title))) {
			spdlog::info("{} is cited, not the paper of the file", candidate.doi);
			continue;
		}
		if (status == B_OK) {
			paper = attempt;
			doiSource = candidate.source;
			found = true;
			break;
		}
		if (status != B_ENTRY_NOT_FOUND) {
			// the services could not be asked: say nothing about the file
			spdlog::error("lookup of {} failed: {}", candidate.doi, strerror(status));
			fSummary = Unreachable(status);
			return status;
		}
		spdlog::info("OpenAlex does not know {} ({})", candidate.doi, candidate.source);
	}

	if (!factsRead && !found && (fSettings.titleSearch || fSettings.rename)) {
		BPath path(file);
		factsRead = ReadDocumentFacts(path.Path(), fSettings.maxPages, &facts) == B_OK;
	}

	if (!found && fSettings.titleSearch && factsRead) {
		Reference hit;
		const status_t search = _FindByTitle(facts, &hit);
		if (search == B_CANCELED) {
			// the user did not choose: nothing is written, not even the title of the document
			fSummary = std::string("No paper was chosen for ") + file->name + ": nothing was changed.";
			return B_CANCELED;
		}
		if (search == B_OK && (!hit.doi.empty() || !hit.openAlexId.empty())) {
			Paper attempt;
			status_t status = !hit.doi.empty() ? _LookUp(hit.doi, &attempt, true) : _LookUpById(hit.openAlexId, &attempt);
			if (status == B_OK) {
				paper = attempt;
				doiSource = source::kTitle;
				found = true;
			} else if (status != B_ENTRY_NOT_FOUND) {
				fSummary = Unreachable(status);
				return status;
			}
		}
	}

	// The other sources (arXiv by the identifier that the document names, then the title at Semantic Scholar, DBLP and arXiv). What they find is a paper like any
	// other: it gets the semantic type. A cited paper's arXiv identifier from a later page is not the paper of the file.
	if (!found && (fSettings.semanticScholar || fSettings.dblp || fSettings.arxiv)) {
		std::vector<std::string> arxivIds;
		static const std::string kArxivDoiPrefix = "10.48550/arxiv.";
		for (const Candidate& candidate : candidates) {
			if (std::string(candidate.source) != source::kLaterPage && candidate.doi.compare(0, kArxivDoiPrefix.size(), kArxivDoiPrefix) == 0)
				arxivIds.push_back(candidate.doi.substr(kArxivDoiPrefix.size()));
		}
		Paper other;
		const char* how = source::kTitle;
		const status_t search = _FindElsewhere(facts, factsRead, arxivIds, &other, &how);
		if (search == B_CANCELED) {
			fSummary = std::string("No paper was chosen for ") + file->name + ": nothing was changed.";
			return B_CANCELED;
		}
		if (search == B_OK) {
			paper = other;
			doiSource = how;
			found = true;
		}
	}

	BNode node(file);
	if (!found) {
		// no service knows the paper; the document may still say what it is called
		std::string title = factsRead ? _DocumentTitle(facts) : "";
		if (title.empty()) {
			store::WriteNotFound(node, candidates.empty() ? outcome::kDoiNotFound : outcome::kNotInOpenAlex);
			fSummary = std::string(candidates.empty() ? "No DOI and no title that a scientific source knows in " : "No source knows the DOIs of ")
				+ file->name + ".";
			return B_ENTRY_NOT_FOUND;
		}

		status_t status = store::WriteDocumentTitle(node, title, overwrite);
		if (status != B_OK) {
			fSummary = std::string("Could not write the title of ") + file->name + ": " + strerror(status);
			return status;
		}
		Paper named;
		named.title = title;
		bool renamed = fSettings.rename && _Rename(file, named);
		if (renamed)
			reply->AddRef("refs", file);
		_WritePageCount(*file, overwrite);
		_WriteThumbnail(*file, overwrite);
		reply->AddString(attr::kTitle, title.c_str());
		fSummaryTitle = "Title from the document";
		fSummary = "'" + title + "' is not in the sources (OpenAlex and the others): the title is the one of the document" + (renamed ? ", the file is named after it." : ".");
		spdlog::info("{}", fSummary);
		return B_OK;
	}

	// (the title without the mark of a publisher; a paper that is known as retracted stays so, also if the notice is not read this time)
	BString held;
	if (node.ReadAttrString(sen::onto::papers::attr::kStatus, &held) == B_OK && held == "retracted")
		paper.retracted = true;
	UnmarkTitle(&paper);

	std::vector<Reference> references;
	_FetchReferences(paper, &references);
	const size_t citesRetracted = fSettings.checkUpdates
		? std::count_if(references.begin(), references.end(), [](const Reference& r) { return r.retracted; }) : 0;

	store::EnsureIndex(*file);
	status_t status = store::WritePaper(node, paper, doiSource.c_str(), paper.fromUnpaywall, overwrite, references);
	if (status != B_OK) {
		spdlog::error("could not write the attributes of {}: {}", file->name, strerror(status));
		fSummary = std::string("Could not write the attributes of ") + file->name + ": " + strerror(status);
		return status;
	}
	status = store::SetSemanticType(*file);
	if (status != B_OK) {
		fSummary = std::string("Could not write the type of ") + file->name + ": " + strerror(status);
		return status;
	}

	bool renamed = fSettings.rename && _Rename(file, paper);
	if (renamed)
		reply->AddRef("refs", file);
	_WritePageCount(*file, overwrite);
	_WriteThumbnail(*file, overwrite);

	// the authors are people next to the paper (after the rename: their relation is to the file as it is called now)
	// the work of the paper: the Reference that the file is a publication of
	entry_ref reference;
	bool hasReference = false, madeReference = false;
	if (fSettings.reference && sen::plugins::ExtractEntitiesIntoFiles()) {
		const status_t made = work::MakeWork(*file, paper, overwrite, &reference, &madeReference);
		hasReference = made == B_OK;
		if (hasReference) {
			_ShareThumbnail(*file, reference, overwrite);
			work::ForgetRelations(reference);
			const status_t related = work::RelatePublication(*file, reference, work::VersionStageOf(paper));
			if (related != B_OK && related != B_NOT_INITIALIZED)
				spdlog::warn("could not relate {} to its Reference: {}", file->name, strerror(related));
			if (paper.retracted)
				work::RaiseStatusOfWork(&reference, paper.doi, "retracted");
		}
	}
	if (paper.retracted)
		work::RaiseStatusOfWork(file, paper.doi, "retracted");

	work::NoticeSummary notices;
	if (fSettings.checkUpdates)
		work::KeepNotices(fHttp, hasReference ? &reference : NULL, *file, paper, &notices);
	// (only Crossref knew of the retraction: the file is named again)
	if (notices.status == "retracted" && !paper.retracted) {
		paper.retracted = true;
		if (fSettings.rename && _Rename(file, paper)) {
			renamed = true;
			reply->RemoveName("refs");
			reply->AddRef("refs", file);
		}
	}

	// the abstract is a text of its own that describes the work and the file
	const status_t kept = work::StorePaperAbstract(*file, hasReference ? &reference : NULL, paper.abstract, paper.language, overwrite);
	if (kept != B_OK && kept != B_NOT_INITIALIZED)
		spdlog::warn("could not keep the abstract of {}: {}", file->name, strerror(kept));

	int32 authors = 0, institutions = 0;
	if (fSettings.authors != "no" && !paper.authors.empty() && sen::plugins::ExtractEntitiesIntoFiles()) {
		AuthorMaker maker(&fHttp, fSettings, overwrite);
		authors = maker.MakeAuthors(*file, paper, hasReference ? &reference : NULL);
		institutions = maker.InstitutionsMade();
	}

	// the topics and keywords are Topic and Label entities that the paper (and the work) is associated with
	int32 topics = 0, labels = 0;
	if (fSettings.topics && (!paper.topics.empty() || !paper.keywords.empty()) && sen::plugins::ExtractEntitiesIntoFiles()) {
		std::vector<std::string> topicTerms, labelTerms;
		paperboy::ClassificationTerms(paper, fSettings.maxAuthors > 0 ? (size_t)fSettings.maxAuthors : 0, &topicTerms, &labelTerms);
		sensei::ClassificationMaker classes;
		classes.Make(*file, topicTerms, labelTerms, hasReference ? &reference : NULL);
		topics = classes.TopicsMade();
		labels = classes.LabelsMade();
	}

	reply->AddString(sensei::key::kSemanticType, kSemanticType);
	if (!paper.doi.empty())
		reply->AddString(attr::kIdentifier, paper.doi.c_str());
	reply->AddString(attr::kTitle, paper.title.c_str());
	fSummaryTitle = EnrichedTitle("Paper enriched", paper);
	if (!notices.status.empty())
		fSummaryTitle += ": " + notices.status;
	fSummary = NoticeWarning(notices) + "'" + paper.title + "'" + (paper.oaStatus.empty() ? "" : ", open access: " + paper.oaStatus)
		+ (paper.fromOpenAlex ? ", " + std::to_string(references.size()) + " cited works" : std::string())
		+ (citesRetracted > 0 ? " (" + std::to_string(citesRetracted) + " of them retracted)" : std::string())
		+ (hasReference ? std::string(madeReference ? ", Reference made" : ", Reference found") : std::string())
		+ (authors > 0 ? ", " + std::to_string(authors) + (authors == 1 ? " author" : " authors") : "")
		+ (institutions > 0 ? " and " + std::to_string(institutions) + (institutions == 1 ? " new institution" : " new institutions") : "")
		+ (topics > 0 ? ", " + std::to_string(topics) + (topics == 1 ? " new topic" : " new topics") : "")
		+ (labels > 0 ? ", " + std::to_string(labels) + (labels == 1 ? " new label" : " new labels") : "")
		+ (notices.about > 0 ? ", a notice about " + std::to_string(notices.about) + (notices.about == 1 ? " work" : " works") : "")
		+ (renamed ? "; the file is named after the title." : ".");
	spdlog::info("{}: {} ({})", file->name, fSummary, doiSource);
	return B_OK;
}


status_t
Paperboy::_FindWorkByTitle(const entry_ref& reference, Paper* paper)
{
	BNode node(&reference);
	BString title;
	if (!fSettings.titleSearch || node.ReadAttrString(attr::kTitle, &title) != B_OK || title.IsEmpty())
		return B_ENTRY_NOT_FOUND;
	int year = 0;
	time_t date = 0;
	struct tm parts;
	if (node.ReadAttr(attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) == (ssize_t) sizeof(date) && gmtime_r(&date, &parts) != NULL)
		year = parts.tm_year + 1900;
	auto otherYear = [year](int found) { return year > 0 && found > 0 && abs(found - year) > 1; };

	DocumentFacts facts;
	facts.infoTitle = title.String();
	Paper found;
	paperboy::Reference hit;
	status_t status = _FindByTitle(facts, &hit);
	if (status == B_OK && !otherYear(hit.year))
		status = hit.doi.empty() ? _LookUpById(hit.openAlexId, &found) : _LookUp(hit.doi, &found, true);
	else if (status != B_CANCELED) {
		const char* how = NULL;
		status = _FindElsewhere(facts, true, std::vector<std::string>(), &found, &how);
		if (status == B_OK && otherYear(found.year))
			status = B_ENTRY_NOT_FOUND;
	}
	if (status != B_OK)
		return status;
	*paper = found;
	return store::WriteReference(node, found, false);
}


status_t
Paperboy::FetchPublication(entry_ref* ref, entry_ref* file, std::string* page)
{
	entry_ref& reference = *ref;		// (renamed if it turns out to be retracted)
	page->clear();
	Paper paper;
	BMessage unused;
	status_t status = EnrichReference(&reference, &unused, false, &paper);
	if (status == B_ENTRY_NOT_FOUND)
		status = _FindWorkByTitle(reference, &paper);

	BNode referenceNode(&reference);
	BString text;
	std::string title = paper.title;
	if (title.empty())
		title = referenceNode.ReadAttrString(attr::kTitle, &text) == B_OK ? text.String() : reference.name;
	fSummaryTitle = "Cited paper not fetched";

	// where a copy may be: the open access locations that were found, what the Reference has, and arXiv
	std::vector<std::string> addresses;
	auto add = [&addresses](const std::string& address) {
		if (!address.empty() && std::find(addresses.begin(), addresses.end(), address) == addresses.end())
			addresses.push_back(address);
	};
	auto collect = [&]() {
		for (const Location& location : paper.locations)
			add(location.pdfUrl);
		if (referenceNode.ReadAttrString(attr::kContentUrl, &text) == B_OK)
			add(text.String());
		if (!paper.arxivId.empty())
			add("https://arxiv.org/pdf/" + paper.arxivId);
		else if (referenceNode.ReadAttrString(attr::kArxivId, &text) == B_OK && !text.IsEmpty())
			add(std::string("https://arxiv.org/pdf/") + text.String());
	};
	collect();
	if (addresses.empty()) {
		// an essay or a post is read where it is: its page, searched for if the citation gives none
		std::string providers, problems;
		status = _PageOfCited(reference, &paper, page, &providers, &problems);
		if (status == B_CANCELED) {
			fSummary = "No page was chosen: nothing was changed.";
			return B_CANCELED;
		}
		if (status == B_OK && !page->empty()) {
			BUrl url(page->c_str(), false);
			fSummaryTitle = "Cited page opened";
			fSummary = "'" + title + "' at " + url.Host().String() + (providers.empty() ? "" : " (found by " + providers + ")") + "." + problems;
			return B_OK;
		}
		if (status == B_OK) {
			if (!paper.title.empty())
				title = paper.title;
			collect();
		}
		if (addresses.empty()) {
			fSummary = "No free full text of '" + title + "' is known." + problems;
			return B_ENTRY_NOT_FOUND;
		}
	}

	// whether the copy is downloaded is up to the user; the lookup above has kept the links with the Reference
	if (fSettings.download != "always") {
		std::string landing;
		if (referenceNode.ReadAttrString(attr::kUrl, &text) == B_OK && IsWebAddress(text.String())
				&& std::find(addresses.begin(), addresses.end(), text.String()) == addresses.end())
			landing = text.String();
		const bool ask = fSettings.download == "ask";
		bool wanted = false;
		if (ask) {
			std::function<void()> moreInformation;
			if (!landing.empty()) {
				// (not encoded again: the address is stored as it is written)
				moreInformation = [landing]() { BUrl(landing.c_str(), false).OpenWithPreferredApplication(); };
			}
			bool remember = false;
			wanted = AskDownload(title, BUrl(addresses.front().c_str(), true).Host().String(), moreInformation, _Logo(), &remember);
			if (remember) {
				const status_t kept = RememberDownload(wanted);
				if (kept != B_OK)
					spdlog::warn("could not keep the decision on downloading: {}", strerror(kept));
			}
		}
		if (!wanted) {
			fSummaryTitle = "Cited paper not downloaded";
			fSummary = "The links of '" + title + "' are kept with the Reference.";
			if (ask)
				return B_CANCELED;
			// (set to never: the work is read where it is)
			if (landing.empty())
				return B_NOT_ALLOWED;
			*page = landing;
			return B_OK;
		}
	}

	HttpClient download(UserAgent(""));
	HttpOptions options;
	options.accept = "application/pdf";
	options.maxAttempts = 1;
	options.networkRetries = 1;
	std::string body, from;
	for (const std::string& address : addresses) {
		status = download.Get(address, &body, options);
		// (a page that asks to sign in or to pay is no copy)
		if (status == B_OK && body.compare(0, 5, "%PDF-") == 0) {
			from = address;
			break;
		}
		spdlog::info("no PDF from {}: {}", address, status == B_OK ? "the answer is not one" : strerror(status));
	}
	if (from.empty()) {
		fSummary = "The free copy of '" + title + "' could not be downloaded.";
		return B_ENTRY_NOT_FOUND;
	}

	BDirectory publications;
	status = work::PublicationsFolder(&publications);
	if (status != B_OK) {
		fSummary = std::string("No folder for the publication in the Library: ") + strerror(status);
		return status;
	}

	const std::string name = work::PublicationName(title);
	std::string fileName = name + ".pdf";
	for (int number = 2; publications.Contains(fileName.c_str()); number++)
		fileName = name + " (" + std::to_string(number) + ").pdf";
	BFile target;
	status = publications.CreateFile(fileName.c_str(), &target, true);
	if (status == B_OK && target.Write(body.data(), body.size()) != (ssize_t) body.size())
		status = B_IO_ERROR;
	BEntry entry(&publications, fileName.c_str());
	if (status == B_OK)
		status = entry.GetRef(file);
	if (status != B_OK) {
		entry.Remove();
		fSummary = std::string("The publication could not be saved: ") + strerror(status);
		return status;
	}
	const status_t typed = BNodeInfo(&target).SetType("application/pdf");
	target.Unset();

	// what is known of the paper, so that it is found again, and the relation to the work
	store::EnsureIndex(*file);
	status = store::SetSemanticType(*file);
	BNode node(file);
	const status_t described = !paper.title.empty()
		? store::WritePaper(node, paper, source::kAttribute, paper.fromUnpaywall, false, std::vector<paperboy::Reference>())
		: store::WriteDocumentTitle(node, title, false);
	if (status == B_OK)
		status = described;
	if (status == B_OK)
		status = typed;
	_WritePageCount(*file, false);
	if (_WriteThumbnail(*file, false))
		_ShareThumbnail(*file, reference);
	work::RelatePublication(*file, reference, work::VersionStageOf(paper));

	BUrl url(from.c_str(), true);
	fSummaryTitle = "Cited paper fetched";
	fSummary = "'" + title + "' from " + url.Host().String() + ", in Publications of the Library.";
	spdlog::info("{}: {} bytes from {}", fileName, body.size(), from);
	// (the publication is there and related, but it is not described as it should be: that is told)
	if (status != B_OK)
		fSummary += std::string(" Its attributes could not be written: ") + strerror(status);
	return status;
}


status_t
Paperboy::_ReadWebPage(const std::string& address, const std::string& title, WebPage* page)
{
	// (the client of sento: it says where redirects end, which is where a DOI leads. Without the e-mail address of the user: that is for the services that ask for it, not for any site)
	std::string html, found;
	int httpStatus = 0;
	status_t status = B_ERROR;
	for (int attempt = 0; attempt < 2; attempt++) {
		status = sen::http::SocketGet(address, UserAgent(""), "text/html,application/xhtml+xml", &html, &httpStatus, kPageTimeout, "", &found);
		// (asked again only if there was no answer at all)
		if (status == B_OK || httpStatus != 0)
			break;
	}
	if (status != B_OK) {
		if (status == B_ENTRY_NOT_FOUND)
			fSummary = "There is no page at " + address + ": nothing was changed.";
		else if (status == B_NOT_ALLOWED)
			fSummary = "The site does not let programs read " + address + ": nothing was changed.";
		else
			fSummary = "Could not read " + address + " (" + strerror(status) + "): nothing was changed.";
		return status;
	}
	*page = ParseWebPage(html, found.empty() ? address : found);
	if (page->title.empty()) {
		fSummary = "The page at " + address + " does not say what it is: nothing was changed.";
		return B_BAD_DATA;
	}
	if (!PageIsOf(*page, title)) {
		fSummary = "The page at " + address + " is '" + page->title + "', not '" + title + "': nothing was changed.";
		return B_MISMATCHED_VALUES;
	}
	return B_OK;
}


status_t
Paperboy::_KeepPage(const entry_ref& file, const WebPage& page, bool overwrite)
{
	BNode node(&file);
	store::EnsureIndex(file);
	const status_t status = store::WriteWebPage(node, page, overwrite);
	if (status != B_OK) {
		fSummary = std::string("Could not write the attributes of ") + file.name + ": " + strerror(status);
		return status;
	}
	Paper summary;
	summary.abstract = page.description;
	summary.language = page.language;
	work::KeepAbstract(file, summary, overwrite);
	// the page itself is what the work is published as: a bookmark of it, named after the title of the work
	BString title;
	node.ReadAttrString(attr::kTitle, &title);
	_KeepBookmark(file, page.url, title.IsEmpty() ? page.title : std::string(title.String()));
	return B_OK;
}


void
Paperboy::_KeepBookmark(const entry_ref& reference, const std::string& address, const std::string& title)
{
	// (without it the work still has the address: no reason to fail)
	const status_t status = work::KeepBookmark(reference, address, title);
	if (status != B_OK)
		spdlog::warn("could not keep the bookmark of {}: {}", reference.name, strerror(status));
	else
		_PreviewInBackground(reference);
}


void
Paperboy::_PreviewInBackground(const entry_ref& reference)
{
	if (!fSettings.thumbnail || fSettings.localOnly)
		return;
	// (only the plugin itself can be started this way: not a test program that is built from its sources)
	app_info info;
	if (be_app == NULL || be_app->GetAppInfo(&info) != B_OK || strcasecmp(info.signature, kPluginSignature) != 0)
		return;
	const BPath program(&info.ref), file(&reference);
	if (program.InitCheck() != B_OK || file.InitCheck() != B_OK)
		return;
	std::string arguments[] = { program.Path(), "--thumbnail", "--missing", file.Path() };
	char* argv[] = { &arguments[0][0], &arguments[1][0], &arguments[2][0], &arguments[3][0], NULL };
	// (its output goes nowhere: whoever reads the output of this process must not have to wait for that one, too)
	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init(&actions);
	posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
	posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
	pid_t process = 0;
	const int error = posix_spawn(&process, argv[0], &actions, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&actions);
	if (error != 0)
		spdlog::warn("could not start the preview of {}: {}", reference.name, strerror(error));
}


status_t
Paperboy::_PageOfCited(const entry_ref& reference, Paper* paper, std::string* address, std::string* providers, std::string* problems)
{
	BNode node(&reference);
	BString text;
	// (a work with an id is a paper: no page stands for it)
	if (!store::StoredDoi(node).empty() || (node.ReadAttrString(attr::kArxivId, &text) == B_OK && !text.IsEmpty()))
		return B_ENTRY_NOT_FOUND;
	text = "";
	node.ReadAttrString(attr::kUrl, &text);
	if (!text.IsEmpty()) {
		if (!IsWebAddress(text.String()) || IsIdentifierAddress(text.String()))
			return B_ENTRY_NOT_FOUND;
		*address = text.String();
		BString title;
		node.ReadAttrString(attr::kTitle, &title);
		// a page that offers the full text: that is a copy, which is fetched as any other (no address is given back)
		WebPage own;
		if (!fSettings.localOnly && _ReadWebPage(*address, title.String(), &own) == B_OK && !own.pdfUrl.empty() && _KeepPage(reference, own, false) == B_OK) {
			address->clear();
			return B_OK;
		}
		_KeepBookmark(reference, *address, title.String());
		return B_OK;
	}

	if ((!fSettings.AsksContextDev() && !fSettings.AsksMarginalia()) || fSettings.localOnly || !fSettings.titleSearch
			|| node.ReadAttrString(attr::kTitle, &text) != B_OK || text.IsEmpty())
		return B_ENTRY_NOT_FOUND;
	const std::string title = text.String();
	std::vector<std::string> families;
	if (node.ReadAttrString(attr::kCreator, &text) == B_OK)
		families = sen::list::Split(text.String(), attr::kListSeparator);
	int year = 0;
	time_t date = 0;
	struct tm parts;
	if (node.ReadAttr(attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) == (ssize_t) sizeof(date) && gmtime_r(&date, &parts) != NULL)
		year = parts.tm_year + 1900;

	Paper hit;
	WebPage page;
	status_t status = _SearchWeb(title, families, year, &hit, &page, providers, problems);
	if (status != B_OK)
		return status;
	if (hit.title.empty() && !page.doi.empty()) {
		Paper named;
		if (_LookUp(page.doi, &named, true) == B_OK)
			hit = named;
	}
	if (!hit.title.empty()) {
		// the search led to the paper itself: it is fetched as any other
		*paper = hit;
		store::EnsureIndex(reference);
		return store::WriteReference(node, hit, false);
	}
	status = _KeepPage(reference, page, false);
	if (status == B_OK)
		*address = page.url;
	return status;
}


status_t
Paperboy::EnrichReference(entry_ref* ref, BMessage* reply, bool overwrite, Paper* looked)
{
	// (the Reference of a retracted work gets a new name)
	entry_ref& file = *ref;
	fSummary.clear();
	fSummaryTitle = "Reference not enriched";
	BNode node(&file);
	if (node.InitCheck() != B_OK)
		return node.InitCheck();

	// what the Reference says of the work (from the reference list that it was made from, or by hand)
	std::string doi = store::StoredDoi(node);
	BString text;
	std::string arxivId, title, citation;
	std::vector<std::string> families;
	int year = 0;
	if (node.ReadAttrString(attr::kArxivId, &text) == B_OK)
		arxivId = text.String();
	if (node.ReadAttrString(attr::kTitle, &text) == B_OK)
		title = text.String();
	if (node.ReadAttrString(attr::kBibliographicCitation, &text) == B_OK)
		citation = text.String();
	if (node.ReadAttrString(attr::kCreator, &text) == B_OK)
		families = sen::list::Split(text.String(), attr::kListSeparator);
	time_t date = 0;
	if (node.ReadAttr(attr::kDate, B_TIME_TYPE, 0, &date, sizeof(date)) == (ssize_t) sizeof(date)) {
		struct tm parts;
		if (gmtime_r(&date, &parts) != NULL)
			year = parts.tm_year + 1900;
	}

	Paper paper;
	bool found = false;
	auto lookUp = [&](const std::string& id) -> status_t {
		Paper attempt;
		const status_t status = _LookUp(id, &attempt, true);
		if (status == B_OK) {
			paper = attempt;
			found = true;
		}
		return status;
	};

	status_t status = B_ENTRY_NOT_FOUND;
	status_t crossref = B_OK;
	if (!doi.empty())
		status = lookUp(doi);
	if (!found && status == B_ENTRY_NOT_FOUND && !arxivId.empty())
		status = lookUp(ArxivDoi(arxivId));
	if (!found && status == B_ENTRY_NOT_FOUND && doi.empty() && arxivId.empty() && fSettings.titleSearch && !title.empty()) {
		// no id: the citation (else the title and the authors) goes to Crossref, which answers with works; only one that is the same work is taken
		std::string query = citation;
		if (query.empty()) {
			query = title;
			for (const std::string& family : families)
				query += " " + family;
		}
		HttpOptions options;
		options.minInterval = 1000000;
		options.maxAttempts = 1;
		std::string body;
		std::vector<CrossrefWork> works;
		status = fHttp.Get(CrossrefBibliographicUrl(query), &body, options);
		if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
			spdlog::info("Crossref did not answer: {}", strerror(status));
			crossref = status;
		}
		if (status == B_OK && ParseCrossrefWorks(body, &works)) {
			const int match = BestCrossrefMatch(works, title, families, year, kMinTitleSimilarity);
			spdlog::debug("Crossref: {} works, the match is {} (title '{}', {}, year {})", works.size(), match, title, families.empty() ? std::string() : families.front(), year);
			status = match >= 0 ? lookUp(works[match].doi) : B_ENTRY_NOT_FOUND;
		} else if (status == B_OK) {
			status = B_ENTRY_NOT_FOUND;
		}
	}
	// a work that no index knows can still say what it is: its page on the web (an essay, a post of a lab), where the citation or the user says that it is. Not where a copy of the
	// work is looked for (looked): a page is none
	BString address;
	node.ReadAttrString(attr::kUrl, &address);
	const bool hasPage = IsWebAddress(address.String()) && !IsIdentifierAddress(address.String());
	// (a work with an id that an index could not be asked for right now is not taken for a mere page)
	const bool idPending = (!doi.empty() || !arxivId.empty()) && status != B_ENTRY_NOT_FOUND;
	auto keepPage = [&](const WebPage& page, const std::string& foundBy) -> status_t {
		const status_t written = _KeepPage(file, page, overwrite);
		if (written != B_OK)
			return written;
		reply->AddString(attr::kTitle, page.title.c_str());
		fSummaryTitle = "Reference enriched (web page)";
		fSummary = "'" + page.title + "'" + (page.publisher.empty() ? "" : ", " + page.publisher) + (foundBy.empty() ? "" : " (found by " + foundBy + ")") + ".";
		spdlog::info("{}: {}", file.name, fSummary);
		return B_OK;
	};
	if (!found && !idPending && hasPage && looked == NULL && !fSettings.localOnly) {
		WebPage page;
		status = _ReadWebPage(address.String(), title, &page);
		if (status != B_OK)
			return status;
		if (!page.doi.empty())
			lookUp(page.doi);
		if (!found)
			return keepPage(page, "");
		AddFromPage(page, &paper);
	}
	// no index knows the DOI (a work of the last weeks): the page that the DOI leads to says what it is, if it names the same DOI
	if (!found && !doi.empty() && status == B_ENTRY_NOT_FOUND && !hasPage && !fSettings.localOnly) {
		WebPage page;
		if (_ReadWebPage("https://doi.org/" + doi, title, &page) == B_OK && NormalizeDoi(page.doi) == NormalizeDoi(doi))
			return keepPage(page, "");
		fSummary.clear();
	}
	// no address at all: the web is searched, if the user has a key for that
	std::string problems;
	const bool canSearch = fSettings.AsksContextDev() || fSettings.AsksMarginalia();
	if (!found && !idPending && address.IsEmpty() && canSearch && looked == NULL && !fSettings.localOnly && fSettings.titleSearch && !title.empty()) {
		Paper hit;
		WebPage page;
		std::string providers;
		const status_t searched = _SearchWeb(title, families, year, &hit, &page, &providers, &problems);
		if (searched == B_CANCELED) {
			fSummary = "No page was chosen: nothing was changed.";
			return B_CANCELED;
		}
		if (searched == B_OK && !hit.title.empty()) {
			paper = hit;
			found = true;
		} else if (searched == B_OK) {
			if (!page.doi.empty())
				lookUp(page.doi);
			if (found)
				AddFromPage(page, &paper);
			if (!found) {
				const status_t kept = keepPage(page, providers);
				fSummary += problems;
				return kept;
			}
		}
	}
	if (!found) {
		const std::string hint = problems + (hasPage ? "" : " If it is on the web, enter its address as Source and enrich again.");
		if (crossref != B_OK) {
			fSummary = std::string("Crossref, which is asked for the title, did not answer (") + (crossref == B_BUSY ? "it asks to slow down" : strerror(crossref))
				+ "): try again later." + hint;
			return crossref;
		}
		if (status != B_ENTRY_NOT_FOUND && status != B_OK) {
			fSummary = Unreachable(status);
			return status;
		}
		fSummary = std::string("No source knows the work '") + (title.empty() ? file.name : title) + "' for sure: nothing was changed." + hint;
		return B_ENTRY_NOT_FOUND;
	}

	BString held;
	if (node.ReadAttrString(sen::onto::papers::attr::kStatus, &held) == B_OK && held == "retracted")
		paper.retracted = true;
	UnmarkTitle(&paper);
	if (looked != NULL)
		*looked = paper;
	store::EnsureIndex(file);
	status = store::WriteReference(node, paper, overwrite);
	if (status != B_OK) {
		fSummary = std::string("Could not write the attributes of ") + file.name + ": " + strerror(status);
		return status;
	}
	work::KeepAbstract(file, paper, overwrite);
	// (a retracted work is named so: the Reference may have a new name after this)
	const entry_ref before = file;
	work::NoticeSummary notices;
	if (paper.retracted)
		work::RaiseStatusOfWork(&file, paper.doi, "retracted");
	if (fSettings.checkUpdates)
		work::KeepNotices(fHttp, &file, file, paper, &notices);
	if (file != before)
		reply->AddRef("refs", &file);
	reply->AddString(attr::kTitle, paper.title.c_str());
	if (!paper.doi.empty())
		reply->AddString(attr::kIdentifier, paper.doi.c_str());
	fSummaryTitle = EnrichedTitle("Reference enriched", paper);
	if (!notices.status.empty())
		fSummaryTitle += ": " + notices.status;
	fSummary = NoticeWarning(notices) + "'" + paper.title + "'" + (paper.oaStatus.empty() ? "" : ", open access: " + paper.oaStatus)
		+ (notices.about > 0 ? ", a notice about " + std::to_string(notices.about) + (notices.about == 1 ? " work" : " works") : "") + ".";
	spdlog::info("{}: {}", file.name, fSummary);
	return B_OK;
}


size_t
Paperboy::_AddCitationFacts(const entry_ref& file, const DocumentFacts& facts, std::vector<CitedWork>* works)
{
	if (!fSettings.intents || fSettings.localOnly || works->empty())
		return 0;

	// the paper: its stored DOI, else the one that the document names itself (not one that a later page cites)
	BNode node(&file);
	std::string doi = store::StoredDoi(node);
	std::string arxivId;
	if (doi.empty()) {
		if (!facts.pages.empty()) {
			for (const std::string& id : FindArxivIds(facts.pages.front())) {
				arxivId = id;
				break;
			}
		}
		for (const std::string& field : facts.metadata) {
			for (const std::string& each : FindDois(field)) {
				doi = each;
				break;
			}
			if (!doi.empty())
				break;
		}
		if (doi.empty() && !facts.pages.empty()) {
			for (const std::string& each : FindDois(facts.pages.front())) {
				doi = each;
				break;
			}
		}
	}
	const std::string id = SemanticScholarPaperId(doi, arxivId);
	if (id.empty())
		return 0;

	HttpOptions options;
	options.minInterval = 1000000;
	options.maxAttempts = 1;
	std::vector<CitationFacts> found;
	int offset = 0;
	for (int page = 0; page < 3; page++) {
		std::string body;
		const status_t status = fHttp.Get(SemanticScholarReferencesUrl(id, offset), &body, options);
		if (status != B_OK) {
			spdlog::info("Semantic Scholar has no references for {}: {}", id, strerror(status));
			break;
		}
		int next = -1;
		if (!ParseSemanticScholarReferences(body, &found, &next))
			break;
		if (next <= offset)
			break;
		offset = next;
	}
	return ApplyCitationFacts(found, works);
}


size_t
Paperboy::_MarkRetracted(std::vector<CitedWork>* works)
{
	if (!fSettings.checkUpdates || fSettings.localOnly)
		return 0;
	// OpenAlex is asked which of the DOIs are of retracted works: one request for every 50 of them
	const std::vector<std::string> dois = DoisToCheck(*works);
	std::vector<std::string> retracted;
	for (size_t start = 0; start < dois.size(); start += kBatchSize) {
		const std::vector<std::string> batch(dois.begin() + start, dois.begin() + std::min(dois.size(), start + kBatchSize));
		std::string body;
		const status_t status = fHttp.Get(OpenAlexRetractedUrl(batch, fAccess), &body);
		if (status != B_OK) {
			spdlog::warn("could not ask whether cited works were retracted: {}", strerror(status));
			break;
		}
		for (const Reference& reference : ParseOpenAlexList(body))
			retracted.push_back(reference.doi);
	}
	return MarkRetracted(retracted, works);
}


std::vector<CitedWork>
Paperboy::_CitedWorksFromOpenAlex(const entry_ref& file)
{
	std::vector<Reference> references;
	BNode node(&file);
	if (!store::StoredReferences(node, &references) && !fSettings.localOnly) {
		DocumentFacts facts;
		bool factsRead;
		for (const Candidate& candidate : _Candidates(file, &facts, &factsRead)) {
			Paper paper;
			status_t status = _LookUp(candidate.doi, &paper, false);
			if (status == B_OK) {
				_FetchReferences(paper, &references);
				break;
			}
			if (status != B_ENTRY_NOT_FOUND)
				break;
		}
	}

	std::vector<CitedWork> works;
	for (const Reference& reference : references) {
		CitedWork work;
		work.entry.doi = reference.doi;
		work.entry.title = reference.title;
		work.entry.year = reference.year;
		work.entry.raw = reference.title;
		work.retracted = reference.retracted;
		if (!reference.doi.empty())
			work.key = "doi:" + reference.doi;
		else if (!reference.openAlexId.empty())
			work.key = "openalex:" + reference.openAlexId;
		else
			continue;
		work.places.push_back(CitationPlace());
		works.push_back(work);
	}
	return works;
}


std::vector<CitedWork>
Paperboy::_CitedWorksFromPage(const entry_ref& file)
{
	if (fSettings.localOnly)
		return {};
	BNode node(&file);
	const std::string doi = store::StoredDoi(node);
	BString url, title;
	node.ReadAttrString(attr::kUrl, &url);
	node.ReadAttrString(attr::kTitle, &title);
	std::string address;
	if (IsWebAddress(url.String()) && !IsIdentifierAddress(url.String()))
		address = url.String();
	else if (!doi.empty())
		address = "https://doi.org/" + doi;
	WebPage page;
	if (address.empty() || _ReadWebPage(address, title.String(), &page) != B_OK)
		return {};
	// (the page of another work, or one that stands in the way: not its list)
	if (!doi.empty() && !page.doi.empty() && NormalizeDoi(page.doi) != NormalizeDoi(doi))
		return {};
	if (title.IsEmpty() && (doi.empty() || page.doi.empty()))
		return {};
	ParsedReferences parsed;
	for (const std::string& tag : page.references)
		parsed.entries.push_back(ParseReferenceTag(tag));
	return CitedWorks(parsed, kMaxCitedWorks);
}


status_t
Paperboy::Resolve(const entry_ref& file, const char* relationType, BMessage* reply)
{
	if (strcmp(relationType, relation::kType) != 0)
		return B_OK;

	// the document first: its reference list, and the places in the text that cite its entries. The work (a Reference) has no text of its own: the files that publish it have (found by the
	// DOI or the arXiv id that both have, so that the server need not be asked while it waits for this answer).
	std::vector<entry_ref> documents(1, file);
	if (store::IsReference(file)) {
		BNode node(&file);
		BString doi, arxivId;
		node.ReadAttrString(attr::kIdentifier, &doi);
		node.ReadAttrString(attr::kArxivId, &arxivId);
		documents = store::FindPublications(NormalizeDoi(doi.String()), arxivId.String(), file);
	}
	DocumentFacts facts;
	std::vector<CitedWork> works;
	status_t status = documents.empty() ? B_OK : B_ENTRY_NOT_FOUND;
	for (const entry_ref& document : documents) {
		BPath path(&document);
		DocumentFacts read;
		status = ReadDocumentFacts(path.Path(), kCitationPages, &read);
		if (status != B_OK)
			continue;
		ParsedReferences parsed = ParseReferences(read.pages);
		AttachLinks(parsed, read.links);
		works = CitedWorks(parsed, kMaxCitedWorks);
		if (!works.empty()) {
			facts = read;
			break;
		}
	}
	if (documents.size() == 1 && documents.front() == file && status != B_OK)
		return status;
	const char* from = "the document";
	if (works.empty()) {
		works = _CitedWorksFromOpenAlex(file);
		from = "OpenAlex";
	}
	if (works.empty()) {
		works = _CitedWorksFromPage(file);
		from = "its web page";
	}
	if (works.empty()) {
		spdlog::info("{}: no reference list found", file.name);
		return B_ENTRY_NOT_FOUND;
	}

	const size_t withFacts = _AddCitationFacts(file, facts, &works);
	const size_t retracted = _MarkRetracted(&works);
	const int32 local = citation::AddItems(file, works, reply, fSettings.titleMatch);
	spdlog::info("{} cites {} works ({}), {} on this computer, {} with intents", file.name, works.size(), from, local, withFacts);
	fSummary = std::to_string(works.size()) + " cited works from " + from + ", " + std::to_string(local) + " on this computer"
		+ (withFacts > 0 ? ", " + std::to_string(withFacts) + " with intents from Semantic Scholar" : std::string())
		+ (retracted > 0 ? "; " + std::to_string(retracted) + (retracted == 1 ? " of them was" : " of them were") + " retracted." : ".");
	return B_OK;
}


status_t
Paperboy::Materialise(const entry_ref& file, const BMessage& request, BMessage* reply)
{
	return citation::Materialise(file, request, reply, fSettings.titleMatch);
}


status_t
Paperboy::Extract(const entry_ref& file, bool self, BMessage* reply)
{
	// a paper contains nothing that is a relation to itself: the server gets an empty answer
	if (self)
		return B_OK;

	std::vector<Reference> references;
	BNode node(&file);
	if (!store::StoredReferences(node, &references)) {
		// not enriched yet: ask OpenAlex for the cited works, but store nothing (an extractor does not write)
		DocumentFacts facts;
		bool factsRead;
		std::vector<Candidate> candidates = _Candidates(file, &facts, &factsRead);
		for (const Candidate& candidate : candidates) {
			Paper paper;
			status_t status = _LookUp(candidate.doi, &paper, false);
			if (status == B_OK) {
				_FetchReferences(paper, &references);
				break;
			}
			if (status != B_ENTRY_NOT_FOUND)
				return status;
		}
	}

	// one item with an entry per cited work in each field (the server wants the same count in all of them)
	BMessage item;
	int32 count = 0;
	for (const Reference& reference : references) {
		entry_ref local;
		bool isLocal = !reference.doi.empty() && store::FindLocalFile(reference.doi, file, &local);
		if (fSettings.localOnly && !isLocal)
			continue;

		std::string location;
		if (isLocal)
			location = BPath(&local).Path();
		else if (!reference.doi.empty())
			location = "https://doi.org/" + reference.doi;
		else
			location = "https://openalex.org/" + reference.openAlexId;

		std::string label = !reference.title.empty() ? reference.title : (!reference.doi.empty() ? reference.doi : reference.openAlexId);
		if (reference.retracted)
			label = !reference.title.empty() ? RetractedName(reference.title) : label + " (retracted)";
		item.AddString(sensei::key::kLabel, label.c_str());
		item.AddString(itemfield::kPath, location.c_str());
		item.AddString(itemfield::kDoi, reference.doi.c_str());
		item.AddString(itemfield::kTitle, reference.title.c_str());
		item.AddInt32(itemfield::kYear, reference.year);
		count++;
	}
	if (count > 0)
		reply->AddMessage(sensei::key::kItem, &item);

	spdlog::info("{} cites {} works{}", file.name, count, fSettings.localOnly ? " on this computer" : "");
	return B_OK;
}
