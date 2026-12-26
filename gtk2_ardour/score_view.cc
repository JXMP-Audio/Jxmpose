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

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "pbd/command.h"
#include "pbd/compose.h"
#include "pbd/string_convert.h"

#include "temporal/tempo.h"

#include "ardour/midi_model.h"
#include "ardour/midi_region.h"
#include "ardour/midi_track.h"
#include "ardour/scale.h"
#include "ardour/session.h"

#include "pbd/history_owner.h"

#include "ytkmm/adjustment.h"
#include "ytkmm/viewport.h"

#include "gtkmm2ext/keyboard.h"

#include "ardour_ui.h"
#include "gui_object.h"
#include "gui_thread.h"
#include "key_signature.h"
#include "note_player.h"
#include "score_view.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace KeySignature;
using namespace Temporal;

namespace {

/* SMuFL code points */
enum : uint32_t {
	Brace          = 0xE000,
	GClef          = 0xE050,
	FClef          = 0xE062,
	PercClef       = 0xE069,
	NoteheadX      = 0xE0A9,
	NoteheadCircleX = 0xE0B3,
	NoteheadTriangle = 0xE0BE,
	TimeSig0       = 0xE080,
	Tuplet0        = 0xE880,
	NoteheadWhole  = 0xE0A2,
	NoteheadHalf   = 0xE0A3,
	NoteheadBlack  = 0xE0A4,
	AugDot         = 0xE1E7,
	Flag8thUp      = 0xE240,
	Flag8thDown    = 0xE241,
	Flag16thUp     = 0xE242,
	Flag16thDown   = 0xE243,
	AccFlat        = 0xE260,
	AccNatural     = 0xE261,
	AccSharp       = 0xE262,
	ArticAccentAbove   = 0xE4A0,
	ArticAccentBelow   = 0xE4A1,
	ArticStaccatoAbove = 0xE4A2,
	ArticStaccatoBelow = 0xE4A3,
	DynamicPPP     = 0xE52A,
	DynamicPP      = 0xE52B,
	DynamicP       = 0xE520,
	DynamicMP      = 0xE52C,
	DynamicMF      = 0xE52D,
	DynamicF       = 0xE522,
	DynamicFF      = 0xE52F,
	DynamicFFF     = 0xE530,
	DynamicFP      = 0xE534,
	DynamicSFZ     = 0xE539,
	RestWhole      = 0xE4E3,
	RestHalf       = 0xE4E4,
	RestQuarter    = 0xE4E5,
	Rest8th        = 0xE4E6,
	Rest16th       = 0xE4E7,
};

/* MuseScore's default colours: score background, paper, voice 1 and 2 */
const double bg_rgb[3]    = { 0xBC / 255., 0xC1 / 255., 0xCC / 255. };
const double paper_rgb[3] = { 0xF9 / 255., 0xF9 / 255., 0xF9 / 255. };
const double voice_rgb[2][3] = {
	{ 0x00 / 255., 0x65 / 255., 0xBF / 255. },
	{ 0x00 / 255., 0x7F / 255., 0x00 / 255. },
};

void
set_voice_color (Cairo::RefPtr<Cairo::Context> const& cr, int voice, double alpha = 1.)
{
	cr->set_source_rgba (voice_rgb[voice][0], voice_rgb[voice][1], voice_rgb[voice][2], alpha);
}

/* the playhead and the notes at it: apart from the selection and the input cursor (blue) */
const double play_rgb[3] = { 0xD9 / 255., 0x3A / 255., 0x1E / 255. };

const int64_t whole   = 7680;
const int64_t half    = 3840;
const int64_t quarter = 1920;
const int64_t eighth  = 960;

std::string
utf8 (uint32_t c)
{
	std::string s;
	if (c < 0x80) {
		s += (char) c;
	} else if (c < 0x800) {
		s += (char) (0xC0 | (c >> 6));
		s += (char) (0x80 | (c & 0x3F));
	} else {
		s += (char) (0xE0 | (c >> 12));
		s += (char) (0x80 | ((c >> 6) & 0x3F));
		s += (char) (0x80 | (c & 0x3F));
	}
	return s;
}

/** spelling in a key: diatonic step (octave * 7 + letter) and alteration.
 * Notes of the key are spelled as in its scale, others as naturals, or
 * with sharps in sharp keys and flats in flat keys. */
void
spell (uint8_t pitch, int& diatonic, int& alter, int fifths = 0)
{
	int const pc = pitch % 12;
	int l = -1, a = 0;
	for (int k = 0; k < 7 && l < 0; ++k) {
		int const ka = key_alter (k, fifths);
		if (((natural_pc[k] + ka) % 12 + 12) % 12 == pc) {
			l = k;
			a = ka;
		}
	}
	for (int k = 0; k < 7 && l < 0; ++k) {
		if (natural_pc[k] == pc) {
			l = k;
		}
	}
	for (int k = 0; k < 7 && l < 0; ++k) {
		if (fifths >= 0 && natural_pc[k] + 1 == pc) {
			l = k;
			a = 1;
		} else if (fifths < 0 && natural_pc[k] - 1 == pc) {
			l = k;
			a = -1;
		}
	}
	int const octave = ((int) pitch - a) / 12 - 1;
	diatonic = octave * 7 + l;
	alter    = a;
}

/** chord templates: intervals above the root and the symbol suffix
 * ('b' and '#' are drawn as accidentals) */
struct ChordTemplate {
	std::vector<int> iv;
	char const*      name;
};

std::vector<ChordTemplate> const&
chord_templates ()
{
	static const std::vector<ChordTemplate> t = {
		{ { 0, 4, 7 }, "" },
		{ { 0, 3, 7 }, "m" },
		{ { 0, 3, 6 }, "dim" },
		{ { 0, 4, 8 }, "+" },
		{ { 0, 5, 7 }, "sus4" },
		{ { 0, 2, 7 }, "sus2" },
		{ { 0, 4, 7, 9 }, "6" },
		{ { 0, 3, 7, 9 }, "m6" },
		{ { 0, 4, 7, 10 }, "7" },
		{ { 0, 4, 7, 11 }, "maj7" },
		{ { 0, 3, 7, 10 }, "m7" },
		{ { 0, 3, 7, 11 }, "m(maj7)" },
		{ { 0, 3, 6, 10 }, "m7b5" },
		{ { 0, 3, 6, 9 }, "dim7" },
		{ { 0, 5, 7, 10 }, "7sus4" },
		{ { 0, 2, 4, 7 }, "add9" },
		{ { 0, 2, 3, 7 }, "m(add9)" },
		{ { 0, 2, 4, 7, 9 }, "6/9" },
		{ { 0, 2, 4, 7, 10 }, "9" },
		{ { 0, 2, 4, 7, 11 }, "maj9" },
		{ { 0, 2, 3, 7, 10 }, "m9" },
		{ { 0, 1, 4, 7, 10 }, "7b9" },
		{ { 0, 3, 4, 7, 10 }, "7#9" },
		{ { 0, 2, 3, 5, 7, 10 }, "m11" },
		{ { 0, 2, 4, 7, 9, 10 }, "13" },
	};
	return t;
}

/** chord root names: letter (0 = C .. 6 = B) and alteration for a pitch class in a key */
void
chord_root_name (int pc, int fifths, int& letter, int& alter)
{
	/* sharps in sharp keys (from D major on), flats in flat keys; in
	 * between the usual names: C# Eb F# Ab Bb */
	static const int sharp_l[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
	static const int sharp_a[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
	static const int flat_l[12]  = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
	static const int flat_a[12]  = { 0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0 };
	static const int mid_l[12]   = { 0, 0, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };
	static const int mid_a[12]   = { 0, 1, 0, -1, 0, 0, 1, 0, -1, 0, -1, 0 };
	pc = ((pc % 12) + 12) % 12;
	if (fifths >= 2) {
		letter = sharp_l[pc];
		alter  = sharp_a[pc];
	} else if (fifths <= -2) {
		letter = flat_l[pc];
		alter  = flat_a[pc];
	} else {
		letter = mid_l[pc];
		alter  = mid_a[pc];
	}
}

/** dynamic level (0 pp .. 5 ff) of a velocity */
int
dyn_level (double vel)
{
	static const double upper[5] = { 44, 59, 73, 88, 104 };
	int l = 0;
	while (l < 5 && vel >= upper[l]) {
		++l;
	}
	return l;
}

/** drum staff position (diatonic step, treble positions) and note head */
void
drum_position (uint8_t pitch, int& d, uint32_t& head)
{
	head = NoteheadBlack;
	switch (pitch) {
	case 35: case 36: d = 31; break;                         /* kick: F4 */
	case 37: d = 35; head = NoteheadX; break;                /* side stick */
	case 38: case 40: d = 35; break;                         /* snare: C5 */
	case 39: d = 35; head = NoteheadX; break;                /* clap */
	case 41: d = 32; break;                                  /* floor toms */
	case 43: d = 33; break;
	case 45: d = 34; break;                                  /* toms */
	case 47: case 48: d = 36; break;
	case 50: d = 37; break;
	case 42: d = 39; head = NoteheadX; break;                /* closed hi-hat: G5 */
	case 46: d = 39; head = NoteheadCircleX; break;          /* open hi-hat */
	case 44: d = 29; head = NoteheadX; break;                /* pedal hi-hat: D4 */
	case 49: case 52: case 55: case 57: d = 40; head = NoteheadX; break; /* crashes: A5 */
	case 51: case 53: case 59: d = 38; head = NoteheadX; break;          /* rides: F5 */
	case 56: d = 37; head = NoteheadTriangle; break;         /* cowbell */
	case 54: d = 37; head = NoteheadX; break;                /* tambourine */
	default: d = 37; break;
	}
}

bool
is_foot (uint8_t pitch)
{
	return pitch == 35 || pitch == 36 || pitch == 44;
}

/* diatonic step of the bottom staff line: E4 (treble), G2 (bass) */
int
bottom_line (int staff)
{
	return staff == 0 ? 4 * 7 + 2 : 2 * 7 + 4;
}

/** split a duration into notatable values (16th grid), aligned to the beat */
std::vector<std::pair<int64_t, int64_t>>
split_duration (int64_t start, int64_t len, int64_t bar_len, bool dots = true)
{
	struct V { int64_t len, align; };
	static const V values[] = {
		{ whole, whole }, { half * 3 / 2 * 1, half }, { half, half },
		{ quarter * 3 / 2, quarter }, { quarter, quarter },
		{ eighth * 3 / 2, eighth }, { eighth, eighth }, { ScoreView::grid, ScoreView::grid },
	};
	std::vector<std::pair<int64_t, int64_t>> r;
	while (len > 0) {
		bool found = false;
		for (auto const& v : values) {
			if (v.len == whole && bar_len < whole) {
				continue;
			}
			bool const dotted = v.len != v.align;
			if (dotted) {
				/* rests are written without dots; a dotted note must
				 * not run over the next boundary of twice its base
				 * value (beat or half bar), to keep the beats visible */
				int64_t const span = 2 * v.align;
				if (!dots || start + v.len > (start / span + 1) * span) {
					continue;
				}
			}
			if (v.len <= len && start % v.align == 0) {
				r.push_back (std::make_pair (start, v.len));
				start += v.len;
				len -= v.len;
				found = true;
				break;
			}
		}
		if (!found) {
			/* off the 16th grid: should not happen, swallow the rest */
			r.push_back (std::make_pair (start, len));
			break;
		}
	}
	return r;
}

/** undotted value and dot flag */
void
note_value (int64_t len, int64_t& base, bool& dotted)
{
	dotted = false;
	base   = len;
	for (int64_t b : { whole, half, quarter, eighth, ScoreView::grid }) {
		if (len == b) {
			return;
		}
		if (len == b * 3 / 2) {
			base   = b;
			dotted = true;
			return;
		}
	}
}

/* placed dynamics live in the session's GUI state; this command changes
 * them in the same undo step as the velocities they give the notes */
PBD::Signal<void(std::string)> marks_changed;

GUIObjectState*
gui_state ()
{
	return ARDOUR_UI::instance () ? ARDOUR_UI::instance ()->gui_object_state : 0;
}

void
store_marks (std::string const& key, std::string const& marks)
{
	if (GUIObjectState* gs = gui_state ()) {
		gs->set_property (key, X_("marks"), marks);
		marks_changed (key);
	}
}

class ScoreMarksCommand : public PBD::Command
{
public:
	ScoreMarksCommand (std::string const& name, std::string const& key, std::string const& before, std::string const& after)
		: PBD::Command (name)
		, _key (key)
		, _before (before)
		, _after (after)
	{}

	ScoreMarksCommand (XMLNode const& node)
	{
		node.get_property (X_("name"), _name);
		node.get_property (X_("key"), _key);
		node.get_property (X_("before"), _before);
		node.get_property (X_("after"), _after);
	}

	~ScoreMarksCommand () { drop_references (); }

	void operator() () { store_marks (_key, _after); }
	void undo () { store_marks (_key, _before); }

	XMLNode& get_state () const
	{
		XMLNode* node = new XMLNode (X_("ScoreMarksCommand"));
		node->set_property (X_("name"), _name);
		node->set_property (X_("key"), _key);
		node->set_property (X_("before"), _before);
		node->set_property (X_("after"), _after);
		return *node;
	}

private:
	std::string _key, _before, _after;
};

PBD::Command*
make_command (XMLNode const& node)
{
	return node.name () == X_("ScoreMarksCommand") ? new ScoreMarksCommand (node) : 0;
}

/* the session makes them again when it reads its saved undo history */
struct RegisterCommands {
	RegisterCommands () { Session::gui_command_factory = &make_command; }
} register_commands;

} // namespace

const int64_t ScoreView::grid;

ScoreView::ScoreView ()
	: _sp (9. * UIConfiguration::instance ().get_ui_scale ())
	, _percussion (false)
	, _bar_len (whole)
	, _beats (4)
	, _beat_value (4)
	, _first_bar (1)
	, _layout_width (0)
	, _page_x (0)
	, _page_w (0)
	, _page_h (0)
	, _margin (0)
	, _title_h (0)
	, _n_pages (0)
	, _page_view (true)
	, _history (0)
	, _channel (0)
	, _insert_len (0)
	, _origin (0)
	, _r_start (0)
	, _r_end (0)
	, _drag_x0 (0)
	, _drag_y0 (0)
	, _dragging (false)
	, _drag_dt (0)
	, _drag_dp (0)
	, _hover (false)
	, _hover_tick (0)
	, _hover_pitch (0)
	, _cursor (-1)
	, _cursor_staff (0)
	, _chord_tick (-1)
	, _chord_len (0)
	, _chord_top (0)
	, _last_pitch (-1)
	, _lasso (false)
	, _lasso_add (false)
	, _lasso_x0 (0)
	, _lasso_y0 (0)
	, _lasso_x1 (0)
	, _lasso_y1 (0)
	, _picture_valid (false)
	, _playhead (NO_PLAYHEAD)
	, _playing (false)
	, _followed_system (-1)
	, _fifths (0)
	, _drum_content (false)
	, _user_marks (false)
	, _mark_sel (false)
	, _mark_sel_pin (false)
	, _mark_sel_tick (0)
{
	marks_changed.connect (_marks_connection, invalidator (*this), [this] (std::string key) {
		if (_region && key == marks_key ()) {
			rebuild ();
		}
	}, gui_context ());
	add_events (Gdk::SCROLL_MASK | Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK | Gdk::KEY_PRESS_MASK);
	set_can_focus (true);
}

ScoreView::~ScoreView ()
{
}

void
ScoreView::set_region (std::shared_ptr<MidiRegion> r)
{
	_connections.drop_connections ();
	if (_region != r) {
		_selection.clear ();
		_anchor.reset ();
		_cursor     = -1;
		_chord_tick = -1;
		_last_pitch = -1;
		_mark_sel   = false;
	}
	_region = r;

	if (_region) {
		std::shared_ptr<MidiModel> m (_region->model ());
		if (m) {
			m->ContentsChanged.connect (_connections, invalidator (*this), std::bind (&ScoreView::model_changed, this), gui_context ());
		}
		_region->PropertyChanged.connect (_connections, invalidator (*this), std::bind (&ScoreView::model_changed, this), gui_context ());
	}
	rebuild ();
}

void
ScoreView::set_scales (KeySignature::Scales const& s)
{
	if (_scales != s) {
		_scales = s;
		rebuild ();
	}
}

void
ScoreView::set_drum_content (bool yn)
{
	if (_drum_content != yn) {
		_drum_content = yn;
		rebuild ();
	}
}

void
ScoreView::set_track (std::shared_ptr<MidiTrack> t)
{
	_track = t;
	rebuild ();
}

void
ScoreView::set_staff_space (double sp)
{
	_sp = std::max (4., std::min (30., sp));
	rebuild ();
	StatusChanged ();
}

void
ScoreView::set_percussion (bool yn)
{
	if (_percussion != yn) {
		_percussion = yn;
		rebuild ();
	}
}

void
ScoreView::model_changed ()
{
	rebuild ();
}

void
ScoreView::rebuild ()
{
	_bars.clear ();

	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());

	if (!model) {
		layout ();
		return;
	}

	TempoMap::SharedPtr tm (TempoMap::use ());
	timepos_t const pos = _region->position ();
	timepos_t const end = _region->end_position ();

	Temporal::MeterPoint const& meter (tm->meter_at (pos));
	_beats      = meter.divisions_per_bar ();
	_beat_value = meter.note_value ();
	int64_t const div_ticks = (Beats::PPQN * 4) / _beat_value;
	_bar_len    = _beats * div_ticks;

	BBT_Argument const bbt (tm->bbt_at (pos));
	_first_bar = bbt.bars;

	/* origin: start of the bar that contains the region start */
	int64_t const origin  = pos.beats ().to_ticks () - ((bbt.beats - 1) * div_ticks + bbt.ticks * 4 / _beat_value);
	int64_t const r_start = pos.beats ().to_ticks () - origin;
	int64_t const r_end   = end.beats ().to_ticks () - origin;
	_origin  = origin;
	_r_start = r_start;
	_r_end   = r_end;

	size_t const n_bars = std::max<int64_t> (1, (r_end + _bar_len - 1) / _bar_len);

	/* segments per bar and staff */
	std::vector<std::vector<Seg>> segs[2];
	segs[0].resize (n_bars);
	segs[1].resize (n_bars);

	{
		MidiModel::ReadLock lm (model->read_lock ());

		/* forget selected notes that are gone */
		std::set<NotePtr> still;
		bool              anchor_ok = false;
		for (auto const& n : model->notes ()) {
			if (_selection.count (n)) {
				still.insert (n);
			}
			anchor_ok |= n == _anchor;
		}
		_selection.swap (still);
		if (!anchor_ok) {
			_anchor.reset ();
		}

		int64_t const bt = beat_ticks ();
		auto staff_of = [&] (uint8_t pitch) {
			/* staff, or voice in drum notation (0: hands, 1: feet) */
			return _percussion ? (is_foot (pitch) ? 1 : 0) : (pitch >= 60 ? 0 : 1);
		};

		/* key signature: the major key (relative minor alike) that leaves
		 * the least note time outside its scale; the track's key when the
		 * notes fit it about as well */
		_fifths = 0;
		if (!_percussion && !_drum_content && _scales.empty ()) {
			double w[12] = { 0 };
			double total = 0;
			for (auto const& n : model->notes ()) {
				double const l = std::max<int64_t> (grid, n->length ().to_ticks ());
				w[n->note () % 12] += l;
				total += l;
			}
			auto outside = [&] (int f) {
				double out = 0;
				for (int pc = 0; pc < 12; ++pc) {
					out += in_major (pc, f) ? 0 : w[pc];
				}
				return out;
			};
			double best = 1e18;
			for (int f = -6; f <= 6; ++f) {
				double const out = outside (f) + total * 0.01 * std::abs (f);
				if (out < best) {
					best    = out;
					_fifths = f;
				}
			}
			MusicalKey const* key = _track ? _track->key_at (_region->position ()) : 0;
			for (int f = -7; key && f <= 7; ++f) {
				bool same = true;
				for (int pc = 0; pc < 12; ++pc) {
					same &= key->in_key (60 + pc) == in_major (pc, f);
				}
				if (same) {
					if (outside (f) <= outside (_fifths) + total * 0.05) {
						_fifths = f;
					}
					break;
				}
			}
		}

		/* key changes: a 4-bar window that clearly does not fit the
		 * current key (more than 15% of its note time outside) and fits
		 * another one at least twice as well starts a new key */
		_bar_fifths.assign (n_bars, _fifths);
		if (!_percussion && !_drum_content && !_scales.empty ()) {
			/* the scales that are set, instead of a guess */
			_bar_fifths = KeySignature::of_bars (_scales, origin, origin + r_start, _bar_len, n_bars, grid / 4);
			_fifths     = _bar_fifths.front ();
		} else if (!_percussion && !_drum_content && n_bars > 2) {
			std::vector<std::array<double, 12>> wb (n_bars);
			for (auto& a : wb) {
				a.fill (0);
			}
			for (auto const& n : model->notes ()) {
				int64_t const s = _region->source_beats_to_absolute_beats (n->time ()).to_ticks () - origin;
				if (s < r_start || s >= r_end) {
					continue;
				}
				size_t const b = std::min<size_t> (n_bars - 1, s / _bar_len);
				wb[b][n->note () % 12] += std::max<int64_t> (grid, n->length ().to_ticks ());
			}
			auto win_out = [&] (int f, size_t b0, double& tot) {
				double out = 0;
				tot        = 0;
				for (size_t b = b0; b < std::min (n_bars, b0 + 4); ++b) {
					for (int pc = 0; pc < 12; ++pc) {
						tot += wb[b][pc];
						out += in_major (pc, f) ? 0 : wb[b][pc];
					}
				}
				return out;
			};
			int cur = _fifths;
			for (size_t b = 0; b < n_bars; ++b) {
				double bar_tot = 0;
				for (int pc = 0; pc < 12; ++pc) {
					bar_tot += wb[b][pc];
				}
				double tot;
				double const oc = win_out (cur, b, tot);
				if (bar_tot > 0 && tot > 0 && oc > 0.15 * tot) {
					int    best   = cur;
					double best_o = 1e18;
					for (int f = -6; f <= 6; ++f) {
						double t2;
						double const o = win_out (f, b, t2) + tot * 0.01 * std::abs (f);
						if (o < best_o) {
							best_o = o;
							best   = f;
						}
					}
					double t3;
					if (best != cur && win_out (best, b, t3) * 2 < oc) {
						cur = best;
					}
				}
				_bar_fifths[b] = cur;
			}
			_fifths = _bar_fifths.front ();
		}

		/* tuplets: per beat, the grid that fits the note starts (and
		 * entered note ends) clearly better than the 16th grid */
		_beat_div[0].clear ();
		_beat_div[1].clear ();
		if (bt == quarter) {
			std::map<int64_t, std::vector<int64_t>> offs[2];
			for (auto const& n : model->notes ()) {
				int64_t const s = _region->source_beats_to_absolute_beats (n->time ()).to_ticks () - origin;
				int64_t const e = _region->source_beats_to_absolute_beats (n->end_time ()).to_ticks () - origin;
				if (e <= r_start || s >= r_end || s < 0) {
					continue;
				}
				int const st = staff_of (n->note ());
				offs[st][s / bt].push_back (s % bt);
				/* ends count when they are exactly on a tuplet grid
				 * (entered tuplets), not when played */
				int64_t const eo = e % bt;
				if (e - s >= grid / 2 && eo % grid && (eo % 320 == 0 || eo % 384 == 0)) {
					offs[st][e / bt].push_back (eo);
				}
			}
			for (int st = 0; st < 2; ++st) {
				std::set<int64_t> beats;
				for (auto const& o : offs[st]) {
					beats.insert (o.first);
				}
				for (int64_t beat : beats) {
					std::vector<int64_t> const& os (offs[st][beat]);
					auto maxdist = [&] (int dv) {
						int64_t const g = quarter / dv;
						int64_t m = 0;
						for (int64_t o : os) {
							int64_t const q = ((o + g / 2) / g) * g;
							m = std::max (m, std::abs (o - q));
						}
						return m;
					};
					int64_t const m4 = maxdist (4);
					int dv = 4;
					int64_t md = m4;
					for (int cand : { 3, 6, 5 }) {
						int64_t const m = maxdist (cand);
						if (m * 2 < m4 && m < md) {
							dv = cand;
							md = m;
						}
					}
					if (dv != 4) {
						_beat_div[st][beat] = dv;
					}
				}
			}
		}

		auto quantize = [&] (int staff, int64_t t) {
			int64_t const b   = t / bt;
			int64_t const g   = quarter / beat_div (staff, t);
			int64_t const off = t - b * bt;
			return b * bt + ((off + g / 2) / g) * g;
		};

		std::vector<std::pair<std::pair<int64_t, int64_t>, NotePtr>> qnotes; /* quantized start, end */

		std::vector<int64_t> next_on[2]; /* quantized note starts per staff */
		for (auto const& n : model->notes ()) {
			int64_t const s = _region->source_beats_to_absolute_beats (n->time ()).to_ticks () - origin;
			if (s >= r_start && s < r_end) {
				int const st = staff_of (n->note ());
				next_on[st].push_back (quantize (st, s));
			}
		}
		for (auto& v : next_on) {
			std::sort (v.begin (), v.end ());
			v.erase (std::unique (v.begin (), v.end ()), v.end ());
		}

		for (auto const& n : model->notes ()) {
			int64_t s = _region->source_beats_to_absolute_beats (n->time ()).to_ticks () - origin;
			int64_t e = _region->source_beats_to_absolute_beats (n->end_time ()).to_ticks () - origin;
			if (e <= r_start || s >= r_end) {
				continue;
			}
			s = std::max (s, r_start);
			e = std::min (e, r_end);
			qnotes.push_back (std::make_pair (std::make_pair (quantize (staff_of (n->note ()), s), quantize (staff_of (n->note ()), e)), n));
			bool const hit = (e - s) < grid / 2; /* drum hits, very short notes */

			int const staff = staff_of (n->note ());

			/* quantize to the 16th (or triplet) grid */
			s = quantize (staff, s);
			e = quantize (staff, e);
			if (e <= s) {
				e = s + quarter / beat_div (staff, s);
			}

			/* detached notes are written up to the next note on their
			 * staff when that is near (staccato instead of rests) */
			if (!_percussion && !_drum_content) {
				std::vector<int64_t> const& ns (next_on[staff]);
				auto const it = std::upper_bound (ns.begin (), ns.end (), s);
				int64_t const next = it == ns.end () ? -1 : *it;
				if (next > e && next - s <= quarter && (next / _bar_len) == (s / _bar_len)) {
					e = next;
				} else if ((next < 0 || (next / _bar_len) != (s / _bar_len)) && e - s < eighth && s % eighth == 0 && beat_div (staff, s) == 4) {
					/* the last one in the bar: an eighth */
					e = std::min (s + eighth, (s / _bar_len + 1) * _bar_len);
				}
			}

			/* split at bar lines, tied */
			while (s < e) {
				size_t const b = s / _bar_len;
				if (b >= n_bars) {
					break;
				}
				int64_t const bar_end = (b + 1) * _bar_len;
				Seg sg;
				sg.start   = s - b * _bar_len;
				sg.end     = std::min (e, bar_end) - b * _bar_len;
				sg.pitch   = n->note ();
				sg.tie_out = e > bar_end && b + 1 < n_bars;
				sg.note    = n;
				sg.hit     = hit;
				segs[staff][b].push_back (sg);
				s = bar_end;
			}
		}

		analyze_harmony_and_dynamics (qnotes, n_bars);

		load_marks ();
		if (_user_marks) {
			_dyns.clear ();
			_hairpins.clear ();
			for (auto const& d : _user_dyns) {
				DynMark m = { view_tick (d.tick), d.level };
				if (m.tick >= r_start && m.tick < r_end) {
					_dyns.push_back (m);
				}
			}
			for (auto const& p : _user_pins) {
				Hairpin h = { view_tick (p.start), view_tick (p.end), p.cresc };
				if (h.end > r_start && h.start < r_end) {
					_hairpins.push_back (h);
				}
			}
		}
	}

	/* two voices per staff: notes that overlap others (by more than a
	 * 16th) and are not part of their chord go to the second voice; the
	 * higher voice is the first one */
	auto split_voices = [&] (std::vector<Seg>& in, std::vector<Seg>& v2) {
		std::sort (in.begin (), in.end (), [] (Seg const& a, Seg const& b) {
			return a.start < b.start || (a.start == b.start && a.pitch > b.pitch);
		});
		std::vector<Seg> v[2];
		int64_t vend[2] = { 0, 0 }, cs[2] = { -1, -1 }, ce[2] = { -1, -1 };
		auto joins = [&] (Seg const& s, int k) {
			return s.start == cs[k] && std::abs (s.end - ce[k]) <= std::max (grid, (ce[k] - cs[k]) / 4);
		};
		int last[2] = { -1, -1 }; /* last (lowest) pitch per voice */
		for (auto const& s : in) {
			int k = -1;
			/* a free second voice keeps its line: a note below the first
			 * voice's chord that is nearer to the second voice's last note */
			if (!v[1].empty () && s.start >= vend[1] - grid && last[0] >= 0 && s.pitch < last[0]
			    && std::abs ((int) s.pitch - last[1]) < std::abs ((int) s.pitch - last[0])) {
				k     = 1;
				cs[1] = s.start;
				ce[1] = s.end;
				vend[1] = s.end;
			}
			for (int c = 0; c < 2 && k < 0; ++c) {
				if (joins (s, c)) {
					k = c;
				} else if (s.start >= vend[c] - grid) {
					k      = c;
					cs[c]  = s.start;
					ce[c]  = s.end;
					vend[c] = s.end;
				}
			}
			if (k < 0) {
				k = 0;
			}
			vend[k] = std::max (vend[k], s.end);
			last[k] = s.pitch;
			v[k].push_back (s);
		}
		if (!v[1].empty ()) {
			double m0 = 0, m1 = 0;
			for (auto const& s : v[0]) { m0 += s.pitch; }
			for (auto const& s : v[1]) { m1 += s.pitch; }
			if (m1 / v[1].size () > m0 / std::max<size_t> (1, v[0].size ())) {
				std::swap (v[0], v[1]);
			}
		}
		in.swap (v[0]);
		v2.swap (v[1]);
	};

	_bars.resize (n_bars);
	for (size_t b = 0; b < n_bars; ++b) {
		Bar& bar (_bars[b]);
		for (int st = 0; st < 2; ++st) {
			std::vector<Seg> v2;
			if (!_percussion) {
				split_voices (segs[st][b], v2);
			}
			build_bar_pieces (bar.staff[st], b, st, segs[st][b]);
			bar.voice2[st].clear ();
			if (!v2.empty ()) {
				build_bar_pieces (bar.voice2[st], b, st, v2);
			}
		}

		std::set<int64_t> on;
		for (int st = 0; st < 2; ++st) {
			for (auto const& p : bar.staff[st]) {
				on.insert (p.start);
			}
			for (auto const& p : bar.voice2[st]) {
				on.insert (p.start);
			}
		}
		bar.onsets.assign (on.begin (), on.end ());
		bar.onset_x.clear ();

		/* a key change takes room at the bar start */
		bar.key_x = key_change_room (b);

		/* spacing: grows with the square root of the duration */
		double x = bar.key_x;
		for (size_t k = 0; k < bar.onsets.size (); ++k) {
			int64_t const next = (k + 1 < bar.onsets.size ()) ? bar.onsets[k + 1] : _bar_len;
			int64_t const gap  = next - bar.onsets[k];
			bool accidental = false;
			for (int li = 0; li < 4 && !_percussion; ++li) {
				for (auto const& p : (li < 2 ? bar.staff[li] : bar.voice2[li - 2])) {
					if (p.start != bar.onsets[k]) {
						continue;
					}
					for (auto pi : p.pitches) {
						accidental |= !in_major (pi % 12, fifths_at (b));
					}
				}
			}
			x += accidental ? _sp * 1.2 : 0;
			bar.onset_x.push_back (x);
			x += _sp * (1.8 + 1.5 * std::sqrt ((double) gap / grid));
		}
		bar.width = _sp * 1.4 + x + _sp * 0.4;
	}

	layout ();
}

void
ScoreView::analyze_harmony_and_dynamics (std::vector<std::pair<std::pair<int64_t, int64_t>, NotePtr>> const& notes, size_t n_bars)
{
	_chords.clear ();
	_dyns.clear ();
	_hairpins.clear ();
	_accents.clear ();

	if (notes.empty ()) {
		return;
	}

	/* chord symbols: per beat, the template that explains the most note
	 * time (notes struck in the beat count more); a beat keeps the chord
	 * before it unless the new chord fits clearly better (passing notes) */
	if (!_percussion && !_drum_content) {
		int64_t const bt     = beat_ticks ();
		int64_t const n_beat = (int64_t) n_bars * _bar_len / bt;
		auto const&   tpl    = chord_templates ();

		struct Cand { int root, q, bass; double score; };
		auto score = [&] (double const* w, int bass_pc, int root, int q) {
			std::vector<int> const& iv (tpl[q].iv);
			bool in[12] = { false };
			for (int i : iv) {
				in[(root + i) % 12] = true;
			}
			double s = 0;
			for (int pc = 0; pc < 12; ++pc) {
				s += in[pc] ? w[pc] : -w[pc];
			}
			for (int i : iv) {
				if (w[(root + i) % 12] < 0.03) {
					/* missing tones: the fifth may go, the root when it is not the bass, extensions may not */
					s -= (i == 7) ? 0.02 : (i == 0 ? 0.05 : ((i == 3 || i == 4) ? 0.12 : 0.1));
				}
			}
			s += (bass_pc == root) ? 0.08 : 0;
			s -= 0.012 * iv.size ();
			return s;
		};

		ChordSym cur;
		cur.tick    = -1;
		cur.quality = -1;
		for (int64_t b = 0; b < n_beat; ++b) {
			int64_t const b0 = b * bt, b1 = b0 + bt;
			if (b1 <= _r_start || b0 >= _r_end) {
				continue;
			}
			double w[12] = { 0 };
			int    low = 128;
			for (auto const& qn : notes) {
				int64_t const s = qn.first.first, e = qn.first.second;
				int64_t const ov = std::min (e, b1) - std::max (s, b0);
				if (ov <= 0) {
					continue;
				}
				int const p = qn.second->note ();
				w[p % 12] += ov + ((s >= b0) ? bt / 2 : 0);
				if (ov >= bt / 4 || s >= b0) {
					low = std::min (low, p);
				}
			}
			double tot = 0;
			for (double v : w) {
				tot += v;
			}
			if (tot < bt * 0.75) {
				/* (nearly) nothing sounds: the previous chord goes on */
				continue;
			}
			for (double& v : w) {
				v /= tot;
			}
			int const bass_pc = low < 128 ? low % 12 : -1;

			Cand best = { 0, 0, -1, -1e9 };
			for (int r = 0; r < 12; ++r) {
				for (size_t q = 0; q < tpl.size (); ++q) {
					double const s = score (w, bass_pc, r, q);
					if (s > best.score) {
						best = { r, (int) q, -1, s };
					}
				}
			}
			if (best.score < 0.2) {
				continue;
			}
			best.bass = (bass_pc >= 0 && bass_pc != best.root) ? bass_pc : -1;
			if (cur.quality >= 0) {
				if (best.root == cur.root && best.q == cur.quality && best.bass == cur.bass) {
					continue;
				}
				double const keep = score (w, bass_pc, cur.root, cur.quality);
				if (keep >= best.score - 0.15 && (b % (_bar_len / bt)) != 0) {
					/* passing notes inside the bar */
					continue;
				}
				if (keep >= best.score - 0.04) {
					continue;
				}
			}
			cur.tick    = b0;
			cur.root    = best.root;
			cur.quality = best.q;
			cur.bass    = best.bass;
			_chords.push_back (cur);
		}
	}

	/* dynamics: onsets (both staves) with their mean velocity, smoothed
	 * over the neighbours; marks where the level changes for good,
	 * hairpins over steady rises and falls, accents on notes clearly
	 * louder than their surroundings */
	std::map<int64_t, std::vector<NotePtr>> by_onset;
	for (auto const& qn : notes) {
		by_onset[qn.first.first].push_back (qn.second);
	}
	/* accents: notes clearly louder than the notes of the same line (the
	 * nearest pitch on their staff) before and after them */
	{
		std::vector<std::vector<NotePtr>> groups[2];
		for (auto const& o : by_onset) {
			std::vector<NotePtr> g[2];
			for (auto const& nt : o.second) {
				int const st = _percussion ? (is_foot (nt->note ()) ? 1 : 0) : (nt->note () >= 60 ? 0 : 1);
				g[st].push_back (nt);
			}
			for (int st = 0; st < 2; ++st) {
				if (!g[st].empty ()) {
					groups[st].push_back (g[st]);
				}
			}
		}
		for (int st = 0; st < 2; ++st) {
			std::vector<std::vector<NotePtr>> const& gs (groups[st]);
			auto nearest = [&] (size_t gi, int pitch, double& vel) {
				int best = 128;
				for (auto const& nt : gs[gi]) {
					int const d = std::abs ((int) nt->note () - pitch);
					if (d < best && d <= 12) {
						best = d;
						vel  = nt->velocity ();
					}
				}
				return best < 128;
			};
			for (size_t i = 0; i < gs.size (); ++i) {
				for (auto const& nt : gs[i]) {
					double sum = 0, v = 0;
					int    cnt = 0;
					if (i > 0 && nearest (i - 1, nt->note (), v)) {
						sum += v;
						++cnt;
					}
					if (i + 1 < gs.size () && nearest (i + 1, nt->note (), v)) {
						sum += v;
						++cnt;
					}
					if (cnt && nt->velocity () >= sum / cnt + ((_percussion || _drum_content) ? 22 : 18) && nt->velocity () >= 70) {
						_accents.insert (nt);
					}
				}
			}
		}
	}

	if (_percussion || _drum_content) {
		return;
	}

	/* the level of an onset leaves its accents out */
	std::vector<int64_t> ticks;
	std::vector<double>  mean;
	for (auto const& o : by_onset) {
		double v = 0;
		int    c = 0;
		for (auto const& nt : o.second) {
			if (!_accents.count (nt)) {
				v += nt->velocity ();
				++c;
			}
		}
		if (c) {
			ticks.push_back (o.first);
			mean.push_back (v / c);
		}
	}
	size_t const n = ticks.size ();
	std::vector<double> sm (n);
	for (size_t i = 0; i < n; ++i) {
		double a[3] = { mean[i > 0 ? i - 1 : i], mean[i], mean[i + 1 < n ? i + 1 : i] };
		std::sort (a, a + 3);
		sm[i] = a[1];
	}

	/* hairpins: at least 4 onsets over a beat or more that keep rising (falling) by 18 or more */
	std::vector<bool> in_pin (n, false);
	for (size_t i = 0; i + 3 < n;) {
		size_t j = i;
		int    dir = 0;
		while (j + 1 < n) {
			double const d = sm[j + 1] - sm[j];
			int const    sd = d > 2 ? 1 : (d < -2 ? -1 : 0);
			if (dir == 0 && sd != 0) {
				dir = sd;
			}
			if ((dir > 0 && d < -2) || (dir < 0 && d > 2)) {
				break;
			}
			++j;
		}
		/* flat ends are not part of it */
		size_t a = i;
		while (a < j && std::abs (sm[a + 1] - sm[a]) <= 2) {
			++a;
		}
		size_t z = j;
		while (z > a && std::abs (sm[z] - sm[z - 1]) <= 2) {
			--z;
		}
		int steps = 0;
		for (size_t k = a; k < z; ++k) {
			steps += std::abs (sm[k + 1] - sm[k]) > 2;
		}
		if (dir != 0 && steps >= 3 && std::abs (sm[z] - sm[a]) >= 18 && ticks[z] - ticks[a] >= quarter) {
			i = a;
			j = z;
			Hairpin hp;
			hp.start = ticks[i];
			hp.end   = ticks[j];
			hp.cresc = dir > 0;
			_hairpins.push_back (hp);
			for (size_t k = i + 1; k < j; ++k) {
				in_pin[k] = true;
			}
			i = j;
		} else {
			++i;
		}
	}

	/* marks with hysteresis: a level change needs the smoothed velocity a
	 * few steps past the boundary */
	static const double upper[5] = { 44, 59, 73, 88, 104 };
	int cur = -1;
	for (size_t i = 0; i < n; ++i) {
		if (in_pin[i]) {
			continue;
		}
		int const l = dyn_level (sm[i]);
		if (cur >= 0) {
			double const lo = cur > 0 ? upper[cur - 1] - 5 : -1e9;
			double const hi = cur < 5 ? upper[cur] + 5 : 1e9;
			if (sm[i] >= lo && sm[i] < hi) {
				continue;
			}
		}
		if (cur >= 0 && i + 1 < n && !in_pin[i + 1] && dyn_level (sm[i + 1]) == cur) {
			/* only one onset: not a new level */
			continue;
		}
		if (l != cur) {
			DynMark m;
			m.tick  = ticks[i];
			m.level = PP + l;
			_dyns.push_back (m);
			cur = l;
		}
	}
}

void
ScoreView::draw_chord_symbol (Cairo::RefPtr<Cairo::Context> cr, ChordSym const& c, double x, double y, int fifths)
{
	double const fs = _sp * 1.7;
	auto text = [&] (std::string const& s, double size, double dy) {
		cr->select_font_face ("Barlow", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_BOLD);
		cr->set_font_size (size);
		cr->move_to (x, y + dy);
		cr->show_text (s);
		Cairo::TextExtents te;
		cr->get_text_extents (s, te);
		x += te.x_advance;
	};
	auto acc = [&] (int alter, double size) {
		if (!alter) {
			return;
		}
		uint32_t const g = alter > 0 ? AccSharp : AccFlat;
		double const   sc = size / (_sp * 4) * 1.0;
		draw_glyph (cr, g, x + _sp * 0.08, y - size * 0.36, sc);
		x += glyph_width (cr, g) * sc + _sp * 0.15;
	};
	auto note_name = [&] (int pc, double size) {
		int l, a;
		chord_root_name (pc, fifths, l, a);
		text (std::string (1, "CDEFGAB"[l]), size, 0);
		acc (a, size);
	};

	note_name (c.root, fs);
	/* the suffix is smaller and raised; b/# before a number are accidentals */
	std::string const suffix (chord_templates ()[c.quality].name);
	double const ss = fs * 0.72;
	std::string run;
	for (size_t i = 0; i < suffix.size (); ++i) {
		char const ch = suffix[i];
		if ((ch == 'b' || ch == '#') && i + 1 < suffix.size () && isdigit (suffix[i + 1])) {
			text (run, ss, -fs * 0.28);
			run.clear ();
			acc (ch == '#' ? 1 : -1, ss);
		} else {
			run += ch;
		}
	}
	text (run, ss, -fs * 0.28);
	if (c.bass >= 0) {
		text ("/", fs, 0);
		note_name (c.bass, fs);
	}
}

void
ScoreView::build_bar_pieces (std::vector<Piece>& out, size_t bar_index, int staff, std::vector<Seg> const& in)
{
	std::vector<Seg> segs (in);
	std::sort (segs.begin (), segs.end (), [] (Seg const& a, Seg const& b) {
		return a.start < b.start || (a.start == b.start && a.pitch < b.pitch);
	});

	out.clear ();

	auto add_rest = [&] (int64_t s, int64_t len) {
		if (s == 0 && len == _bar_len) {
			/* whole bar rest */
			Piece p;
			p.start = 0;
			p.len   = _bar_len;
			out.push_back (p);
			return;
		}
		for (auto const& v : split_piece (bar_index, staff, s, len, false)) {
			Piece p;
			p.start  = v.first.first;
			p.len    = v.first.second;
			p.tuplet = v.second;
			out.push_back (p);
		}
	};

	int64_t t = 0;
	size_t  i = 0;
	while (i < segs.size ()) {
		int64_t const st = segs[i].start;
		size_t j = i;
		int64_t en = _bar_len;
		while (j < segs.size () && segs[j].start == st) {
			en = std::min (en, segs[j].end);
			++j;
		}
		int64_t const next = (j < segs.size ()) ? segs[j].start : _bar_len;
		en = std::min (en, next);

		/* readability: a hit (shorter than a 32nd) followed by a rest in
		 * the same beat takes the rest's time (16th + rest -> 8th or
		 * quarter), like drum hits are usually written. Notes with a
		 * real length are shown as they are. */
		{
			int64_t const beat     = (_beat_value == 8 && _beats % 3 == 0) ? eighth * 3 : quarter;
			int64_t const beat_end = (st / beat + 1) * beat;
			bool tied = false;
			bool hits = true;
			for (size_t k = i; k < j; ++k) {
				tied |= segs[k].tie_out;
				hits &= segs[k].hit;
			}
			if (!tied && hits && en < next && en < beat_end) {
				en = std::min (next, beat_end);
			}
		}

		if (st < t) {
			/* overlaps the previous chord (single voice): skip */
			i = j;
			continue;
		}
		if (st > t) {
			add_rest (t, st - t);
		}

		std::vector<uint8_t> pitches;
		std::vector<bool>    ties;
		std::vector<NotePtr> notes;
		for (size_t k = i; k < j; ++k) {
			if (std::find (pitches.begin (), pitches.end (), segs[k].pitch) != pitches.end ()) {
				continue;
			}
			pitches.push_back (segs[k].pitch);
			ties.push_back (segs[k].tie_out && en == _bar_len);
			notes.push_back (segs[k].note);
		}

		auto const parts = split_piece (bar_index, staff, st, en - st, true);
		for (size_t k = 0; k < parts.size (); ++k) {
			Piece p;
			p.start   = parts[k].first.first;
			p.len     = parts[k].first.second;
			p.tuplet  = parts[k].second;
			p.pitches = pitches;
			p.notes   = notes;
			p.tie_out = (k + 1 < parts.size ()) ? std::vector<bool> (pitches.size (), true) : ties;
			out.push_back (p);
		}
		t = en;
		i = j;
	}
	if (t < _bar_len) {
		add_rest (t, _bar_len - t);
	}
}

int64_t
ScoreView::beat_ticks () const
{
	return (_beat_value == 8 && _beats % 3 == 0) ? eighth * 3 : (Beats::PPQN * 4) / _beat_value;
}

int
ScoreView::beat_div (int staff, int64_t abs_tick) const
{
	if (beat_ticks () != quarter) {
		return 4;
	}
	auto i = _beat_div[staff].find (abs_tick / quarter);
	return i == _beat_div[staff].end () ? 4 : i->second;
}

std::vector<std::pair<std::pair<int64_t, int64_t>, int>>
ScoreView::split_piece (size_t bar_index, int staff, int64_t start, int64_t len, bool dots) const
{
	std::vector<std::pair<std::pair<int64_t, int64_t>, int>> r;
	int64_t const bar0 = bar_index * _bar_len;

	while (len > 0) {
		int64_t const abs = bar0 + start;
		int const     dv  = beat_div (staff, abs);
		if (dv != 4) {
			/* inside a tuplet beat: multiples of the tuplet unit */
			int64_t const u        = quarter / dv;
			int64_t const beat_end = (abs / quarter + 1) * quarter - bar0;
			int64_t const chunk    = std::min (len, beat_end - start);
			int64_t const off      = start % quarter;
			int64_t v;
			if (off == 0 && chunk >= quarter) {
				v = quarter;
				r.push_back (std::make_pair (std::make_pair (start, v), 0));
			} else {
				int64_t const units = chunk / u;
				int64_t n = 1;
				/* rests are written without dots */
				for (int64_t c : (dv == 3 ? std::vector<int64_t> { 2, 1 } : (dots ? std::vector<int64_t> { 4, 3, 2, 1 } : std::vector<int64_t> { 2, 1 }))) {
					if (c <= units) {
						n = c;
						break;
					}
				}
				v = units ? n * u : chunk;
				r.push_back (std::make_pair (std::make_pair (start, v), dv));
			}
			start += v;
			len   -= v;
			continue;
		}

		/* plain values, up to the next tuplet beat */
		int64_t limit = len;
		for (int64_t t = (abs / quarter + 1) * quarter; t < bar0 + start + len; t += quarter) {
			if (beat_div (staff, t) != 4) {
				limit = t - abs;
				break;
			}
		}
		for (auto const& v : split_duration (start, limit, _bar_len, dots)) {
			r.push_back (std::make_pair (v, 0));
		}
		start += limit;
		len   -= limit;
	}
	return r;
}

void
ScoreView::piece_value (Piece const& p, int64_t& base, bool& dotted)
{
	if (p.tuplet) {
		/* written value: units of an eighth (triplets) or a 16th */
		int64_t const u    = quarter / p.tuplet;
		int64_t const unit = p.tuplet == 3 ? eighth : grid;
		note_value (std::max<int64_t> (1, p.len / u) * unit, base, dotted);
		return;
	}
	note_value (p.len, base, dotted);
}

int
ScoreView::fifths_at (size_t bar) const
{
	return bar < _bar_fifths.size () ? _bar_fifths[bar] : _fifths;
}

double
ScoreView::key_width (int fifths) const
{
	return std::abs (fifths) * _sp;
}

double
ScoreView::key_change_width (int from, int to) const
{
	int const cancel = ((from > 0) != (to > 0) || to == 0) ? std::abs (from) : std::max (0, std::abs (from) - std::abs (to));
	return (cancel + std::abs (to)) * _sp + _sp * 1.2;
}

double
ScoreView::key_change_room (size_t bar) const
{
	return (bar > 0 && fifths_at (bar) != fifths_at (bar - 1)) ? key_change_width (fifths_at (bar - 1), fifths_at (bar)) : 0;
}

double
ScoreView::system_height () const
{
	if (_percussion) {
		return _sp * (6 + 4 + 6);
	}
	/* treble + gap + bass, with room for ledger lines */
	return _sp * (6 + 4 + 7 + 4 + 6);
}

double
ScoreView::staff_y (System const& s, int staff) const
{
	if (_percussion) {
		return s.y + _sp * 6;
	}
	return s.y + _sp * 6 + (staff == 0 ? 0 : _sp * 11);
}

double
ScoreView::page_gap () const
{
	return 16. * UIConfiguration::instance ().get_ui_scale ();
}

double
ScoreView::page_top (size_t page) const
{
	return page_gap () + page * (_page_h + page_gap ());
}

std::string
ScoreView::instrument_name () const
{
	return _track ? _track->name () : std::string ();
}

void
ScoreView::layout ()
{
	_systems.clear ();

	Gtk::Allocation const a (get_allocation ());
	double const gap = page_gap ();
	_layout_width    = a.get_width ();

	/* page view, like MuseScore: A4 pages on the score background */
	/* A4 is about 120 staff spaces wide (1.75 mm staves): the page grows
	 * with the zoom, up to the window width */
	_page_w  = std::max (300., std::min ((double) a.get_width () - 2 * gap, _sp * 120));
	/* continuous view: one sheet, as long as the systems need */
	_page_h  = _page_view ? _page_w * 297. / 210. : 1e12;
	_page_x  = std::max (gap, (a.get_width () - _page_w) / 2);
	_margin  = std::max (_sp * 2, _page_w * 0.06);
	_title_h = _region ? _sp * 7 : 0;

	double const name_indent = instrument_name ().empty () ? 0 : _sp * 6;
	double const left_edge   = _page_x + _margin;
	double const right_edge  = _page_x + _page_w - _margin;
	double const top_margin  = _margin * 0.6;

	/* a system starts with its key signature: no room for a key change in its first bar */
	auto set_key_room = [this] (Bar& bar, double room) {
		double const d = room - bar.key_x;
		if (d) {
			for (auto& ox : bar.onset_x) {
				ox += d;
			}
			bar.width += d;
			bar.key_x = room;
		}
	};

	size_t page = 0;
	double y    = page_top (0) + top_margin + _title_h;
	size_t b    = 0;
	while (b < _bars.size ()) {
		bool const first = _systems.empty ();
		double const content_top = page_top (page) + top_margin + (page == 0 ? _title_h : 0);
		/* the next page when the system does not fit (one at least on each) */
		if (y > content_top + 1 && y + system_height () > page_top (page) + _page_h - top_margin) {
			++page;
			y = page_top (page) + top_margin;
		}

		System s;
		s.first_bar = b;
		s.page      = page;
		s.y         = y;
		s.left      = left_edge + (first ? name_indent : 0);
		s.x0        = s.left + _sp * 4.5 + key_width (fifths_at (b)) + (first ? _sp * 3 : 0);

		double w = 0;
		size_t n = 0;
		while (b + n < _bars.size ()) {
			set_key_room (_bars[b + n], n ? key_change_room (b + n) : 0);
			if (n && s.x0 + w + _bars[b + n].width > right_edge) {
				break;
			}
			w += _bars[b + n].width;
			++n;
		}
		/* the key changes at the line break: the new signature is announced at the end of this system.
		 * Without room for it, the last bar goes to the next system */
		s.courtesy = b + n < _bars.size () ? key_change_room (b + n) : 0;
		while (n > 1 && s.courtesy > 0 && s.x0 + w + s.courtesy > right_edge) {
			--n;
			w -= _bars[b + n].width;
			s.courtesy = key_change_room (b + n);
		}
		s.n_bars = n;
		bool const last = (b + n >= _bars.size ());
		double const room = right_edge - s.x0 - s.courtesy;
		s.stretch = (!last && w > 0) ? std::max (1., room / w) : std::min (1.5, std::max (1., room / std::max (1., w)));

		double bx = s.x0;
		for (size_t k = 0; k < n; ++k) {
			_bars[b + k].x      = bx;
			_bars[b + k].system = _systems.size ();
			bx += _bars[b + k].width * s.stretch;
		}
		_systems.push_back (s);

		b += n;
		y += system_height ();
	}
	_n_pages = page + 1;
	if (!_page_view) {
		_page_h = std::max (y + top_margin - page_top (0), _sp * 20);
	}

	set_size_request (-1, (int) page_top (_n_pages));
	queue_draw ();
}

void
ScoreView::on_size_allocate (Gtk::Allocation& a)
{
	Gtk::DrawingArea::on_size_allocate (a);
	if (a.get_width () != _layout_width) {
		layout ();
	}
}

bool
ScoreView::on_scroll_event (GdkEventScroll* ev)
{
	if (!(ev->state & Gtkmm2ext::Keyboard::PrimaryModifier)) {
		return false;
	}
	if (ev->direction == GDK_SCROLL_UP) {
		set_staff_space (_sp * 1.1);
		return true;
	} else if (ev->direction == GDK_SCROLL_DOWN) {
		set_staff_space (_sp / 1.1);
		return true;
	}
	return false;
}

bool
ScoreView::on_expose_event (GdkEventExpose* ev)
{
	Cairo::RefPtr<Cairo::Context> cr = get_window ()->create_cairo_context ();
	cr->rectangle (ev->area.x, ev->area.y, ev->area.width, ev->area.height);
	cr->clip ();

	Gdk::Rectangle const area (ev->area.x, ev->area.y, ev->area.width, ev->area.height);
	Gdk::Rectangle const& p (_picture_area);
	bool const inside = area.get_x () >= p.get_x () && area.get_y () >= p.get_y ()
	                    && area.get_x () + area.get_width () <= p.get_x () + p.get_width ()
	                    && area.get_y () + area.get_height () <= p.get_y () + p.get_height ();
	if (!_picture || !_picture_valid || !inside) {
		_picture_area = visible_area ();
		_picture_area.join (area);
		_picture = Cairo::Surface::create (cr->get_target (), Cairo::CONTENT_COLOR, _picture_area.get_width (), _picture_area.get_height ());
		Cairo::RefPtr<Cairo::Context> pc = Cairo::Context::create (_picture);
		pc->translate (-_picture_area.get_x (), -_picture_area.get_y ());
		_picture_valid = true;
		draw (pc);
	}
	cr->set_source (_picture, _picture_area.get_x (), _picture_area.get_y ());
	cr->paint ();
	draw_playhead (cr);
	return true;
}

void
ScoreView::queue_draw ()
{
	_picture_valid = false;
	Gtk::DrawingArea::queue_draw ();
}

Gdk::Rectangle
ScoreView::visible_area () const
{
	Gtk::Allocation const a (get_allocation ());
	Gtk::Viewport const*  vp = dynamic_cast<Gtk::Viewport const*> (get_parent ());
	if (!vp) {
		return Gdk::Rectangle (0, 0, a.get_width (), a.get_height ());
	}
	int const y0 = std::max (0, (int) vp->get_vadjustment ()->get_value ());
	int const y1 = std::min (a.get_height (), y0 + vp->get_height ());
	return Gdk::Rectangle (0, y0, a.get_width (), std::max (1, y1 - y0));
}

void
ScoreView::set_playhead (int64_t tick, bool rolling, bool follow)
{
	if (tick != _playhead || rolling != _playing) {
		queue_playhead ();
		_playhead = tick;
		_playing  = rolling;
		queue_playhead ();
	}

	double x;
	size_t system;
	if (!rolling || !playhead_place (x, system)) {
		_followed_system = -1;
	} else if (follow && !_drag_note && !_lasso && _followed_system != (int64_t) system) {
		/* once for each system: in between the user can scroll away */
		_followed_system = system;
		ensure_visible (_playhead - _origin);
	}
}

/** @return false if the playhead is outside the region */
bool
ScoreView::playhead_place (double& x, size_t& system) const
{
	if (_playhead == NO_PLAYHEAD || _bars.empty () || _systems.empty ()) {
		return false;
	}
	int64_t const t = _playhead - _origin;
	double        y;
	if (t < _r_start || t >= _r_end || !position_of (t, 71, x, y)) {
		return false;
	}
	x += _sp * 0.6; /* the middle of a note head */
	system = _bars[t / _bar_len].system;
	return true;
}

/** redraw the system with the playhead, with room for notes far outside the staves */
void
ScoreView::queue_playhead ()
{
	double x;
	size_t system;
	if (playhead_place (x, system)) {
		int const y0 = std::max (0, (int) (_systems[system].y - _sp * 10));
		queue_draw_area (0, y0, get_width (), (int) (system_height () + _sp * 20));
	}
}

void
ScoreView::draw_playhead (Cairo::RefPtr<Cairo::Context> cr)
{
	double x;
	size_t system;
	if (!playhead_place (x, system)) {
		return;
	}
	cr->set_source_rgb (play_rgb[0], play_rgb[1], play_rgb[2]);
	if (_playing) {
		int64_t const t = _playhead - _origin;
		for (auto const& h : _hits) {
			if (t >= h.start && t < h.end) {
				draw_glyph (cr, h.glyph, h.x, h.y);
			}
		}
	}
	System const& sys (_systems[system]);
	double const  y0 = staff_y (sys, 0) - 2 * _sp;
	double const  y1 = staff_y (sys, _percussion ? 0 : 1) + 6 * _sp;
	double const  w  = std::max (1.5, _sp * 0.16);
	cr->rectangle (x - w / 2, y0, w, y1 - y0);
	cr->fill ();
}

void
ScoreView::draw_glyph (Cairo::RefPtr<Cairo::Context> cr, uint32_t c, double x, double y, double scale)
{
	cr->select_font_face ("Leland", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
	cr->set_font_size (4 * _sp * scale);
	cr->move_to (x, y);
	cr->show_text (utf8 (c));
}

double
ScoreView::glyph_width (Cairo::RefPtr<Cairo::Context> cr, uint32_t c)
{
	cr->select_font_face ("Leland", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
	cr->set_font_size (4 * _sp);
	Cairo::TextExtents te;
	cr->get_text_extents (utf8 (c), te);
	return te.x_advance;
}

void
ScoreView::draw (Cairo::RefPtr<Cairo::Context> cr)
{
	Gtk::Allocation const a (get_allocation ());

	_hits.clear ();
	_mark_hits.clear ();

	/* score background and the pages (MuseScore's page view) */
	cr->set_source_rgb (bg_rgb[0], bg_rgb[1], bg_rgb[2]);
	cr->paint ();
	for (size_t pg = 0; pg < std::max<size_t> (1, _n_pages); ++pg) {
		double const py = page_top (pg);
		for (int k = 3; k >= 1; --k) {
			cr->rectangle (_page_x + k * 0.7, py + k * 0.9, _page_w, _page_h);
			cr->set_source_rgba (0, 0, 0, 0.07);
			cr->fill ();
		}
		cr->rectangle (_page_x, py, _page_w, _page_h);
		cr->set_source_rgb (paper_rgb[0], paper_rgb[1], paper_rgb[2]);
		cr->fill ();
	}

	cr->set_source_rgb (0.1, 0.1, 0.1);

	/* title: the region name, centred on the first page */
	if (_region && _title_h > 0) {
		cr->select_font_face ("Serif", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
		cr->set_font_size (_sp * 2.4);
		Cairo::TextExtents te;
		std::string const title = _region->name ();
		cr->get_text_extents (title, te);
		double const fit = std::min (1., (_page_w - 2 * _margin) / std::max (1., te.width));
		cr->set_font_size (_sp * 2.4 * fit);
		cr->get_text_extents (title, te);
		cr->move_to (_page_x + (_page_w - te.width) / 2 - te.x_bearing, page_top (0) + _margin * 0.6 + _sp * 3.5);
		cr->show_text (title);
	}

	if (_bars.empty ()) {
		cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
		cr->set_font_size (14);
		cr->move_to (20, 30);
		cr->show_text (_("No MIDI region"));
		return;
	}

	double const sp     = _sp;
	double const line_w = std::max (1., sp * 0.13);
	double const stem_w = std::max (1., sp * 0.12);
	double const headw  = glyph_width (cr, NoteheadBlack);
	int cur_fifths = _fifths; /* key of the bar being drawn */

	/* staff position: pitch spelling, or the drum map */
	auto pos = [&] (uint8_t pitch, int& d, int& alt) {
		if (_percussion) {
			uint32_t head;
			drum_position (pitch, d, head);
			alt = 0;
		} else {
			spell (pitch, d, alt, cur_fifths);
		}
	};

	/* key signature (with naturals cancelling the previous one) at x on both staves */
	auto draw_key = [&] (double x, double top0, double top1, int from, int to) {
		static const int sharp_d[7] = { 38, 35, 39, 36, 33, 37, 34 };
		static const int flat_d[7]  = { 34, 37, 33, 36, 32, 35, 31 };
		int const cancel = ((from > 0) != (to > 0) || to == 0) ? std::abs (from) : std::max (0, std::abs (from) - std::abs (to));
		int const keep   = std::abs (from) - cancel; /* the cancelled ones are the last of the old key */
		for (int st = 0; st < 2; ++st) {
			double const bottom = (st == 0 ? top0 : top1) + 4 * sp;
			int const    ref    = bottom_line (st);
			double       xx     = x;
			for (int i = keep; i < keep + cancel; ++i) {
				int const d = (from > 0 ? sharp_d[i] : flat_d[i]) - (st == 0 ? 0 : 14);
				draw_glyph (cr, AccNatural, xx, bottom - (d - ref) * sp / 2.);
				xx += sp;
			}
			for (int i = 0; i < std::abs (to); ++i) {
				int const d = (to > 0 ? sharp_d[i] : flat_d[i]) - (st == 0 ? 0 : 14);
				draw_glyph (cr, to > 0 ? AccSharp : AccFlat, xx, bottom - (d - ref) * sp / 2.);
				xx += sp;
			}
		}
	};

	struct Pending { double x, y; size_t system; bool below; };
	std::map<uint8_t, Pending> pending_tie[2]; /* per staff */

	auto draw_tie = [&] (double x1, double x2, double y, bool below) {
		double const h  = (below ? 1 : -1) * std::min (sp * 1.2, std::max (sp * 0.5, (x2 - x1) * 0.12));
		double const yy = y + (below ? 0.6 : -0.6) * sp;
		double const dx = (x2 - x1) / 3;
		cr->move_to (x1, yy);
		cr->curve_to (x1 + dx, yy + h, x2 - dx, yy + h, x2, yy);
		cr->curve_to (x2 - dx, yy + h * 0.55, x1 + dx, yy + h * 0.55, x1, yy);
		cr->fill ();
	};

	for (size_t si = 0; si < _systems.size (); ++si) {
		System const& sys (_systems[si]);
		double const  margin = sys.left; /* where the staff lines start */

		double x_end = sys.x0;
		for (size_t b = 0; b < sys.n_bars; ++b) {
			x_end += _bars[sys.first_bar + b].width * sys.stretch;
		}

		double const top0 = staff_y (sys, 0);
		double const top1 = staff_y (sys, 1);

		/* the key change of the next system, announced after a double bar line */
		if (sys.courtesy > 0 && !_percussion) {
			size_t const next = sys.first_bar + sys.n_bars;
			cr->set_line_width (line_w * 1.2);
			cr->move_to (x_end - sp * 0.4, top0);
			cr->line_to (x_end - sp * 0.4, top1 + 4 * sp);
			cr->stroke ();
			draw_key (x_end + sp * 0.6, top0, top1, fifths_at (next - 1), fifths_at (next));
		}

		/* staff lines */
		cr->set_line_width (line_w);
		for (int st = 0; st < (_percussion ? 1 : 2); ++st) {
			double const top = st == 0 ? top0 : top1;
			for (int l = 0; l < 5; ++l) {
				cr->move_to (margin, top + l * sp);
				cr->line_to (x_end + sys.courtesy, top + l * sp);
			}
		}
		cr->stroke ();

		/* system bar line and brace */
		cr->set_line_width (line_w * 1.5);
		cr->move_to (margin, top0);
		cr->line_to (margin, top1 + 4 * sp);
		cr->stroke ();
		if (!_percussion) {
			double const span = top1 + 4 * sp - top0;
			cr->save ();
			cr->translate (margin - sp * 1.6, top1 + 4 * sp);
			cr->scale (2., span / (4 * sp));
			draw_glyph (cr, Brace, 0, 0);
			cr->restore ();
		}

		/* clefs */
		if (_percussion) {
			draw_glyph (cr, PercClef, margin + sp * 1.2, top0 + 2 * sp);
		} else {
			draw_glyph (cr, GClef, margin + sp * 0.7, top0 + 3 * sp);
			draw_glyph (cr, FClef, margin + sp * 0.7, top1 + 1 * sp);
		}

		/* key signature of the system's first bar */
		int const sys_key = fifths_at (sys.first_bar);
		if (!_percussion && sys_key) {
			draw_key (margin + sp * 3.8, top0, top1, 0, sys_key);
		}

		/* time signature on the first system */
		if (si == 0) {
			for (int st = 0; st < (_percussion ? 1 : 2); ++st) {
				double const top = st == 0 ? top0 : top1;
				std::string const n = string_compose ("%1", _beats);
				std::string const d = string_compose ("%1", _beat_value);
				double x = margin + sp * 4.6 + key_width (sys_key);
				for (char c : n) {
					draw_glyph (cr, TimeSig0 + (c - '0'), x, top + sp);
					x += glyph_width (cr, TimeSig0 + (c - '0'));
				}
				x = margin + sp * 4.6 + key_width (sys_key);
				for (char c : d) {
					draw_glyph (cr, TimeSig0 + (c - '0'), x, top + 3 * sp);
					x += glyph_width (cr, TimeSig0 + (c - '0'));
				}
			}
		}

		/* instrument name left of the first system, as in MuseScore */
		if (si == 0) {
			std::string const name = instrument_name ();
			if (!name.empty ()) {
				cr->select_font_face ("Serif", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
				cr->set_font_size (sp * 1.4);
				Cairo::TextExtents te;
				cr->get_text_extents (name, te);
				double const room = sp * 6 - sp * 2.4;
				if (te.width > room) {
					cr->set_font_size (sp * 1.4 * room / te.width);
					cr->get_text_extents (name, te);
				}
				double const mid = _percussion ? top0 + 2 * sp : (top0 + top1 + 4 * sp) / 2;
				cr->move_to (margin - sp * 2.4 - te.width - te.x_bearing, mid - te.y_bearing - te.height / 2);
				cr->show_text (name);
			}
		}

		/* bar number */
		cr->select_font_face ("Sans", Cairo::FONT_SLANT_ITALIC, Cairo::FONT_WEIGHT_NORMAL);
		cr->set_font_size (sp * 1.2);
		cr->move_to (margin, top0 - sp * 2.2);
		cr->show_text (string_compose ("%1", _first_bar + (int) sys.first_bar));

		double bx = sys.x0;

		for (size_t bi = 0; bi < sys.n_bars; ++bi) {
			Bar const& bar (_bars[sys.first_bar + bi]);
			double const bw = bar.width * sys.stretch;

			cur_fifths = fifths_at (sys.first_bar + bi);
			if (bar.key_x > 0 && !_percussion) {
				/* key change: after a thin double bar line (the system start already shows the key) */
				if (bi > 0) {
					cr->set_line_width (line_w * 1.2);
					cr->move_to (bx - sp * 0.4, top0);
					cr->line_to (bx - sp * 0.4, top1 + 4 * sp);
					cr->stroke ();
					draw_key (bx + sp * 0.6, top0, top1, fifths_at (sys.first_bar + bi - 1), cur_fifths);
				}
			}

			auto onset_x = [&] (int64_t start) {
				size_t k = std::lower_bound (bar.onsets.begin (), bar.onsets.end (), start) - bar.onsets.begin ();
				double const ox = k < bar.onset_x.size () ? bar.onset_x[k] : 0;
				return bx + (sp * 1.4 + ox) * sys.stretch;
			};

			std::map<int, int> altered_bar[2]; /* per staff: diatonic step -> alteration in this bar */

			/* layers: staff 0, staff 1, then their second voices */
			for (int li = 0; li < 4; ++li) {
				int const  st  = li % 2;
				bool const v2  = li >= 2;
				bool const two = !_percussion && !bar.voice2[st].empty ();
				if (v2 && !two) {
					continue;
				}
				double const top    = st == 0 ? top0 : top1;
				int const    ref    = _percussion ? bottom_line (0) : bottom_line (st);
				double const bottom = top + 4 * sp;
				double const middle = top + 2 * sp;
				auto y_of = [&] (int d) { return bottom - (d - ref) * sp / 2.; };

				std::vector<Piece> const& pieces (v2 ? bar.voice2[st] : bar.staff[st]);

				/* beam groups: 8ths/16ths inside one beat */
				int64_t const beat = (_beat_value == 8 && _beats % 3 == 0) ? eighth * 3 : quarter;
				std::vector<int> group (pieces.size (), -1);
				{
					int g = 0;
					size_t k = 0;
					while (k < pieces.size ()) {
						auto beamable = [&] (Piece const& p) {
							int64_t base; bool dotted;
							piece_value (p, base, dotted);
							return !p.pitches.empty () && base <= eighth;
						};
						if (!beamable (pieces[k])) {
							++k;
							continue;
						}
						int64_t const bt = pieces[k].start / beat;
						size_t e = k;
						while (e < pieces.size () && beamable (pieces[e]) && pieces[e].start / beat == bt && pieces[e].start + pieces[e].len <= (bt + 1) * beat) {
							++e;
						}
						if (e - k >= 2) {
							for (size_t m = k; m < e; ++m) {
								group[m] = g;
							}
							++g;
						}
						k = std::max (e, k + 1);
					}
				}

				/* stem direction per group and beam height */
				std::map<int, bool>   group_up;
				std::map<int, double> group_y;
				for (size_t k = 0; k < pieces.size (); ++k) {
					if (group[k] < 0) {
						continue;
					}
					int dmin = 1000, dmax = -1000;
					for (size_t m = 0; m < pieces.size (); ++m) {
						if (group[m] != group[k]) {
							continue;
						}
						for (auto pi : pieces[m].pitches) {
							int d, alt;
							pos (pi, d, alt);
							dmin = std::min (dmin, d);
							dmax = std::max (dmax, d);
						}
					}
					bool const up = _percussion ? (st == 0) : (two ? !v2 : ((dmin + dmax) / 2. < ref + 4));
					group_up[group[k]] = up;
					group_y[group[k]]  = up ? std::min (y_of (dmax) - 3.25 * sp, middle) : std::max (y_of (dmin) + 3.25 * sp, middle);
				}

				std::map<int, int>& altered (altered_bar[st]);
				std::vector<double> stem_x (pieces.size (), 0);
				std::vector<double> piece_x (pieces.size (), 0);
				std::vector<double> piece_top (pieces.size (), 1e9); /* highest ink, for tuplet numbers */
				std::vector<std::pair<size_t, double>> accent_above, accent_below; /* piece, x */
				std::vector<double> piece_bottom (pieces.size (), -1e9);

				for (size_t k = 0; k < pieces.size (); ++k) {
					Piece const& p (pieces[k]);
					double const x = onset_x (p.start);

					int64_t base;
					bool    dotted;
					piece_value (p, base, dotted);

					if (p.pitches.empty ()) {
						/* rest */
						if (_percussion && st == 1) {
							/* the feet voice only shows rests in bars where it plays */
							bool plays = false;
							for (auto const& q : pieces) {
								plays |= !q.pitches.empty ();
							}
							if (!plays) {
								continue;
							}
						}
						/* two voices on one staff: rests move out of the way */
						double const voice_dy = _percussion ? (st == 0 ? -sp : 2 * sp) : (two ? (v2 ? 2 * sp : -sp) : 0);
						if (p.len == _bar_len) {
							double const w = glyph_width (cr, RestWhole);
							draw_glyph (cr, RestWhole, bx + (bw - w) / 2, top + sp + ((_percussion && st == 0) ? 0 : voice_dy));
							continue;
						}
						uint32_t g = Rest16th;
						if (base >= whole) {
							g = RestWhole;
						} else if (base >= half) {
							g = RestHalf;
						} else if (base >= quarter) {
							g = RestQuarter;
						} else if (base >= eighth) {
							g = Rest8th;
						}
						double const ry = ((g == RestWhole) ? top + sp : middle) + voice_dy;
						draw_glyph (cr, g, x, ry);
						piece_x[k]   = x;
						piece_top[k] = ry - 1.5 * sp;
						if (dotted) {
							draw_glyph (cr, AugDot, x + glyph_width (cr, g) + sp * 0.3, middle - sp / 2 + voice_dy);
						}
						continue;
					}

					/* chord */
					std::vector<std::pair<int, int>> ds; /* diatonic, alteration (drums: pitch) */
					for (auto pi : p.pitches) {
						int d, alt;
						pos (pi, d, alt);
						ds.push_back (std::make_pair (d, _percussion ? (int) pi : alt));
					}
					std::sort (ds.begin (), ds.end ());
					int const dmin = ds.front ().first;
					int const dmax = ds.back ().first;

					bool const beamed = group[k] >= 0;
					bool const up     = beamed ? group_up[group[k]] : (_percussion ? (st == 0) : (two ? !v2 : ((dmin + dmax) / 2. < ref + 4)));

					/* seconds: displace every other head to the other side of the stem */
					std::vector<double> head_dx (ds.size (), 0);
					bool any_displaced = false;
					if (up) {
						for (size_t m = 1; m < ds.size (); ++m) {
							if (ds[m].first - ds[m - 1].first == 1 && head_dx[m - 1] == 0) {
								head_dx[m] = headw - stem_w;
								any_displaced = true;
							}
						}
					} else {
						for (size_t m = ds.size () - 1; m-- > 0;) {
							if (ds[m + 1].first - ds[m].first == 1 && head_dx[m + 1] == 0) {
								head_dx[m] = -(headw - stem_w);
								any_displaced = true;
							}
						}
					}

					/* ledger lines */
					cr->set_line_width (line_w);
					double const lx0 = x - sp * 0.4 + (up ? 0 : (any_displaced ? -(headw - stem_w) : 0));
					double const lx1 = x + headw + sp * 0.4 + (up && any_displaced ? headw - stem_w : 0);
					for (int d = ref - 2; d >= dmin; d -= 2) {
						cr->move_to (lx0, y_of (d));
						cr->line_to (lx1, y_of (d));
					}
					for (int d = ref + 10; d <= dmax; d += 2) {
						cr->move_to (lx0, y_of (d));
						cr->line_to (lx1, y_of (d));
					}
					cr->stroke ();

					/* accidentals (not on tied continuation notes) */
					double acc_x = x - sp * 0.3 + (up ? 0 : (any_displaced ? -(headw - stem_w) : 0));
					int last_acc_d = 1000;
					for (size_t m = (_percussion ? 0 : ds.size ()); m-- > 0;) {
						int const d   = ds[m].first;
						int const alt = ds[m].second;
						uint8_t pitch = 0;
						for (auto pi : p.pitches) {
							int dd, aa;
							spell (pi, dd, aa, cur_fifths);
							if (dd == d && aa == alt) {
								pitch = pi;
							}
						}
						bool const tied_in = pending_tie[st].count (pitch) > 0;
						int const cur = altered.count (d) ? altered[d] : key_alter (((d % 7) + 7) % 7, cur_fifths);
						altered[d] = alt;
						if (tied_in || cur == alt) {
							continue;
						}
						uint32_t const g = alt > 0 ? AccSharp : (alt < 0 ? AccFlat : AccNatural);
						double const gw  = glyph_width (cr, g);
						if (last_acc_d - d < 6) {
							acc_x -= gw + sp * 0.15;
						}
						draw_glyph (cr, g, acc_x - gw, y_of (d));
						last_acc_d = d;
					}

					/* note heads */
					uint32_t const head = base >= whole ? NoteheadWhole : (base >= half ? NoteheadHalf : NoteheadBlack);
					for (size_t m = 0; m < ds.size (); ++m) {
						uint32_t h = head;
						if (_percussion) {
							int dd;
							drum_position (ds[m].second, dd, h);
							if (h == NoteheadBlack) {
								h = head;
							}
						}
						/* the model note behind this head */
						NotePtr note;
						for (size_t j = 0; j < p.pitches.size () && j < p.notes.size (); ++j) {
							int dd, aa;
							pos (p.pitches[j], dd, aa);
							if (dd == ds[m].first && (_percussion ? (int) p.pitches[j] : aa) == ds[m].second) {
								note = p.notes[j];
							}
						}
						bool const sel = note && _selection.count (note);
						if (sel) {
							set_voice_color (cr, v2 ? 1 : 0);
						}
						draw_glyph (cr, h, x + head_dx[m], y_of (ds[m].first));
						if (sel) {
							cr->set_source_rgb (0.1, 0.1, 0.1);
						}
						if (note) {
							Hit ht;
							ht.x0   = x + head_dx[m] - sp * 0.2;
							ht.x1   = x + head_dx[m] + headw + sp * 0.2;
							ht.y0   = y_of (ds[m].first) - sp * 0.6;
							ht.y1   = y_of (ds[m].first) + sp * 0.6;
							ht.note = note;
							ht.glyph = h;
							ht.x     = x + head_dx[m];
							ht.y     = y_of (ds[m].first);
							ht.start = (int64_t) (sys.first_bar + bi) * _bar_len + p.start;
							ht.end   = ht.start + p.len;
							_hits.push_back (ht);
						}
					}

					/* dots */
					if (dotted) {
						double const dx = x + headw + sp * 0.35 + (up && any_displaced ? headw - stem_w : 0);
						for (auto const& dd : ds) {
							bool const on_line = ((dd.first - ref) % 2) == 0;
							draw_glyph (cr, AugDot, dx, y_of (dd.first) - (on_line ? sp / 2 : 0));
						}
					}

					/* articulations, opposite the stem: staccato for notes
					 * played much shorter than written, accents */
					{
						bool tied_in = true;
						bool tie_out = false;
						bool accent  = false;
						int64_t played = 0;
						for (size_t m = 0; m < p.pitches.size (); ++m) {
							tied_in &= pending_tie[st].count (p.pitches[m]) > 0;
							tie_out |= m < p.tie_out.size () && p.tie_out[m];
						}
						for (auto const& nt : p.notes) {
							if (nt) {
								accent |= _accents.count (nt) > 0;
								played = std::max<int64_t> (played, nt->length ().to_ticks ());
							}
						}
						bool const staccato = !_percussion && !tied_in && !tie_out && p.len <= quarter && played > 0 && played * 2 <= p.len;
						if (!tied_in && accent && _percussion) {
							/* drums: outside the stems and beams */
							(up ? accent_above : accent_below).push_back (std::make_pair (k, x + headw / 2));
							accent = false;
						}
						if (!tied_in && (staccato || accent)) {
							double const cx = x + headw / 2 + (any_displaced ? (up ? (headw - stem_w) / 2 : -(headw - stem_w) / 2) : 0);
							double       ay = up ? y_of (dmin) + sp * 1.1 : y_of (dmax) - sp * 1.1;
							if (staccato) {
								uint32_t const g = up ? ArticStaccatoBelow : ArticStaccatoAbove;
								draw_glyph (cr, g, cx - glyph_width (cr, g) / 2, ay);
								ay += up ? sp * 0.9 : -sp * 0.9;
							}
							if (accent) {
								uint32_t const g = up ? ArticAccentBelow : ArticAccentAbove;
								draw_glyph (cr, g, cx - glyph_width (cr, g) / 2, ay + (up ? sp * 0.3 : 0));
							}
						}
					}

					piece_x[k]   = x;
					piece_top[k] = y_of (dmax) - sp * 0.6;

					/* stem and flags */
					if (base < whole) {
						double sx, y0, y1;
						if (up) {
							sx = x + headw - stem_w / 2;
							y0 = y_of (dmin);
							y1 = beamed ? group_y[group[k]] : std::min (y_of (dmax) - 3.5 * sp, middle);
						} else {
							sx = x + stem_w / 2;
							y0 = y_of (dmax);
							y1 = beamed ? group_y[group[k]] : std::max (y_of (dmin) + 3.5 * sp, middle);
						}
						stem_x[k] = sx;
						if (up) {
							piece_top[k] = std::min (piece_top[k], y1);
						} else {
							piece_bottom[k] = y1;
						}
						cr->set_line_width (stem_w);
						cr->move_to (sx, y0);
						cr->line_to (sx, y1);
						cr->stroke ();

						if (!beamed && base <= eighth) {
							uint32_t const flag = base == eighth ? (up ? Flag8thUp : Flag8thDown) : (up ? Flag16thUp : Flag16thDown);
							draw_glyph (cr, flag, sx - stem_w / 2, y1);
						}
					}

					/* ties */
					for (size_t m = 0; m < p.pitches.size (); ++m) {
						uint8_t const pitch = p.pitches[m];
						int d, alt;
						pos (pitch, d, alt);
						auto pt = pending_tie[st].find (pitch);
						if (pt != pending_tie[st].end ()) {
							if (pt->second.system == si) {
								draw_tie (pt->second.x, x - sp * 0.2, y_of (d), pt->second.below);
							} else {
								draw_tie (sys.x0 - sp, x - sp * 0.2, y_of (d), pt->second.below);
							}
							pending_tie[st].erase (pt);
						}
						if (m < p.tie_out.size () && p.tie_out[m]) {
							Pending pd;
							pd.x      = x + headw + sp * 0.2;
							pd.y      = y_of (d);
							pd.system = si;
							pd.below  = up;
							pending_tie[st][pitch] = pd;
						}
					}
				}

				/* beams */
				for (auto const& gu : group_up) {
					int const g   = gu.first;
					bool const up = gu.second;
					double const by = group_y[g];
					double const th = sp * 0.5;
					std::vector<size_t> members;
					for (size_t k = 0; k < pieces.size (); ++k) {
						if (group[k] == g) {
							members.push_back (k);
						}
					}
					double const x0 = stem_x[members.front ()] - stem_w / 2;
					double const x1 = stem_x[members.back ()] + stem_w / 2;
					double const y0 = up ? by : by - th;
					cr->rectangle (x0, y0, x1 - x0, th);
					cr->fill ();

					/* secondary beams for 16ths */
					double const y2 = up ? by + sp * 0.75 : by - sp * 0.75 - th;
					for (size_t m = 0; m < members.size (); ++m) {
						int64_t base;
						bool dotted;
						piece_value (pieces[members[m]], base, dotted);
						if (base != grid) {
							continue;
						}
						auto is16 = [&] (size_t mm) {
							int64_t b2; bool d2;
							piece_value (pieces[members[mm]], b2, d2);
							return b2 == grid;
						};
						double const sx = stem_x[members[m]];
						if (m + 1 < members.size () && is16 (m + 1)) {
							cr->rectangle (sx - stem_w / 2, y2, stem_x[members[m + 1]] - sx + stem_w, th);
						} else if (!(m > 0 && is16 (m - 1))) {
							double const stub = sp * 1.1;
							if (m > 0) {
								cr->rectangle (sx - stub, y2, stub + stem_w / 2, th);
							} else {
								cr->rectangle (sx - stem_w / 2, y2, stub, th);
							}
						}
						cr->fill ();
					}
				}

				for (auto const& aa : accent_above) {
					double const w = glyph_width (cr, ArticAccentAbove);
					draw_glyph (cr, ArticAccentAbove, aa.second - w / 2, std::min (piece_top[aa.first], top) - sp * 0.8);
				}
				for (auto const& aa : accent_below) {
					double const w = glyph_width (cr, ArticAccentBelow);
					draw_glyph (cr, ArticAccentBelow, aa.second - w / 2, std::max (piece_bottom[aa.first], bottom) + sp * 1.3);
				}

				/* triplet numbers (and a bracket unless the beat is one beam) */
				for (size_t k = 0; k < pieces.size ();) {
					if (!pieces[k].tuplet) {
						++k;
						continue;
					}
					int64_t const beat_no = pieces[k].start / quarter;
					size_t e = k;
					double x0 = piece_x[k], x1 = piece_x[k], ytop = top;
					bool one_beam = group[k] >= 0;
					while (e < pieces.size () && pieces[e].tuplet == pieces[k].tuplet && pieces[e].start / quarter == beat_no) {
						x1   = piece_x[e];
						ytop = std::min (ytop, piece_top[e]);
						one_beam &= (group[e] >= 0 && group[e] == group[k]);
						++e;
					}
					x1 += headw;
					double const ny = ytop - sp * 0.8;
					uint32_t const num = Tuplet0 + pieces[k].tuplet;
					double const   nw  = glyph_width (cr, num) * 0.7;
					draw_glyph (cr, num, (x0 + x1) / 2 - nw / 2, ny, 0.7);
					if (!one_beam) {
						cr->set_line_width (line_w);
						cr->move_to (x0, ny);
						cr->line_to (x0, ny - sp * 0.6);
						cr->line_to ((x0 + x1) / 2 - nw * 0.8, ny - sp * 0.6);
						cr->move_to ((x0 + x1) / 2 + nw * 0.8, ny - sp * 0.6);
						cr->line_to (x1, ny - sp * 0.6);
						cr->line_to (x1, ny);
						cr->stroke ();
					}
					k = e;
				}
			}

			/* x of any tick in the bar: between the onsets */
			{
				int64_t const bar0 = (int64_t) (sys.first_bar + bi) * _bar_len;
				std::vector<std::pair<int64_t, double>> pts;
				if (bar.onsets.empty () || bar.onsets.front () > 0) {
					pts.push_back (std::make_pair ((int64_t) 0, bx + (sp * 1.4 + bar.key_x) * sys.stretch));
				}
				for (auto t : bar.onsets) {
					pts.push_back (std::make_pair (t, onset_x (t)));
				}
				pts.push_back (std::make_pair (_bar_len, bx + bw));
				auto tick_x = [&] (int64_t t) {
					for (size_t k = 0; k + 1 < pts.size (); ++k) {
						if (t >= pts[k].first && t <= pts[k + 1].first) {
							double const f = (double) (t - pts[k].first) / std::max<int64_t> (1, pts[k + 1].first - pts[k].first);
							return pts[k].second + f * (pts[k + 1].second - pts[k].second);
						}
					}
					return pts.back ().second;
				};

				/* chord symbols above the treble staff */
				for (auto const& ch : _chords) {
					if (ch.tick >= bar0 && ch.tick < bar0 + _bar_len) {
						draw_chord_symbol (cr, ch, tick_x (ch.tick - bar0), top0 - sp * 2.6, cur_fifths);
					}
				}

				/* dynamics and hairpins between the staves (below the drum staff) */
				double const dyn_y = top0 + sp * 8.1;
				for (auto const& d : _dyns) {
					if (d.tick >= bar0 && d.tick < bar0 + _bar_len) {
						uint32_t const g   = dynamic_glyph ((Dynamic) d.level);
						double const   x   = tick_x (d.tick - bar0) - sp * 0.4;
						bool const     sel = mark_selected (false, d.tick);
						if (sel) {
							set_voice_color (cr, 0);
						}
						draw_glyph (cr, g, x, dyn_y);
						if (sel) {
							cr->set_source_rgb (0.1, 0.1, 0.1);
						}
						MarkHit mh = { x - sp * 0.3, dyn_y - sp * 1.6, x + glyph_width (cr, g) + sp * 0.3, dyn_y + sp * 0.7, false, d.tick };
						_mark_hits.push_back (mh);
					}
				}
				for (auto const& hp : _hairpins) {
					int64_t const s = std::max (hp.start, bar0);
					int64_t const e = std::min (hp.end, bar0 + _bar_len);
					if (e <= s) {
						continue;
					}
					double const len  = std::max<int64_t> (1, hp.end - hp.start);
					double const open = sp * 0.75;
					auto half = [&] (int64_t t) {
						double const f = (t - hp.start) / len;
						return open * (hp.cresc ? f : 1 - f);
					};
					double const x0 = tick_x (s - bar0) + (s == hp.start ? sp * 1.8 : 0);
					double const x1 = tick_x (e - bar0) - (e == hp.end ? sp * 0.9 : 0);
					if (x1 - x0 < sp) {
						continue;
					}
					double const yc  = dyn_y - sp * 0.45;
					bool const   sel = mark_selected (true, hp.start);
					if (sel) {
						set_voice_color (cr, 0);
					}
					cr->set_line_width (line_w);
					cr->move_to (x0, yc - half (s));
					cr->line_to (x1, yc - half (e));
					cr->move_to (x0, yc + half (s));
					cr->line_to (x1, yc + half (e));
					cr->stroke ();
					if (sel) {
						cr->set_source_rgb (0.1, 0.1, 0.1);
					}
					MarkHit mh = { x0, yc - open - sp * 0.4, x1, yc + open + sp * 0.4, true, hp.start };
					_mark_hits.push_back (mh);
				}
			}

			bx += bw;

			/* bar line through both staves */
			cr->set_line_width (line_w * 1.2);
			cr->move_to (bx, top0);
			cr->line_to (bx, top1 + 4 * sp);
			cr->stroke ();
		}

		/* ties running into the next system: draw the first half here */
		for (int st = 0; st < 2; ++st) {
			for (auto const& pt : pending_tie[st]) {
				if (pt.second.system == si) {
					draw_tie (pt.second.x, x_end + sp * 0.5, pt.second.y, pt.second.below);
				}
			}
		}
	}

	/* final bar line */
	if (!_systems.empty ()) {
		System const& sys (_systems.back ());
		double x_end = sys.x0;
		for (size_t b = 0; b < sys.n_bars; ++b) {
			x_end += _bars[sys.first_bar + b].width * sys.stretch;
		}
		double const top0 = staff_y (sys, 0);
		double const top1 = staff_y (sys, 1);
		cr->rectangle (x_end - sp * 0.5, top0, sp * 0.5, top1 + 4 * sp - top0);
		cr->fill ();
		cr->set_line_width (line_w * 1.2);
		cr->move_to (x_end - sp * 1.0, top0);
		cr->line_to (x_end - sp * 1.0, top1 + 4 * sp);
		cr->stroke ();
	}

	/* drag preview: the selected notes at their new place */
	if (_dragging && (_drag_dt || _drag_dp)) {
		set_voice_color (cr, 0, 0.55);
		for (auto const& n : _selection) {
			int const p = n->note () + _drag_dp;
			double gx, gy;
			if (p >= 0 && p <= 127 && position_of (note_tick (n) + _drag_dt, p, gx, gy)) {
				draw_glyph (cr, NoteheadBlack, gx, gy);
			}
		}
	}

	draw_cursor (cr);
	draw_hover (cr);

	/* the status bar follows what is drawn */
	std::string const status = status_text ();
	if (status != _last_status) {
		_last_status = status;
		Glib::signal_idle ().connect_once (sigc::mem_fun (*this, &ScoreView::emit_status));
	}

	if (_lasso) {
		cr->rectangle (std::min (_lasso_x0, _lasso_x1), std::min (_lasso_y0, _lasso_y1), std::fabs (_lasso_x1 - _lasso_x0), std::fabs (_lasso_y1 - _lasso_y0));
		set_voice_color (cr, 0, 0.12);
		cr->fill_preserve ();
		set_voice_color (cr, 0, 0.7);
		cr->set_line_width (1);
		cr->stroke ();
	}

	(void) a;
}

/* ---- editing ---- */

namespace {

/** notes chosen by `which` that start inside [t, t + len) are removed,
 * the ones sounding into it end at t (MuseScore's overwriting input);
 * the model's read lock must be held. @return number of changes */
template <typename TickOf, typename Which>
int
clear_span (MidiModel::NoteDiffCommand* cmd, MidiModel const& model, int64_t t, int64_t len, TickOf tick_of, Which which)
{
	int n = 0;
	for (auto const& e : model.notes ()) {
		if (!which (e)) {
			continue;
		}
		int64_t const et = tick_of (e);
		int64_t const ee = et + e->length ().to_ticks ();
		if (et >= t && et < t + len) {
			cmd->remove (e);
			++n;
		} else if (et < t && ee > t) {
			cmd->change (e, MidiModel::NoteDiffCommand::Length, Beats::ticks (t - et));
			++n;
		}
	}
	return n;
}

/** the pitch of a letter (0 = C .. 6 = B) in a key, nearest to `ref` */
int
nearest_letter_pitch (int letter, int fifths, int ref)
{
	int best = -1;
	for (int o = -1; o <= 9; ++o) {
		int const p = (o + 1) * 12 + natural_pc[letter] + key_alter (letter, fifths);
		if (p < 0 || p > 127) {
			continue;
		}
		if (best < 0 || std::abs (p - ref) < std::abs (best - ref)) {
			best = p;
		}
	}
	return best;
}

/** the pitch of a diatonic step (octave * 7 + letter) in a key */
int
diatonic_pitch (int d, int fifths)
{
	int const octave = (int) floor (d / 7.);
	int const letter = d - octave * 7;
	return (octave + 1) * 12 + natural_pc[letter] + key_alter (letter, fifths);
}

} // namespace

int64_t
ScoreView::time_in_bar (Bar const& bar, double x) const
{
	System const& sys (_systems[bar.system]);
	double const ox = (x - bar.x) / sys.stretch - _sp * 1.4;

	/* piecewise linear between the onsets, the last one runs to the bar end */
	std::vector<double>  xs (bar.onset_x);
	std::vector<int64_t> ts (bar.onsets);
	if (xs.empty () || ts.front () != 0) {
		xs.insert (xs.begin (), 0.);
		ts.insert (ts.begin (), 0);
	}
	xs.push_back (bar.width - _sp * 1.8);
	ts.push_back (_bar_len);

	if (ox <= xs.front ()) {
		return 0;
	}
	for (size_t k = 0; k + 1 < xs.size (); ++k) {
		if (ox < xs[k + 1]) {
			double const f = (xs[k + 1] > xs[k]) ? (ox - xs[k]) / (xs[k + 1] - xs[k]) : 0;
			return ts[k] + (int64_t) (f * (ts[k + 1] - ts[k]));
		}
	}
	return _bar_len - grid;
}

bool
ScoreView::pitch_at (double x, double y, size_t& bar_index, uint8_t& pitch) const
{
	if (_systems.empty ()) {
		return false;
	}
	/* the system nearest to y (pages leave gaps between them) */
	size_t si   = 0;
	double best = 1e18;
	for (size_t i = 0; i < _systems.size (); ++i) {
		double const d = std::fabs (y - (_systems[i].y + system_height () / 2));
		if (d < best) {
			best = d;
			si   = i;
		}
	}
	System const& sys (_systems[si]);

	/* which bar */
	bool found = false;
	for (size_t b = sys.first_bar; b < sys.first_bar + sys.n_bars; ++b) {
		if (x >= _bars[b].x && x < _bars[b].x + _bars[b].width * sys.stretch) {
			bar_index = b;
			found     = true;
			break;
		}
	}
	if (!found) {
		return false;
	}

	/* which staff: the nearer middle line */
	int st = 0;
	if (!_percussion) {
		double const m0 = staff_y (sys, 0) + 2 * _sp;
		double const m1 = staff_y (sys, 1) + 2 * _sp;
		st = std::fabs (y - m0) <= std::fabs (y - m1) ? 0 : 1;
	}
	double const top    = staff_y (sys, st);
	double const bottom = top + 4 * _sp;
	if (y < top - 6 * _sp || y > bottom + 6 * _sp) {
		return false;
	}
	int const ref = _percussion ? bottom_line (0) : bottom_line (st);
	int const d   = ref + (int) lrint ((bottom - y) / (_sp / 2));

	if (_percussion) {
		/* the drum on that staff position */
		static const int drum_at[][2] = {
			{ 29, 44 }, { 31, 36 }, { 32, 41 }, { 33, 43 }, { 34, 45 }, { 35, 38 },
			{ 36, 48 }, { 37, 50 }, { 38, 51 }, { 39, 42 }, { 40, 49 },
		};
		int best = 38, dist = 1000;
		for (auto const& da : drum_at) {
			if (std::abs (da[0] - d) < dist) {
				dist = std::abs (da[0] - d);
				best = da[1];
			}
		}
		pitch = best;
		return true;
	}

	static const int semis[7] = { 0, 2, 4, 5, 7, 9, 11 };
	int const octave = (int) floor (d / 7.);
	int const letter = d - octave * 7;
	int const p      = (octave + 1) * 12 + semis[letter] + key_alter (letter, fifths_at (bar_index));
	if (p < 0 || p > 127) {
		return false;
	}
	pitch = p;
	return true;
}

ScoreView::NotePtr
ScoreView::write_note (int64_t tick, int64_t len, uint8_t pitch, bool replace)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || tick < _r_start || tick >= _r_end) {
		return NotePtr ();
	}
	len = std::min (len, _r_end - tick);
	if (len <= 0) {
		return NotePtr ();
	}
	Beats const start = _region->absolute_time_to_source_beats (timepos_t (Beats::ticks (_origin + tick)));

	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("add note"));

	{
		MidiModel::ReadLock lm (model->read_lock ());
		if (replace) {
			/* overwrite: what was there on the staff goes (drums: that drum) */
			int const st = staff_of (pitch);
			clear_span (cmd, *model, tick, len, [this] (NotePtr const& e) { return note_tick (e); },
			            [&] (NotePtr const& e) { return _percussion ? e->note () == pitch : staff_of (e->note ()) == st; });
		} else {
			for (auto const& e : model->notes ()) {
				/* the same note is already there: select it instead of stacking a copy */
				if (e->note () == pitch && e->time () == start) {
					delete cmd;
					_selection.clear ();
					_selection.insert (e);
					_anchor = e;
					queue_draw ();
					return e;
				}
			}
			/* notes on the same staff do not overlap the new one (that would
			 * make a second voice): it ends where the next one starts, and a
			 * note sounding into it ends there; same start makes a chord */
			if (!_percussion) {
				for (auto const& e : model->notes ()) {
					if ((e->note () >= 60) != (pitch >= 60)) {
						continue;
					}
					int64_t const et = note_tick (e);
					int64_t const ee = et + e->length ().to_ticks ();
					if (et > tick && et < tick + len) {
						len = et - tick;
					} else if (et < tick && ee > tick) {
						cmd->change (e, MidiModel::NoteDiffCommand::Length, Beats::ticks (tick - et));
					}
				}
			}
		}
	}

	/* at the level of the dynamics there */
	double const  mv  = mark_velocity (tick);
	uint8_t const vel = mv >= 0 ? (uint8_t) std::max (1, std::min (127, (int) lrint (mv))) : 100;
	NotePtr n (new Evoral::Note<Beats> (_channel, start, Beats::ticks (len), pitch, vel));
	cmd->add (n);
	model->apply_diff_command_as_commit (*_history, cmd);

	_selection.clear ();
	_selection.insert (n);
	_anchor = n;
	play (n);
	rebuild ();
	return n;
}

int
ScoreView::staff_of (uint8_t pitch) const
{
	/* staff, or voice in drum notation (0: hands, 1: feet) */
	return _percussion ? (is_foot (pitch) ? 1 : 0) : (pitch >= 60 ? 0 : 1);
}

std::vector<std::pair<int64_t, ScoreView::NotePtr>>
ScoreView::region_notes () const
{
	std::vector<std::pair<int64_t, NotePtr>> v;
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model) {
		return v;
	}
	{
		MidiModel::ReadLock lm (model->read_lock ());
		for (auto const& n : model->notes ()) {
			int64_t const t = note_tick (n);
			if (t >= _r_start && t < _r_end) {
				v.push_back (std::make_pair (t, n));
			}
		}
	}
	std::sort (v.begin (), v.end (), [] (std::pair<int64_t, NotePtr> const& a, std::pair<int64_t, NotePtr> const& b) {
		return a.first != b.first ? a.first < b.first : a.second->note () < b.second->note ();
	});
	return v;
}

int
ScoreView::top_pitch_at (int64_t tick, int staff) const
{
	int top = -1;
	for (auto const& tn : region_notes ()) {
		if (tn.first == tick && staff_of (tn.second->note ()) == staff) {
			top = std::max (top, (int) tn.second->note ());
		}
	}
	return top;
}

void
ScoreView::follow_selection_pitch ()
{
	if (!in_input () || _selection.empty ()) {
		return;
	}
	int top = -1;
	for (auto const& n : _selection) {
		top = std::max (top, (int) n->note ());
	}
	_last_pitch = top;
	_chord_top  = top;
}

void
ScoreView::delete_selection ()
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty ()) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("delete notes"));
	for (auto const& n : _selection) {
		cmd->remove (n);
	}
	_selection.clear ();
	_anchor.reset ();
	_chord_tick = -1;
	model->apply_diff_command_as_commit (*_history, cmd);
	rebuild ();
}

void
ScoreView::transpose_selection (int semitones)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty ()) {
		return;
	}
	for (auto const& n : _selection) {
		int const p = n->note () + semitones;
		if (p < 0 || p > 127) {
			return;
		}
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("transpose"));
	for (auto const& n : _selection) {
		cmd->change (n, MidiModel::NoteDiffCommand::NoteNumber, (uint8_t) (n->note () + semitones));
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	follow_selection_pitch ();
	play_selection ();
	rebuild ();
}

bool
ScoreView::on_button_press_event (GdkEventButton* ev)
{
	grab_focus ();

	if (ev->type != GDK_BUTTON_PRESS) {
		/* the second press of a double click already did its work */
		return true;
	}

	clear_hover ();

	bool const toggle = ev->state & Gtkmm2ext::Keyboard::PrimaryModifier;
	bool const shift  = ev->state & Gtkmm2ext::Keyboard::TertiaryModifier;

	size_t  b;
	uint8_t pitch;

	/* note input: right click enters a rest */
	if (ev->button == 3) {
		if (in_input () && pitch_at (ev->x, ev->y, b, pitch)) {
			int64_t const tick = b * _bar_len + snap_time (time_in_bar (_bars[b], ev->x));
			enter_rest (tick, staff_of (pitch));
			return true;
		}
		return false;
	}

	if (ev->button != 1) {
		return false;
	}

	/* a note head: select it (Ctrl toggles, Shift selects the range from the last one) */
	for (auto h = _hits.rbegin (); h != _hits.rend (); ++h) {
		if (ev->x >= h->x0 && ev->x <= h->x1 && ev->y >= h->y0 && ev->y <= h->y1) {
			_mark_sel = false;
			if (shift && _anchor && !in_input ()) {
				select_range (_anchor, h->note);
			} else if (toggle) {
				if (_selection.count (h->note)) {
					_selection.erase (h->note);
				} else {
					_selection.insert (h->note);
				}
				_anchor = h->note;
			} else {
				if (!_selection.count (h->note)) {
					_selection.clear ();
					_selection.insert (h->note);
				}
				_anchor = h->note;
			}
			if (in_input ()) {
				/* input goes on after this chord, Shift+letter adds to it */
				int64_t const t = note_tick (h->note);
				int const     st = staff_of (h->note->note ());
				_chord_tick = t;
				_chord_len  = h->note->length ().to_ticks ();
				_chord_top  = top_pitch_at (t, st);
				_last_pitch = h->note->note ();
				set_cursor (t + _chord_len, st);
			}
			if (_selection.count (h->note)) {
				/* may become a drag */
				_drag_note = h->note;
				_drag_x0   = ev->x;
				_drag_y0   = ev->y;
				_dragging  = false;
				_drag_dt   = 0;
				_drag_dp   = 0;
				play (h->note);
			}
			queue_draw ();
			return true;
		}
	}

	/* a dynamic or hairpin: select it (Delete removes it, a dynamic from
	 * the bar replaces it, < and > make a hairpin cresc. or dim.) */
	for (auto h = _mark_hits.rbegin (); h != _mark_hits.rend (); ++h) {
		if (ev->x >= h->x0 && ev->x <= h->x1 && ev->y >= h->y0 && ev->y <= h->y1) {
			_mark_sel      = true;
			_mark_sel_pin  = h->pin;
			_mark_sel_tick = h->tick;
			_selection.clear ();
			_anchor.reset ();
			queue_draw ();
			return true;
		}
	}
	if (_mark_sel) {
		_mark_sel = false;
		queue_draw ();
	}

	/* note input: a click adds to the chord there, Shift+click replaces it */
	if (in_input ()) {
		if (pitch_at (ev->x, ev->y, b, pitch)) {
			int64_t const tick = b * _bar_len + snap_time (time_in_bar (_bars[b], ev->x));
			if (tick >= _r_start && tick < _r_end) {
				int64_t const len = std::min (_insert_len, _r_end - tick);
				NotePtr const n   = write_note (tick, len, pitch, shift);
				if (n) {
					int const st = staff_of (pitch);
					_chord_tick = tick;
					_chord_len  = n->length ().to_ticks ();
					_chord_top  = top_pitch_at (tick, st);
					_last_pitch = pitch;
					set_cursor (tick + _chord_len, st);
				}
			}
		}
		return true;
	}

	/* empty place: rubber band selection (Ctrl or Shift adds) */
	_lasso     = true;
	_lasso_add = toggle || shift;
	_lasso_x0  = _lasso_x1 = ev->x;
	_lasso_y0  = _lasso_y1 = ev->y;
	return true;
}

bool
ScoreView::handle_key (GdkEventKey* ev)
{
	bool const ctrl  = ev->state & Gtkmm2ext::Keyboard::PrimaryModifier;
	bool const alt   = ev->state & Gtkmm2ext::Keyboard::SecondaryModifier;
	bool const shift = ev->state & Gtkmm2ext::Keyboard::TertiaryModifier;

	switch (ev->keyval) {
	case GDK_Delete:
	case GDK_BackSpace:
		if (!remove_selected_mark ()) {
			delete_selection ();
		}
		return true;
	case GDK_less:
		add_hairpin (true);
		return true;
	case GDK_greater:
		add_hairpin (false);
		return true;
	case GDK_Up:
	case GDK_Down: {
		int const dir = ev->keyval == GDK_Up ? 1 : -1;
		if (alt && shift) {
			diatonic_transpose (dir);
		} else if (alt) {
			step_in_chord (dir);
		} else {
			transpose_selection (dir * (ctrl ? 12 : 1));
		}
		return !_selection.empty ();
	}
	case GDK_Left:
	case GDK_Right: {
		int const dir = ev->keyval == GDK_Right ? 1 : -1;
		if (in_input ()) {
			int64_t t = std::max<int64_t> (_cursor, _r_start);
			if (ctrl) {
				int64_t const bs = (t / _bar_len) * _bar_len;
				t = dir > 0 ? bs + _bar_len : (t > bs ? bs : bs - _bar_len);
			} else {
				t += dir * snap_step ();
			}
			_chord_tick = -1;
			set_cursor (t, _cursor_staff);
		} else if (ctrl) {
			step_bar (dir);
		} else {
			step_chord (dir, shift);
		}
		return true;
	}
	case GDK_Escape:
		_selection.clear ();
		_anchor.reset ();
		_mark_sel = false;
		queue_draw ();
		return true;
	case GDK_plus:
	case GDK_KP_Add:
		set_accidental (1);
		return true;
	case GDK_minus:
	case GDK_KP_Subtract:
		set_accidental (-1);
		return true;
	case GDK_equal:
		set_accidental (0);
		return true;
	default:
		break;
	}

	guint const key = gdk_keyval_to_lower (ev->keyval);

	if (ctrl) {
		if (alt) {
			return false;
		}
		switch (key) {
		case GDK_a:
			select_all ();
			return true;
		case GDK_c:
			copy_selection ();
			return true;
		case GDK_x:
			copy_selection ();
			delete_selection ();
			return true;
		case GDK_v:
			paste ();
			return true;
		default:
			return false;
		}
	}

	if (alt) {
		/* intervals above the note: Alt+3 a third, Alt+8 an octave */
		if (ev->keyval >= GDK_2 && ev->keyval <= GDK_9) {
			enter_interval (ev->keyval - GDK_1);
			return true;
		}
		return false;
	}

	switch (key) {
	case GDK_c: enter_letter (0, shift); return true;
	case GDK_d: enter_letter (1, shift); return true;
	case GDK_e: enter_letter (2, shift); return true;
	case GDK_f: enter_letter (3, shift); return true;
	case GDK_g: enter_letter (4, shift); return true;
	case GDK_a: enter_letter (5, shift); return true;
	case GDK_b: enter_letter (6, shift); return true;
	case GDK_0:
		if (in_input ()) {
			enter_rest (_cursor, _cursor_staff);
		} else {
			delete_selection ();
		}
		return true;
	case GDK_t:
		add_tie ();
		return true;
	case GDK_r:
		repeat_selection ();
		return true;
	case GDK_q:
		scale_selection_length (false);
		return true;
	case GDK_w:
		scale_selection_length (true);
		return true;
	default:
		break;
	}
	return false;
}

int64_t
ScoreView::snap_step () const
{
	return _insert_len > 0 ? std::min (_insert_len, quarter) : grid;
}

int64_t
ScoreView::snap_time (int64_t t) const
{
	/* the grid restarts on every beat (tuplet steps do not add up
	 * across beats), or every half note for quarter triplets */
	int64_t const step   = snap_step ();
	int64_t const period = (quarter % step == 0) ? quarter : ((2 * quarter) % step == 0 ? 2 * quarter : _bar_len);
	int64_t const p0     = (t / period) * period;
	return std::min (_bar_len - 1, p0 + ((t - p0) / step) * step);
}

int64_t
ScoreView::note_tick (NotePtr const& n) const
{
	return _region->source_beats_to_absolute_beats (n->time ()).to_ticks () - _origin;
}

bool
ScoreView::position_of (int64_t tick, uint8_t pitch, double& x, double& y) const
{
	if (tick < 0 || _bars.empty ()) {
		return false;
	}
	size_t const b = tick / _bar_len;
	if (b >= _bars.size ()) {
		return false;
	}
	Bar const&    bar (_bars[b]);
	System const& sys (_systems[bar.system]);
	int64_t const t = tick - b * _bar_len;

	/* inverse of time_in_bar () */
	std::vector<double>  xs (bar.onset_x);
	std::vector<int64_t> ts (bar.onsets);
	if (xs.empty () || ts.front () != 0) {
		xs.insert (xs.begin (), 0.);
		ts.insert (ts.begin (), 0);
	}
	xs.push_back (bar.width - _sp * 1.8);
	ts.push_back (_bar_len);
	double ox = xs.front ();
	for (size_t k = 0; k + 1 < ts.size (); ++k) {
		if (t >= ts[k] && t < ts[k + 1]) {
			ox = xs[k] + (xs[k + 1] - xs[k]) * (double) (t - ts[k]) / (ts[k + 1] - ts[k]);
			break;
		}
	}
	x = bar.x + (_sp * 1.4 + ox) * sys.stretch;

	int d, alt;
	int st;
	if (_percussion) {
		uint32_t head;
		drum_position (pitch, d, head);
		st = 0;
	} else {
		spell (pitch, d, alt, fifths_at (b));
		st = pitch >= 60 ? 0 : 1;
	}
	int const ref = _percussion ? bottom_line (0) : bottom_line (st);
	y = staff_y (sys, st) + 4 * _sp - (d - ref) * _sp / 2.;
	return true;
}

void
ScoreView::play (NotePtr const& n)
{
	if (!_track || !n || !UIConfiguration::instance ().get_sound_midi_notes ()) {
		return;
	}
	NotePlayer* np = new NotePlayer (_track);
	np->add (n);
	np->play ();
	/* NotePlayer deletes itself */
}

bool
ScoreView::on_motion_notify_event (GdkEventMotion* ev)
{
	if (_lasso) {
		_lasso_x1 = ev->x;
		_lasso_y1 = ev->y;
		queue_draw ();
		return true;
	}
	if (!_drag_note) {
		update_hover (ev->x, ev->y);
		return false;
	}
	if (!_dragging && std::fabs (ev->x - _drag_x0) < 4 && std::fabs (ev->y - _drag_y0) < 4) {
		return true;
	}
	_dragging = true;

	size_t  b;
	uint8_t pitch;
	if (pitch_at (ev->x, ev->y, b, pitch)) {
		int64_t const t    = b * _bar_len + snap_time (time_in_bar (_bars[b], ev->x));
		int64_t const t0   = note_tick (_drag_note);
		int64_t const b0   = (t0 / _bar_len) * _bar_len;
		/* keep the grabbed note's offset from the snap grid */
		int64_t const dt   = t - (b0 + snap_time (t0 - b0));
		int const     dp   = (int) pitch - (int) _drag_note->note ();
		if (dt != _drag_dt || dp != _drag_dp) {
			_drag_dt = dt;
			_drag_dp = dp;
			queue_draw ();
		}
	}
	return true;
}

bool
ScoreView::on_button_release_event (GdkEventButton* ev)
{
	if (ev->button == 1 && _lasso) {
		_lasso = false;
		bool const moved = std::fabs (_lasso_x1 - _lasso_x0) > 3 || std::fabs (_lasso_y1 - _lasso_y0) > 3;
		if (!_lasso_add) {
			_selection.clear ();
			_anchor.reset ();
		}
		if (moved) {
			double const x0 = std::min (_lasso_x0, _lasso_x1), x1 = std::max (_lasso_x0, _lasso_x1);
			double const y0 = std::min (_lasso_y0, _lasso_y1), y1 = std::max (_lasso_y0, _lasso_y1);
			for (auto const& h : _hits) {
				if (h.x1 >= x0 && h.x0 <= x1 && h.y1 >= y0 && h.y0 <= y1) {
					_selection.insert (h.note);
					_anchor = h.note;
				}
			}
		}
		queue_draw ();
		return true;
	}
	if (ev->button != 1 || !_drag_note) {
		return false;
	}
	NotePtr const grabbed = _drag_note;
	_drag_note.reset ();

	if (!_dragging || (_drag_dt == 0 && _drag_dp == 0)) {
		_dragging = false;
		return true;
	}
	_dragging = false;

	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history) {
		return true;
	}

	/* all moved notes must stay inside the region and the MIDI range */
	for (auto const& n : _selection) {
		int64_t const t = note_tick (n) + _drag_dt;
		int const     p = n->note () + _drag_dp;
		if (t < _r_start || t >= _r_end || p < 0 || p > 127) {
			queue_draw ();
			return true;
		}
	}

	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("move notes"));
	for (auto const& n : _selection) {
		if (_drag_dt) {
			Beats const start = _region->absolute_time_to_source_beats (timepos_t (Beats::ticks (_origin + note_tick (n) + _drag_dt)));
			cmd->change (n, MidiModel::NoteDiffCommand::StartTime, start);
		}
		if (_drag_dp) {
			cmd->change (n, MidiModel::NoteDiffCommand::NoteNumber, (uint8_t) (n->note () + _drag_dp));
		}
	}
	_drag_dt = 0;
	_drag_dp = 0;
	model->apply_diff_command_as_commit (*_history, cmd);
	play (grabbed);
	rebuild ();
	return true;
}

void
ScoreView::set_selection_length (int64_t len)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty () || len <= 0) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("change note length"));
	for (auto const& n : _selection) {
		int64_t const l = std::min (len, std::max<int64_t> (grid / 4, _r_end - note_tick (n)));
		cmd->change (n, MidiModel::NoteDiffCommand::Length, Beats::ticks (l));
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	rebuild ();
}

void
ScoreView::set_insert_length (int64_t len)
{
	if (_insert_len == len) {
		return;
	}
	bool const starts = _insert_len <= 0 && len > 0;
	_insert_len = len;
	if (starts) {
		reset_cursor ();
	}
	if (len <= 0) {
		clear_hover ();
		_chord_tick = -1;
	}
	queue_draw ();
}

void
ScoreView::clear_hover ()
{
	if (_hover) {
		_hover = false;
		queue_draw ();
	}
}

bool
ScoreView::on_leave_notify_event (GdkEventCrossing*)
{
	clear_hover ();
	return false;
}

void
ScoreView::update_hover (double x, double y)
{
	bool    on      = false;
	int64_t tick    = 0;
	uint8_t pitch   = 0;
	size_t  b;

	if (_insert_len > 0 && _region && pitch_at (x, y, b, pitch)) {
		tick = b * _bar_len + snap_time (time_in_bar (_bars[b], x));
		on   = tick >= _r_start && tick < _r_end;
		/* over a note head a click selects it: no preview */
		for (auto const& h : _hits) {
			if (x >= h.x0 && x <= h.x1 && y >= h.y0 && y <= h.y1) {
				on = false;
				break;
			}
		}
	}

	if (on != _hover || (on && (tick != _hover_tick || pitch != _hover_pitch))) {
		_hover       = on;
		_hover_tick  = tick;
		_hover_pitch = pitch;
		queue_draw ();
	}
}

void
ScoreView::draw_hover (Cairo::RefPtr<Cairo::Context> cr)
{
	if (!_hover || _dragging || _insert_len <= 0) {
		return;
	}
	double x, y;
	if (!position_of (_hover_tick, _hover_pitch, x, y)) {
		return;
	}
	size_t const  b   = _hover_tick / _bar_len;
	Bar const&    bar (_bars[b]);
	System const& sys (_systems[bar.system]);

	/* the written value of the insert length: plain or dotted, tuplets
	 * as the next longer plain value */
	static const int64_t values[] = { whole, half, quarter, eighth, grid };
	int64_t const len    = std::min (_insert_len, _r_end - _hover_tick);
	int64_t       base   = grid;
	bool          dotted = false;
	for (auto v : values) {
		if (len == v || len == v * 3 / 2) {
			base   = v;
			dotted = len != v;
			break;
		}
		if (v >= len) {
			base = v;
		}
	}

	double const sp     = _sp;
	double const line_w = std::max (1., sp * 0.13);
	double const stem_w = std::max (1., sp * 0.12);
	double const headw  = glyph_width (cr, NoteheadBlack);

	int d, alt = 0, st = 0;
	uint32_t head = base >= whole ? NoteheadWhole : (base >= half ? NoteheadHalf : NoteheadBlack);
	if (_percussion) {
		uint32_t h;
		drum_position (_hover_pitch, d, h);
		if (h != NoteheadBlack) {
			head = h;
		}
	} else {
		spell (_hover_pitch, d, alt, fifths_at (b));
		st = _hover_pitch >= 60 ? 0 : 1;
	}
	int const    ref    = _percussion ? bottom_line (0) : bottom_line (st);
	double const bottom = staff_y (sys, st) + 4 * sp;
	auto y_of = [&] (int dd) { return bottom - (dd - ref) * sp / 2.; };

	cr->save ();
	set_voice_color (cr, 0, 0.6);

	/* ledger lines */
	cr->set_line_width (line_w);
	for (int dd = ref - 2; dd >= d; dd -= 2) {
		cr->move_to (x - sp * 0.4, y_of (dd));
		cr->line_to (x + headw + sp * 0.4, y_of (dd));
	}
	for (int dd = ref + 10; dd <= d; dd += 2) {
		cr->move_to (x - sp * 0.4, y_of (dd));
		cr->line_to (x + headw + sp * 0.4, y_of (dd));
	}
	cr->stroke ();

	/* accidental, when out of the key */
	if (!_percussion && alt != key_alter (((d % 7) + 7) % 7, fifths_at (b))) {
		uint32_t const g = alt > 0 ? AccSharp : (alt < 0 ? AccFlat : AccNatural);
		draw_glyph (cr, g, x - sp * 0.3 - glyph_width (cr, g), y);
	}

	draw_glyph (cr, head, x, y);

	if (dotted) {
		bool const on_line = ((d - ref) % 2) == 0;
		draw_glyph (cr, AugDot, x + headw + sp * 0.35, y - (on_line ? sp / 2 : 0));
	}

	/* stem and flag */
	if (base < whole) {
		double const middle = bottom - 2 * sp;
		/* drums: feet (kick, pedal hi-hat) stems down */
		bool const   up     = _percussion ? !(_hover_pitch == 35 || _hover_pitch == 36 || _hover_pitch == 44) : d < ref + 4;
		double const sx     = up ? x + headw - stem_w / 2 : x + stem_w / 2;
		double const y1     = up ? std::min (y - 3.5 * sp, middle) : std::max (y + 3.5 * sp, middle);
		cr->set_line_width (stem_w);
		cr->move_to (sx, y);
		cr->line_to (sx, y1);
		cr->stroke ();
		if (base <= eighth) {
			uint32_t const flag = base == eighth ? (up ? Flag8thUp : Flag8thDown) : (up ? Flag16thUp : Flag16thDown);
			draw_glyph (cr, flag, sx - stem_w / 2, y1);
		}
	}

	cr->restore ();
}

/* ---- note input cursor ---- */

void
ScoreView::reset_cursor ()
{
	/* MuseScore: input starts at the selected note (the next entry replaces it) */
	NotePtr first;
	int64_t ft = 0;
	for (auto const& n : _selection) {
		int64_t const t = note_tick (n);
		if (!first || t < ft || (t == ft && n->note () > first->note ())) {
			first = n;
			ft    = t;
		}
	}
	_chord_tick = -1;
	if (first) {
		_last_pitch = first->note ();
		set_cursor (ft, staff_of (first->note ()));
		return;
	}
	if (_cursor < _r_start || _cursor > _r_end) {
		set_cursor (_r_start, 0);
	} else {
		ensure_visible (_cursor);
		queue_draw ();
	}
}

void
ScoreView::set_cursor (int64_t tick, int staff)
{
	_cursor       = std::max (_r_start, std::min (_r_end, tick));
	_cursor_staff = staff;
	ensure_visible (std::min (_cursor, std::max (_r_start, _r_end - 1)));
	queue_draw ();
}

void
ScoreView::draw_cursor (Cairo::RefPtr<Cairo::Context> cr)
{
	if (!in_input () || _cursor < 0 || _bars.empty () || _r_end <= _r_start) {
		return;
	}
	int const st = _percussion ? 0 : _cursor_staff;
	double    x, y;
	if (_cursor < _r_end) {
		if (!position_of (_cursor, st == 0 ? 71 : 50, x, y)) {
			return;
		}
	} else {
		/* past the last note: at the end of the region */
		size_t const b = std::min<size_t> (_bars.size () - 1, (_r_end - 1) / _bar_len);
		Bar const&   bar (_bars[b]);
		x = bar.x + (bar.width - _sp * 1.6) * _systems[bar.system].stretch;
	}
	size_t const  b   = std::min<size_t> (_bars.size () - 1, std::max<int64_t> (0, std::min (_cursor, _r_end - 1)) / _bar_len);
	System const& sys (_systems[_bars[b].system]);
	double const  top   = staff_y (sys, st);
	double const  headw = glyph_width (cr, NoteheadBlack);

	/* MuseScore: the voice colour at 50/255 with a solid left edge 0.14 sp wide */
	double const cx = x - _sp * 0.35;
	double const cy = top - _sp;
	double const cw = headw + _sp * 0.7;
	double const ch = 6 * _sp;
	cr->save ();
	cr->rectangle (cx, cy, cw, ch);
	set_voice_color (cr, 0, 50. / 255.);
	cr->fill ();
	cr->rectangle (cx, cy, std::max (1., _sp * 0.14), ch);
	set_voice_color (cr, 0);
	cr->fill ();
	cr->restore ();
}

void
ScoreView::ensure_visible (int64_t tick)
{
	if (_bars.empty () || _systems.empty () || tick < 0) {
		return;
	}
	Gtk::Viewport* vp = dynamic_cast<Gtk::Viewport*> (get_parent ());
	if (!vp) {
		return;
	}
	size_t const  b = std::min<size_t> (_bars.size () - 1, tick / _bar_len);
	System const& sys (_systems[_bars[b].system]);
	Gtk::Adjustment* adj = vp->get_vadjustment ();
	double const y0   = sys.y;
	double const y1   = sys.y + system_height ();
	double const page = adj->get_page_size ();
	if (y0 < adj->get_value ()) {
		adj->set_value (y0);
	} else if (y1 > adj->get_value () + page) {
		adj->set_value (std::max (0., std::min (y1 - page, adj->get_upper () - page)));
	}
}

/* ---- entry ---- */

void
ScoreView::enter_letter (int letter, bool add_to_chord)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (_percussion || !model || !_history) {
		return;
	}

	if (!in_input ()) {
		/* MuseScore: a letter gives the selected notes that pitch name, in the nearest octave */
		if (_selection.empty ()) {
			return;
		}
		MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("change pitch"));
		for (auto const& n : _selection) {
			int const f = fifths_at (std::max<int64_t> (0, note_tick (n)) / _bar_len);
			int const p = nearest_letter_pitch (letter, f, n->note ());
			if (p >= 0) {
				cmd->change (n, MidiModel::NoteDiffCommand::NoteNumber, (uint8_t) p);
			}
		}
		model->apply_diff_command_as_commit (*_history, cmd);
		play_selection ();
		rebuild ();
		return;
	}

	if (add_to_chord && _chord_tick >= 0) {
		/* Shift+letter: the next such note above the chord */
		int const f = fifths_at (_chord_tick / _bar_len);
		int       p = -1;
		for (int o = -1; o <= 9 && p < 0; ++o) {
			int const q = (o + 1) * 12 + natural_pc[letter] + key_alter (letter, f);
			if (q > _chord_top && q <= 127) {
				p = q;
			}
		}
		if (p < 0) {
			return;
		}
		if (write_note (_chord_tick, _chord_len, p, false)) {
			_chord_top  = p;
			_last_pitch = p;
		}
		return;
	}

	int64_t const tick = std::max (_cursor, _r_start);
	if (tick >= _r_end) {
		return;
	}
	int const ref = _last_pitch >= 0 ? _last_pitch : (_cursor_staff == 0 ? 71 : 50);
	int const p   = nearest_letter_pitch (letter, fifths_at (tick / _bar_len), ref);
	if (p < 0) {
		return;
	}
	int64_t const len = std::min (_insert_len, _r_end - tick);
	if (write_note (tick, len, p, true)) {
		_chord_tick = tick;
		_chord_len  = len;
		_chord_top  = p;
		_last_pitch = p;
		set_cursor (tick + len, staff_of (p));
	}
}

void
ScoreView::enter_rest (int64_t tick, int staff)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || !in_input ()) {
		return;
	}
	tick = std::max (tick, _r_start);
	if (tick >= _r_end) {
		return;
	}
	int64_t const len = std::min (_insert_len, _r_end - tick);

	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("enter rest"));
	int changes;
	{
		MidiModel::ReadLock lm (model->read_lock ());
		changes = clear_span (cmd, *model, tick, len, [this] (NotePtr const& e) { return note_tick (e); },
		                      [&] (NotePtr const& e) { return staff_of (e->note ()) == staff; });
	}
	if (changes) {
		model->apply_diff_command_as_commit (*_history, cmd);
	} else {
		delete cmd;
	}
	_selection.clear ();
	_chord_tick = -1;
	set_cursor (tick + len, staff);
	rebuild ();
}

void
ScoreView::enter_interval (int steps)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (_percussion || !model || !_history || _selection.empty ()) {
		return;
	}
	NotePtr top;
	for (auto const& n : _selection) {
		if (!top || n->note () > top->note ()) {
			top = n;
		}
	}
	int const f = fifths_at (std::max<int64_t> (0, note_tick (top)) / _bar_len);
	int       d, alt;
	spell (top->note (), d, alt, f);
	int const p = diatonic_pitch (d + steps, f);
	if (p < 0 || p > 127) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("add interval"));
	NotePtr n (new Evoral::Note<Beats> (top->channel (), top->time (), top->length (), p, top->velocity ()));
	cmd->add (n);
	model->apply_diff_command_as_commit (*_history, cmd);
	_selection.clear ();
	_selection.insert (n);
	_anchor = n;
	follow_selection_pitch ();
	play (n);
	rebuild ();
}

void
ScoreView::set_accidental (int alter)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (_percussion || !model || !_history || _selection.empty ()) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("accidental"));
	for (auto const& n : _selection) {
		int d, a;
		spell (n->note (), d, a, fifths_at (std::max<int64_t> (0, note_tick (n)) / _bar_len));
		int const p = diatonic_pitch (d, 0) + alter;
		if (p >= 0 && p <= 127 && p != n->note ()) {
			cmd->change (n, MidiModel::NoteDiffCommand::NoteNumber, (uint8_t) p);
		}
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	follow_selection_pitch ();
	play_selection ();
	rebuild ();
}

void
ScoreView::diatonic_transpose (int steps)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (_percussion || !model || !_history || _selection.empty ()) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("transpose"));
	for (auto const& n : _selection) {
		int const f = fifths_at (std::max<int64_t> (0, note_tick (n)) / _bar_len);
		int       d, a;
		spell (n->note (), d, a, f);
		int const p = diatonic_pitch (d + steps, f);
		if (p < 0 || p > 127) {
			delete cmd;
			return;
		}
		cmd->change (n, MidiModel::NoteDiffCommand::NoteNumber, (uint8_t) p);
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	follow_selection_pitch ();
	play_selection ();
	rebuild ();
}

void
ScoreView::add_tie ()
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty ()) {
		return;
	}
	auto tick_of = [this] (NotePtr const& e) { return note_tick (e); };

	if (in_input ()) {
		/* "add tied note": the last entered chord sounds one more note value */
		int64_t end = 0;
		for (auto const& n : _selection) {
			end = std::max (end, note_tick (n) + n->length ().to_ticks ());
		}
		if (end >= _r_end) {
			return;
		}
		int64_t const len = std::min (_insert_len, _r_end - end);
		std::set<int> staves;
		MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("tie"));
		for (auto const& n : _selection) {
			if (note_tick (n) + n->length ().to_ticks () == end) {
				cmd->change (n, MidiModel::NoteDiffCommand::Length, n->length () + Beats::ticks (len));
				staves.insert (staff_of (n->note ()));
			}
		}
		{
			MidiModel::ReadLock lm (model->read_lock ());
			clear_span (cmd, *model, end, len, tick_of, [&] (NotePtr const& e) {
				return !_selection.count (e) && staves.count (staff_of (e->note ()));
			});
		}
		model->apply_diff_command_as_commit (*_history, cmd);
		_chord_tick = -1;
		set_cursor (end + len, _cursor_staff);
		rebuild ();
		return;
	}

	/* tie each selected note to the next one of the same pitch: in MIDI one longer note */
	std::vector<std::pair<int64_t, NotePtr>> const v = region_notes ();
	std::vector<std::pair<int64_t, NotePtr>>       sel;
	for (auto const& tn : v) {
		if (_selection.count (tn.second)) {
			sel.push_back (tn);
		}
	}
	std::set<NotePtr> removed;
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("tie"));
	int changes = 0;
	for (auto const& s : sel) {
		if (removed.count (s.second)) {
			continue;
		}
		int64_t end   = s.first + s.second->length ().to_ticks ();
		bool    first = true;
		for (;;) {
			NotePtr next;
			int64_t nt = 0;
			for (auto const& tn : v) {
				if (tn.second == s.second || removed.count (tn.second) || tn.second->note () != s.second->note ()) {
					continue;
				}
				/* follows the note (a short gap is legato in MIDI) */
				if (tn.first > s.first && tn.first <= end + grid) {
					next = tn.second;
					nt   = tn.first;
					break;
				}
			}
			/* a chain of selected notes ties together */
			if (!next || (!first && !_selection.count (next))) {
				break;
			}
			removed.insert (next);
			cmd->remove (next);
			end   = std::max (end, nt + next->length ().to_ticks ());
			first = false;
		}
		if (!first) {
			cmd->change (s.second, MidiModel::NoteDiffCommand::Length, Beats::ticks (end - s.first));
			++changes;
		}
	}
	if (!changes) {
		delete cmd;
		return;
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	rebuild ();
}

void
ScoreView::scale_selection_length (bool longer)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty ()) {
		return;
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (longer ? _("double length") : _("halve length"));
	for (auto const& n : _selection) {
		int64_t const l  = n->length ().to_ticks ();
		int64_t const nl = longer ? std::min (l * 2, std::max<int64_t> (l, _r_end - note_tick (n))) : std::max (grid / 4, l / 2);
		if (nl != l) {
			cmd->change (n, MidiModel::NoteDiffCommand::Length, Beats::ticks (nl));
		}
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	rebuild ();
}

/* ---- copy, paste, repeat ---- */

void
ScoreView::copy_selection ()
{
	if (_selection.empty ()) {
		return;
	}
	int64_t t0 = INT64_MAX;
	for (auto const& n : _selection) {
		t0 = std::min (t0, note_tick (n));
	}
	_clipboard.clear ();
	for (auto const& n : _selection) {
		Clip c;
		c.dt       = note_tick (n) - t0;
		c.len      = n->length ().to_ticks ();
		c.pitch    = n->note ();
		c.velocity = n->velocity ();
		_clipboard.push_back (c);
	}
}

namespace {

/** write `clip` at `dest`, overwriting the staves it uses; @return the new notes */
template <typename TickOf, typename StaffOf, typename ToSource>
std::set<std::shared_ptr<Evoral::Note<Beats>>>
write_clip (MidiModel::NoteDiffCommand* cmd, MidiModel const& model, int64_t dest, int64_t span, int64_t r_end, uint8_t channel,
            std::vector<std::pair<std::pair<int64_t, int64_t>, std::pair<uint8_t, uint8_t>>> const& clip,
            std::set<std::shared_ptr<Evoral::Note<Beats>>> const& keep, TickOf tick_of, StaffOf staff_of, ToSource to_source)
{
	std::set<int> staves;
	for (auto const& c : clip) {
		staves.insert (staff_of (c.second.first));
	}
	clear_span (cmd, model, dest, std::min (span, r_end - dest), tick_of, [&] (std::shared_ptr<Evoral::Note<Beats>> const& e) {
		return !keep.count (e) && staves.count (staff_of (e->note ()));
	});
	std::set<std::shared_ptr<Evoral::Note<Beats>>> added;
	for (auto const& c : clip) {
		int64_t const t = dest + c.first.first;
		if (t >= r_end) {
			continue;
		}
		int64_t const len = std::min (c.first.second, r_end - t);
		std::shared_ptr<Evoral::Note<Beats>> n (new Evoral::Note<Beats> (channel, to_source (t), Beats::ticks (len), c.second.first, c.second.second));
		cmd->add (n);
		added.insert (n);
	}
	return added;
}

} // namespace

void
ScoreView::paste ()
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _clipboard.empty ()) {
		return;
	}
	/* at the input cursor, or the first selected note (MuseScore pastes at the selection) */
	int64_t dest = -1;
	if (in_input ()) {
		dest = std::max (_cursor, _r_start);
	} else {
		for (auto const& n : _selection) {
			int64_t const t = note_tick (n);
			dest = dest < 0 ? t : std::min (dest, t);
		}
	}
	if (dest < _r_start || dest >= _r_end) {
		return;
	}
	std::vector<std::pair<std::pair<int64_t, int64_t>, std::pair<uint8_t, uint8_t>>> clip;
	int64_t span = 0;
	for (auto const& c : _clipboard) {
		clip.push_back (std::make_pair (std::make_pair (c.dt, c.len), std::make_pair (c.pitch, c.velocity)));
		span = std::max (span, c.dt + c.len);
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("paste"));
	std::set<NotePtr> added;
	{
		MidiModel::ReadLock lm (model->read_lock ());
		added = write_clip (cmd, *model, dest, span, _r_end, _channel, clip, std::set<NotePtr> (),
		                    [this] (NotePtr const& e) { return note_tick (e); },
		                    [this] (uint8_t p) { return staff_of (p); },
		                    [this] (int64_t t) { return _region->absolute_time_to_source_beats (timepos_t (Beats::ticks (_origin + t))); });
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	_selection = added;
	_anchor.reset ();
	if (in_input ()) {
		_chord_tick = -1;
		set_cursor (dest + span, _cursor_staff);
	}
	ensure_visible (dest);
	rebuild ();
}

void
ScoreView::repeat_selection ()
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	if (!model || !_history || _selection.empty ()) {
		return;
	}
	int64_t t0 = INT64_MAX, t1 = 0;
	for (auto const& n : _selection) {
		t0 = std::min (t0, note_tick (n));
		t1 = std::max (t1, note_tick (n) + n->length ().to_ticks ());
	}
	/* played (shortened) notes repeat on the 16th grid, written values as they are */
	int64_t span = t1 - t0;
	if (span % 32) {
		span = ((span + grid - 1) / grid) * grid;
	}
	int64_t const dest = t0 + span;
	if (dest >= _r_end) {
		return;
	}
	std::vector<std::pair<std::pair<int64_t, int64_t>, std::pair<uint8_t, uint8_t>>> clip;
	for (auto const& n : _selection) {
		clip.push_back (std::make_pair (std::make_pair (note_tick (n) - t0, n->length ().to_ticks ()), std::make_pair (n->note (), n->velocity ())));
	}
	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (_("repeat"));
	std::set<NotePtr> added;
	{
		MidiModel::ReadLock lm (model->read_lock ());
		added = write_clip (cmd, *model, dest, span, _r_end, _channel, clip, _selection,
		                    [this] (NotePtr const& e) { return note_tick (e); },
		                    [this] (uint8_t p) { return staff_of (p); },
		                    [this] (int64_t t) { return _region->absolute_time_to_source_beats (timepos_t (Beats::ticks (_origin + t))); });
	}
	model->apply_diff_command_as_commit (*_history, cmd);
	/* the copy is selected, so R repeats on */
	_selection = added;
	_anchor.reset ();
	if (in_input ()) {
		_chord_tick = -1;
		set_cursor (dest + span, _cursor_staff);
	}
	ensure_visible (dest);
	rebuild ();
}

/* ---- keyboard selection ---- */

void
ScoreView::play_selection ()
{
	if (!_track || _selection.empty () || !UIConfiguration::instance ().get_sound_midi_notes ()) {
		return;
	}
	NotePlayer* np = new NotePlayer (_track);
	int         k  = 0;
	for (auto const& n : _selection) {
		if (++k > 8) {
			break;
		}
		np->add (n);
	}
	np->play ();
	/* NotePlayer deletes itself */
}

void
ScoreView::step_chord (int dir, bool extend)
{
	std::vector<std::pair<int64_t, NotePtr>> const v = region_notes ();
	if (v.empty ()) {
		return;
	}

	int64_t ref = -1;
	int     st  = 0;
	int     top = -1;
	for (auto const& tn : v) {
		if (!_selection.count (tn.second)) {
			continue;
		}
		/* the selected note farthest in that direction (the top one of its chord) */
		if (ref < 0 || (dir > 0 ? tn.first > ref : tn.first < ref) || (tn.first == ref && tn.second->note () > top)) {
			ref = tn.first;
			top = tn.second->note ();
			st  = staff_of (tn.second->note ());
		}
	}

	int64_t target = -1;
	if (ref < 0) {
		/* nothing selected: the first (last) chord */
		target = dir > 0 ? v.front ().first : v.back ().first;
		st     = staff_of ((dir > 0 ? v.front () : v.back ()).second->note ());
	} else if (dir > 0) {
		for (auto const& tn : v) {
			if (tn.first > ref && staff_of (tn.second->note ()) == st) {
				target = tn.first;
				break;
			}
		}
	} else {
		for (auto i = v.rbegin (); i != v.rend (); ++i) {
			if (i->first < ref && staff_of (i->second->note ()) == st) {
				target = i->first;
				break;
			}
		}
	}
	if (target < 0) {
		return;
	}

	std::set<NotePtr> chord;
	NotePtr           high;
	for (auto const& tn : v) {
		if (tn.first == target && staff_of (tn.second->note ()) == st) {
			chord.insert (tn.second);
			high = tn.second; /* sorted by pitch: the last is the top */
		}
	}
	if (extend) {
		_selection.insert (chord.begin (), chord.end ());
	} else {
		/* MuseScore selects the top note of the next chord */
		_selection.clear ();
		_selection.insert (high);
		_anchor = high;
	}
	if (high) {
		play (high);
	}
	ensure_visible (target);
	queue_draw ();
}

void
ScoreView::step_bar (int dir)
{
	std::vector<std::pair<int64_t, NotePtr>> const v = region_notes ();
	if (v.empty ()) {
		return;
	}
	int64_t ref = -1;
	int     st  = 0;
	for (auto const& tn : v) {
		if (_selection.count (tn.second) && (ref < 0 || (dir > 0 ? tn.first > ref : tn.first < ref))) {
			ref = tn.first;
			st  = staff_of (tn.second->note ());
		}
	}
	int64_t bar = ref < 0 ? (dir > 0 ? -1 : (int64_t) _bars.size ()) : ref / _bar_len;

	/* the first chord of the next bar that has notes, on the same staff if it can */
	for (bar += dir; bar >= 0 && bar < (int64_t) _bars.size (); bar += dir) {
		NotePtr any, same;
		int64_t ta = -1, ts = -1;
		for (auto const& tn : v) {
			if (tn.first / _bar_len != bar) {
				continue;
			}
			if (ta < 0 || tn.first == ta) {
				ta  = tn.first;
				any = tn.second;
			}
			if (staff_of (tn.second->note ()) == st && (ts < 0 || tn.first == ts)) {
				ts   = tn.first;
				same = tn.second;
			}
		}
		NotePtr const n = same ? same : any;
		if (n) {
			_selection.clear ();
			_selection.insert (n);
			_anchor = n;
			play (n);
			ensure_visible (bar * _bar_len);
			queue_draw ();
			return;
		}
	}
}

void
ScoreView::step_in_chord (int dir)
{
	if (_selection.empty ()) {
		return;
	}
	NotePtr cur = (_anchor && _selection.count (_anchor)) ? _anchor : *_selection.begin ();
	int64_t const t = note_tick (cur);

	NotePtr next;
	for (auto const& tn : region_notes ()) {
		if (tn.first != t || tn.second == cur) {
			continue;
		}
		int const p = tn.second->note ();
		if (dir > 0 ? p > cur->note () && (!next || p < next->note ()) : p < cur->note () && (!next || p > next->note ())) {
			next = tn.second;
		}
	}
	if (!next) {
		return;
	}
	_selection.clear ();
	_selection.insert (next);
	_anchor = next;
	play (next);
	queue_draw ();
}

void
ScoreView::select_range (NotePtr const& a, NotePtr const& b)
{
	int64_t const ta = note_tick (a), tb = note_tick (b);
	int64_t const lo = std::min (ta, tb), hi = std::max (ta, tb);
	int const     s0 = std::min (staff_of (a->note ()), staff_of (b->note ()));
	int const     s1 = std::max (staff_of (a->note ()), staff_of (b->note ()));
	_selection.clear ();
	for (auto const& tn : region_notes ()) {
		int const s = staff_of (tn.second->note ());
		if (tn.first >= lo && tn.first <= hi && s >= s0 && s <= s1) {
			_selection.insert (tn.second);
		}
	}
	queue_draw ();
}

void
ScoreView::select_all ()
{
	_selection.clear ();
	for (auto const& tn : region_notes ()) {
		_selection.insert (tn.second);
	}
	_anchor.reset ();
	queue_draw ();
}

/* ---- status bar, zoom, toolbar ---- */

namespace {

std::string
duration_name (int64_t len)
{
	struct V { int64_t ticks; const char* name; };
	static const V values[] = {
		{ 7680, N_("Whole") }, { 3840, N_("Half") }, { 1920, N_("Quarter") },
		{ 960, N_("Eighth") }, { 480, N_("16th") }, { 240, N_("32nd") },
	};
	for (auto const& v : values) {
		if (len == v.ticks) {
			return _(v.name);
		}
		if (len == v.ticks * 3 / 2) {
			return string_compose (_("Dotted %1"), _(v.name));
		}
		if (len == v.ticks * 2 / 3) {
			return string_compose (_("%1 triplet"), _(v.name));
		}
	}
	if (len == 384) {
		return _("16th quintuplet");
	}
	return string_compose (_("%1 beats"), PBD::to_string (len / 1920.).substr (0, 5));
}

/** "2", "2.5": a beat number as MuseScore shows it */
std::string
beat_string (double beat)
{
	char buf[32];
	snprintf (buf, sizeof (buf), "%.3f", beat);
	std::string s (buf);
	while (!s.empty () && s.back () == '0') {
		s.pop_back ();
	}
	if (!s.empty () && s.back () == '.') {
		s.pop_back ();
	}
	return s;
}

} // namespace

std::string
ScoreView::status_text () const
{
	if (!_region || _bars.empty ()) {
		return std::string ();
	}
	auto where = [&] (int64_t t) {
		int64_t const bar = std::max<int64_t> (0, t) / _bar_len;
		double const  beat = 1. + (double) (std::max<int64_t> (0, t) - bar * _bar_len) / beat_ticks ();
		return string_compose (_("Measure: %1; Beat: %2"), _first_bar + bar, beat_string (beat));
	};

	if (_mark_sel) {
		for (auto const& d : _dyns) {
			if (!_mark_sel_pin && d.tick == _mark_sel_tick) {
				return string_compose (_("Dynamic; Type: %1; Velocity: %2; %3"), dynamic_text ((Dynamic) d.level), dynamic_velocity ((Dynamic) d.level), where (d.tick));
			}
		}
		for (auto const& h : _hairpins) {
			if (_mark_sel_pin && h.start == _mark_sel_tick) {
				return string_compose (_("Hairpin; %1; Start: %2; End: %3"), h.cresc ? _("Crescendo") : _("Diminuendo"), where (h.start), where (h.end));
			}
		}
	}

	if (_selection.size () == 1) {
		NotePtr const n = *_selection.begin ();
		int64_t const t = note_tick (n);
		std::string pitch;
		if (_percussion) {
			pitch = string_compose (_("drum %1"), (int) n->note ());
		} else {
			int d, alt;
			spell (n->note (), d, alt, fifths_at (std::max<int64_t> (0, t) / _bar_len));
			int const oct = (int) floor (d / 7.);
			pitch = std::string (1, "CDEFGAB"[d - oct * 7]) + (alt > 0 ? "♯" : (alt < 0 ? "♭" : "")) + PBD::to_string (oct);
		}
		/* MuseScore: "Note; Pitch: E4; Duration: Quarter; ... Measure: 2; Beat: 1" */
		return string_compose (_("Note; Pitch: %1; Duration: %2; Velocity: %3; %4"),
		                       pitch, duration_name (n->length ().to_ticks ()), (int) n->velocity (), where (t));
	}
	if (_selection.size () > 1) {
		return string_compose (_("List selection; %1 notes"), _selection.size ());
	}
	if (in_input ()) {
		return string_compose (_("Note input; Duration: %1; %2"), duration_name (_insert_len), where (_cursor));
	}
	return _("Press N to enter notes, click a note to select it");
}

void
ScoreView::set_page_view (bool yn)
{
	if (_page_view != yn) {
		_page_view = yn;
		layout ();
		StatusChanged ();
	}
}

int
ScoreView::zoom_percent () const
{
	return (int) lrint (100. * _sp / (9. * UIConfiguration::instance ().get_ui_scale ()));
}

void
ScoreView::zoom_step (int dir)
{
	set_staff_space (dir > 0 ? _sp * 1.1 : _sp / 1.1);
}

void
ScoreView::rest_or_delete ()
{
	if (in_input ()) {
		enter_rest (_cursor, _cursor_staff);
	} else if (!remove_selected_mark ()) {
		delete_selection ();
	}
}

/* ---- dynamics ---- */

uint32_t
ScoreView::dynamic_glyph (Dynamic d)
{
	static const uint32_t g[N_DYNAMICS] = { DynamicPPP, DynamicPP, DynamicP, DynamicMP, DynamicMF, DynamicF, DynamicFF, DynamicFFF, DynamicSFZ, DynamicFP };
	return g[std::max (0, std::min ((int) N_DYNAMICS - 1, (int) d))];
}

const char*
ScoreView::dynamic_text (Dynamic d)
{
	static const char* t[N_DYNAMICS] = { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff", "sfz", "fp" };
	return t[std::max (0, std::min ((int) N_DYNAMICS - 1, (int) d))];
}

int
ScoreView::dynamic_velocity (Dynamic d)
{
	/* MuseScore's velocities (fp: the forte note) */
	static const int v[N_DYNAMICS] = { 16, 33, 49, 64, 80, 96, 112, 126, 112, 96 };
	return v[std::max (0, std::min ((int) N_DYNAMICS - 1, (int) d))];
}

std::string
ScoreView::marks_key () const
{
	return std::string (X_("score-dynamics ")) + (_region ? _region->id ().to_s () : std::string ());
}

int64_t
ScoreView::source_tick (int64_t t) const
{
	return _region->absolute_time_to_source_beats (timepos_t (Beats::ticks (_origin + t))).to_ticks ();
}

int64_t
ScoreView::view_tick (int64_t s) const
{
	return _region->source_beats_to_absolute_beats (Beats::ticks (s)).to_ticks () - _origin;
}

void
ScoreView::load_marks ()
{
	_user_dyns.clear ();
	_user_pins.clear ();
	_user_marks = false;
	GUIObjectState* gs = gui_state ();
	if (!_region || !gs) {
		return;
	}
	/* "d <tick> <dynamic> ... h <start> <end> <cresc> ..." */
	std::istringstream is (gs->get_string (marks_key (), X_("marks")));
	std::string        kind;
	while (is >> kind) {
		if (kind == "d") {
			DynMark m;
			if (!(is >> m.tick >> m.level)) {
				break;
			}
			if (m.level >= 0 && m.level < N_DYNAMICS) {
				_user_dyns.push_back (m);
			}
		} else if (kind == "h") {
			Hairpin h;
			int     c;
			if (!(is >> h.start >> h.end >> c)) {
				break;
			}
			h.cresc = c != 0;
			if (h.end > h.start) {
				_user_pins.push_back (h);
			}
		} else {
			break;
		}
	}
	_user_marks = !_user_dyns.empty () || !_user_pins.empty ();
}

std::vector<ScoreView::Knot>
ScoreView::velocity_curve (std::vector<DynMark> const& dyns, std::vector<Hairpin> const& pins) const
{
	std::vector<DynMark> d (dyns);
	std::vector<Hairpin> h (pins);
	std::stable_sort (d.begin (), d.end (), [] (DynMark const& a, DynMark const& b) { return a.tick < b.tick; });
	std::stable_sort (h.begin (), h.end (), [] (Hairpin const& a, Hairpin const& b) { return a.start < b.start; });

	/* sfz and fp hold for their chord only */
	int64_t const moment = grid / 2;

	std::vector<Knot> k;
	auto push = [&] (int64_t t, double v, bool ramp) {
		Knot const n = { t, v, ramp };
		k.push_back (n);
	};
	/* one level up or down from a velocity */
	auto step = [] (double v, bool up) {
		int best = MF;
		for (int l = PPP; l <= FFF; ++l) {
			if (std::fabs (dynamic_velocity ((Dynamic) l) - v) < std::fabs (dynamic_velocity ((Dynamic) best) - v)) {
				best = l;
			}
		}
		return (double) dynamic_velocity ((Dynamic) std::max ((int) PPP, std::min ((int) FFF, best + (up ? 1 : -1))));
	};

	double level = -1;
	size_t di = 0, hi = 0;
	while (di < d.size () || hi < h.size ()) {
		if (di < d.size () && (hi >= h.size () || d[di].tick <= h[hi].start)) {
			DynMark const& m (d[di++]);
			switch (m.level) {
			case SFZ:
				push (m.tick, dynamic_velocity (SFZ), false);
				push (m.tick + moment, level, false);
				break;
			case FP:
				push (m.tick, dynamic_velocity (F), false);
				level = dynamic_velocity (P);
				push (m.tick + moment, level, false);
				break;
			default:
				level = dynamic_velocity ((Dynamic) m.level);
				push (m.tick, level, false);
				break;
			}
			continue;
		}
		Hairpin const& p (h[hi++]);
		if (p.end <= p.start) {
			continue;
		}
		/* from the level there (mf before any dynamic) to the next
		 * dynamic, when that follows soon after the hairpin's end
		 * (not an sfz: that falls back), else one level on */
		double const from = level >= 0 ? level : dynamic_velocity (MF);
		double       to   = step (from, p.cresc);
		int64_t      end  = p.end;
		if (di < d.size () && d[di].level != SFZ && d[di].tick <= p.end + beat_ticks ()) {
			to  = dynamic_velocity (d[di].level == FP ? F : (Dynamic) d[di].level);
			end = d[di].tick;
		}
		push (p.start, from, true);
		push (end, to, false);
		level = to;
	}
	std::stable_sort (k.begin (), k.end (), [] (Knot const& a, Knot const& b) { return a.tick < b.tick; });
	return k;
}

double
ScoreView::curve_at (std::vector<Knot> const& k, int64_t t)
{
	auto it = std::upper_bound (k.begin (), k.end (), t, [] (int64_t tt, Knot const& n) { return tt < n.tick; });
	if (it == k.begin ()) {
		return -1;
	}
	--it;
	auto const next = it + 1;
	if (it->ramp && next != k.end () && next->tick > it->tick && it->vel >= 0 && next->vel >= 0) {
		return it->vel + (next->vel - it->vel) * (double) (t - it->tick) / (double) (next->tick - it->tick);
	}
	return it->vel;
}

/* a mark at a chord covers its notes played a little early */
static const int64_t mark_slack = ScoreView::grid / 4;

double
ScoreView::mark_velocity (int64_t tick) const
{
	return curve_at (velocity_curve (_dyns, _hairpins), tick + mark_slack);
}

void
ScoreView::edit_marks (std::string const& name, std::function<void (std::vector<DynMark>&, std::vector<Hairpin>&)> const& change)
{
	std::shared_ptr<MidiModel> model (_region ? _region->model () : std::shared_ptr<MidiModel> ());
	GUIObjectState*            gs = gui_state ();
	if (!model || !_history || !gs) {
		return;
	}

	/* the marks shown: placed ones, else the ones read from the velocities (they stay) */
	std::vector<DynMark> dyns (_dyns);
	std::vector<Hairpin> pins (_hairpins);
	change (dyns, pins);
	std::stable_sort (dyns.begin (), dyns.end (), [] (DynMark const& a, DynMark const& b) { return a.tick < b.tick; });
	std::stable_sort (pins.begin (), pins.end (), [] (Hairpin const& a, Hairpin const& b) { return a.start < b.start; });

	std::ostringstream os;
	for (auto const& d : dyns) {
		os << "d " << source_tick (d.tick) << ' ' << d.level << ' ';
	}
	for (auto const& h : pins) {
		os << "h " << source_tick (h.start) << ' ' << source_tick (h.end) << ' ' << (h.cresc ? 1 : 0) << ' ';
	}
	std::string const after  = os.str ();
	std::string const before = gs->get_string (marks_key (), X_("marks"));
	if (after == before) {
		return;
	}

	/* the notes where the level changes play at the new one. Under placed
	 * marks a note keeps its own difference to the level (accents, a
	 * played line); the first time, the level is set as written (an
	 * accent a little louder) */
	std::vector<Knot> const c0 = velocity_curve (_dyns, _hairpins);
	std::vector<Knot> const c1 = velocity_curve (dyns, pins);

	MidiModel::NoteDiffCommand* cmd = model->new_note_diff_command (name);
	size_t                      changed = 0;
	for (auto const& tn : region_notes ()) {
		int64_t const t  = tn.first + mark_slack;
		double const  v1 = curve_at (c1, t);
		if (v1 < 0) {
			continue;
		}
		double const v0 = curve_at (c0, t);
		if (v0 >= 0 && std::fabs (v1 - v0) < 0.5) {
			continue;
		}
		NotePtr const& n (tn.second);
		double const   v  = (_user_marks && v0 >= 0) ? n->velocity () + v1 - v0 : v1 + (_accents.count (n) ? 24 : 0);
		uint8_t const  nv = (uint8_t) std::max (1, std::min (127, (int) lrint (v)));
		if (nv != n->velocity ()) {
			cmd->change (n, MidiModel::NoteDiffCommand::Velocity, nv);
			++changed;
		}
	}

	_history->begin_reversible_command (name);
	if (changed) {
		model->apply_diff_command_as_subcommand (*_history, cmd);
	} else {
		delete cmd;
	}
	PBD::Command* mc = new ScoreMarksCommand (name, marks_key (), before, after);
	(*mc) ();
	_history->add_command (mc);
	_history->commit_reversible_command ();
}

void
ScoreView::add_dynamic (Dynamic dy)
{
	if (!_region) {
		return;
	}
	/* where: the selected mark, the first selected chord, the input cursor */
	int64_t t;
	if (_mark_sel) {
		t = _mark_sel_tick;
	} else if (!_selection.empty ()) {
		t = INT64_MAX;
		for (auto const& n : _selection) {
			t = std::min (t, note_tick (n));
		}
	} else if (in_input () && _cursor >= 0) {
		t = _cursor;
	} else {
		return;
	}
	if (t < _r_start || t >= _r_end) {
		return;
	}
	int64_t const tol = grid / 2; /* not "near": a macro on Windows */
	edit_marks (string_compose (_("dynamic %1"), dynamic_text (dy)), [&] (std::vector<DynMark>& d, std::vector<Hairpin>& h) {
		d.erase (std::remove_if (d.begin (), d.end (), [&] (DynMark const& m) { return std::abs (m.tick - t) < tol; }), d.end ());
		DynMark const m = { t, (int) dy };
		d.push_back (m);
		/* a hairpin running over it ends there */
		for (auto& p : h) {
			if (p.start < t - tol && p.end > t) {
				p.end = t;
			}
		}
	});
	if (_mark_sel && !_mark_sel_pin) {
		_mark_sel_tick = t;
	}
	queue_draw ();
}

void
ScoreView::add_hairpin (bool cresc)
{
	if (!_region) {
		return;
	}
	std::string const name = cresc ? _("crescendo") : _("diminuendo");

	/* a selected hairpin becomes this kind */
	if (_mark_sel && _mark_sel_pin) {
		int64_t const s = _mark_sel_tick;
		edit_marks (name, [&] (std::vector<DynMark>&, std::vector<Hairpin>& h) {
			for (auto& p : h) {
				if (p.start == s) {
					p.cresc = cresc;
				}
			}
		});
		return;
	}

	if (_selection.empty ()) {
		return;
	}
	/* from the first selected note to the end of the last one */
	int64_t s = INT64_MAX, e = 0;
	for (auto const& n : _selection) {
		int64_t const t = note_tick (n);
		s = std::min (s, t);
		e = std::max (e, t + n->length ().to_ticks ());
	}
	s = std::max (s, _r_start);
	e = std::min (e, _r_end);
	if (e <= s) {
		return;
	}
	edit_marks (name, [&] (std::vector<DynMark>& d, std::vector<Hairpin>& h) {
		/* it leads to a dynamic inside it */
		for (auto const& m : d) {
			if (m.tick > s + grid / 2 && m.tick < e) {
				e = std::min (e, m.tick);
			}
		}
		/* and replaces the hairpins it overlaps */
		h.erase (std::remove_if (h.begin (), h.end (), [&] (Hairpin const& p) { return p.start < e && p.end > s; }), h.end ());
		Hairpin const p = { s, e, cresc };
		h.push_back (p);
	});
}

bool
ScoreView::remove_selected_mark ()
{
	if (!_mark_sel) {
		return false;
	}
	bool const    pin = _mark_sel_pin;
	int64_t const t   = _mark_sel_tick;
	_mark_sel = false;
	edit_marks (pin ? _("remove hairpin") : _("remove dynamic"), [&] (std::vector<DynMark>& d, std::vector<Hairpin>& h) {
		if (pin) {
			h.erase (std::remove_if (h.begin (), h.end (), [&] (Hairpin const& p) { return p.start == t; }), h.end ());
		} else {
			d.erase (std::remove_if (d.begin (), d.end (), [&] (DynMark const& m) { return m.tick == t; }), d.end ());
		}
	});
	queue_draw ();
	return true;
}
