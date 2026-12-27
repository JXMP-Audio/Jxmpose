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

#include <string>
#include <vector>

#include <sigc++/signal.h>

#include "ardour/plugin.h"

namespace ARDOUR {
	class Session;
}

/** What the plugin lists of the program show: one place decides about the
 * groups, the search and the order, so that every list agrees.
 */
namespace PluginCatalog
{
	enum Kind {
		Effects,
		Instruments,
		Everything
	};

	enum Group {
		BuiltIn,   ///< shipped with the program
		Favorites,
		Recent,
		AllPlugins,
		Maker
	};

	struct Filter {
		Filter (Kind k = Effects, Group g = BuiltIn) : kind (k), group (g) {}

		Kind        kind;
		Group       group;
		std::string maker;  ///< only for the group Maker
		std::string search; ///< looks in all groups if it is not empty
	};

	bool        is_builtin (ARDOUR::PluginInfoPtr const&);
	std::string maker (ARDOUR::PluginInfoPtr const&);
	std::string display_name (ARDOUR::PluginInfoPtr const&);
	std::string kind_name (Kind);
	std::string group_name (Filter const&);

	std::vector<ARDOUR::PluginInfoPtr> list (Filter const&);

	typedef std::pair<Filter, size_t> GroupCount;
	/** all groups, the makers last, with the number of their plugins */
	std::vector<GroupCount> groups (Kind);

	ARDOUR::PluginInfoPtr find (ARDOUR::PluginType, std::string const& unique_id);
	ARDOUR::PluginInfoPtr default_instrument ();

	bool is_favorite (ARDOUR::PluginInfoPtr const&);
	void set_favorite (ARDOUR::PluginInfoPtr const&, bool);

	/** Add to every selected track or bus: instruments first in the chain (after a Chord Player),
	 * effects before the fader.
	 * @return number of tracks that got the plugin, -1 if none is selected
	 */
	int add_to_selected (ARDOUR::Session&, ARDOUR::PluginInfoPtr const&);

	/** The program quits: forget all PluginInfoPtr */
	extern sigc::signal<void> Release;
}
