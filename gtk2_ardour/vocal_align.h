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

/* Lining up vocals: where each moment of the guide (the lead) is in another take of the same words (a double, a
 * harmony). Only plain audio goes in and out, see vocal_align.cc; the regions are handled in editor_align.cc.
 */

#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>

namespace VocalAlign {

/** position in the take -> position where it belongs, samples */
typedef std::pair<int64_t, int64_t> Point;

struct Result {
	std::vector<Point> points;  ///< ascending in both; empty: nothing to move
	double             match;   ///< how well the two fit after lining up, 0 (not the same words) .. 1
	double             before;  ///< mean distance that was corrected, ms
	Result () : match (0), before (0) {}
};

/** `guide` and `take` are mono, start at the same time in the project and have the same length (silence where there
 *  is nothing). Words are looked for up to `max_shift` seconds away. Safe in a worker thread. */
Result align (std::vector<float> const& guide, std::vector<float> const& take, double sr, double max_shift = 0.4,
              std::atomic<bool> const* cancel = 0);

/** Two recordings with less in common than this do not sing the same words */
const double least_match = 0.28;

/** Where a position of the take belongs, and the other way round (the lag goes on before the first and after the last point) */
double to_out (std::vector<Point> const&, double src);
double to_src (std::vector<Point> const&, double out);

/** The take (all channels) with its timing changed as the points say, the same length. Made for a single voice: windows
 *  of 30 ms are laid over each other where the waveform goes on best, at most 8 ms from the exact place, and the error
 *  does not add up. (Rubber Band misses key frames by up to 45 ms when neighbours move in opposite directions.)
 *  Where the lag does not change the audio is copied as it is. */
void warp (std::vector<std::vector<float> > const& in, double sr, std::vector<Point> const&,
           std::vector<std::vector<float> >& out, std::atomic<bool> const* cancel = 0);

} // namespace VocalAlign
