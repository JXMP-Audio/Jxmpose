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

/* Sampler tracks: MIDI tracks with the JX-SMP sampler as their instrument. A sound file or an audio region that is
 * dropped on one is loaded into the sampler. */

#include <memory>
#include <string>

#include "ardour/plugin.h"

namespace ARDOUR {
	class AudioRegion;
	class Plugin;
	class PluginInsert;
	class Route;
}

namespace Sampler {

/** The sampler plugin, to create tracks with (null: the bundled plugins are missing) */
ARDOUR::PluginInfoPtr plugin_info ();

bool is_sampler (std::shared_ptr<ARDOUR::Plugin>);

/** The sampler that is the instrument of this route, or null */
std::shared_ptr<ARDOUR::PluginInsert> of_route (std::shared_ptr<ARDOUR::Route>);

/** Loads a sound file, to be played from its start to its end. False (and a message in the log) if it can not be read. */
bool load (std::shared_ptr<ARDOUR::PluginInsert>, std::string const& path);

/** Loads what the region plays, without its fades and gain (written to the session's "samples" folder) */
bool load (std::shared_ptr<ARDOUR::PluginInsert>, std::shared_ptr<ARDOUR::AudioRegion>);

} // namespace Sampler
