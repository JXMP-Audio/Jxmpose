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

#include "ardour/interthread_info.h"

/** Put the folder of a session that is not open elsewhere and/or give it
 * another name, see ARDOUR_UI::save_session_as ()
 */
struct SessionMove {
	std::string from;     ///< folder of the session
	std::string to;       ///< new folder, must not exist
	std::string old_name; ///< name of the session
	std::string new_name;
	std::string snapshot; ///< in: the open snapshot, out: the one to open in the new folder
	bool        copy = false;

	/* results */
	bool        ok       = false;
	bool        original = false; ///< there still is something in \ref from
	std::string error;            ///< empty if it was cancelled

	ARDOUR::InterThreadInfo itt;

	/** may take long, call it in a thread of its own; sets itt.progress and itt.done */
	void run ();

	/** put a folder into the trash. Nothing is ever deleted for good */
	static bool trash (std::string const& dir);
};
