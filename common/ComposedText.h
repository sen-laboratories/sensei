/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file ComposedText.h
 * @brief Texts of services in composed form (Unicode NFC). Library catalogues send an accented letter as two characters (the letter and the accent): it looks the same,
 * but it is not found by a query for the letter as it is typed, and it does not compare as equal to the answer of another service. Needs ICU (`icuuc`).
 */

#include <Message.h>
#include <String.h>

#include <unicode/normalizer2.h>
#include <unicode/unistr.h>

#include <string>

namespace sensei {

/** Puts every string of a message (and of the messages in it) into composed form. */
inline void
ComposeStrings(BMessage* message)
{
	UErrorCode status = U_ZERO_ERROR;
	const icu::Normalizer2* composed = icu::Normalizer2::getNFCInstance(status);
	if (U_FAILURE(status))
		return;

	char* found;
	type_code type;
	int32 count;
	for (int32 field = 0; message->GetInfo(B_ANY_TYPE, field, &found, &type, &count) == B_OK; field++) {
		const BString name(found);		// (a change can move the names of the message)
		for (int32 index = 0; index < count; index++) {
			if (type == B_STRING_TYPE) {
				const char* value = NULL;
				if (message->FindString(name.String(), index, &value) != B_OK)
					continue;
				const icu::UnicodeString text = icu::UnicodeString::fromUTF8(value);
				status = U_ZERO_ERROR;
				if (composed->isNormalized(text, status))
					continue;
				std::string result;
				composed->normalize(text, status).toUTF8String(result);
				if (U_SUCCESS(status))
					message->ReplaceString(name.String(), index, result.c_str());
			} else if (type == B_MESSAGE_TYPE) {
				BMessage inner;
				if (message->FindMessage(name.String(), index, &inner) != B_OK)
					continue;
				ComposeStrings(&inner);
				message->ReplaceMessage(name.String(), index, &inner);
			}
		}
	}
}

}	// namespace sensei
