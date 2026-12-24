/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PlaceWriter.h"

#include <Node.h>
#include <TypeConstants.h>
#include <String.h>
#include <fs_attr.h>

#include <stdio.h>

#include <sen/Sen.h>
#include <sen/SenList.h>
#include <sen/SenOntoSpatial.h>
#include <sen/SenProvenance.h>

#include "../../common/AttrWriter.h"
#include "../../common/ThumbnailUtil.h"
#include "ListSeparator.h"

namespace place {

namespace {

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

void
PutDouble(sensei::AttrWriter& file, const char* attribute, double value, bool overwrite)
{
	if (!overwrite && HasAttr(file.Node(), attribute))
		return;
	file.Double(attribute, value);
}

void
PutList(sensei::AttrWriter& file, const char* attribute, const std::vector<std::string>& values, bool overwrite)
{
	if (values.empty())
		return;
	PutString(file, attribute, sen::list::Join(values, ListSeparatorOf(sen::onto::spatial::mime::kPlace, attribute)), overwrite);
}

}	// namespace


status_t
WritePlace(const entry_ref& file, const Hit& hit, const std::string& description, bool boundary, bool overwrite)
{
	BNode node(&file);
	status_t result = node.InitCheck();
	if (result != B_OK)
		return result;
	sensei::AttrWriter writer(node);

	namespace attr = sen::onto::spatial::attr;
	PutString(writer, attr::kTitle, NameFor(hit), overwrite);
	PutList(writer, attr::kAlternateName, hit.otherNames, overwrite);
	PutString(writer, attr::kDescription, description, overwrite);
	PutString(writer, attr::kPlaceType, PlaceTypeName(hit), overwrite);
	PutString(writer, attr::kPlaceTypeUri, PlaceTypeIri(hit), overwrite);
	PutString(writer, attr::kUrl, hit.website, overwrite);

	// the position that the file has is its own (where a photo was taken): the place found does not replace it, whatever @p overwrite says
	PutDouble(writer, attr::kLatitude, hit.latitude, false);
	PutDouble(writer, attr::kLongitude, hit.longitude, false);
	if (hit.hasBox) {
		PutDouble(writer, attr::kBoxSouth, hit.south, overwrite);
		PutDouble(writer, attr::kBoxNorth, hit.north, overwrite);
		PutDouble(writer, attr::kBoxWest, hit.west, overwrite);
		PutDouble(writer, attr::kBoxEast, hit.east, overwrite);
	}
	if (boundary && !hit.wkt.empty()) {
		if (hit.wkt.size() <= kMaxBoundaryBytes)
			PutString(writer, attr::kGeometry, hit.wkt, overwrite);
		else
			printf("the outline of %s is %zu bytes, too much to keep: left out.\n", hit.name.c_str(), hit.wkt.size());
	}

	PutString(writer, attr::kAddress, AddressLine(hit), overwrite);
	PutString(writer, attr::kPostalCode, hit.postcode, overwrite);
	PutString(writer, attr::kLocality, hit.locality, overwrite);
	PutString(writer, attr::kRegion, hit.region, overwrite);
	PutString(writer, attr::kCountry, hit.countryCode, overwrite);

	// the links: the ones that the file has stay, the ones found are added (the link to OpenStreetMap is how the place is found again)
	const char separator = ListSeparatorOf(sen::onto::spatial::mime::kPlace, attr::kSameAs);
	std::vector<std::string> links;
	BString existing;
	if (node.ReadAttrString(attr::kSameAs, &existing) == B_OK)
		links = SplitValues(existing.String(), separator);
	for (const std::string& link : SameAs(hit)) {
		bool known = false;
		for (const std::string& each : links)
			known = known || each == link;
		if (!known)
			links.push_back(link);
	}
	const std::string joined = sen::list::Join(links, separator);
	writer.String(attr::kSameAs, joined);

	// the semantic type: what a file is for SEN (Shoji shows its form for it); a file that has one (a Location) keeps it
	if (!HasAttr(node, sen::attr::kType)) {
		const std::string type = sen::onto::spatial::mime::kPlace;
		writer.String(sen::attr::kType, type);
	}
	// (the record at OpenStreetMap, else the item of Wikidata that gave the description)
	std::string origin = place::OsmUrl(hit);
	if (origin.empty() && !description.empty() && !hit.wikidataId.empty())
		origin = "https://www.wikidata.org/wiki/" + hit.wikidataId;
	// (a file that cannot be written is a failure of the whole step)
	return writer.Finish(origin.c_str());
}


status_t
WriteImage(const entry_ref& file, const std::string& imageData, const Image& image, bool overwrite)
{
	BNode node(&file);
	attr_info info;
	if (!overwrite && node.GetAttrInfo(THUMBNAIL_ATTR_NAME, &info) == B_OK && info.size > 0)
		return B_OK;
	status_t result = WriteThumbnail(&file, imageData);
	if (result != B_OK)
		return result;

	// where the picture is from, and what its license asks to say
	namespace attr = sen::onto::spatial::attr;
	sensei::AttrWriter writer(node);
	PutString(writer, attr::kImage, image.pageUrl, true);
	PutString(writer, attr::kImageLicense, image.license, true);
	PutString(writer, attr::kImageCredit, CreditOf(image), true);
	return writer.Status();
}

}	// namespace place
