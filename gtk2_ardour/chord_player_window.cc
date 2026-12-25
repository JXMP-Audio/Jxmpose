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

#include <cmath>

#include <ytkmm/box.h>
#include <ytkmm/label.h>
#include <ytkmm/table.h>

#include "pbd/compose.h"
#include "pbd/error.h"

#include "ardour/chord_player.h"
#include "ardour/midi_track.h"
#include "ardour/playlist.h"
#include "ardour/plugin_insert.h"
#include "ardour/plugin.h"
#include "ardour/region.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "widgets/tooltips.h"

#include "chord_editor_panel.h"
#include "chord_player_window.h"
#include "gui_thread.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

ChordPlayerWindow::ChordPlayerWindow (Session* s, std::shared_ptr<Route> r, std::shared_ptr<ChordPlayer> p)
	: ArdourWindow (string_compose (_("Chord Player: %1"), r->name ()))
	, _route (r)
	, _player (p)
	, _updating (false)
	, _velocity_adj (100, 1, 127, 1, 10)
	, _velocity (_velocity_adj)
	, _octave_adj (0, -3, 3, 1, 1)
	, _octave (_octave_adj)
	, _edit (_("Edit Chords..."))
	, _render (_("Render Chords to MIDI"))
{
	set_session (s);

	for (int i = 0; i < 16; ++i) {
		_channel.add_menu_elem (Gtk::Menu_Helpers::MenuElem (std::to_string (i + 1), [this, i] () {
			change ([i] (ChordPlayer& c) { c.set_channel ((uint8_t) i); });
		}));
	}
	_channel.set_name ("generic button");
	_velocity.set_numeric (true);
	_octave.set_numeric (true);
	_velocity_adj.signal_value_changed ().connect ([this] () {
		change ([this] (ChordPlayer& c) { c.set_velocity ((uint8_t) lrint (_velocity_adj.get_value ())); });
	});
	_octave_adj.signal_value_changed ().connect ([this] () {
		change ([this] (ChordPlayer& c) { c.set_octave ((int) lrint (_octave_adj.get_value ())); });
	});

	Gtk::Table* t = manage (new Gtk::Table (3, 2));
	t->set_spacings (6);
	int row = 0;
	auto add_row = [&] (std::string const& name, Gtk::Widget& w) {
		Gtk::Label* l = manage (new Gtk::Label (name, 0.0, 0.5));
		t->attach (*l, 0, 1, row, row + 1, Gtk::FILL, Gtk::SHRINK);
		t->attach (w, 1, 2, row, row + 1, Gtk::EXPAND | Gtk::FILL, Gtk::SHRINK);
		++row;
	};
	add_row (_("MIDI channel"), _channel);
	add_row (_("Velocity"), _velocity);
	add_row (_("Octave"), _octave);

	for (ArdourWidgets::ArdourButton* b : { &_edit, &_render }) {
		b->set_name ("generic button");
	}
	_edit.signal_clicked.connect ([this] () { ChordEditorWindow::open (_session, 0); });
	_render.signal_clicked.connect ([this] () {
		if (std::shared_ptr<Route> r = _route.lock ()) {
			render_chords_to_midi (_session, r);
		}
	});
	ArdourWidgets::set_tooltip (_render, _("Write the chords as notes to a new MIDI track, and bypass this Chord Player"));

	Gtk::VBox* v = manage (new Gtk::VBox);
	v->set_spacing (10);
	v->set_border_width (12);
	v->pack_start (*manage (new Gtk::Label (_("Plays the chords of the song on this track."), 0.0, 0.5)), false, false);
	v->pack_start (*t, false, false);
	v->pack_start (_edit, false, false);
	v->pack_start (_render, false, false);
	add (*v);
	v->show_all ();

	p->Changed.connect (_player_connections, invalidator (*this), std::bind (&ChordPlayerWindow::update, this), gui_context ());
	update ();
}

void
ChordPlayerWindow::update ()
{
	std::shared_ptr<ChordPlayer> p = _player.lock ();
	if (!p) {
		return;
	}
	_updating = true;
	_channel.set_text (std::to_string (p->channel () + 1));
	_velocity_adj.set_value (p->velocity ());
	_octave_adj.set_value (p->octave ());
	_updating = false;
}

void
ChordPlayerWindow::change (std::function<void (ChordPlayer&)> const& f)
{
	std::shared_ptr<ChordPlayer> p = _player.lock ();
	if (_updating || !p || !_session) {
		return;
	}
	f (*p);
	_session->set_dirty ();
}

void
ChordPlayerWindow::render_chords_to_midi (Session* s, std::shared_ptr<Route> r)
{
	std::shared_ptr<ChordPlayer> p = r ? r->chord_player () : std::shared_ptr<ChordPlayer> ();
	if (!s || !p) {
		return;
	}
	std::vector<ChordTheory::Event> ev (s->harmony ().chords ());
	if (ev.empty ()) {
		return;
	}
	const int64_t start  = ev.front ().start;
	const int64_t length = ev.back ().start + ev.back ().length - start;
	for (auto& e : ev) {
		e.start -= start;
	}

	std::shared_ptr<PluginInfo> instrument;
	if (std::shared_ptr<PluginInsert> pi = std::dynamic_pointer_cast<PluginInsert> (r->the_instrument ())) {
		instrument = pi->plugin ()->get_info ();
	}
	ChanCount const                       midi (DataType::MIDI, 1);
	std::list<std::shared_ptr<MidiTrack>> made;
	try {
		made = s->new_midi_track (midi, midi, r->strict_io (), instrument, 0, std::shared_ptr<RouteGroup> (), 1,
		                          string_compose (_("%1 MIDI"), r->name ()), r->presentation_info ().order () + 1, Normal, true);
	} catch (...) {
		/* below */
	}
	std::shared_ptr<Region> notes;
	if (!made.empty ()) {
		notes = ChordPlayer::render (*s, ev, length, string_compose (_("%1 chords"), r->name ()), p->channel (), p->velocity (), p->octave ());
	}
	if (!notes) {
		error << _("The chords could not be written to a MIDI track") << endmsg;
		return; /* the player plays on */
	}
	made.front ()->playlist ()->add_region (notes, Temporal::timepos_t (Temporal::Beats::ticks (start)));
	p->deactivate ();
	s->set_dirty ();
}
