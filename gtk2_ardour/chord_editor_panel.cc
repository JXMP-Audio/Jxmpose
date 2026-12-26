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
#include <bitset>

#include <glibmm/main.h>
#include <ydk/gdkkeysyms.h>

#include "pbd/compose.h"
#include "pbd/error.h"

#include "gtkmm2ext/doi.h"
#include "gtkmm2ext/keyboard.h"

#include "ardour/chord_player.h"
#include "ardour/midi_track.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "widgets/tooltips.h"

#include "ardour_ui.h"
#include "chord_editor_panel.h"
#include "gui_thread.h"
#include "harmony_rows.h"
#include "public_editor.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

ChordEditorPanel::ChordEditorPanel ()
	: _session (0)
	, _lane (_pads)
	, _scrollbar (_lane.adjustment ())
	, _tick (0)
	, _seen_selection (-1)
	, _instrument (InstrumentSelector::ForTrackDefault)
	, _add_track (_("Add MIDI Track"))
{
	_no_player.set_spacing (8);
	_no_player.set_border_width (4);
	_add_track.set_name ("generic button");
	_add_track.signal_clicked.connect (sigc::mem_fun (*this, &ChordEditorPanel::add_track));
	ArdourWidgets::set_tooltip (_add_track, _("Add a MIDI track with a Chord Player and this instrument"));
	_no_player.pack_start (_no_player_label, false, false);
	_no_player.pack_start (_instrument, false, false);
	_no_player.pack_start (_add_track, false, false);
	_no_player.show_all_children ();
	_no_player.set_no_show_all ();

	_scale_note.set_alignment (0.0, 0.5);
	_scale_note.set_padding (4, 2);
	_scale_note.set_no_show_all ();

	_pads.InsertRequested.connect (sigc::mem_fun (*this, &ChordEditorPanel::insert_at_playhead));
	_pads.AppendRequested.connect ([this] (int pad) { _lane.append_chord (ChordPads::pad (pad), _pads.length ().to_ticks ()); });
	_pads.KeyChanged.connect (sigc::mem_fun (*this, &ChordEditorPanel::key_changed));
	_lane.ChordPicked.connect ([this] () { _seen_selection = -1; }); /* also when it was selected already */

	pack_start (_no_player, false, false);
	pack_start (_lane, false, false);
	pack_start (_scrollbar, false, false);
	pack_start (_scale_note, false, false);
	pack_start (_pads, true, true);
	show_all ();
}

ChordEditorPanel::~ChordEditorPanel ()
{
	_timer.disconnect ();
}

void
ChordEditorPanel::set_session (Session* s)
{
	_timer.disconnect ();
	_connections.drop_connections ();
	_pads.set_player (std::shared_ptr<ChordPlayer> ());
	_session        = s;
	_tick           = 0;
	_seen_selection = -1;
	_lane.set_session (s);
	if (_session) {
		_session->harmony ().ScalesChanged.connect (_connections, invalidator (*this), std::bind (&ChordEditorPanel::show_key, this), gui_context ());
		_timer = Glib::signal_timeout ().connect (sigc::mem_fun (*this, &ChordEditorPanel::idle_update), 100);
		find_player ();
		reset_follower ();
		show_key ();
	}
}

void
ChordEditorPanel::show_tick (int64_t t)
{
	_tick = t;
	_lane.show_tick (t);
	_seen_selection = _lane.selected_tick ();
	reset_follower ();
	find_player ();
	show_key ();
}

int64_t
ChordEditorPanel::playhead_tick () const
{
	return Temporal::timepos_t (_session->audible_sample ()).beats ().to_ticks ();
}

int64_t
ChordEditorPanel::scale_start (int64_t tick) const
{
	int64_t at = 0;
	for (auto const& s : _session->harmony ().scales ()) {
		if (s.tick <= tick) {
			at = s.tick;
		}
	}
	return at;
}

void
ChordEditorPanel::reset_follower ()
{
	if (_session) {
		const int64_t ph = playhead_tick ();
		_follower.reset (ph, scale_start (ph), _session->transport_rolling ());
	}
}

bool
ChordEditorPanel::mouse_button_held ()
{
	Glib::RefPtr<Gdk::Window> w = get_window ();
	if (!w) {
		return false;
	}
	int               x, y;
	Gdk::ModifierType mask;
	w->get_pointer (x, y, mask);
	return mask & (Gdk::BUTTON1_MASK | Gdk::BUTTON2_MASK | Gdk::BUTTON3_MASK);
}

/** follow the playhead, the selected chord, and the tracks and inserts that come and go */
bool
ChordEditorPanel::idle_update ()
{
	/* not while a pad is held or dragged: it must not become another chord on the way */
	if (_session && !mouse_button_held ()) {
		const int64_t ph = playhead_tick ();
		if (_follower.update (ph, scale_start (ph), _session->transport_rolling ())) {
			_tick = ph;
			show_key ();
		}
	}
	const int64_t t = _lane.selected_tick ();
	if (t != _seen_selection) {
		_seen_selection = t;
		if (t >= 0) {
			_tick = t;
			show_key ();
		}
	}
	find_player ();
	return true;
}

void
ChordEditorPanel::find_player ()
{
	if (!_session) {
		return;
	}
	std::shared_ptr<ChordPlayer>     found;
	bool                             bypassed = false;
	std::shared_ptr<RouteList const> rl       = _session->get_routes ();
	RouteList                        routes (*rl);
	routes.sort (Stripable::Sorter ());
	for (auto const& r : routes) {
		std::shared_ptr<ChordPlayer> p = r->chord_player ();
		if (p && p->active ()) {
			found = p;
			break;
		}
		bypassed = bypassed || p;
	}
	_pads.set_player (found);

	if (found) {
		_no_player.hide ();
		return;
	}
	std::string const t = bypassed ? _("Every Chord Player is bypassed, so the chords are silent.") : _("No track plays the chords. Add a Chord Player to a track in the mixer, or:");
	if (_no_player_label.get_text () != t) {
		_no_player_label.set_text (t);
	}
	_instrument.set_visible (!bypassed);
	_add_track.set_visible (!bypassed);
	_no_player.show ();
}

void
ChordEditorPanel::add_track ()
{
	if (!_session) {
		return;
	}
	ChanCount const one (DataType::MIDI, 1);
	try {
		std::list<std::shared_ptr<MidiTrack>> made = _session->new_midi_track (
		        one, one, false, _instrument.selected_instrument (), 0, std::shared_ptr<RouteGroup> (), 1,
		        _("Chords"), PresentationInfo::max_order, Normal, true);
		if (!made.empty ()) {
			made.front ()->add_chord_player ();
		}
	} catch (...) {
		error << _("The track could not be added") << endmsg;
	}
	find_player ();
}

void
ChordEditorPanel::insert_at_playhead (int pad)
{
	_lane.insert_at_playhead (ChordPads::pad (pad), _pads.length ().to_ticks ());
}

/** the key was picked on the pads: it changes the scale they show, at the selected chord or the playhead */
void
ChordEditorPanel::key_changed ()
{
	if (!_session) {
		return;
	}
	const int64_t    at = scale_start (_tick);
	MusicalKey const k (SongHarmony::key_of_pads (_pads.key_root (), _pads.key_scale ()));
	_session->edit_harmony (_("change scale"), [&] (SongHarmony& h) { h.set_scale_at (at, k); });
	show_key ();
}

void
ChordEditorPanel::show_key ()
{
	if (!_session) {
		return;
	}
	MusicalKey const* k = _session->harmony ().key_at (_tick);
	int               root, scale;
	if (SongHarmony::pads_of_key (*k, root, scale)) {
		_scale_note.hide ();
	} else {
		/* no seven notes: the scale on the same root that shares most of them */
		root     = ((int) k->root ()) % 12;
		scale    = 0;
		int best = -100;
		for (int i = 0; i < ChordTheory::n_scales; ++i) {
			if (!SongHarmony::valid_pad_scale (root, i)) {
				continue;
			}
			std::bitset<12> s;
			for (int n = 0; n < 7; ++n) {
				s.set ((root + ChordTheory::scales[i].st[n]) % 12);
			}
			int score = 0;
			for (int pc = 0; pc < 12; ++pc) {
				score += s[pc] == k->in_key (60 + pc);
			}
			if (score > best) {
				best  = score;
				scale = i;
			}
		}
		_scale_note.set_text (string_compose (_("The pads need a scale of seven notes. The song has %1 here, the pads show the closest one."), HarmonyRows::key_name (*k)));
		_scale_note.show ();
	}
	_pads.set_key (root, scale);
}

bool
ChordEditorPanel::handle_key (GdkEventKey* ev)
{
	if (_lane.handle_key (ev)) {
		return true;
	}
	if (ev->state & Gtkmm2ext::Keyboard::PrimaryModifier) {
		if (ev->keyval == GDK_z || ev->keyval == GDK_Z) {
			if (ev->state & Gtkmm2ext::Keyboard::TertiaryModifier) {
				PublicEditor::instance ().redo ();
			} else {
				PublicEditor::instance ().undo ();
			}
			return true;
		}
		if (ev->keyval == GDK_y || ev->keyval == GDK_Y) {
			PublicEditor::instance ().redo ();
			return true;
		}
	}
	return false;
}

/* ------------------------------------------------------------------------------------------------------ */

ChordEditorWindow* ChordEditorWindow::_instance = 0;

ChordEditorWindow::ChordEditorWindow ()
	: ArdourWindow (_("Chord Editor"))
{
	const double s = UIConfiguration::instance ().get_ui_scale ();
	set_default_size ((int) (1320 * s), (int) (780 * s));
	add (_panel);
	_panel.show ();
}

void
ChordEditorWindow::open (Session* s, int64_t tick)
{
	if (!s) {
		return;
	}
	if (!_instance) {
		_instance = new ChordEditorWindow ();
	}
	if (_instance->session () != s) {
		_instance->set_session (s);
		_instance->_panel.set_session (s);
	}
	_instance->present ();
	_instance->_panel.show_tick (tick);
}

bool
ChordEditorWindow::on_key_press_event (GdkEventKey* ev)
{
	if (_panel.handle_key (ev)) {
		return true;
	}
	return ARDOUR_UI::instance ()->key_event_handler (ev, this);
}

bool
ChordEditorWindow::on_delete_event (GdkEventAny*)
{
	hide ();
	return true;
}

void
ChordEditorWindow::session_going_away ()
{
	_panel.set_session (0); /* now, not when the window is deleted: the session is gone by then */
	ArdourWindow::session_going_away ();
	hide ();
	if (_instance == this) {
		_instance = 0;
	}
	delete_when_idle (this);
}
