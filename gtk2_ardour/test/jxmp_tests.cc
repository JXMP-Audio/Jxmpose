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

/* Tests of the GUI-free logic of JXMPOSE's own editors: the Chord Pads' music theory (chord_theory.cc) and
 * Edit Notes (note_edit.cc: glides, rendering, the analysis cache) and
 * finding the hits of a sound (jxmp_hits.h), when the chord editor takes the key at the playhead
 * (key_follower.h), the key signatures of the score (key_signature.h) and the search of the plugin
 * lists (search_words.h). No test framework is needed: every
 * failed CHECK is printed and the exit status is the number of failures.
 *
 * Run: gtk2_ardour/jxmp-tests (after ./waf) */

#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include <glib.h>
#include <glib/gstdio.h>

#include "ardour/chord_theory.h"
#include "key_follower.h"
#include "key_signature.h"
#include "note_edit.h"
#include "note_pieces.h"
#include "search_words.h"
#include "vocal_align.h"

#include "../libs/plugins/jxmp.lv2/jxmp_hits.h"

using namespace ChordTheory;
using std::vector;

static int failures = 0;
static int checks   = 0;

#define CHECK(cond)                                                                \
	do {                                                                           \
		++checks;                                                                  \
		if (!(cond)) {                                                             \
			++failures;                                                            \
			fprintf (stderr, "%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                          \
	} while (0)

static Chord
chord (int root, int type, int tension = 0, int bass = -1, int inversion = 0, int octave = 0)
{
	Chord c = { root, type, tension, bass, inversion, octave };
	return c;
}

static vector<int>
v (std::initializer_list<int> l)
{
	return vector<int> (l);
}

/* ---- Chord Pads ---- */

static int
tension_index (const char* label)
{
	for (int i = 0; i < n_tensions; ++i) {
		if (std::string (tensions[i].label) == label) {
			return i;
		}
	}
	return -1;
}

static void
test_chord_pitches ()
{
	CHECK (chord_pitches (chord (0, 0)) == v ({ 60, 64, 67 }));                         /* C */
	CHECK (chord_pitches (chord (9, 1, tension_index ("7"), -1, 0, -1)) == v ({ 57, 60, 64, 67 })); /* Am7 below C4 */
	CHECK (chord_pitches (chord (0, 0, 0, -1, 1)) == v ({ 64, 67, 72 }));               /* C, first inversion */
	CHECK (chord_pitches (chord (0, 0, 0, -1, 2)) == v ({ 67, 72, 76 }));               /* second inversion */
	CHECK (chord_pitches (chord (0, 0, 0, 4)) == v ({ 52, 60, 64, 67 }));               /* C/E: the bass below */
	CHECK (chord_pitches (chord (7, 0, tension_index ("7"))) == v ({ 67, 71, 74, 77 })); /* G7 */
	CHECK (chord_pitches (chord (0, 6)) == v ({ 60, 67 }));                             /* power chord */
	/* out of range values are clamped, never read outside the tables */
	CHECK (!chord_pitches (chord (0, 99, 99)).empty ());
	CHECK (!chord_pitches (chord (0, -5, -5)).empty ());
	/* nothing outside MIDI */
	for (int n : chord_pitches (chord (11, 0, tension_index ("13"), -1, 0, 6))) {
		CHECK (n >= 0 && n <= 127);
	}
}

static void
test_key_chords ()
{
	const int maj7 = tension_index ("maj7"), dom7 = tension_index ("7");

	/* C major: C Dm Em F G Am Bdim (as m7b5), sevenths Cmaj7 Dm7 Em7 Fmaj7 G7 Am7 Bm7b5 */
	vector<Chord> k = key_chords (0, 0);
	CHECK ((int) k.size () == n_key_chords);
	const int roots[7] = { 0, 2, 4, 5, 7, 9, 11 };
	const int typ[7]   = { 0, 1, 1, 0, 0, 1, 2 };
	const int sev[7]   = { maj7, dom7, dom7, maj7, dom7, dom7, dom7 };
	for (int d = 0; d < 7; ++d) {
		CHECK (k[d].root == roots[d]);
		CHECK (k[d].type == typ[d]);
		CHECK (k[9 + d].root == roots[d]);
		CHECK (k[9 + d].tension == sev[d]);
	}
	CHECK (k[6].tension == dom7); /* the diminished triad comes as m7b5 */
	CHECK (k[0].tension == 0);
	CHECK (k[7].root == 0 && k[7].tension == tension_index ("6"));
	CHECK (k[8].root == 0 && k[8].tension == tension_index ("6/9"));

	/* A minor (Aeolian): Am Bdim C Dm Em F G */
	k                  = key_chords (9, 5);
	const int mroot[7] = { 9, 11, 0, 2, 4, 5, 7 };
	const int mtyp[7]  = { 1, 2, 0, 1, 1, 0, 0 };
	for (int d = 0; d < 7; ++d) {
		CHECK (k[d].root == mroot[d]);
		CHECK (k[d].type == mtyp[d]);
	}

	/* every scale and key: where the scale has a regular triad on a degree (major, minor, diminished,
	 * augmented), the chord is that triad and all its notes (with the seventh of a diminished one) lie in the
	 * scale. Degrees without one (exotic scales) get the nearest triad on purpose and are left out. */
	for (int s = 0; s < n_scales; ++s) {
		if (!scales[s].name[0]) {
			continue;
		}
		int const* st    = scales[s].st;
		auto       above = [st] (int d, int k) { return (st[(d + k) % 7] - st[d] + 12) % 12; };
		for (int root = 0; root < 12; ++root) {
			std::set<int> pcs;
			for (int i = 0; i < 7; ++i) {
				pcs.insert ((root + st[i]) % 12);
			}
			vector<Chord> kc = key_chords (root, s);
			for (int d = 0; d < 7; ++d) {
				CHECK (kc[d].root == (root + st[d]) % 12);
				const int third = above (d, 2), fifth = above (d, 4);
				int       want  = -1;
				if (third == 4 && fifth == 7) {
					want = 0;
				} else if (third == 3 && fifth == 7) {
					want = 1;
				} else if (third == 3 && fifth == 6) {
					want = 2;
				} else if (third == 4 && fifth == 8) {
					want = 3;
				}
				if (want < 0) {
					continue;
				}
				CHECK (kc[d].type == want);
				for (int n : chord_pitches (kc[d])) {
					CHECK (pcs.count (n % 12));
				}
			}
		}
	}

	/* an invalid key falls back to C major instead of reading outside the tables */
	CHECK (key_chords (-1, 0)[0].root == 0);
	CHECK (key_chords (0, 999)[0].root == 0);
	CHECK ((int) key_chords (0, 999).size () == n_key_chords);
}

static void
test_identify ()
{
	Chord c;
	CHECK (identify (v ({ 60, 64, 67 }), c) && c.root == 0 && c.type == 0 && c.tension == 0 && c.bass == -1);
	CHECK (identify (v ({ 57, 60, 64 }), c) && c.root == 9 && c.type == 1 && c.bass == -1); /* Am */
	CHECK (identify (v ({ 64, 67, 72 }), c) && c.root == 0 && c.type == 0 && c.bass == 4);  /* C/E */
	CHECK (identify (v ({ 55, 59, 62, 65 }), c) && c.root == 7 && c.tension == tension_index ("7")); /* G7 */
	CHECK (!identify (v ({ 60 }), c));
	CHECK (!identify (v ({ 60, 61, 62, 63 }), c)); /* a cluster is no chord */

	/* every chord type and tension, in every root, is recognised as the same notes */
	for (int root = 0; root < 12; ++root) {
		for (int ty = 0; ty < n_types; ++ty) {
			for (int tn = 0; tn < n_tensions; ++tn) {
				const vector<int> p = chord_pitches (chord (root, ty, tn));
				Chord             r;
				CHECK (identify (p, r));
				std::set<int> a, b;
				for (int n : p) {
					a.insert (n % 12);
				}
				for (int n : chord_pitches (r)) {
					b.insert (n % 12);
				}
				CHECK (a == b);
			}
		}
	}
}

static void
test_fit ()
{
	const Chord C = chord (0, 0), G = chord (7, 0), F = chord (5, 0), Am = chord (9, 1), D = chord (2, 0), Fs = chord (6, 0);
	const Chord Dm = chord (2, 1), Em = chord (4, 1), Bdim = chord (11, 2), E = chord (4, 0), Db = chord (1, 0);
	CHECK (fit (C, C) == -1);
	CHECK (fit (C, G) == 3);  /* the root a fifth up */
	CHECK (fit (C, F) == 3);  /* a fourth up */
	CHECK (fit (Dm, G) == 3); /* ii - V */
	CHECK (fit (Am, Dm) == 3);
	CHECK (fit (C, Am) == 2); /* two shared notes */
	CHECK (fit (C, Em) == 2);
	CHECK (fit (C, Dm) == 2); /* a whole step */
	CHECK (fit (F, G) == 2);
	CHECK (fit (C, D) == 2);
	CHECK (fit (C, E) == 1);  /* one shared note */
	CHECK (fit (C, chord (0, 1)) == 1); /* C - Cm */
	CHECK (fit (C, Fs) == 0); /* nothing shared */
	CHECK (fit (C, Db) == 0);
	CHECK (fit (Bdim, C) == 3); /* leading tone */
	/* not everything in the key is green any more */
	int best = 0;
	for (Chord const& n : { Dm, Em, F, G, Am, Bdim }) {
		best += fit (C, n) == 3;
	}
	CHECK (best == 2);
	/* G7 resolves down a fifth (to C), to Am it is the deceptive cadence */
	const Chord G7 = chord (7, 0, tension_index ("7"));
	CHECK (fit (G7, C) == 3);
	CHECK (fit (G7, Am) == 2);
	CHECK (fit (G7, D) == 1);
	/* symmetric for plain triads */
	for (int a = 0; a < 12; ++a) {
		for (int b = 0; b < 12; ++b) {
			CHECK (fit (chord (a, 0), chord (b, 0)) == fit (chord (b, 0), chord (a, 0)));
		}
	}
}

/* ---- Edit Notes ---- */

static NoteEdit::Note
note (ARDOUR::samplepos_t s, ARDOUR::samplepos_t e, float pitch, float shift = 0)
{
	NoteEdit::Note n;
	n.start = n.ostart = s;
	n.end = n.oend = e;
	n.pitch        = pitch;
	n.shift        = shift;
	return n;
}

static void
test_glides ()
{
	const ARDOUR::samplecnt_t sr = 48000;
	vector<NoteEdit::Note>    ns;
	ns.push_back (note (0, sr, 60));
	ns.push_back (note (sr + sr / 10, 2 * sr, 62)); /* 100 ms after the first */
	ns.push_back (note (4 * sr, 5 * sr, 64));       /* far from the others */

	/* nothing edited: no glides */
	CHECK (NoteEdit::glides (ns, sr).empty ());

	/* the second note re-pitched: joined to the first (close), open towards the third (far) */
	ns[1].shift                            = 2;
	vector<NoteEdit::Glide> g              = NoteEdit::glides (ns, sr);
	bool                    joined_to_prev = false;
	for (auto const& x : g) {
		CHECK (x.a < x.b);
		if (x.open == 0) {
			joined_to_prev = x.s0 == 0 && x.s1 == 2 && x.a < ns[0].oend && x.b > ns[1].ostart;
		}
		/* the far note is never touched */
		CHECK (x.b <= ns[2].ostart);
	}
	CHECK (joined_to_prev);
}

static double
zero_crossing_hz (vector<float> const& x, size_t a, size_t b, double sr)
{
	int n = 0;
	for (size_t i = a + 1; i < b; ++i) {
		n += (x[i - 1] < 0) != (x[i] < 0);
	}
	return n * sr / (2.0 * (b - a));
}

static void
test_render ()
{
	const ARDOUR::samplecnt_t sr  = 48000;
	const size_t              len = 2 * sr;
	vector<vector<float> >    in (1, vector<float> (len));
	for (size_t i = 0; i < len; ++i) {
		in[0][i] = 0.5f * sinf (2 * M_PI * 220.0 * i / sr); /* A3 = MIDI 57 */
	}
	NoteEdit::Analysis an;
	an.sr     = sr;
	an.hop    = 256;
	an.origin = 0;
	an.length = len;
	an.midi.assign (len / an.hop, 57.f);
	an.rms.assign (len / an.hop, 1.f);

	vector<NoteEdit::Note> ns;
	ns.push_back (note (sr / 2, 3 * sr / 2, 57));

	/* nothing edited: the audio comes back unchanged */
	vector<vector<float> > out;
	NoteEdit::render (in, 0, sr, ns, an, out);
	CHECK (out.size () == 1 && out[0].size () == len);
	double maxdiff = 0;
	for (size_t i = 0; i < len && out.size () == 1 && out[0].size () == len; ++i) {
		maxdiff = std::max (maxdiff, (double) fabsf (out[0][i] - in[0][i]));
	}
	CHECK (maxdiff < 1e-6);

	/* a fifth up: the middle of the note plays at 330 Hz, outside it the audio stays */
	ns[0].shift = 7;
	NoteEdit::render (in, 0, sr, ns, an, out);
	CHECK (out.size () == 1 && out[0].size () == len);
	if (out.size () == 1 && out[0].size () == len) {
		const double mid = zero_crossing_hz (out[0], 3 * sr / 4, 5 * sr / 4, sr);
		const double pre = zero_crossing_hz (out[0], 0, sr * 3 / 10, sr); /* before the note and its 150 ms tail */
		CHECK (fabs (mid - 220.0 * pow (2.0, 7 / 12.0)) < 4.0);
		CHECK (fabs (pre - 220.0) < 3.0); /* one zero crossing = 1.7 Hz here */
		if (fabs (mid - 329.6) >= 4.0 || fabs (pre - 220.0) >= 3.0) {
			fprintf (stderr, "  render: %.1f Hz in the note (want 329.6), %.1f Hz before it (want 220)\n", mid, pre);
		}
	}
}

static void
test_analysis_cache ()
{
	gchar* dir = g_dir_make_tmp ("jxmp-tests-XXXXXX", 0);
	CHECK (dir != 0);
	if (!dir) {
		return;
	}
	const std::string file = std::string (dir) + "/a.bin";

	NoteEdit::Analysis a;
	a.sr     = 44100;
	a.hop    = 256;
	a.origin = 12345;
	a.length = 99999;
	for (int i = 0; i < 300; ++i) {
		a.midi.push_back (i % 7 ? 60.f + i * 0.01f : 0.f);
		a.rms.push_back (i / 300.f);
	}
	NoteEdit::Note n = note (12345, 20000, 61.5f, 1.25f);
	n.ostart         = 12400;
	n.drift          = 0.5f;
	n.gain           = -3;
	n.formant        = 2;
	n.trans          = 0.05f;
	a.notes.push_back (n);
	a.notes.push_back (note (30000, 40000, 64));

	CHECK (NoteEdit::save_analysis (file, "key 1", a));
	NoteEdit::Analysis b;
	CHECK (NoteEdit::load_analysis (file, "key 1", b));
	CHECK (b.sr == a.sr && b.hop == a.hop && b.origin == a.origin && b.length == a.length);
	CHECK (b.midi == a.midi && b.rms == a.rms);
	CHECK (b.notes.size () == 2);
	if (b.notes.size () == 2) {
		NoteEdit::Note const& m = b.notes[0];
		CHECK (m.start == n.start && m.end == n.end && m.ostart == n.ostart && m.oend == n.oend);
		CHECK (m.pitch == n.pitch && m.shift == n.shift && m.drift == n.drift && m.gain == n.gain && m.formant == n.formant && m.trans == n.trans);
	}

	/* made from other audio: not used */
	NoteEdit::Analysis c;
	CHECK (!NoteEdit::load_analysis (file, "key 2", c));
	CHECK (c.midi.empty ());

	/* damaged (cut short): not used */
	gchar* data = 0;
	gsize  size = 0;
	CHECK (g_file_get_contents (file.c_str (), &data, &size, 0));
	CHECK (g_file_set_contents (file.c_str (), data, size / 2, 0));
	g_free (data);
	CHECK (!NoteEdit::load_analysis (file, "key 1", c));

	/* missing */
	CHECK (!NoteEdit::load_analysis (std::string (dir) + "/none.bin", "key 1", c));

	g_unlink (file.c_str ());
	g_rmdir (dir);
	g_free (dir);
}

/* ---- the sampler's slices: finding the hits ---- */

static const int WSR = 48000;

/** decaying notes that start at these times (seconds) */
static vector<float>
plucks (vector<double> const& at, double len)
{
	vector<float> x ((size_t) (len * WSR), 0.f);
	for (size_t k = 0; k < at.size (); ++k) {
		const double f  = 110 * std::pow (2.0, (k * 5 % 12) / 12.0);
		const size_t i0 = (size_t) llrint (at[k] * WSR);
		for (size_t i = i0; i < x.size (); ++i) {
			const double t = (i - i0) / (double) WSR;
			for (int h = 1; h < 6; ++h) {
				x[i] += 0.2 / h * std::exp (-t * 8) * std::min (1.0, t * 500) * std::sin (2 * M_PI * f * h * t);
			}
		}
	}
	return x;
}

static vector<double>
hits (vector<float> const& x)
{
	vector<uint32_t> at (256);
	vector<float>    strength (256);
	uint32_t         sound;
	const uint32_t   n = jx_find_hits (&x[0], &x[0], x.size (), WSR, &at[0], &strength[0], 256, &sound);
	vector<double>   r;
	for (uint32_t i = 0; i < n; ++i) {
		if (strength[i] >= jx_hit_threshold (75)) {
			r.push_back (at[i] / (double) WSR);
		}
	}
	return r;
}

static void
test_hits ()
{
	const vector<double> played = { 0.1, 0.63, 1.075, 1.64, 2.07, 2.62, 3.135, 3.56 };
	const vector<double> found  = hits (plucks (played, 4.2));
	CHECK (found.size () == played.size ());
	for (size_t i = 0; i < found.size () && i < played.size (); ++i) {
		CHECK (std::fabs (found[i] - played[i]) < 0.008);
	}
	CHECK (hits (vector<float> (WSR, 0.f)).empty ());
}

/* ---- Line Up Vocals ---- */

/** "Syllables": a buzz at `pitch` Hz through two resonances that differ from one to the next, 160 ms each */
static vector<float>
syllables (vector<double> const& at, double pitch, double secs)
{
	vector<float> x ((size_t) (secs * WSR), 0.f);
	for (size_t s = 0; s < at.size (); ++s) {
		const double f1 = 300 + 130 * ((s * 3) % 5), f2 = 1000 + 320 * ((s * 5) % 7);
		for (int i = 0; i < 0.16 * WSR; ++i) {
			const double t   = i / (double) WSR;
			const double env = std::min (1.0, t / 0.008) * std::min (1.0, (0.16 - t) / 0.04);
			double       v   = 0;
			for (int h = 1; h * pitch < 5000; ++h) {
				const double f = h * pitch;
				v += (std::exp (-std::pow ((f - f1) / 120, 2)) + 0.6 * std::exp (-std::pow ((f - f2) / 180, 2)) + 0.01) * std::sin (2 * M_PI * f * t);
			}
			x[(size_t) (at[s] * WSR) + i] += 0.2 * env * v;
		}
	}
	return x;
}

static void
test_align ()
{
	vector<double> lead, dbl;
	for (int i = 0; i < 16; ++i) {
		lead.push_back (0.5 + 0.3 * i);
		dbl.push_back (lead.back () + 0.05 * std::sin (i * 0.9) + 0.03);
	}
	const vector<float> g = syllables (lead, 200, 6);

	/* the same pitch, and a harmony */
	for (double pitch : { 200.0, 252.0 }) {
		const vector<float>            t = syllables (dbl, pitch, 6);
		const VocalAlign::Result       r = VocalAlign::align (g, t, WSR);
		CHECK (r.match > VocalAlign::least_match);
		for (size_t i = 0; i < lead.size (); ++i) {
			const double mid = VocalAlign::to_out (r.points, (dbl[i] + 0.08) * WSR) / WSR;
			CHECK (std::fabs (mid - lead[i] - 0.08) < 0.015);
			CHECK (std::fabs (VocalAlign::to_src (r.points, mid * WSR) / WSR - dbl[i] - 0.08) < 0.001);
		}
		for (size_t i = 1; i < r.points.size (); ++i) {
			CHECK (r.points[i].first > r.points[i - 1].first && r.points[i].second > r.points[i - 1].second);
		}
		vector<vector<float> > out;
		VocalAlign::warp (vector<vector<float> > (2, t), WSR, r.points, out);
		CHECK (out.size () == 2 && out[0].size () == t.size () && out[0] == out[1]);
	}

	/* nothing to move: the audio stays as it is */
	vector<vector<float> > same;
	VocalAlign::warp (vector<vector<float> > (1, g), WSR, vector<VocalAlign::Point> (), same);
	float d = 0;
	for (size_t i = 0; i < g.size (); ++i) {
		d = std::max (d, std::fabs (g[i] - same[0][i]));
	}
	CHECK (d < 1e-5f);

	/* silence, and nothing at all */
	CHECK (VocalAlign::align (g, vector<float> (g.size (), 0.f), WSR).points.empty ());
	CHECK (VocalAlign::align (vector<float> (), vector<float> (), WSR).points.empty ());
}

static void
test_quiet_notes ()
{
	/* the level that counts as low follows the recording */
	vector<float> x (48000 * 4, 0.f);
	for (size_t i = 48000; i < x.size (); ++i) {
		x[i] = 0.5f * sinf (i * 0.03f);
	}
	const float l = NoteEdit::low_level (x, 256, 2048);
	CHECK (l > 0.009f && l < 0.013f);

	vector<float> q (x);
	for (auto& v : q) {
		v *= 0.02f;
	}
	const float lq = NoteEdit::low_level (q, 256, 2048);
	CHECK (std::fabs (lq / l - 0.02f) < 0.001f);
	q[100000] = 1.f; /* a click */
	CHECK (NoteEdit::low_level (q, 256, 2048) < lq * 1.1f);
	CHECK (NoteEdit::low_level (vector<float> (), 256, 2048) > 0);
	CHECK (NoteEdit::low_level (vector<float> (5000, 0.f), 256, 2048) > 0);

	/* notes are added only where there is none */
	auto note = [] (int a, int b) { NoteEdit::Note n; n.start = n.ostart = a; n.end = n.oend = b; return n; };
	vector<NoteEdit::Note> have = { note (100, 200), note (300, 400) };
	have[1].shift  = 2;
	have[1].ostart = 450; /* moved */
	have[1].oend   = 550;
	NoteEdit::add_missing_notes (have, { note (0, 90), note (110, 190), note (200, 290), note (390, 420), note (500, 600), note (600, 700) });
	CHECK (have.size () == 5);
	CHECK (have[0].start == 0 && have[1].start == 100 && have[2].start == 200 && have[3].shift == 2 && have[4].start == 600);
}

/* the chord editor: the scale changes at 0, 1000 and 2000 */
static void
test_key_follower ()
{
	KeyFollower f;

	/* opened on a chord elsewhere: a playhead at rest does not take its key away */
	f.reset (500, 0, false);
	CHECK (!f.update (500, 0, false));

	/* playback starts, runs, and passes a scale change */
	CHECK (f.update (510, 0, true));
	CHECK (!f.update (900, 0, true));
	CHECK (f.update (1000, 1000, true));
	CHECK (!f.update (1100, 1000, true));

	/* a loop goes back */
	CHECK (f.update (100, 0, true));

	/* moved while stopped */
	f.reset (100, 0, false);
	CHECK (f.update (2500, 2000, false));
	CHECK (!f.update (2500, 2000, false));
	CHECK (f.update (2600, 2000, false));

	/* a scale change edited around a playhead at rest */
	CHECK (!f.update (2600, 2550, false));

	/* opened during playback */
	f.reset (100, 0, true);
	CHECK (!f.update (200, 0, true));
	CHECK (f.update (1200, 1000, true));
}

static uint16_t
scale_pcs (int root, std::vector<int> const& steps)
{
	uint16_t m = 0;
	for (int s : steps) {
		m |= 1 << ((root + s) % 12);
	}
	return m;
}

static void
test_key_signatures ()
{
	using namespace KeySignature;
	vector<int> const major    = { 0, 2, 4, 5, 7, 9, 11 };
	vector<int> const minor    = { 0, 2, 3, 5, 7, 8, 10 };
	vector<int> const harmonic = { 0, 2, 3, 5, 7, 8, 11 };
	vector<int> const dorian   = { 0, 2, 3, 5, 7, 9, 10 };

	CHECK (of_scale (scale_pcs (0, major)) == 0);
	CHECK (of_scale (scale_pcs (2, major)) == 2);
	CHECK (of_scale (scale_pcs (3, major)) == -3);
	CHECK (of_scale (scale_pcs (9, minor)) == 0);
	CHECK (of_scale (scale_pcs (0, harmonic)) == -3);
	CHECK (of_scale (scale_pcs (0, dorian)) == -2);
	CHECK (of_scale (scale_pcs (6, major), 5) == 6);
	CHECK (of_scale (scale_pcs (6, major), -5) == -6);

	int64_t const  bar = 7680;
	uint16_t const C = scale_pcs (0, major), D = scale_pcs (2, major), Eb = scale_pcs (3, major);
	typedef vector<int> V;

	/* none set */
	CHECK (of_bars ({}, 0, 0, bar, 4, 120).empty ());
	/* one for the whole song */
	CHECK (of_bars ({ { 0, D } }, bar * 3, bar * 3, bar, 3, 120) == V ({ 2, 2, 2 }));
	/* inside the region, and back */
	CHECK (of_bars ({ { -1, C }, { bar * 2, D }, { bar * 3, Eb } }, 0, 0, bar, 5, 120) == V ({ 0, 0, 2, -3, -3 }));
	/* a region later in the song */
	CHECK (of_bars ({ { -1, C }, { bar * 11, D } }, bar * 10, bar * 10, bar, 3, 120) == V ({ 0, 2, 2 }));
	/* in the middle of a bar: from the next one on; a hair after the bar line: on it */
	CHECK (of_bars ({ { -1, C }, { bar + bar / 2, D } }, 0, 0, bar, 4, 120) == V ({ 0, 0, 2, 2 }));
	CHECK (of_bars ({ { -1, C }, { bar + 3, D } }, 0, 0, bar, 3, 120) == V ({ 0, 2, 2 }));
	/* the region starts inside a bar, after the change */
	CHECK (of_bars ({ { -1, C }, { bar / 4, D } }, 0, bar / 2, bar, 2, 120) == V ({ 2, 2 }));
	/* two changes in a bar: the later one */
	CHECK (of_bars ({ { -1, C }, { bar / 4, D }, { bar / 2, Eb } }, 0, 0, bar, 2, 120) == V ({ 0, -3 }));
}

/* what Edit Notes finds in a recording: a bass below pYIN's range, drums, a melody */
static void
test_analysis ()
{
	const int sr = 44100;
	auto run = [&] (vector<float> const& x) {
		NoteEdit::Analysis a;
		a.sr     = sr;
		a.origin = 1000;
		a.length = x.size ();
		CHECK (NoteEdit::analyse_mono (x, a) == 0);
		for (size_t i = 0; i < a.notes.size (); ++i) {
			NoteEdit::Note const& n = a.notes[i];
			CHECK (n.start >= a.origin && n.end <= a.origin + a.length && n.end - n.start >= sr / 40);
			CHECK (i == 0 || n.start >= a.notes[i - 1].end);
			CHECK (!n.edited ());
		}
		return a;
	};
	auto tone = [&] (vector<float>& x, double from, double len, double midi) {
		const double hz = 440 * pow (2, (midi - 69) / 12);
		for (size_t i = 0; i < len * sr; ++i) {
			const double t = i / (double) sr, env = std::min (1.0, std::min (t / 0.01, (len - t) / 0.02));
			for (int h = 1; h <= 5; ++h) {
				x[from * sr + i] += 0.3 * env / h * sin (2 * M_PI * hz * h * t);
			}
		}
	};
	auto at = [&] (NoteEdit::Analysis const& a, double sec) {
		for (auto const& n : a.notes) {
			if (n.start - a.origin <= sec * sr && n.end - a.origin > sec * sr) {
				return n;
			}
		}
		return NoteEdit::Note ();
	};

	for (int low = 0; low < 2; ++low) {
		const double  m[4] = { 28, 33, 31, 40 }; /* E1 A1 G1 E2 */
		vector<float> x (sr * 4, 0.f);
		for (int i = 0; i < 4; ++i) {
			tone (x, i + 0.1, 0.8, m[i] + (low ? 0 : 29));
		}
		NoteEdit::Analysis a = run (x);
		for (int i = 0; i < 4; ++i) {
			const NoteEdit::Note n = at (a, i + 0.5);
			CHECK (!n.noise && std::fabs (n.pitch - m[i] - (low ? 0 : 29)) < 0.2);
		}
		CHECK (at (a, 1.0).end == 0); /* the pause */
	}

	/* eight hits of noise: one note each, from its attack */
	vector<float> d (sr * 4, 0.f);
	uint32_t      seed = 1;
	for (int k = 0; k < 8; ++k) {
		for (int i = 0; i < sr * 3 / 10; ++i) {
			seed = seed * 1664525u + 1013904223u;
			d[k * sr / 2 + sr / 10 + i] = 0.5 * exp (-i / (0.08 * sr)) * ((seed >> 8) / 8388608.0 - 1);
		}
	}
	NoteEdit::Analysis a = run (d);
	CHECK (a.notes.size () == 8);
	for (size_t k = 0; k < a.notes.size () && k < 8; ++k) {
		CHECK (a.notes[k].noise);
		CHECK (std::fabs ((a.notes[k].start - a.origin) / (double) sr - (k * 0.5 + 0.1)) < 0.025);
	}
	CHECK (run (vector<float> (sr, 0.f)).notes.empty ());

	/* the heights of a kick, a snare and a hi-hat */
	auto height = [&] (double hz, double noise, bool highs) {
		vector<float> x (sr / 10);
		float         last = 0;
		for (size_t i = 0; i < x.size (); ++i) {
			seed          = seed * 1664525u + 1013904223u;
			const float r = (seed >> 8) / 8388608.0 - 1;
			x[i]          = exp (-(double) i / (0.03 * sr)) * (sin (2 * M_PI * hz * i / sr) * (1 - noise) + noise * (highs ? r - last : r));
			last          = r;
		}
		return NoteEdit::hit_height (&x[0], x.size (), sr);
	};
	const float kick = height (60, 0.02, false), snare = height (200, 0.15, false), hat = height (0, 1, true);
	CHECK (kick >= 33 && kick < 42);
	CHECK (snare > 50 && snare < 64);
	CHECK (hat == 84);
	CHECK (NoteEdit::hit_height (&d[0], 0, sr) == 60);

	/* three tones of a bass without a pause between them, each is a tone of its own */
	vector<float> track (100, 0.f);
	for (int f = 5; f < 95; ++f) {
		track[f] = (f < 35 ? 26 : f < 65 ? 29 : 31) + 0.1f * (f % 3);
	}
	track[50] = 0;
	const vector<NoteEdit::Steady> st = NoteEdit::steady_pitches (track, 0, 100, 12);
	CHECK (st.size () == 3);
	if (st.size () == 3) {
		CHECK (st[0].start == 0 && st[0].end == 35 && st[1].end == 65 && st[2].end == 100);
		CHECK (std::fabs (st[0].pitch - 26.1f) < 0.11f && std::fabs (st[1].pitch - 29.1f) < 0.11f && std::fabs (st[2].pitch - 31.1f) < 0.11f);
	}
	CHECK (NoteEdit::steady_pitches (vector<float> (50, 0.f), 0, 50, 12).empty ());
	CHECK (NoteEdit::steady_pitches (track, 0, 10, 12).empty ());

	/* a hit between two sung notes does not change how one slides into the other */
	vector<NoteEdit::Note> ns = { note (0, 20000, 60, 2), note (26000, 46000, 62, 0) };
	const vector<NoteEdit::Glide> g = NoteEdit::glides (ns, 48000);
	NoteEdit::Note hit = note (21000, 25000, 50, 0);
	hit.noise = true;
	ns.insert (ns.begin () + 1, hit);
	const vector<NoteEdit::Glide> h = NoteEdit::glides (ns, 48000);
	CHECK (g.size () == h.size () && !g.empty () && g.back ().a == h.back ().a && g.back ().b == h.back ().b);
	ns[0].shift = 0;
	ns[1].shift = 3;
	CHECK (NoteEdit::glides (ns, 48000).empty ());
}

static void
test_search_words ()
{
	CHECK (search_words_match ("ACE EQ Ardour", ""));
	CHECK (search_words_match ("ACE EQ Ardour", "  "));
	CHECK (search_words_match ("ACE EQ Ardour", "ardour ace"));
	CHECK (!search_words_match ("ACE EQ Ardour", "ace comp"));
	CHECK (search_words_match ("JX-TUN Tuner", "jx-t"));
	CHECK (search_words_match (u8"\u017Dlu\u0165 K\u016F\u0148", u8"\u017ELU\u0164"));
}

int
main ()
{
	test_analysis ();
	test_chord_pitches ();
	test_key_chords ();
	test_identify ();
	test_fit ();
	test_glides ();
	test_render ();
	test_analysis_cache ();
	test_hits ();
	test_align ();
	test_key_follower ();
	test_key_signatures ();
	test_quiet_notes ();
	test_search_words ();
	printf ("%d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
