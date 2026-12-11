/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>
#include <vector>

#include "PaperModel.h"

/**
 * @file PaperTerms.h
 * @brief What a paper says about its subject: the topics of its classification and its keywords.
 *
 * The classification is a controlled list (the topics of OpenAlex, the categories of arXiv): its terms become Topic entities. The keywords are free words (those that
 * OpenAlex extracts from the work, or the concepts that it used to give): they become Label entities.
 */
namespace paperboy {

/** @brief The name of an arXiv category (`cs.CL` is "Computation and Language"); the code itself for one that is not known. */
std::string ArxivCategoryName(const std::string& code);

/** @brief The terms of a list as they are shown: no blanks at the ends or in a row, none twice (as letters: `Deep Learning` is `deep learning`), at most @p limit; empty ones go. */
std::vector<std::string> CleanTerms(const std::vector<std::string>& terms, size_t limit);

/**
 * @brief The terms that become classification entities: the topics and the keywords of a paper, each cleaned (see CleanTerms) and at most @p limit of each. A keyword that is a topic, too, is only
 * the topic: the more specific entity wins.
 */
void ClassificationTerms(const Paper& paper, size_t limit, std::vector<std::string>* topics, std::vector<std::string>* labels);

/** @brief The topics and keywords of a paper together, the topics first, none twice: what `dc:subject` holds. */
std::vector<std::string> SubjectTerms(const Paper& paper);

}	// namespace paperboy
