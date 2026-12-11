/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 SEN Labs e.U.
 */
#pragma once

#include <string>

namespace movie {

/**
 * The settings of Akari, the movie enricher: lines of `key = value` in `~/config/settings/sen/akari.settings` (`#` starts a comment), changed in the settings window of SEN. The
 * options of the command line win over them for one run. Plain C++.
 */
struct Settings {
	/** The API key (v3) of The Movie Database: free, https://www.themoviedb.org/settings/api. Without one nothing can be looked up. */
	std::string apiKey;
	/** The language of the titles, descriptions and biographies that TMDB gives: `en-US`, `de-DE`, ... */
	std::string language = "en-US";
	/** if several movies are found: ask which one is meant; off: the best one is taken (`--auto`). Not a setting of the file: the settings of SEN that all plugins share say it
	 *  (sen::plugins::LoadSharedSettings()), the application puts it here. */
	bool choose = true;
	/** make people of the director and the key crew (writers, producers, composer, cinematography, editing), with a Contribution to the movie */
	bool crew = true;
	/** make people of the cast, with a Contribution (the role Actor, the character and the place in the credits) */
	bool cast = true;
	/** make a Topic entity of each genre of the movie (Science Fiction, Adventure...) and associate the movie with it; the topics are the ones that papers and books about the same subject share */
	bool genres = true;
	/** the most actors that are made (the crew is only the key jobs); as `choose`, from the settings that all plugins share (Max. number of entities to extract) */
	int maxCast = 10;
};

/** Reads `key = value` lines into the settings; unknown keys and bad values are ignored (what is there stays). */
void ParseSettings(const std::string& text, Settings* settings);

/** Whether a value can be the value of a setting (an empty key clears it), so that the settings window can say what is wrong; `reason` gets it. */
bool ValidateSetting(const std::string& key, const std::string& value, std::string* reason = nullptr);

}	// namespace movie
