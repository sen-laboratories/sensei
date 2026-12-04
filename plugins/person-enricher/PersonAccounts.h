/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <Entry.h>
#include <SupportDefs.h>

#include <vector>

#include "core/AccountService.h"

namespace robin {

/**
 * The accounts that a person holds: the targets of its Account relations (foaf:holdsAccount), read from the file of the person and the Account files (the name, the service, the page).
 * Nothing happens at the SEN server except the question for the file of a relation target.
 */
std::vector<AccountInfo> ReadAccounts(const entry_ref& person);

/**
 * The person holds this account: the Account file (entity/x-vnd.sen-labs.entity.account) of the name and the service is found or made in the Library, and the Account relation of the
 * person to it is added (the same relation twice is one). What the file has already is not replaced.
 * @return B_OK, or B_NOT_INITIALIZED if the SEN server is not running (the file is there, the relation comes with the next enrichment)
 */
status_t HoldAccount(const entry_ref& person, const AccountInfo& account);

/** Whether the file is an Account (its type or its semantic type). */
bool IsAccountFile(const entry_ref& file);

/**
 * The handle or the service of an Account file was changed by hand (in Shoji): the page of the profile, the form of the handle and of the service and the logo of the service (unless the
 * file has an icon of its own) follow them (WireAccount()). The name of the file stays.
 * @return B_OK, B_BAD_VALUE if the handle is none that can be told (nothing is changed then)
 */
status_t WireAccountFile(const entry_ref& file);

}	// namespace robin
