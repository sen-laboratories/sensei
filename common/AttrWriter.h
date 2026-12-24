/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

/**
 * @file AttrWriter.h
 * @brief The attributes that a step of a plugin writes to one file (header only).
 *
 *     sensei::AttrWriter writer(node);
 *     writer.String("dc:title", title);
 *     writer.Int32("schema:ratingCount", count);
 *     return writer.Finish(origin);
 *
 * A write can fail (a volume that is full or read-only, a file that is gone). Each failure is told on stderr, the first one is kept, and the file is then not noted as
 * imported (pav:importedBy): the step ends with the failure, and SENricherr lists the file again.
 */

#include <Node.h>
#include <NodeInfo.h>
#include <String.h>
#include <TypeConstants.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <string>

#include <sen/SenProvenance.h>

namespace sensei {

class AttrWriter {
public:
	explicit AttrWriter(BNode& node)
		:
		fNode(node),
		fStatus(node.InitCheck())
	{
	}

	/** @return B_OK if all of @p size was written */
	status_t Write(const char* name, type_code type, const void* data, size_t size)
	{
		const ssize_t written = fNode.WriteAttr(name, type, 0, data, size);
		if (written == static_cast<ssize_t>(size))
			return B_OK;
		return Keep(name, written < 0 ? static_cast<status_t>(written) : B_IO_ERROR);
	}

	status_t String(const char* name, const std::string& value, type_code type = B_STRING_TYPE)
	{
		return Write(name, type, value.c_str(), value.size() + 1);
	}

	status_t Time(const char* name, time_t value) { return Write(name, B_TIME_TYPE, &value, sizeof(value)); }
	status_t Int32(const char* name, int32 value) { return Write(name, B_INT32_TYPE, &value, sizeof(value)); }
	status_t Double(const char* name, double value) { return Write(name, B_DOUBLE_TYPE, &value, sizeof(value)); }

	/** the type of the file for Haiku (BEOS:TYPE) */
	status_t Type(const char* mimeType)
	{
		BNodeInfo info(&fNode);
		return Keep("BEOS:TYPE", info.SetType(mimeType));
	}

	/** notes the result of a step of the same file that is not a write of this writer; @return @p status */
	status_t Keep(const char* what, status_t status)
	{
		if (status != B_OK) {
			fprintf(stderr, "could not write %s: %s\n", what, strerror(status));
			if (fStatus == B_OK)
				fStatus = status;
		}
		return status;
	}

	/** the first failure, B_OK if there is none */
	status_t Status() const { return fStatus; }

	/**
	 * Ends the step: if everything was written, notes who wrote it (see sen::provenance::Stamp(), also for @p origin).
	 * @return the first failure
	 */
	status_t Finish(const char* origin = NULL)
	{
		return fStatus != B_OK ? fStatus : sen::provenance::Stamp(fNode, origin);
	}

	BNode& Node() { return fNode; }

private:
	BNode&		fNode;
	status_t	fStatus;
};

}	// namespace sensei
