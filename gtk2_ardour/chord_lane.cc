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
#include <cmath>

#include <glibmm/main.h>
#include <ydkmm/cursor.h>
#include <pango/pangocairo.h>

#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "gtkmm2ext/keyboard.h"

#include "temporal/tempo.h"

#include "chord_lane.h"
#include "chord_pads.h"
#include "gui_thread.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace Temporal;

namespace {

void
rgb (cairo_t* cr, uint32_t c, double a = 1.0)
{
	cairo_set_source_rgba (cr, ((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0, (c & 0xff) / 255.0, a);
}

void
rounded (cairo_t* cr, double x, double y, double w, double h, double r)
{
	r = std::min (r, std::min (w, h) / 2);
	cairo_new_sub_path (cr);
	cairo_arc (cr, x + w - r, y + r, r, -M_PI / 2, 0);
	cairo_arc (cr, x + w - r, y + h - r, r, 0, M_PI / 2);
	cairo_arc (cr, x + r, y + h - r, r, M_PI / 2, M_PI);
	cairo_arc (cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
	cairo_close_path (cr);
}

/* a layout of pango markup, clipped to a width (ellipsized) */
void
show_text (cairo_t* cr, Gtk::Widget& w, std::string const& m, char const* font, double x, double cy, double width, uint32_t c, bool centre)
{
	Glib::RefPtr<Pango::Layout> l = w.create_pango_layout ("");
	l->set_markup (m);
	Pango::FontDescription fd (font);
	l->set_font_description (fd);
	l->set_ellipsize (Pango::ELLIPSIZE_END);
	l->set_width ((int) std::max (1.0, width) * PANGO_SCALE);
	int tw, th;
	l->get_pixel_size (tw, th);
	rgb (cr, c);
	cairo_move_to (cr, centre ? x + std::max (0.0, (width - tw) / 2) : x, cy - th / 2.0);
	pango_cairo_show_layout (cr, l->gobj ());
}

const int64_t chord_slop = Beats::PPQN / 16; /* chords starting this close together are the same place */
const int64_t min_len    = Beats::PPQN / 16;

} // namespace

std::vector<ChordLane::ClipChord> ChordLane::_clipboard;
int64_t                          ChordLane::_clip_span = 0;

ChordLane::ChordLane (ChordPads& p)
	: _pads (p)
	, _session (0)
	, _end (Beats::PPQN * 16)
	, _scroll (0, 0, 1, 40, 400, 1)
	, _show (-1)
	, _ppb (48 * UIConfiguration::instance ().get_ui_scale ())
	, _playhead (-1)
	, _sel (-1)
	, _hover (-1)
	, _drag (0)
	, _band_x1 (0)
	, _band_y0 (0)
	, _band_y1 (0)
	, _mouse_x (0)
	, _mouse_in (false)
	, _drag_block (-1)
	, _drag_x0 (0)
	, _drag_delta (0)
	, _dragged (false)
	, _press_in_selection (false)
	, _drop_tick (-1)
{
	add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK
	            | Gdk::ENTER_NOTIFY_MASK | Gdk::SCROLL_MASK | Gdk::KEY_PRESS_MASK | Gdk::FOCUS_CHANGE_MASK);
	set_can_focus (true);
	set_size_request (300, lane_h ());
	_scroll.signal_value_changed ().connect (sigc::mem_fun (*this, &Gtk::Widget::queue_draw));
	std::vector<Gtk::TargetEntry> targets;
	targets.push_back (Gtk::TargetEntry (ChordPads::drag_target (), Gtk::TARGET_SAME_APP));
	drag_dest_set (targets, Gtk::DEST_DEFAULT_DROP | Gtk::DEST_DEFAULT_HIGHLIGHT, Gdk::ACTION_COPY);
	_timer = Glib::signal_timeout ().connect (sigc::mem_fun (*this, &ChordLane::tick_timer), 80);
}

ChordLane::~ChordLane ()
{
	_timer.disconnect ();
}

void
ChordLane::set_session (Session* se)
{
	_connections.drop_connections ();
	_session = se;
	_sel     = -1;
	_drag    = 0;
	_selection.clear ();
	if (_session) {
		_session->harmony ().ChordsChanged.connect (_connections, invalidator (*this), std::bind (&ChordLane::rebuild, this), gui_context ());
		TempoMap::MapChanged.connect (_connections, invalidator (*this), std::bind (&ChordLane::tempo_map_changed, this), gui_context ());
	}
	rebuild ();
}

void
ChordLane::tempo_map_changed ()
{
	TempoMap::fetch ();
	rebuild ();
}

int
ChordLane::lane_h ()
{
	return (int) lrint (84 * UIConfiguration::instance ().get_ui_scale ());
}

int
ChordLane::ruler_h ()
{
	return (int) lrint (20 * UIConfiguration::instance ().get_ui_scale ());
}

void
ChordLane::rebuild ()
{
	_blocks.clear ();
	if (!_session) {
		update_scroll ();
		return;
	}
	for (auto const& e : _session->harmony ().chords ()) {
		Block b;
		b.start   = e.start;
		b.end     = e.start + e.length;
		b.chord   = e.chord;
		b.pitches = ChordTheory::chord_pitches (b.chord);
		_blocks.push_back (b);
	}
	if (_sel >= (int) _blocks.size ()) {
		_sel = -1;
	}
	/* chords that are gone are no longer selected */
	std::set<int64_t> keep;
	for (auto const& b : _blocks) {
		if (_selection.count (b.start)) {
			keep.insert (b.start);
		}
	}
	_selection.swap (keep);
	update_scroll ();
}

void
ChordLane::commit (std::string const& what, std::vector<Block> blocks)
{
	if (!_session) {
		return;
	}
	/* in time order; one chord per place (the later one in the list wins) */
	std::stable_sort (blocks.begin (), blocks.end (), [] (Block const& a, Block const& b) { return a.start < b.start; });
	std::vector<ChordTheory::Event> ev;
	for (auto const& b : blocks) {
		if (b.end - b.start < min_len) {
			continue;
		}
		ChordTheory::Event e;
		e.start  = std::max<int64_t> (0, b.start);
		e.length = b.end - e.start;
		e.chord  = b.chord;
		if (!ev.empty () && e.start - ev.back ().start < chord_slop) {
			ev.back () = e;
		} else {
			ev.push_back (e);
		}
	}
	_session->edit_harmony (what, [&ev] (SongHarmony& h) { h.set_chords (ev); });
	rebuild (); /* the signal comes later, the selection is set now */
}

/* ---- scrolling ---- */

void
ChordLane::update_scroll ()
{
	/* some empty bars after the last chord and the end of the song */
	_end = _blocks.empty () ? 0 : _blocks.back ().end;
	if (_session) {
		_end = std::max (_end, _session->current_end ().beats ().to_ticks ());
	}
	_end += 32 * Beats::PPQN;

	const double page = std::max (1, get_width ());
	_scroll.set_upper (16 + (double) _end * _ppb / Beats::PPQN);
	_scroll.set_page_size (std::min (page, _scroll.get_upper ()));
	_scroll.set_page_increment (page * 0.8);
	_scroll.set_step_increment (_ppb);
	_scroll.set_value (std::max (0.0, std::min (_scroll.get_value (), _scroll.get_upper () - _scroll.get_page_size ())));
	_scroll.changed ();
	queue_draw ();
}

void
ChordLane::scroll_to (int64_t tick)
{
	const double x = tick_x (tick);
	if (x < 0 || x > get_width () * 0.8) {
		const double v = _scroll.get_value () + x - get_width () * 0.2;
		_scroll.set_value (std::max (0.0, std::min (v, _scroll.get_upper () - _scroll.get_page_size ())));
	}
}

/** a drag at the edge of the widget goes on beyond it */
void
ChordLane::drag_scroll (double x)
{
	const double by = x < 0 ? x : (x > get_width () ? x - get_width () : 0);
	if (by != 0) {
		const double v = _scroll.get_value () + std::max (-_ppb, std::min (_ppb, by));
		_scroll.set_value (std::max (0.0, std::min (v, _scroll.get_upper () - _scroll.get_page_size ())));
	}
}

void
ChordLane::show_tick (int64_t t)
{
	if (get_width () < 50) {
		_show = t; /* once there is a size */
		return;
	}
	_show = -1;
	int i = -1;
	for (size_t k = 0; k < _blocks.size (); ++k) {
		if (t >= _blocks[k].start && t < _blocks[k].end) {
			i = (int) k;
		}
	}
	select_only (i);
	scroll_to (t);
	queue_draw ();
}

void
ChordLane::on_size_allocate (Gtk::Allocation& a)
{
	Gtk::DrawingArea::on_size_allocate (a);
	update_scroll ();
	if (_show >= 0) {
		show_tick (_show);
	}
}

int64_t
ChordLane::snap (int64_t t, bool fine) const
{
	t = std::max<int64_t> (0, t);
	if (fine) { /* a sixteenth with Shift */
		const int64_t g = Beats::PPQN / 4;
		return ((t + g / 2) / g) * g;
	}
	/* the beats of the time signature */
	TempoMap::SharedPtr tm (TempoMap::use ());
	timepos_t const     pos (Beats::ticks (t));
	BBT_Argument const  bbt (tm->bbt_at (pos));
	const int64_t       lo  = tm->quarters_at (BBT_Argument (bbt.reference (), bbt.round_down_to_beat ())).to_ticks ();
	const int64_t       len = Beats::PPQN * 4 / tm->meter_at (pos).note_value ();
	return t - lo < len / 2 ? lo : lo + len;
}

int
ChordLane::block_at (double x, double y, int& edge) const
{
	edge = 0;
	if (y < ruler_h ()) {
		return -1;
	}
	for (int i = (int) _blocks.size () - 1; i >= 0; --i) {
		const double x0 = tick_x (_blocks[i].start);
		const double x1 = tick_x (_blocks[i].end);
		if (x >= x0 && x < x1) {
			const double grip = std::min (7.0, (x1 - x0) / 4);
			edge              = x < x0 + grip ? -1 : (x >= x1 - grip ? 1 : 0);
			return i;
		}
	}
	return -1;
}

bool
ChordLane::tick_timer ()
{
	int64_t ph = -1;
	if (_session) {
		ph = timepos_t (_session->audible_sample ()).beats ().to_ticks ();
	}
	if (ph != _playhead) {
		_playhead = ph;
		queue_draw ();
	}
	return true;
}

bool
ChordLane::on_expose_event (GdkEventExpose* ev)
{
	cairo_t* cr = gdk_cairo_create (get_window ()->gobj ());
	cairo_rectangle (cr, ev->area.x, ev->area.y, ev->area.width, ev->area.height);
	cairo_clip (cr);
	const double H = get_height ();

	rgb (cr, 0x1e2023);
	cairo_paint (cr);
	/* ruler: bars and beats */
	rgb (cr, 0x2c2f34);
	cairo_rectangle (cr, 0, 0, get_width (), ruler_h ());
	cairo_fill (cr);
	{
		TempoMap::SharedPtr tm (TempoMap::use ());
		TempoMapPoints      grid;
		tm->get_grid (grid, tm->superclock_at (Beats::ticks (std::max<int64_t> (0, x_tick (0) - Beats::PPQN * 4))), tm->superclock_at (Beats::ticks (std::max<int64_t> (0, x_tick (get_width ())))), 0);
		for (auto const& p : grid) {
			const double x   = std::floor (tick_x (p.beats ().to_ticks ())) + 0.5;
			const bool   bar = p.bbt ().is_bar ();
			rgb (cr, bar ? 0x4c5158 : 0x33363b);
			cairo_move_to (cr, x, bar ? 4 : ruler_h () - 6);
			cairo_line_to (cr, x, H);
			cairo_set_line_width (cr, 1);
			cairo_stroke (cr);
			if (bar) {
				show_text (cr, *this, std::to_string (p.bbt ().bars), "Sans 8", x + 3, ruler_h () / 2.0, 40, 0x9aa3ad, false);
			}
		}
	}

	/* the chords */
	const double top = ruler_h () + 5, bh = H - ruler_h () - 10;
	for (size_t i = 0; i < _blocks.size (); ++i) {
		Block const& b  = _blocks[i];
		int64_t      s  = b.start, e = b.end;
		if (_dragged && drags ((int) i)) {
			if (_drag == 1) {
				s += _drag_delta;
				e += _drag_delta;
			} else if (_drag == 2) {
				s = std::min (e - Beats::PPQN / 4, s + _drag_delta);
			} else if (_drag == 3) {
				e = std::max (s + Beats::PPQN / 4, e + _drag_delta);
			}
		}
		const double x0 = tick_x (s) + 1, x1 = tick_x (e) - 1;
		if (x1 < 0 || x0 > get_width ()) {
			continue;
		}
		const bool   sel = is_sel ((int) i);
		cairo_pattern_t* g = cairo_pattern_create_linear (0, top, 0, top + bh);
		const uint32_t   c0 = sel ? 0x6b7fa0 : ((int) i == _hover ? 0x585c63 : 0x4d5056);
		const uint32_t   c1 = sel ? 0x55688a : ((int) i == _hover ? 0x4a4e54 : 0x404348);
		cairo_pattern_add_color_stop_rgb (g, 0, ((c0 >> 16) & 0xff) / 255.0, ((c0 >> 8) & 0xff) / 255.0, (c0 & 0xff) / 255.0);
		cairo_pattern_add_color_stop_rgb (g, 1, ((c1 >> 16) & 0xff) / 255.0, ((c1 >> 8) & 0xff) / 255.0, (c1 & 0xff) / 255.0);
		const double bw = std::max (3.0, x1 - x0);
		rounded (cr, x0, top, bw, bh, std::min (5.0, bw / 3));
		cairo_set_source (cr, g);
		cairo_fill_preserve (cr);
		cairo_pattern_destroy (g);
		rgb (cr, sel ? 0xc9d6ea : 0x6a6f77);
		cairo_set_line_width (cr, sel ? 1.5 : 1);
		cairo_stroke (cr);
		/* narrow blocks (short chords, or every hit of a drum region) stay plain tiles:
		 * grips and text only where they fit, never a row of ellipses */
		if (bw >= 24) {
			/* grips at the ends */
			rgb (cr, 0xffffff, 0.18);
			cairo_rectangle (cr, x0 + 2, top + bh / 2 - 8, 2, 16);
			cairo_rectangle (cr, x1 - 4, top + bh / 2 - 8, 2, 16);
			cairo_fill (cr);
		}
		if (bw < 30) {
			continue;
		}
		show_text (cr, *this, ChordPads::chord_markup (b.chord), "Sans Bold 12", x0 + 6, top + bh / 2 - 6, x1 - x0 - 12, 0xffffff, true);
		if (bw < 48) {
			continue;
		}
		/* the notes, small */
		std::string nn;
		for (int p : b.pitches) {
			nn += (nn.empty () ? "" : " ") + std::string (ChordPads::pc_name (p % 12));
		}
		show_text (cr, *this, Glib::Markup::escape_text (nn), "Sans 8", x0 + 6, top + bh - 12, x1 - x0 - 12, 0xb4bbc4, true);
	}

	/* the rubber band */
	if (_drag == 5 && _dragged) {
		const double x = std::min (_drag_x0, _band_x1) - _scroll.get_value (), w = std::abs (_band_x1 - _drag_x0);
		const double y = std::max ((double) ruler_h (), std::min (_band_y0, _band_y1));
		const double h = std::min (H, std::max (_band_y0, _band_y1)) - y;
		cairo_rectangle (cr, x + 0.5, y + 0.5, w, h);
		rgb (cr, 0x4a90e2, 0.2);
		cairo_fill_preserve (cr);
		rgb (cr, 0x7fb2ee);
		cairo_set_line_width (cr, 1);
		cairo_stroke (cr);
	}

	/* where a dragged pad would land */
	if (_drop_tick >= 0) {
		const double x = tick_x (_drop_tick);
		rgb (cr, 0x4a90e2, 0.35);
		cairo_rectangle (cr, x, top, tick_x (_drop_tick + _pads.length ().to_ticks ()) - x, bh);
		cairo_fill (cr);
		rgb (cr, 0x4a90e2);
		cairo_rectangle (cr, x - 1, ruler_h (), 2, H - ruler_h ());
		cairo_fill (cr);
	}

	if (_blocks.empty ()) {
		show_text (cr, *this, std::string ("<i>") + _("Drag pads or chords of the circle here") + "</i>", "Sans 10", tick_x (0) + 10,
		      ruler_h () + (H - ruler_h ()) / 2, 400, 0x7c838c, false);
	}

	/* the playhead */
	if (_playhead >= 0) {
		const double x = std::floor (tick_x (_playhead)) + 0.5;
		rgb (cr, 0xe04040);
		cairo_move_to (cr, x, 0);
		cairo_line_to (cr, x, H);
		cairo_set_line_width (cr, 1.5);
		cairo_stroke (cr);
	}
	cairo_destroy (cr);
	return true;
}

bool
ChordLane::on_button_press_event (GdkEventButton* ev)
{
	grab_focus ();
	if (ev->button != 1 || !_session) {
		return false;
	}
	if (ev->y < ruler_h ()) {
		/* the ruler moves the playhead */
		_session->request_locate (timepos_t (Beats::ticks (snap (x_tick (ev->x), true))).samples ());
		_drag = 4;
		return true;
	}
	int       edge;
	const int b = block_at (ev->x, ev->y, edge);
	if (ev->type == GDK_2BUTTON_PRESS) {
		if (b < 0) {
			/* double-click on empty space: the selected pad goes there */
			insert_chord (ChordPads::pad (_pads.selected ()), snap (x_tick (ev->x), ev->state & GDK_SHIFT_MASK), _pads.length ().to_ticks ());
		}
		return true;
	}
	if (ev->type != GDK_BUTTON_PRESS) {
		return true;
	}
	const bool toggle = ev->state & Gtkmm2ext::Keyboard::PrimaryModifier;
	const bool range  = (ev->state & GDK_SHIFT_MASK) && _sel >= 0 && _sel < (int) _blocks.size ();
	if (b < 0) {
		/* empty space: a rubber band selects the chords it touches (Ctrl: adds to the selection) */
		if (!toggle && !range) {
			_selection.clear ();
			_sel = -1;
		}
		_band_base = _selection;
		_drag      = 5;
		_drag_x0   = _band_x1 = ev->x + _scroll.get_value ();
		_band_y0   = _band_y1 = ev->y;
		_dragged   = false;
	} else if (toggle) {
		if (is_sel (b)) {
			_selection.erase (_blocks[b].start);
		} else {
			_selection.insert (_blocks[b].start);
		}
		_sel = b;
	} else if (range) {
		for (int i = std::min (_sel, b); i <= std::max (_sel, b); ++i) {
			_selection.insert (_blocks[i].start);
		}
	} else if (is_sel (b)) {
		/* a selected chord: the whole selection is dragged */
		_press_in_selection = true;
		_sel                = b;
	} else {
		select_only (b);
	}
	if (b >= 0) {
		_drag       = edge < 0 ? 2 : (edge > 0 ? 3 : 1);
		_drag_block = b;
		_drag_x0    = ev->x + _scroll.get_value ();
		_drag_delta = 0;
		_dragged    = false;
		_pads.play_notes (_blocks[b].pitches);
		ChordPicked ();
	}
	queue_draw ();
	return true;
}

bool
ChordLane::on_motion_notify_event (GdkEventMotion* ev)
{
	_mouse_x  = ev->x;
	_mouse_in = true;
	if (_drag == 4) {
		return true;
	}
	if (_drag) {
		drag_scroll (ev->x);
	}
	const double song_x = ev->x + _scroll.get_value ();
	if (_drag == 5) {
		_band_x1 = song_x;
		_band_y1 = ev->y;
		_dragged = _dragged || std::abs (song_x - _drag_x0) > 3;
		const int64_t a = x_tick (std::min (_drag_x0, _band_x1) - _scroll.get_value ());
		const int64_t z = x_tick (std::max (_drag_x0, _band_x1) - _scroll.get_value ());
		_selection      = _band_base;
		for (size_t i = 0; i < _blocks.size (); ++i) {
			if (_blocks[i].end > a && _blocks[i].start < z) {
				_selection.insert (_blocks[i].start);
				_sel = (int) i;
			}
		}
		queue_draw ();
		return true;
	}
	if (_drag && _drag_block >= (int) _blocks.size ()) {
		/* the notes changed under the drag (undo, recording): give it up */
		_drag       = 0;
		_drag_block = -1;
		_dragged    = false;
	}
	if (_drag && _drag_block >= 0) {
		const bool    fine = ev->state & GDK_SHIFT_MASK;
		const int64_t raw  = (int64_t) ((song_x - _drag_x0) * Beats::PPQN / _ppb);
		Block const&  b    = _blocks[_drag_block];
		int64_t       d;
		if (_drag == 3) {
			d = snap (b.end + raw, fine) - b.end;
		} else {
			d = snap (b.start + raw, fine) - b.start;
			if (_drag == 1) {
				/* none of the dragged chords goes before the start */
				for (size_t i = 0; i < _blocks.size (); ++i) {
					if (drags ((int) i)) {
						d = std::max (d, -_blocks[i].start);
					}
				}
			}
		}
		if (std::abs (song_x - _drag_x0) > 3) {
			_dragged = true;
		}
		if (d != _drag_delta || _dragged) {
			_drag_delta = d;
			queue_draw ();
		}
		return true;
	}
	int       edge;
	const int h = block_at (ev->x, ev->y, edge);
	if (h != _hover) {
		_hover = h;
		queue_draw ();
	}
	Glib::RefPtr<Gdk::Window> w = get_window ();
	if (w) {
		if (h >= 0 && edge) {
			w->set_cursor (Gdk::Cursor (Gdk::SB_H_DOUBLE_ARROW));
		} else if (h >= 0) {
			w->set_cursor (Gdk::Cursor (Gdk::FLEUR));
		} else {
			w->set_cursor ();
		}
	}
	return true;
}

bool
ChordLane::on_button_release_event (GdkEventButton* ev)
{
	if (ev->button != 1) {
		return false;
	}
	_pads.silence ();
	if (_drag && _drag != 4 && _dragged && _drag_delta != 0) {
		apply_drag ();
	} else if (_press_in_selection && !_dragged && _drag_block >= 0 && _drag_block < (int) _blocks.size ()) {
		select_only (_drag_block);
	}
	_press_in_selection = false;
	_drag       = 0;
	_drag_block = -1;
	_dragged    = false;
	queue_draw ();
	return true;
}

bool
ChordLane::on_enter_notify_event (GdkEventCrossing* ev)
{
	_mouse_x  = ev->x;
	_mouse_in = true;
	/* keys go to the chords under the mouse, not to the editor */
	grab_focus ();
	return false;
}

bool
ChordLane::on_leave_notify_event (GdkEventCrossing*)
{
	_mouse_in = false;
	if (_hover >= 0) {
		_hover = -1;
		queue_draw ();
	}
	return false;
}

bool
ChordLane::on_scroll_event (GdkEventScroll* ev)
{
	const bool up = ev->direction == GDK_SCROLL_UP || ev->direction == GDK_SCROLL_LEFT;
	if (!(ev->state & GDK_CONTROL_MASK)) {
		const double v = _scroll.get_value () + (up ? -1 : 1) * get_width () / 8.0;
		_scroll.set_value (std::max (0.0, std::min (v, _scroll.get_upper () - _scroll.get_page_size ())));
		return true;
	}
	/* zoom; the place under the mouse stays there */
	const int64_t at = x_tick (ev->x);
	_ppb = up ? std::min (400.0 * UIConfiguration::instance ().get_ui_scale (), _ppb * 1.25) : std::max (4.0, _ppb / 1.25);
	update_scroll ();
	_scroll.set_value (std::max (0.0, std::min (_scroll.get_value () + tick_x (at) - ev->x, _scroll.get_upper () - _scroll.get_page_size ())));
	return true;
}

bool
ChordLane::on_key_press_event (GdkEventKey* ev)
{
	return handle_key (ev);
}

bool
ChordLane::handle_key (GdkEventKey* ev)
{
	/* the window passes keys here and so does the widget's own handler: one event acts once */
	static guint32 last_time = 0;
	static guint   last_key  = 0;
	if (ev->time == last_time && ev->keyval == last_key && ev->time != 0) {
		return true;
	}
	const guint key  = gdk_keyval_to_lower (ev->keyval);
	const bool  ctrl = ev->state & Gtkmm2ext::Keyboard::PrimaryModifier;
	bool        done = true;
	if ((key == GDK_KEY_Delete || key == GDK_KEY_BackSpace) && !_selection.empty ()) {
		delete_selected ();
	} else if ((key == GDK_KEY_Left || key == GDK_KEY_Right) && !_blocks.empty ()) {
		const int i = _sel < 0 ? (key == GDK_KEY_Left ? (int) _blocks.size () - 1 : 0)
		                       : std::max (0, std::min ((int) _blocks.size () - 1, _sel + (key == GDK_KEY_Left ? -1 : 1)));
		select_only (i);
		scroll_to (_blocks[i].start);
		_pads.play_notes (_blocks[i].pitches);
		ChordPicked ();
		Glib::signal_timeout ().connect_once ([this] () { _pads.silence (); }, 500);
	} else if (key == GDK_KEY_Escape && !_selection.empty ()) {
		_selection.clear ();
	} else if (ctrl && key == GDK_KEY_a) {
		for (auto const& b : _blocks) {
			_selection.insert (b.start);
		}
	} else if (ctrl && (key == GDK_KEY_c || key == GDK_KEY_x) && !_selection.empty ()) {
		copy_selection (_clipboard, _clip_span);
		if (key == GDK_KEY_x) {
			delete_selected ();
		}
	} else if (ctrl && key == GDK_KEY_v && !_clipboard.empty ()) {
		/* like the other editors: at the mouse (onto a chord: from its start), else after the selection,
		 * else at the playhead */
		int64_t at = -1;
		if (_mouse_in) {
			int       edge;
			const int b = block_at (_mouse_x, ruler_h () + 1, edge);
			at          = b >= 0 ? _blocks[b].start : snap (x_tick (_mouse_x), ev->state & GDK_SHIFT_MASK);
		}
		if (at < 0) {
			at = selection_end ();
		}
		if (at < 0) {
			at = _playhead >= 0 ? snap (_playhead, true) : 0;
		}
		paste (_clipboard, _clip_span, at, _("paste chords"));
	} else if (ctrl && key == GDK_KEY_d && !_selection.empty ()) {
		std::vector<ClipChord> c;
		int64_t               span;
		copy_selection (c, span);
		paste (c, span, selection_end (), _("duplicate chords"));
	} else {
		done = false;
	}
	if (done) {
		last_time = ev->time;
		last_key  = ev->keyval;
		queue_draw ();
	}
	/* edit keys with nothing to act on in the lane stay here: passed on, the editor's own
	 * Cut / Delete / Paste took the selected region itself (a whole MIDI region was cut) */
	if (!done && (key == GDK_KEY_Delete || key == GDK_KEY_BackSpace
	              || (ctrl && (key == GDK_KEY_x || key == GDK_KEY_c || key == GDK_KEY_v || key == GDK_KEY_d)))) {
		return true;
	}
	return done;
}

void
ChordLane::select_only (int i)
{
	_selection.clear ();
	if (i >= 0 && i < (int) _blocks.size ()) {
		_selection.insert (_blocks[i].start);
	}
	_sel = i;
}

void
ChordLane::select_starting (int64_t from, int64_t to)
{
	_selection.clear ();
	for (size_t i = 0; i < _blocks.size (); ++i) {
		if (_blocks[i].start >= from - chord_slop && _blocks[i].start < to) {
			_selection.insert (_blocks[i].start);
			_sel = (int) i;
		}
	}
}

int64_t
ChordLane::selection_end () const
{
	int64_t e = -1;
	for (size_t i = 0; i < _blocks.size (); ++i) {
		if (is_sel ((int) i)) {
			e = std::max (e, _blocks[i].end);
		}
	}
	return e;
}

void
ChordLane::copy_selection (std::vector<ClipChord>& out, int64_t& span) const
{
	out.clear ();
	int64_t from = -1, to = -1;
	for (size_t i = 0; i < _blocks.size (); ++i) {
		if (is_sel ((int) i)) {
			from = from < 0 ? _blocks[i].start : std::min (from, _blocks[i].start);
			to   = std::max (to, _blocks[i].end);
		}
	}
	span = std::max<int64_t> (0, to - from);
	for (size_t i = 0; i < _blocks.size (); ++i) {
		if (is_sel ((int) i)) {
			ClipChord c;
			c.off   = _blocks[i].start - from;
			c.len   = _blocks[i].end - _blocks[i].start;
			c.chord = _blocks[i].chord;
			out.push_back (c);
		}
	}
}

void
ChordLane::paste (std::vector<ClipChord> const& clip, int64_t span, int64_t at, std::string const& what)
{
	if (!_session || clip.empty ()) {
		return;
	}
	at = std::max<int64_t> (0, at);
	/* the chords where the pasted ones go are replaced */
	std::vector<Block> nb;
	for (auto const& b : _blocks) {
		if (b.start >= at && b.start < at + span) {
			continue;
		}
		Block k = b;
		if (k.start < at && k.end > at) {
			k.end = at; /* a chord sounding into the pasted ones ends there */
		}
		nb.push_back (k);
	}
	for (auto const& c : clip) {
		Block b;
		b.start = at + c.off;
		b.end   = b.start + c.len;
		b.chord = c.chord;
		nb.push_back (b);
	}
	commit (what, nb);
	select_starting (at, at + span);
	queue_draw ();
}

bool
ChordLane::on_focus_in_event (GdkEventFocus* ev)
{
	Gtkmm2ext::Keyboard::magic_widget_grab_focus ();
	return Gtk::DrawingArea::on_focus_in_event (ev);
}

bool
ChordLane::on_focus_out_event (GdkEventFocus* ev)
{
	Gtkmm2ext::Keyboard::magic_widget_drop_focus ();
	return Gtk::DrawingArea::on_focus_out_event (ev);
}

void
ChordLane::apply_drag ()
{
	if (!_session || _drag_block < 0 || _drag_block >= (int) _blocks.size ()) {
		return;
	}
	std::vector<Block>   moved, rest;
	std::vector<int64_t> keep;
	for (size_t i = 0; i < _blocks.size (); ++i) {
		Block b = _blocks[i];
		if (!drags ((int) i)) {
			rest.push_back (b);
			continue;
		}
		if (_drag == 1) {
			b.start += _drag_delta;
			b.end += _drag_delta;
		} else if (_drag == 2) {
			b.start = std::min (b.end - min_len, b.start + _drag_delta); /* the start moves, the end stays */
		} else {
			b.end = std::max (b.start + min_len, b.end + _drag_delta);
		}
		keep.push_back (b.start);
		moved.push_back (b);
	}
	/* the dragged chords take their place: chords under them go, a chord sounding into them ends there */
	std::vector<Block> nb;
	for (auto b : rest) {
		bool covered = false;
		for (auto const& m : moved) {
			if (b.start >= m.start && b.start < m.end) {
				covered = true;
			} else if (b.start < m.start && b.end > m.start) {
				b.end = m.start;
			}
		}
		if (!covered) {
			nb.push_back (b);
		}
	}
	nb.insert (nb.end (), moved.begin (), moved.end ());
	commit (_drag == 1 ? _("move chords") : _("change chord length"), nb);
	/* the dragged chords stay selected */
	_selection.clear ();
	for (size_t i = 0; i < _blocks.size (); ++i) {
		for (int64_t k : keep) {
			if (std::abs (_blocks[i].start - k) <= chord_slop) {
				_selection.insert (_blocks[i].start);
				_sel = (int) i;
			}
		}
	}
}

void
ChordLane::delete_selected ()
{
	if (!_session || _selection.empty ()) {
		return;
	}
	std::vector<Block> nb;
	int                first = -1;
	for (size_t i = 0; i < _blocks.size (); ++i) {
		if (is_sel ((int) i)) {
			first = first < 0 ? (int) i : first;
		} else {
			nb.push_back (_blocks[i]);
		}
	}
	commit (_("delete chords"), nb);
	/* the next chord gets selected, so Delete can be held */
	select_only (_blocks.empty () ? -1 : std::min (first, (int) _blocks.size () - 1));
	queue_draw ();
}

void
ChordLane::insert_chord (ChordTheory::Chord const& c, int64_t tick, int64_t len)
{
	if (!_session) {
		return;
	}
	tick = std::max<int64_t> (0, tick);
	len  = std::max (min_len, len);
	std::vector<Block> nb;
	bool               replaced = false;
	for (auto const& b : _blocks) {
		if (!replaced && tick >= b.start && tick < b.end) {
			/* dropped onto a chord: it takes that one's place and length */
			Block r = b;
			r.chord  = c;
			nb.push_back (r);
			tick     = b.start;
			replaced = true;
			continue;
		}
		nb.push_back (b);
	}
	if (!replaced) {
		Block b;
		b.start = tick;
		b.end   = tick + len;
		b.chord = c;
		/* it does not run into the next chord; a chord before it ends where it starts */
		for (auto& k : nb) {
			if (k.start > tick) {
				b.end = std::min (b.end, k.start);
			} else if (k.end > tick) {
				k.end = tick;
			}
		}
		nb.push_back (b);
	}
	commit (string_compose (_("add chord %1"), ChordPads::chord_name (c)), nb);
	select_starting (tick, tick + 1);
	scroll_to (tick);
	/* the new chord is selected: Ctrl+C / Ctrl+V must reach the lane now, not the editor
	 * (which would copy the whole region and paste it as a new layer) */
	grab_focus ();
	queue_draw ();
}

void
ChordLane::insert_at_playhead (ChordTheory::Chord const& c, int64_t len)
{
	if (_session) {
		insert_chord (c, snap (timepos_t (_session->audible_sample ()).beats ().to_ticks (), false), len);
	}
}

void
ChordLane::append_chord (ChordTheory::Chord const& c, int64_t len)
{
	int64_t t = 0;
	for (auto const& b : _blocks) {
		t = std::max (t, b.end);
	}
	insert_chord (c, t, len);
}

bool
ChordLane::on_drag_motion (Glib::RefPtr<Gdk::DragContext> const& ctx, int x, int y, guint time)
{
	int64_t t = snap (x_tick (x), false);
	int     edge;
	const int b = block_at (x, std::max (y, ruler_h () + 1), edge);
	if (b >= 0) {
		t = _blocks[b].start;
	}
	if (t != _drop_tick) {
		_drop_tick = t;
		queue_draw ();
	}
	ctx->drag_status (Gdk::ACTION_COPY, time);
	return true;
}

void
ChordLane::on_drag_leave (Glib::RefPtr<Gdk::DragContext> const&, guint)
{
	_drop_tick = -1;
	queue_draw ();
}

void
ChordLane::on_drag_data_received (Glib::RefPtr<Gdk::DragContext> const& ctx, int x, int y, Gtk::SelectionData const& data, guint, guint time)
{
	_drop_tick = -1;
	ChordTheory::Chord c;
	if (data.get_length () <= 0 || !_pads.drag_chord (data.get_data_as_string (), c)) {
		ctx->drag_finish (false, false, time);
		return;
	}
	insert_chord (c, snap (x_tick (x), false), _pads.length ().to_ticks ());
	ctx->drag_finish (true, false, time);
	(void) y;
}
