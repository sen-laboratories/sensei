/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */

#include "PaperTerms.h"

#include <algorithm>
#include <cctype>

#include "PaperString.h"

namespace paperboy {

namespace {

struct CategoryName {
	const char* code;
	const char* name;
};

/** the categories of the sciences that the users of SEN read: computer science, statistics, electrical engineering, economics and the big archives of mathematics and physics */
const CategoryName kCategories[] = {
	{"cs.AI", "Artificial Intelligence"}, {"cs.AR", "Hardware Architecture"}, {"cs.CC", "Computational Complexity"},
	{"cs.CE", "Computational Engineering, Finance, and Science"}, {"cs.CG", "Computational Geometry"},
	{"cs.CL", "Computation and Language"}, {"cs.CR", "Cryptography and Security"}, {"cs.CV", "Computer Vision and Pattern Recognition"},
	{"cs.CY", "Computers and Society"}, {"cs.DB", "Databases"}, {"cs.DC", "Distributed, Parallel, and Cluster Computing"},
	{"cs.DL", "Digital Libraries"}, {"cs.DM", "Discrete Mathematics"}, {"cs.DS", "Data Structures and Algorithms"},
	{"cs.ET", "Emerging Technologies"}, {"cs.FL", "Formal Languages and Automata Theory"}, {"cs.GL", "General Literature"},
	{"cs.GR", "Graphics"}, {"cs.GT", "Computer Science and Game Theory"}, {"cs.HC", "Human-Computer Interaction"},
	{"cs.IR", "Information Retrieval"}, {"cs.IT", "Information Theory"}, {"cs.LG", "Machine Learning"},
	{"cs.LO", "Logic in Computer Science"}, {"cs.MA", "Multiagent Systems"}, {"cs.MM", "Multimedia"},
	{"cs.MS", "Mathematical Software"}, {"cs.NA", "Numerical Analysis"}, {"cs.NE", "Neural and Evolutionary Computing"},
	{"cs.NI", "Networking and Internet Architecture"}, {"cs.OH", "Other Computer Science"}, {"cs.OS", "Operating Systems"},
	{"cs.PF", "Performance"}, {"cs.PL", "Programming Languages"}, {"cs.RO", "Robotics"}, {"cs.SC", "Symbolic Computation"},
	{"cs.SD", "Sound"}, {"cs.SE", "Software Engineering"}, {"cs.SI", "Social and Information Networks"}, {"cs.SY", "Systems and Control"},
	{"stat.AP", "Statistics: Applications"}, {"stat.CO", "Statistics: Computation"}, {"stat.ME", "Statistics: Methodology"},
	{"stat.ML", "Statistics: Machine Learning"}, {"stat.OT", "Statistics: Other"}, {"stat.TH", "Statistics: Theory"},
	{"eess.AS", "Audio and Speech Processing"}, {"eess.IV", "Image and Video Processing"}, {"eess.SP", "Signal Processing"},
	{"eess.SY", "Systems and Control"},
	{"math.AG", "Algebraic Geometry"}, {"math.AP", "Analysis of PDEs"}, {"math.CO", "Combinatorics"}, {"math.LO", "Logic"},
	{"math.NA", "Numerical Analysis"}, {"math.OC", "Optimization and Control"}, {"math.PR", "Probability"}, {"math.ST", "Statistics Theory"},
	{"q-bio.NC", "Neurons and Cognition"}, {"q-bio.QM", "Quantitative Methods"},
	{"econ.EM", "Econometrics"}, {"econ.GN", "General Economics"}, {"econ.TH", "Theoretical Economics"},
	{"physics.soc-ph", "Physics and Society"}, {"physics.data-an", "Data Analysis, Statistics and Probability"},
	{"hep-th", "High Energy Physics: Theory"}, {"hep-ph", "High Energy Physics: Phenomenology"}, {"hep-ex", "High Energy Physics: Experiment"},
	{"quant-ph", "Quantum Physics"}, {"gr-qc", "General Relativity and Quantum Cosmology"}, {"cond-mat", "Condensed Matter"},
	{"astro-ph", "Astrophysics"}, {"nlin", "Nonlinear Sciences"},
};

/** the term as letters only for comparing (ASCII is lowered; the other bytes of UTF-8 stay, which cannot be lowered byte by byte) */
std::string
Lowered(const std::string& text)
{
	std::string lower = text;
	for (char& c : lower) {
		if ((unsigned char)c < 0x80)
			c = (char)std::tolower((unsigned char)c);
	}
	return lower;
}

}	// namespace


std::string
ArxivCategoryName(const std::string& code)
{
	for (const CategoryName& category : kCategories) {
		if (code == category.code)
			return category.name;
	}
	return code;
}


std::vector<std::string>
CleanTerms(const std::vector<std::string>& terms, size_t limit)
{
	std::vector<std::string> clean, seen;
	for (const std::string& term : terms) {
		if (clean.size() >= limit)
			break;
		const std::string text = SqueezeBlanks(term);
		if (text.empty())
			continue;
		const std::string key = Lowered(text);
		if (std::find(seen.begin(), seen.end(), key) != seen.end())
			continue;
		seen.push_back(key);
		clean.push_back(text);
	}
	return clean;
}


void
ClassificationTerms(const Paper& paper, size_t limit, std::vector<std::string>* topics, std::vector<std::string>* labels)
{
	*topics = CleanTerms(paper.topics, limit);
	*labels = CleanTerms(paper.keywords, limit);
	labels->erase(std::remove_if(labels->begin(), labels->end(), [&](const std::string& label) {
		const std::string key = Lowered(label);
		for (const std::string& topic : *topics) {
			if (Lowered(topic) == key)
				return true;
		}
		return false;
	}), labels->end());
}


std::vector<std::string>
SubjectTerms(const Paper& paper)
{
	std::vector<std::string> all = paper.topics;
	all.insert(all.end(), paper.keywords.begin(), paper.keywords.end());
	return CleanTerms(all, all.size());
}

}	// namespace paperboy
