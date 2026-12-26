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

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

/* Key signatures of the score. A signature is its number of sharps (> 0) or flats (< 0). */

namespace KeySignature {

const int natural_pc[7] = { 0, 2, 4, 5, 7, 9, 11 };

/** alteration of a letter (0 = C .. 6 = B) in a key signature */
inline int
key_alter (int letter, int fifths)
{
	static const int sharps[7] = { 3, 0, 4, 1, 5, 2, 6 }; /* F C G D A E B */
	static const int flats[7]  = { 6, 2, 5, 1, 4, 0, 3 }; /* B E A D G C F */
	int const n = std::min (7, std::abs (fifths));
	for (int i = 0; i < n; ++i) {
		if ((fifths > 0 ? sharps[i] : flats[i]) == letter) {
			return fifths > 0 ? 1 : -1;
		}
	}
	return 0;
}

/** pitch class of a major key's scale degree set */
inline bool
in_major (int pc, int fifths)
{
	for (int l = 0; l < 7; ++l) {
		if (((natural_pc[l] + key_alter (l, fifths)) % 12 + 12) % 12 == pc) {
			return true;
		}
	}
	return false;
}

/** The signature of a scale (bit n = pitch class n): that of the major key holding most of it (C dorian: B flat
 * major, C harmonic minor: E flat major), with the fewest accidentals on a tie, then the one nearer to the
 * signature before it (F sharp major after B major, G flat major after D flat major). */
inline int
of_scale (uint16_t pitch_classes, int before = 0)
{
	int best = 0, best_in = -1;
	for (int f = -7; f <= 7; ++f) {
		int in = 0;
		for (int pc = 0; pc < 12; ++pc) {
			in += ((pitch_classes >> pc) & 1) && in_major (pc, f);
		}
		if (in > best_in
		    || (in == best_in && (std::abs (f) < std::abs (best)
		                          || (std::abs (f) == std::abs (best) && std::abs (f - before) < std::abs (best - before))))) {
			best_in = in;
			best    = f;
		}
	}
	return best;
}

/** scales and where they start (ticks), sorted; the first one counts before its place, too */
typedef std::vector<std::pair<int64_t, uint16_t>> Scales;

/** The signature of each bar. A signature changes at a bar line: a scale that starts inside a bar shows from the
 * next bar on (up to there its notes have accidentals).
 * @param origin start of the first bar
 * @param start start of the music, inside the first bar
 * @param slack a scale that starts this little after a bar line counts as on it */
inline std::vector<int>
of_bars (Scales const& scales, int64_t origin, int64_t start, int64_t bar_len, size_t n_bars, int64_t slack)
{
	std::vector<int> r;
	if (scales.empty ()) {
		return r;
	}
	size_t k = 0;
	int    f = of_scale (scales[0].second);
	for (size_t b = 0; b < n_bars; ++b) {
		int64_t const at = std::max (start, origin + (int64_t) b * bar_len) + slack;
		size_t        n  = k;
		while (n + 1 < scales.size () && scales[n + 1].first <= at) {
			++n;
		}
		if (n != k) {
			k = n;
			f = of_scale (scales[k].second, b ? f : 0);
		}
		r.push_back (f);
	}
	return r;
}

} // namespace KeySignature
