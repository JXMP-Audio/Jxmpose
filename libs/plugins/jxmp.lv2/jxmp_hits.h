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

/* finding the hits (drum hits, plucked or struck notes) of a sound: JX-SMP's slices and the warp editor (C++) */

#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* Hits: where the level (of the signal and of its treble) jumps within a few ms. All of them are kept with their
 * strength, the sensitivity only chooses among them.
 * hit: where each one starts (at a zero crossing), strength: how far it rises above what was before (dB), sound: where
 * the silence before the first sound ends. Returns the number of hits. Allocates memory: not for the realtime thread. */
static inline uint32_t
jx_find_hits (const float* l, const float* r, uint32_t frames, float rate,
              uint32_t* hit, float* strength, uint32_t max_hits, uint32_t* sound)
{
	uint32_t       n_hits = 0;
	const uint32_t hop    = (uint32_t)fmaxf (16.f, rate * 0.003f);
	const uint32_t nf     = frames / hop;
	*sound                = 0;
	if (nf < 4) {
		return 0;
	}
	float* lev = (float*)malloc (sizeof (float) * nf);
	float* ris = (float*)malloc (sizeof (float) * nf);
	if (!lev || !ris) {
		free (lev);
		free (ris);
		return 0;
	}
	float top = 0, last = 0;
	for (uint32_t f = 0; f < nf; ++f) {
		double e = 0;
		for (uint32_t i = f * hop; i < (f + 1) * hop; ++i) {
			const float x = 0.5f * (l[i] + r[i]);
			const float d = x - last;
			last          = x;
			e += x * x * 0.1 + d * d;
		}
		lev[f] = sqrt (e / hop);
		top    = fmaxf (top, lev[f]);
	}
	if (top <= 1e-6f) {
		free (lev);
		free (ris);
		return 0;
	}
	const float floor_ = top * 0.01f; /* quieter than -40 dB: not a hit */
	const uint32_t back = 8;          /* compared with the 24 ms before */
	for (uint32_t f = 0; f < nf; ++f) {
		float    before = 0;
		uint32_t n      = 0;
		for (uint32_t k = 2; k <= back && k <= f; ++k, ++n) {
			before += lev[f - k];
		}
		before = n ? before / n : 0;
		ris[f] = lev[f] > floor_ * 2 ? 20.f * log10f ((lev[f] + floor_) / (before + floor_)) : 0;
	}
	while (*sound < nf && lev[*sound] < floor_) {
		++*sound;
	}
	*sound *= hop;
	const uint32_t gap = (uint32_t)(0.05f * rate / hop) + 1;
	for (uint32_t f = 0; f < nf && n_hits < max_hits; ++f) {
		if (ris[f] < 1.5f) {
			continue;
		}
		/* the strongest one within 50 ms */
		bool peak = true;
		for (uint32_t k = 1; k <= gap && peak; ++k) {
			peak = (f < k || ris[f - k] < ris[f]) && (f + k >= nf || ris[f + k] <= ris[f]);
		}
		if (!peak) {
			continue;
		}
		/* back to the frame where the rise began, to the first sample that is louder than what was before it,
		 * and to the zero crossing before that (at most 2 ms earlier) */
		uint32_t b = f;
		while (b > 0 && f - b < 4 && lev[b - 1] < lev[b] * 0.7f) {
			--b;
		}
		uint32_t at     = b > 0 ? (b - 1) * hop : 0;
		float    before = 0;
		for (uint32_t i = at > 4 * hop ? at - 4 * hop : 0; i < at; ++i) { /* 12 ms: a period of a low note */
			before = fmaxf (before, fabsf (l[i] + r[i]));
		}
		while (at < (f + 1) * hop - 1 && fabsf (l[at] + r[at]) <= before * 1.2f + floor_) {
			++at;
		}
		const uint32_t ms2 = (uint32_t)(0.002f * rate);
		const uint32_t lim = at > ms2 ? at - ms2 : 0;
		for (uint32_t i = at; i > lim; --i) {
			if ((l[i - 1] <= 0) != (l[i] <= 0)) {
				at = i;
				break;
			}
		}
		hit[n_hits]      = at;
		strength[n_hits] = ris[f];
		++n_hits;
	}
	free (lev);
	free (ris);
	return n_hits;
}

/* a hit counts when it is at least this strong (dB), sensitivity 0 .. 100 */
static inline float
jx_hit_threshold (float sensitivity)
{
	return 24.f - 0.22f * sensitivity;
}
