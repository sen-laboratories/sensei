/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "../../common/AttrWriter.h"
#include "../../common/EntityFile.h"
#include "PaperInstitutions.h"

#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Query.h>
#include <String.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>
#include <fs_index.h>

#include <algorithm>
#include <string.h>

#include <sen/Sen.h>
#include <sen/SenList.h>
#include <sen/SenMessages.h>
#include <sen/SenOntoCore.h>
#include <sen/SenOntoPapers.h>
#include <sen/SenOntoPeople.h>
#include <sen/SenRelationViews.h>
#include <sen/SenTrash.h>
#include <sen/SenProvenance.h>
#include <spdlog/spdlog.h>

#include "PaperConfidence.h"
#include "PaperServer.h"
#include "PaperDate.h"

using namespace paperboy;

namespace {

namespace people = sen::onto::people::attr;

bool
HasAttr(BNode& node, const char* name)
{
	attr_info info;
	return node.GetAttrInfo(name, &info) == B_OK && info.size > 1;
}

}	// namespace


InstitutionMaker::InstitutionMaker()
	:
	fMade(0)
{
}


int32
InstitutionMaker::Affiliate(const entry_ref& person, const entry_ref& paper, const std::vector<Stay>& stays)
{
	int32 related = 0;
	// (the evidence of a position is shared among the institutions where the author held one: the paper may come from either)
	int32 positions = 0;
	for (const Stay& stay : stays) {
		if (!stay.rorId.empty() && !stay.name.empty() && stay.ProducedPaper())
			positions++;
	}
	for (const Stay& stay : stays) {
		if (stay.rorId.empty() || stay.name.empty())
			continue;

		entry_ref institution;
		bool created = false;
		status_t result = _FindOrCreate(paper, stay, &institution, &created);
		if (result != B_OK) {
			spdlog::warn("could not make the institution {}: {}", stay.name, strerror(result));
			continue;
		}
		if (created) {
			fMade++;
			spdlog::info("making institution '{}' ({})", stay.name, stay.rorId);
		}
		_WriteAttributes(institution, stay, stay.namedByPaper ? paper : person);

		result = _Relate(person, institution, stay);
		if (result == B_OK)
			related++;
		else if (result != B_NOT_INITIALIZED)
			spdlog::warn("could not relate {} to {}: {}", person.name, stay.name, strerror(result));

		// (the paper is related when all the authors are done: the institution of several authors is one relation, surer for each of them)
		if (stay.ProducedPaper()) {
			Production& production = fProduction[stay.rorId];
			production.institution = institution;
			production.evidence.push_back(ProductionEvidence(stay, positions));
		}
	}
	return related;
}


int32
InstitutionMaker::RelatePaper(const entry_ref& paper, const entry_ref* from)
{
	int32 related = 0;
	for (const auto& entry : fProduction) {
		const status_t result = _RelatePaper(paper, entry.second.institution, ProductionConfidence(entry.second.evidence));
		if (result == B_OK) {
			related++;
			// (what an earlier enrichment related at the file is the relation of the work now)
			if (from != NULL)
				_UnrelatePaper(*from, entry.second.institution);
		} else if (result != B_NOT_INITIALIZED)
			spdlog::warn("could not relate the paper to the institution {}: {}", entry.first, strerror(result));
	}
	fProduction.clear();
	return related;
}


/** The institution with the id (in `dc:identifier`, bare), wherever it is: the volume of the paper first, then the others that have the index (the Library can be on another volume than the paper). */
bool
InstitutionMaker::_FindByRor(const std::string& rorId, const entry_ref& near, entry_ref* found)
{
	std::vector<dev_t> devices(1, near.device);
	BVolumeRoster roster;
	BVolume each;
	while (roster.GetNextVolume(&each) == B_OK) {
		if (each.Device() != near.device)
			devices.push_back(each.Device());
	}

	BString predicate;
	predicate << people::kRor << "==\"" << rorId.c_str() << "\"";
	for (dev_t device : devices) {
		BVolume volume(device);
		if (volume.InitCheck() != B_OK || !volume.KnowsQuery())
			continue;

		index_info info;
		if (fs_stat_index(device, people::kRor, &info) != 0) {
			if (device != near.device)
				continue;		// (no index: no institutions of that kind there, and a query would not work)
			fs_create_index(device, people::kRor, B_STRING_TYPE, 0);
		}

		BQuery query;
		if (query.SetVolume(&volume) != B_OK || query.SetPredicate(predicate.String()) != B_OK || query.Fetch() != B_OK)
			continue;

		entry_ref hit;
		while (query.GetNextRef(&hit) == B_OK) {
			if (sen::trash::IsInTrash(hit) || sen::views::IsInRelationViews(hit))
				continue;		// (an institution that was thrown away is none until it is restored)
			BNode node(&hit);
			char type[B_MIME_TYPE_LENGTH];
			type[0] = '\0';
			BNodeInfo(&node).GetType(type);
			if (strcmp(type, sen::onto::people::mime::kInstitution) == 0) {
				*found = hit;
				return true;
			}
		}
	}
	return false;
}


status_t
InstitutionMaker::_FindOrCreate(const entry_ref& paper, const Stay& stay, entry_ref* found, bool* created)
{
	if (_FindByRor(stay.rorId, paper, found)) {
		*created = false;
		return B_OK;
	}

	// (a file of that name that has no id is the institution that somebody made by hand; one with another id is another institution)
	return sensei::FindOrCreateEntityFile(paper, sen::onto::people::mime::kInstitution, stay.name.c_str(), stay.rorId.c_str(),
		[&stay](BNode& node) {
			BString id;
			node.ReadAttrString(people::kRor, &id);
			return id.IsEmpty() || id == stay.rorId.c_str();
		}, found, created);
}


void
InstitutionMaker::_WriteAttributes(const entry_ref& ref, const Stay& stay, const entry_ref& source)
{
	BNode node(&ref);
	if (node.InitCheck() != B_OK)
		return;

	// only what the file lacks: an institution that was enriched or written by hand is not overwritten by what a paper says of it
	bool wrote = false;
	sensei::AttrWriter writer(node);
	auto put = [&](const char* attribute, const std::string& value) {
		if (value.empty() || HasAttr(node, attribute))
			return;
		writer.String(attribute, value);
		wrote = true;
	};
	put(people::kName, stay.name);
	put(people::kRor, stay.rorId);
	put(people::kCountry, stay.country);
	put(people::kLocality, stay.city);
	put(people::kInstitutionType, stay.type);

	// the link to the registry is the same iD, the link of the list that the file has
	const std::string registry = "https://ror.org/" + stay.rorId;
	BString existing;
	node.ReadAttrString(people::kSameAs, &existing);
	std::vector<std::string> links = sen::list::Split(existing.String(), ',');
	if (std::find(links.begin(), links.end(), registry) == links.end()) {
		links.push_back(registry);
		const std::string joined = sen::list::Join(links, ',');
		writer.String(people::kSameAs, joined);
		wrote = true;
	}
	// (a file that had all of it already stays as whoever wrote it left it)
	if (wrote) {
		BNode from(&source);
		writer.Finish(sen::provenance::OriginOf(from).String());
	}
	node.Sync();
}


/** the paper comes from the institution: stored at the paper only (an institution does not list its papers); the same relation again (another author of the same institution) is one */
status_t
InstitutionMaker::_RelatePaper(const entry_ref& paper, const entry_ref& institution, double confidence)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;

	BMessage properties;
	properties.AddFloat(sen::onto::core::attr::kRelConfidence, (float)confidence);
	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, sen::onto::papers::mime::kSourceInstitution);
	add.AddRef(sen::key::kSourceRef, &paper);
	add.AddRef(sen::key::kTargetRef, &institution);
	add.AddMessage(sen::key::kRelationProperties, &properties);
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		spdlog::warn("the SEN server: {}", answer.GetString(sen::key::kDetail, "no relation"));
		return B_ERROR;
	}
	return B_OK;
}


void
InstitutionMaker::_UnrelatePaper(const entry_ref& paper, const entry_ref& institution)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return;
	BMessage remove(sen::cmd::kRelationRemove), answer;
	remove.AddString(sen::key::kRelationType, sen::onto::papers::mime::kSourceInstitution);
	remove.AddRef(sen::key::kSourceRef, &paper);
	remove.AddRef(sen::key::kTargetRef, &institution);
	remove.AddBool(sen::key::kAllRelations, true);
	// (no relation there is the usual answer: the paper is enriched the first time, or the move was done)
	if (AskServer(server, &remove, &answer) == B_OK && answer.GetInt32(sen::key::kStatus, 0) < 400)
		spdlog::info("the institution of {} is the one of its work now", paper.name);
}


/** the person is affiliated with the institution (stored at the person: the relation has no opposite direction) */
status_t
InstitutionMaker::_Relate(const entry_ref& person, const entry_ref& institution, const Stay& stay)
{
	BMessenger server(sen::kServerSignature);
	if (!server.IsValid())
		return B_NOT_INITIALIZED;		// the SEN server is not running: the institution is there, the relation comes with the next enrichment

	BMessage properties;
	// (a period is as long as it is said: "2019" since the first moment of the year, until its last)
	const time_t since = ParseDate(stay.since);
	if (since != (time_t) -1)
		properties.AddData(people::kRelSince, B_TIME_TYPE, &since, sizeof(since));
	const time_t until = ParseDateEnd(stay.until);
	if (until != (time_t) -1)
		properties.AddData(people::kRelUntil, B_TIME_TYPE, &until, sizeof(until));
	if (!stay.role.empty())
		properties.AddString(sen::onto::core::attr::kRelRole, stay.role.c_str());
	if (!stay.note.empty())
		properties.AddString(people::kRelNote, stay.note.c_str());
	properties.AddFloat(sen::onto::core::attr::kRelConfidence, (float)AffiliationConfidence(stay));

	BMessage add(sen::cmd::kRelationAdd), answer;
	add.AddString(sen::key::kRelationType, sen::onto::people::mime::kAffiliation);
	add.AddRef(sen::key::kSourceRef, &person);
	add.AddRef(sen::key::kTargetRef, &institution);
	if (!properties.IsEmpty())
		add.AddMessage(sen::key::kRelationProperties, &properties);
	status_t result = AskServer(server, &add, &answer);
	if (result != B_OK)
		return result;
	if (answer.GetInt32(sen::key::kStatus, 0) >= 400) {
		spdlog::warn("the SEN server: {}", answer.GetString(sen::key::kDetail, "no relation"));
		return B_ERROR;
	}
	return B_OK;
}
