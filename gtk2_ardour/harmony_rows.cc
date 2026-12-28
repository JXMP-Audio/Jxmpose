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
#include <memory>

#include <ytkmm/menu.h>
#include <ytkmm/stock.h>

#include "canvas/container.h"
#include "canvas/debug.h"
#include "canvas/rectangle.h"
#include "canvas/text.h"

#include "gtkmm2ext/keyboard.h"

#include "ardour/session.h"

#include "temporal/tempo.h"

#include "chord_editor_panel.h"
#include "chord_pads.h"
#include "editor_drag.h"
#include "gui_thread.h"
#include "harmony_rows.h"
#include "mouse_cursors.h"
#include "public_editor.h"
#include "scale_dialog.h"
#include "selection.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace Temporal;
using Gtkmm2ext::Keyboard;

static const int64_t min_len = Beats::PPQN / 16;

HarmonyRows::HarmonyRows (PublicEditor& e, ArdourCanvas::Container* scale_group, ArdourCanvas::Container* chord_group, double height)
	: _editor (e)
	, _session (0)
	, _height (height)
	, _clearing (false)
	, _menu (0)
	, _drag (None)
	, _drag_row (Chords)
	, _drag_x0 (0)
	, _drag_tick (0)
	, _drag_delta (0)
	, _dragged (false)
	, _press_in_selection (false)
{
	_group[Scales] = scale_group;
	_group[Chords] = chord_group;

	for (Row r : { Scales, Chords }) {
		_bar[r] = new ArdourCanvas::Rectangle (_group[r], ArdourCanvas::Rect (0, 0, ArdourCanvas::COORD_MAX, height));
		CANVAS_DEBUG_NAME (_bar[r], r == Scales ? "scale bar" : "chord bar");
		_bar[r]->set_outline (true);
		_bar[r]->set_outline_what (ArdourCanvas::Rectangle::BOTTOM);
		_bar[r]->Event.connect (sigc::bind (sigc::mem_fun (*this, &HarmonyRows::event), r));
		_items[r] = new ArdourCanvas::Container (_group[r]);
		_items[r]->set_ignore_events (true);
	}
	set_colors ();

	/* one selection at a time, so Delete never takes more than what was selected last */
	Selection& s (_editor.get_selection ());
	for (sigc::signal<void>* sig : { &s.TracksChanged, &s.RegionsChanged, &s.TimeChanged, &s.PointsChanged, &s.MarkersChanged }) {
		sig->connect (sigc::mem_fun (*this, &HarmonyRows::clear_selection));
	}
	_editor.ZoomChanged.connect (sigc::mem_fun (*this, &HarmonyRows::redisplay));
}

HarmonyRows::~HarmonyRows ()
{
	delete _menu;
}

void
HarmonyRows::set_session (Session* s)
{
	_connections.drop_connections ();
	_session = s;
	_drag    = None;
	_selected[Scales].clear ();
	_selected[Chords].clear ();
	if (_session) {
		_session->harmony ().ChordsChanged.connect (_connections, invalidator (*this), std::bind (&HarmonyRows::redisplay, this), gui_context ());
		_session->harmony ().ScalesChanged.connect (_connections, invalidator (*this), std::bind (&HarmonyRows::redisplay, this), gui_context ());
		TempoMap::MapChanged.connect (_connections, invalidator (*this), std::bind (&HarmonyRows::tempo_map_changed, this), gui_context ());
	}
	redisplay ();
}

void
HarmonyRows::tempo_map_changed ()
{
	TempoMap::fetch ();
	redisplay ();
}

void
HarmonyRows::set_height (double h)
{
	_height = h;
	for (Row r : { Scales, Chords }) {
		_bar[r]->set_y1 (_bar[r]->y0 () + h);
	}
	redisplay ();
}

void
HarmonyRows::set_colors ()
{
	UIConfiguration& ui (UIConfiguration::instance ());
	_bar[Scales]->set_fill_color (ui.color_mod ("meter bar", "marker bar"));
	_bar[Chords]->set_fill_color (ui.color_mod ("tempo bar", "marker bar"));
	for (Row r : { Scales, Chords }) {
		_bar[r]->set_outline_color (ui.color ("marker bar separator"));
	}
}

/* ---- places ---- */

int64_t
HarmonyRows::tick_at (double x) const
{
	return timepos_t (_editor.pixel_to_sample (std::max (0.0, x))).beats ().to_ticks ();
}

double
HarmonyRows::x_at (int64_t tick) const
{
	return _editor.sample_to_pixel_unrounded (timepos_t (Beats::ticks (tick)).samples ());
}

int64_t
HarmonyRows::place (Row r, int i) const
{
	return r == Chords ? _chords[i].start : _scales[i].tick;
}

int
HarmonyRows::hit (Row r, double x, DragKind& edge) const
{
	edge = Move;
	if (r == Scales) {
		for (int i = (int) _scales.size () - 1; i >= 0; --i) {
			if (x >= x_at (_scales[i].tick) && x < _scale_x1[i]) {
				return i;
			}
		}
		return -1;
	}
	for (int i = (int) _chords.size () - 1; i >= 0; --i) {
		const double x0 = x_at (_chords[i].start);
		const double x1 = x_at (_chords[i].start + _chords[i].length);
		if (x >= x0 && x < x1) {
			const double grip = std::min (6.0, (x1 - x0) / 4);
			edge              = x < x0 + grip ? Left : (x >= x1 - grip ? Right : Move);
			return i;
		}
	}
	return -1;
}

/* ---- drawing ---- */

std::string
HarmonyRows::key_name (MusicalKey const& k)
{
	static const char* const sharps[12] = { "C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B" };
	static const char* const flats[12]  = { "C", "D♭", "D", "E♭", "E", "F", "G♭", "G", "A♭", "A", "B♭", "B" };

	const int pc = ((int) k.root ()) % 12;
	int       root, scale;
	bool      flat = pc == 3 || pc == 8 || pc == 10;
	if (SongHarmony::pads_of_key (k, root, scale)) {
		flat = ChordPads::flat_spelling (root, scale);
	}
	return std::string (flat ? flats[pc] : sharps[pc]) + " " + k.mode_name ();
}

void
HarmonyRows::redisplay ()
{
	_items[Scales]->clear (true);
	_items[Chords]->clear (true);
	_chords.clear ();
	_scales.clear ();
	_scale_x1.clear ();
	if (!_session) {
		return;
	}
	_chords = _session->harmony ().chords ();
	_scales = _session->harmony ().scales ();

	/* what is gone is no longer selected */
	std::set<int64_t> c, s;
	for (auto const& e : _chords) {
		if (_selected[Chords].count (e.start)) {
			c.insert (e.start);
		}
	}
	for (auto const& e : _scales) {
		if (_selected[Scales].count (e.tick)) {
			s.insert (e.tick);
		}
	}
	_selected[Chords].swap (c);
	_selected[Scales].swap (s);

	if (_drag != None && !_selected[_drag_row].count (_drag_tick)) {
		/* what is dragged has gone meanwhile, e.g. by an undo */
		_bar[_drag_row]->ungrab ();
		_drag = None;
	}

	draw_chords ();
	draw_scales ();
}

void
HarmonyRows::draw_chords ()
{
	std::set<int64_t>                     sel (_selected[Chords]);
	std::vector<ChordTheory::Event> const show = any_drag () && _drag_row == Chords ? dragged_chords (&sel) : _chords;

	for (auto const& e : show) {
		const double x0 = std::floor (x_at (e.start));
		const double x1 = std::max (x0 + 2, std::floor (x_at (e.start + e.length)) - 1);
		const bool   on = sel.count (e.start);

		ArdourCanvas::Rectangle* r = new ArdourCanvas::Rectangle (_items[Chords], ArdourCanvas::Rect (x0, 1, x1, _height - 2));
		r->set_corner_radius (std::min (3.0, (x1 - x0) / 3));
		r->set_fill_color (on ? 0x55688aff : 0x4d5056ff);
		r->set_outline_color (on ? 0xc9d6eaff : 0x6a6f77ff);

		if (x1 - x0 < 14) {
			continue;
		}
		int                    root, scale;
		MusicalKey const*      k    = _session->harmony ().key_at (e.start);
		const int              flat = SongHarmony::pads_of_key (*k, root, scale) ? ChordPads::flat_spelling (root, scale) : -1;
		ArdourCanvas::Text*    t    = new ArdourCanvas::Text (_items[Chords]);
		t->set_font_description (UIConfiguration::instance ().get_SmallFont ());
		t->set_color (0xffffffff);
		t->set (ChordPads::chord_name (e.chord, flat));
		t->set_position (ArdourCanvas::Duple (x0 + 4, std::max (0.0, std::floor ((_height - t->height ()) / 2))));
		t->clamp_width (x1 - x0 - 6);
	}
}

void
HarmonyRows::draw_scales ()
{
	std::set<int64_t>              sel (_selected[Scales]);
	std::vector<ScaleChange> const show = any_drag () && _drag_row == Scales ? dragged_scales (&sel) : _scales;

	auto text = [this] (std::string const& s, double x, uint32_t color) {
		ArdourCanvas::Text* t = new ArdourCanvas::Text (_items[Scales]);
		t->set_font_description (UIConfiguration::instance ().get_SmallFont ());
		t->set_color (color);
		t->set (s);
		t->set_position (ArdourCanvas::Duple (x, std::max (0.0, std::floor ((_height - t->height ()) / 2))));
		return t;
	};

	if (show.empty () || show.front ().tick > 0) {
		/* what counts where nothing is set */
		ArdourCanvas::Text* t = text (key_name (*_session->harmony ().key_at (-1)), 6, UIConfiguration::instance ().color ("ruler text"));
		if (!show.empty ()) {
			t->clamp_width (std::max (1.0, x_at (show.front ().tick) - 8));
		}
	}

	std::vector<double> right;
	for (size_t i = 0; i < show.size (); ++i) {
		const double x0  = std::floor (x_at (show[i].tick));
		const double end = i + 1 < show.size () ? std::floor (x_at (show[i + 1].tick)) - 1 : 1e9;
		const bool   on  = sel.count (show[i].tick);

		ArdourCanvas::Rectangle* r = new ArdourCanvas::Rectangle (_items[Scales]);
		ArdourCanvas::Text*      t = text (key_name (*show[i].key), x0 + 5, 0xffffffff);
		const double             x1 = std::max (x0 + 4, std::min (end, std::ceil (x0 + t->width () + 10)));
		t->clamp_width (std::max (1.0, x1 - x0 - 6));
		r->set (ArdourCanvas::Rect (x0, 1, x1, _height - 2));
		r->set_corner_radius (std::min (3.0, (x1 - x0) / 3));
		r->set_fill_color (on ? 0x55688aff : 0x3f6b5cff);
		r->set_outline_color (on ? 0xc9d6eaff : 0x6f9c8cff);
		right.push_back (x1);
	}
	if (!any_drag () || _drag_row != Scales) {
		_scale_x1.swap (right);
	}
}

/* ---- the mouse ---- */

bool
HarmonyRows::event (GdkEvent* ev, Row r)
{
	if (!_session) {
		return false;
	}
	switch (ev->type) {
	case GDK_BUTTON_PRESS:
		return press (&ev->button, r);
	case GDK_2BUTTON_PRESS:
		return double_click (&ev->button, r);
	case GDK_MOTION_NOTIFY:
		motion (&ev->motion, r);
		return true;
	case GDK_BUTTON_RELEASE:
		if (ev->button.button == 1 && _drag != None) {
			release (r);
		}
		return true;
	case GDK_LEAVE_NOTIFY:
		if (_drag == None) {
			_editor.set_canvas_cursor (_editor.cursors ()->selector);
		}
		break;
	default:
		break;
	}
	return false;
}

bool
HarmonyRows::press (GdkEventButton* ev, Row r)
{
	DragKind  edge;
	const int i = hit (r, ev->x, edge);

	/* what is selected in the editor is no longer meant */
	_clearing = true;
	_editor.get_selection ().clear ();
	_clearing = false;
	_selected[r == Chords ? Scales : Chords].clear ();

	std::set<int64_t>& sel (_selected[r]);

	if (Keyboard::is_context_menu_event (ev)) {
		if (i >= 0 && !sel.count (place (r, i))) {
			sel = { place (r, i) };
		}
		const int64_t t = i >= 0 ? place (r, i) : tick_at (ev->x);
		redisplay ();
		popup (ev, r, i, t);
		return true;
	}
	if (ev->button != 1) {
		return true;
	}

	_press_in_selection = false;
	if (i < 0) {
		sel.clear ();
	} else {
		const int64_t at = place (r, i);
		if (ev->state & Keyboard::PrimaryModifier) {
			if (!sel.insert (at).second) {
				sel.erase (at);
			}
		} else if ((ev->state & Keyboard::RangeSelectModifier) && !sel.empty ()) {
			const int64_t a = std::min (*sel.begin (), at), z = std::max (*sel.rbegin (), at);
			for (int k = 0; k < (int) (r == Chords ? _chords.size () : _scales.size ()); ++k) {
				if (place (r, k) >= a && place (r, k) <= z) {
					sel.insert (place (r, k));
				}
			}
		} else if (sel.count (at)) {
			_press_in_selection = true; /* the whole selection may be dragged */
		} else {
			sel = { at };
		}
		if (sel.count (at)) {
			_drag       = edge;
			_drag_row   = r;
			_drag_x0    = ev->x;
			_drag_tick  = at;
			_drag_delta = 0;
			_dragged    = false;
			_bar[r]->grab ();
		}
	}
	redisplay ();
	return true;
}

bool
HarmonyRows::double_click (GdkEventButton* ev, Row r)
{
	if (ev->button != 1) {
		return true;
	}
	if (_drag != None) {
		_bar[_drag_row]->ungrab ();
		_drag = None;
	}
	DragKind      edge;
	const int     i  = hit (r, ev->x, edge);
	timepos_t     pos (_editor.pixel_to_sample (std::max (0.0, ev->x)));
	if (r == Chords) {
		if (i >= 0) {
			ChordEditorWindow::open (_session, _chords[i].start);
		} else {
			add_chord (pos.beats ().to_ticks ());
		}
	} else {
		if (i < 0) {
			_editor.snap_to_with_modifier (pos, (GdkEvent*) ev);
		}
		edit_scale (i >= 0 ? _scales[i].tick : pos.beats ().to_ticks ());
	}
	return true;
}

void
HarmonyRows::motion (GdkEventMotion* ev, Row r)
{
	if (_drag == None) {
		DragKind  edge;
		const int i = hit (r, ev->x, edge);
		MouseCursors const* c (_editor.cursors ());
		_editor.set_canvas_cursor (i < 0 ? c->selector : (edge == Left ? c->left_side_trim : (edge == Right ? c->right_side_trim : c->grabber)));
		return;
	}

	_dragged = _dragged || std::abs (ev->x - _drag_x0) > 3;
	if (!_dragged) {
		return;
	}

	/* the grabbed end goes to the grid, the others by the same distance */
	int64_t from = _drag_tick;
	if (_drag == Right) {
		for (auto const& e : _chords) {
			if (e.start == _drag_tick) {
				from = e.start + e.length;
			}
		}
	}
	timepos_t to (_editor.pixel_to_sample (std::max (0.0, x_at (from) + ev->x - _drag_x0)));
	_editor.snap_to_with_modifier (to, (GdkEvent*) ev);
	int64_t delta = to.beats ().to_ticks () - from;

	if (_drag == Move) {
		delta = std::max (delta, -*_selected[_drag_row].begin ()); /* nothing goes before the start */
	}
	if (delta != _drag_delta) {
		_drag_delta = delta;
		redisplay ();
	}
}

void
HarmonyRows::release (Row r)
{
	_bar[_drag_row]->ungrab ();

	if (any_drag ()) {
		std::set<int64_t> places;
		if (_drag_row == Chords) {
			std::vector<ChordTheory::Event> const c (dragged_chords (&places));
			_selected[Chords] = places;
			const DragKind kind = _drag;
			_drag               = None;
			_session->edit_harmony (kind == Move ? _("move chords") : _("change chord length"), [&c] (SongHarmony& h) { h.set_chords (c); });
		} else {
			std::vector<ScaleChange> const s (dragged_scales (&places));
			_selected[Scales] = places;
			_drag             = None;
			_session->edit_harmony (_("move scale change"), [&s] (SongHarmony& h) { h.set_scales (s); });
		}
	} else if (_press_in_selection && !_dragged) {
		_selected[_drag_row] = { _drag_tick };
	}
	_drag = None;
	redisplay ();
	(void) r;
}

std::vector<ChordTheory::Event>
HarmonyRows::dragged_chords (std::set<int64_t>* places) const
{
	std::vector<ChordTheory::Event> rest, moved;
	if (places) {
		places->clear ();
	}
	for (auto e : _chords) {
		if (!_selected[Chords].count (e.start)) {
			rest.push_back (e);
			continue;
		}
		if (_drag == Move) {
			e.start += _drag_delta;
		} else if (_drag == Left) {
			const int64_t end = e.start + e.length;
			e.start           = std::max<int64_t> (0, std::min (end - min_len, e.start + _drag_delta));
			e.length          = end - e.start;
		} else {
			e.length = std::max (min_len, e.length + _drag_delta);
		}
		if (places) {
			places->insert (e.start);
		}
		moved.push_back (e);
	}
	return SongHarmony::place (rest, moved);
}

std::vector<ScaleChange>
HarmonyRows::dragged_scales (std::set<int64_t>* places) const
{
	std::vector<ScaleChange> rest, moved;
	if (places) {
		places->clear ();
	}
	for (auto s : _scales) {
		if (_selected[Scales].count (s.tick)) {
			s.tick += _drag_delta;
			if (places) {
				places->insert (s.tick);
			}
			moved.push_back (s);
		} else {
			rest.push_back (s);
		}
	}
	/* one on the place of another replaces it (the later one in the list wins) */
	std::vector<ScaleChange> out;
	for (auto const& s : rest) {
		if (std::none_of (moved.begin (), moved.end (), [&s] (ScaleChange const& m) { return m.tick == s.tick; })) {
			out.push_back (s);
		}
	}
	out.insert (out.end (), moved.begin (), moved.end ());
	std::sort (out.begin (), out.end (), [] (ScaleChange const& a, ScaleChange const& b) { return a.tick < b.tick; });
	return out;
}

void
HarmonyRows::popup (GdkEventButton* ev, Row r, int i, int64_t tick)
{
	using namespace Gtk::Menu_Helpers;

	delete _menu;
	_menu = new Gtk::Menu;
	_menu->set_name ("ArdourContextMenu");
	MenuList& items (_menu->items ());

	if (r == Chords) {
		if (i >= 0) {
			items.push_back (MenuElem (_("Edit Chord..."), [this, tick] () { ChordEditorWindow::open (_session, tick); }));
			items.push_back (MenuElem (_("Delete"), [this] () { delete_selected (); }));
		} else {
			items.push_back (MenuElem (_("Add Chord"), [this, tick] () { add_chord (tick); }));
			items.push_back (MenuElem (_("Chord Editor..."), [this, tick] () { ChordEditorWindow::open (_session, tick); }));
		}
	} else {
		if (i < 0) {
			timepos_t pos (Beats::ticks (tick));
			_editor.snap_to_with_modifier (pos, (GdkEvent*) ev);
			tick = pos.beats ().to_ticks ();
		}
		items.push_back (MenuElem (i >= 0 ? _("Edit Scale...") : _("Change Scale Here..."), [this, tick] () { edit_scale (tick); }));
		if (i >= 0) {
			items.push_back (MenuElem (_("Delete"), [this] () { delete_selected (); }));
		}
	}
	_menu->popup (ev->button, ev->time);
}

/* ---- edits ---- */

void
HarmonyRows::clear_selection ()
{
	if (_clearing || (_selected[Scales].empty () && _selected[Chords].empty ())) {
		return;
	}
	_selected[Scales].clear ();
	_selected[Chords].clear ();
	redisplay ();
}

bool
HarmonyRows::delete_selected ()
{
	if (!_session || (_selected[Scales].empty () && _selected[Chords].empty ())) {
		return false;
	}
	const bool                      chords = !_selected[Chords].empty ();
	std::vector<ChordTheory::Event> c;
	std::vector<ScaleChange>        s;
	for (auto const& e : _chords) {
		if (!_selected[Chords].count (e.start)) {
			c.push_back (e);
		}
	}
	for (auto const& e : _scales) {
		if (!_selected[Scales].count (e.tick)) {
			s.push_back (e);
		}
	}
	_session->edit_harmony (chords ? _("delete chords") : _("delete scale change"), [&] (SongHarmony& h) {
		h.set_chords (c);
		h.set_scales (s);
	});
	return true;
}

void
HarmonyRows::add_chord (int64_t tick)
{
	if (!_session) {
		return;
	}
	TempoMap::SharedPtr tm (TempoMap::use ());
	timepos_t const     pos (Beats::ticks (std::max<int64_t> (0, tick)));
	Meter const&        meter (tm->meter_at (pos));
	const int64_t       bar = meter.divisions_per_bar () * Beats::PPQN * 4 / meter.note_value ();
	BBT_Argument const  bbt (tm->bbt_at (pos));

	int64_t start = tm->quarters_at (BBT_Argument (bbt.reference (), bbt.round_down_to_bar ())).to_ticks ();
	int64_t end   = start + bar;

	/* the bar around it, as far as it is free */
	std::vector<ChordTheory::Event> chords (_session->harmony ().chords ());
	for (auto const& e : chords) {
		if (tick >= e.start && tick < e.start + e.length) {
			ChordEditorWindow::open (_session, e.start); /* there is one */
			return;
		}
		if (e.start + e.length <= tick) {
			start = std::max (start, e.start + e.length);
		} else {
			end = std::min (end, e.start);
		}
	}

	/* the chord on the root of the key */
	int root, scale;
	if (!SongHarmony::pads_of_key (*_session->harmony ().key_at (start), root, scale)) {
		root  = ((int) _session->harmony ().key_at (start)->root ()) % 12;
		scale = 0;
	}
	ChordTheory::Event e;
	e.start  = start;
	e.length = end - start;
	e.chord  = ChordTheory::key_chords (root, scale).front ();
	if (e.length < min_len) {
		return;
	}
	chords.push_back (e);
	_session->edit_harmony (_("add chord"), [&chords] (SongHarmony& h) { h.set_chords (chords); });
	ChordEditorWindow::open (_session, start);
}

void
HarmonyRows::edit_scale (int64_t tick)
{
	if (!_session) {
		return;
	}
	std::vector<ScaleChange> scales (_session->harmony ().scales ());
	auto const               at = std::find_if (scales.begin (), scales.end (), [tick] (ScaleChange const& s) { return s.tick == tick; });

	ScaleDialog d (_("Song"));
	d.set (_session->harmony ().key_at (tick));
	d.sensitize_remove (at != scales.end ());
	d.present ();

	switch (d.run ()) {
	case Gtk::RESPONSE_OK: {
		std::unique_ptr<MusicalKey> key (d.get ());
		if (key) {
			_session->edit_harmony (_("change scale"), [&] (SongHarmony& h) { h.set_scale_at (tick, *key); });
		}
		break;
	}
	case Gtk::RESPONSE_REJECT:
		if (at != scales.end ()) {
			scales.erase (at);
			_session->edit_harmony (_("delete scale change"), [&] (SongHarmony& h) { h.set_scales (scales); });
		}
		break;
	default:
		break;
	}
}
