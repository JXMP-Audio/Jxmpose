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
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

/* Parts of the analysis of Edit Notes that need nothing but numbers. */

namespace NoteEdit {

struct Steady {
	size_t start, end; /* frames */
	float  pitch;
};

/** The tones in the frames [s, e) of a pitch track (0 = unvoiced): stretches of at least
 * `min_len` frames in which the pitch stays within a semitone. Their edges touch and the
 * first and the last one reach to s and e. Empty if there is no such stretch.
 */
inline std::vector<Steady>
steady_pitches (std::vector<float> const& midi, size_t s, size_t e, size_t min_len)
{
	std::vector<Steady> out;
	e = std::min (e, midi.size ());
	for (size_t f = s; f < e;) {
		if (midi[f] <= 0) {
			++f;
			continue;
		}
		float  lo = midi[f], hi = midi[f];
		size_t last = f;
		for (size_t g = f + 1; g < e && g - last <= 3; ++g) {
			if (midi[g] <= 0) {
				continue;
			}
			const float l = std::min (lo, midi[g]);
			const float h = std::max (hi, midi[g]);
			if (h - l > 0.9f) {
				break;
			}
			lo   = l;
			hi   = h;
			last = g;
		}
		if (last + 1 - f < min_len) {
			++f;
			continue;
		}
		std::vector<float> v;
		for (size_t g = f; g <= last; ++g) {
			if (midi[g] > 0) {
				v.push_back (midi[g]);
			}
		}
		std::nth_element (v.begin (), v.begin () + v.size () / 2, v.end ());
		const float p = v[v.size () / 2];
		if (!out.empty () && std::fabs (out.back ().pitch - p) < 0.6f) {
			out.back ().end = last + 1; /* the same tone goes on */
		} else {
			out.push_back (Steady { f, last + 1, p });
		}
		f = last + 1;
	}
	for (size_t i = 0; i + 1 < out.size (); ++i) {
		out[i].end = out[i + 1].start = (out[i].end + out[i + 1].start) / 2;
	}
	if (!out.empty ()) {
		out.front ().start = s;
		out.back ().end    = e;
	}
	return out;
}

/** Where to draw a hit without a pitch, as a MIDI note: a kick low, a snare in the middle,
 * a hi-hat or a cymbal high. It is the frequency with half of the energy below it.
 * @param x the audio from the attack, n samples
 */
inline float
hit_height (float const* x, size_t n, double sr)
{
	typedef std::complex<float> C;
	const double   pi = 3.14159265358979; /* M_PI is not everywhere */
	const size_t   N  = 4096;
	std::vector<C> a (N);
	n = std::min (n, N);
	for (size_t i = 0; i < n; ++i) {
		/* the attack counts most */
		a[i] = x[i] * (float) (0.5 + 0.5 * cos (pi * i / n));
	}
	/* FFT, radix 2 */
	for (size_t i = 1, j = 0; i < N; ++i) {
		size_t bit = N >> 1;
		for (; j & bit; bit >>= 1) {
			j ^= bit;
		}
		j ^= bit;
		if (i < j) {
			std::swap (a[i], a[j]);
		}
	}
	for (size_t len = 2; len <= N; len <<= 1) {
		std::vector<C> w (len / 2);
		for (size_t k = 0; k < len / 2; ++k) {
			w[k] = std::polar (1.f, (float) (-2 * pi * k / len));
		}
		for (size_t i = 0; i < N; i += len) {
			for (size_t k = 0; k < len / 2; ++k) {
				const C u        = a[i + k];
				const C v        = a[i + k + len / 2] * w[k];
				a[i + k]           = u + v;
				a[i + k + len / 2] = u - v;
			}
		}
	}
	const size_t k0  = std::max ((size_t) 1, (size_t) (35 * N / sr));
	const size_t k1  = std::min (N / 2, (size_t) (16000 * N / sr));
	double       all = 0;
	for (size_t k = k0; k < k1; ++k) {
		all += std::norm (a[k]);
	}
	if (all <= 0) {
		return 60;
	}
	double sum = 0;
	size_t k   = k0;
	for (; k < k1; ++k) {
		sum += std::norm (a[k]);
		if (sum >= all * 0.5) {
			break;
		}
	}
	const double m = 69 + 12 * log2 (k * sr / N / 440);
	return std::round (std::max (33.0, std::min (84.0, m)));
}

} // namespace NoteEdit
