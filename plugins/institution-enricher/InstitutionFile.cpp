/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "InstitutionFile.h"

#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>
#include <TypeConstants.h>
#include <fs_attr.h>

#include <algorithm>
#include <climits>
#include <cstring>

#include <sen/SenList.h>
#include <sen/SenOntoPeople.h>
#include <sen/SenProvenance.h>

#include "../../common/AttrWriter.h"
#include "../../common/EntityFile.h"
#include "../../common/ThumbnailUtil.h"
#include "ListSeparator.h"
#include "core/InstitutionApi.h"

namespace campus {

namespace {

namespace attr = sen::onto::people::attr;

bool
HasAttr(BNode& node, const char* attribute)
{
	attr_info info;
	return node.GetAttrInfo(attribute, &info) == B_OK && info.size > 0;
}


void
PutString(sensei::AttrWriter& file, const char* attribute, const std::string& value, bool overwrite)
{
	if (value.empty() || (!overwrite && HasAttr(file.Node(), attribute)))
		return;
	file.String(attribute, value);
}


/** the values are added to the list that the file has (`overwrite`: they are the list); the separator is the one that the ontology says for the attribute */
void
PutList(sensei::AttrWriter& file, const char* attribute, const std::vector<std::string>& values, bool overwrite)
{
	if (values.empty())
		return;
	const char separator = campus::ListSeparatorOf(sen::onto::people::mime::kInstitution, attribute);
	std::vector<std::string> list;
	BString existing;
	if (!overwrite && file.Node().ReadAttrString(attribute, &existing) == B_OK && !existing.IsEmpty())
		list = campus::SplitValues(existing.String(), separator);
	for (const std::string& value : values) {
		if (std::find(list.begin(), list.end(), value) == list.end())
			list.push_back(value);
	}
	const std::string joined = sen::list::Join(list, separator);
	file.String(attribute, joined);
}


void
PutCount(sensei::AttrWriter& file, const char* attribute, int64_t value)
{
	if (value < 0)
		return;
	const int32 count = value > INT32_MAX ? INT32_MAX : (int32) value;
	file.Int32(attribute, count);
}

const size_t kKeywordTopics = 8;

/** the names of the most frequent topics (OpenAlex gives them in that order) */
std::vector<std::string>
TopicNames(const institution::Record& record, size_t most)
{
	std::vector<std::string> names;
	for (const institution::Topic& topic : record.topics) {
		if (names.size() >= most)
			break;
		names.push_back(topic.name);
	}
	return names;
}

}	// namespace

status_t
ReadInstitution(const entry_ref& file, FileState* state)
{
	BNode node(&file);
	if (node.InitCheck() != B_OK)
		return node.InitCheck();

	BString text;
	if (node.ReadAttrString(attr::kName, &text) == B_OK && !text.IsEmpty()) {
		state->name = text.String();
		state->hasName = true;
	} else {
		// the name of the file, as it is: an underscore is a blank, an extension of a few letters is not part of the name
		BString name(file.name);
		name.ReplaceAll('_', ' ');
		const int32 dot = name.FindLast('.');
		if (dot > 0 && name.Length() - dot <= 5)
			name.Truncate(dot);
		state->name = name.String();
	}

	text.SetTo("");
	if (node.ReadAttrString(attr::kRor, &text) == B_OK)
		state->rorId = institution::BareRorId(text.String());

	text.SetTo("");
	if (node.ReadAttrString(attr::kSameAs, &text) == B_OK && !text.IsEmpty()) {
		const char separator = campus::ListSeparatorOf(sen::onto::people::mime::kInstitution, attr::kSameAs);
		state->sameAs = campus::SplitValues(text.String(), separator);
		// (a link to the registry is its id as well)
		if (state->rorId.empty()) {
			for (const std::string& link : state->sameAs) {
				if (link.find("ror.org/") != std::string::npos) {
					state->rorId = institution::BareRorId(link);
					if (!state->rorId.empty())
						break;
				}
			}
		}
	}
	return B_OK;
}


status_t
WriteInstitution(const entry_ref& file, const institution::Record& record, bool overwrite)
{
	BNode node(&file);
	if (node.InitCheck() != B_OK)
		return node.InitCheck();
	sensei::AttrWriter writer(node);

	PutString(writer, attr::kName, record.name, overwrite);
	PutString(writer, attr::kRor, record.rorId, overwrite);
	PutString(writer, attr::kHomepage, record.homepage, overwrite);
	PutString(writer, attr::kLocality, record.locality, overwrite);
	PutString(writer, attr::kCountry, record.country, overwrite);
	PutList(writer, attr::kInstitutionType, record.types, overwrite);
	PutList(writer, attr::kAlternateName, record.otherNames, overwrite);
	PutList(writer, attr::kSameAs, record.sameAs, false);
	PutList(writer, attr::kSubject, TopicNames(record, kKeywordTopics), overwrite);
	// what is counted is the state of the day, whatever the file had
	PutCount(writer, attr::kWorksCount, record.worksCount);
	PutCount(writer, attr::kCitationCount, record.citedByCount);

	// (a file that was no institution yet is one now)
	char type[B_MIME_TYPE_LENGTH];
	type[0] = '\0';
	BNodeInfo info(&node);
	if (info.GetType(type) != B_OK || type[0] == '\0')
		writer.Type(sen::onto::people::mime::kInstitution);
	// (the record that the data is taken from: that of the registry, else that of OpenAlex)
	std::string origin;
	if (record.HasRor())
		origin = "https://ror.org/" + record.rorId;
	else if (!record.openAlexId.empty())
		origin = "https://openalex.org/" + record.openAlexId;
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish(origin.c_str());
}


bool
HasThumbnail(const entry_ref& file)
{
	BNode node(&file);
	return node.InitCheck() == B_OK && HasAttr(node, THUMBNAIL_ATTR_NAME);
}


status_t
WriteLogo(const entry_ref& file, const std::string& imageData, const institution::LogoImage& image)
{
	status_t result = WriteThumbnail(&file, imageData);
	if (result != B_OK)
		return result;
	// where the logo is from, and what its license asks to say
	BNode node(&file);
	sensei::AttrWriter writer(node);
	PutString(writer, attr::kLogo, image.pageUrl, true);
	PutString(writer, attr::kLogoLicense, image.license, true);
	const std::string credit = institution::CreditOf(image);
	if (credit.empty())
		node.RemoveAttr(attr::kLogoCredit);
	else
		PutString(writer, attr::kLogoCredit, credit, true);
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish();
}


status_t
FindOrMakeInstitution(const entry_ref& beside, const std::string& name, const std::string& rorId, entry_ref* found, bool* created)
{
	status_t result = sensei::FindOrCreateEntityFile(beside, sen::onto::people::mime::kInstitution, name.c_str(), rorId.c_str(),
		[&rorId](BNode& node) {
			// the institution that is meant: the one with the id, or one of that name that has none (made by hand)
			BString id;
			node.ReadAttrString(attr::kRor, &id);
			const std::string bare = institution::BareRorId(id.String());
			return bare.empty() || bare == rorId;
		}, found, created);
	if (result != B_OK)
		return result;
	if (*created) {
		BNode node(found);
		sensei::AttrWriter writer(node);
		PutString(writer, attr::kName, name, false);
		PutString(writer, attr::kRor, rorId, false);
		PutList(writer, attr::kSameAs, std::vector<std::string>{"https://ror.org/" + rorId}, false);
		return writer.Status();
	}
	return B_OK;
}

}	// namespace campus
