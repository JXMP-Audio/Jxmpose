/*
 * Copyright (C) 2026 JXMP Audio
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#pragma once

#include <sstream>
#include <string>

#include <glibmm/ustring.h>

/** every word of @p search is found somewhere in @p text, in any case */
inline bool
search_words_match (std::string const& text, std::string const& search)
{
	std::string const  hay (Glib::ustring (text).lowercase ());
	std::istringstream words (Glib::ustring (search).lowercase ());
	std::string        w;
	while (words >> w) {
		if (hay.find (w) == std::string::npos) {
			return false;
		}
	}
	return true;
}
