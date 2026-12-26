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

#include <cstdint>

/** When the chord editor takes the key at the playhead, in place of the one at the chord that was selected:
 *  when the playhead gets to another scale of the song, when playback starts, and when the playhead is moved
 *  while stopped. In between, a chord that is clicked keeps its key. Fed by a timer. */
class KeyFollower
{
public:
	/** start from here, without following */
	void reset (int64_t playhead, int64_t scale_start, bool rolling)
	{
		_playhead    = playhead;
		_scale_start = scale_start;
		_rolling     = rolling;
	}

	/** @param scale_start where the scale at the playhead starts
	 *  @return true if the key at the playhead is to be taken */
	bool update (int64_t playhead, int64_t scale_start, bool rolling)
	{
		const bool follow = playhead != _playhead && (scale_start != _scale_start || !_rolling);
		reset (playhead, scale_start, rolling);
		return follow;
	}

private:
	int64_t _playhead    = 0;
	int64_t _scale_start = 0;
	bool    _rolling     = false; ///< at the last update
};
