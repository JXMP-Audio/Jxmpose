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

#include <cstdlib>

#include <ydk/gdkkeysyms.h>

#include "ardour/chord_generator.h"
#include "ardour/midi_region.h"
#include "ardour/midi_track.h"
#include "ardour/session.h"

#include "pbd/compose.h"

#include "gtkmm2ext/doi.h"
#include "gtkmm2ext/keyboard.h"

#include "widgets/tooltips.h"

#include "ardour_ui.h"
#include "chord_editor_panel.h"
#include "gui_object.h"
#include "public_editor.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;

static std::string
region_key_id (std::shared_ptr<MidiRegion> r)
{
	return std::string (X_("chord-key ")) + r->id ().to_s ();
}

bool
ChordEditorPanel::load_key (std::shared_ptr<MidiRegion> r, int& root, int& scale)
{
	if (!r || !ARDOUR_UI::instance () || !ARDOUR_UI::instance ()->gui_object_state) {
		return false;
	}
	GUIObjectState&   gs (*ARDOUR_UI::instance ()->gui_object_state);
	bool              empty = true;
	std::string const rs    = gs.get_string (region_key_id (r), X_("root"), &empty);
	if (empty || rs.empty ()) {
		return false;
	}
	root  = atoi (rs.c_str ());
	scale = atoi (gs.get_string (region_key_id (r), X_("scale")).c_str ());
	if (root < 0 || root > 11 || scale < 0 || scale >= ChordTheory::n_scales || !ChordTheory::scales[scale].name[0]) {
		return false;
	}
	return true;
}

void
ChordEditorPanel::save_key (std::shared_ptr<MidiRegion> r, int root, int scale)
{
	if (!r || !ARDOUR_UI::instance () || !ARDOUR_UI::instance ()->gui_object_state) {
		return;
	}
	GUIObjectState& gs (*ARDOUR_UI::instance ()->gui_object_state);
	gs.set_property (region_key_id (r), X_("root"), root);
	gs.set_property (region_key_id (r), X_("scale"), scale);
	if (Session* s = ARDOUR_UI::instance ()->the_session ()) {
		s->set_dirty ();
	}
}

ChordEditorPanel::ChordEditorPanel ()
	: _lane (_pads)
	, _velocity_adj (100, 1, 127, 1, 10)
	, _velocity_spin (_velocity_adj)
	, _updating_output (false)
{
	/* the output of the chord track: above the chord row */
	Gtk::HBox* out = manage (new Gtk::HBox ());
	out->set_spacing (6);
	Gtk::Label* cl = manage (new Gtk::Label ());
	cl->set_markup (std::string ("<span foreground='#9aa3ad'>") + _("MIDI channel") + "</span>");
	out->pack_start (*cl, false, false);
	for (int i = 0; i < 16; ++i) {
		_channel_dropdown.add_menu_elem (Gtk::Menu_Helpers::MenuElem (std::to_string (i + 1), [this, i] () { set_channel (i); }));
	}
	_channel_dropdown.set_name ("generic button");
	_channel_dropdown.set_text ("1");
	ArdourWidgets::set_tooltip (_channel_dropdown, _("MIDI channel of the notes the chord track plays (and of the pads)"));
	out->pack_start (_channel_dropdown, false, false);
	Gtk::Label* vl = manage (new Gtk::Label ());
	vl->set_markup (std::string ("<span foreground='#9aa3ad'>") + _("Velocity") + "</span>");
	out->pack_start (*vl, false, false, 6);
	_velocity_spin.set_digits (0);
	_velocity_spin.set_numeric (true);
	_velocity_spin.set_width_chars (4);
	ArdourWidgets::set_tooltip (_velocity_spin, _("Velocity of the notes the chord track plays (1 .. 127), also used by Render Chords to MIDI"));
	_velocity_adj.signal_value_changed ().connect (sigc::mem_fun (*this, &ChordEditorPanel::velocity_changed));
	out->pack_start (_velocity_spin, false, false);
	pack_start (*out, false, false, 2);

	_lane.set_history (&PublicEditor::instance ().history ());
	_lane_scroller.set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_NEVER);
	_lane_scroller.add (_lane);
	_lane_scroller.set_size_request (-1, ChordLane::lane_h () + 16); /* + the scrollbar */

	_pads.InsertRequested.connect (sigc::mem_fun (*this, &ChordEditorPanel::insert_at_playhead));
	_pads.AppendRequested.connect ([this] (int pad) { _lane.append_chord (ChordPads::pad (pad), _pads.length ().to_ticks ()); });
	_pads.KeyChanged.connect (sigc::mem_fun (*this, &ChordEditorPanel::key_changed));

	pack_start (_lane_scroller, false, false);
	pack_start (_pads, true, true);
	show_all ();
}

ChordEditorPanel::~ChordEditorPanel ()
{
}

void
ChordEditorPanel::set_session (Session* s)
{
	_lane.set_session (s);
}

void
ChordEditorPanel::set_region (std::shared_ptr<MidiTrack> track, std::shared_ptr<MidiRegion> region)
{
	_track  = track;
	_region = region;
	_pads.set_track (track);
	int root, scale;
	if (load_key (region, root, scale)) {
		_pads.set_key (root, scale);
	}
	_lane.set_region (region);
	output_from_track ();
}

void
ChordEditorPanel::insert_at_playhead (int pad)
{
	_lane.insert_at_playhead (ChordPads::pad (pad), _pads.length ().to_ticks ());
}

void
ChordEditorPanel::key_changed ()
{
	save_key (_region, _pads.key_root (), _pads.key_scale ());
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
	set_default_size ((int) (1320 * s), (int) (900 * s));
	add (_panel);
	_panel.show ();
}

void
ChordEditorWindow::open (Session* s, std::shared_ptr<MidiTrack> track, std::shared_ptr<MidiRegion> region)
{
	if (!s || !track || !region) {
		return;
	}
	if (!_instance) {
		_instance = new ChordEditorWindow ();
	}
	if (_instance->session () != s) {
		_instance->set_session (s);
		_instance->_panel.set_session (s);
	}
	if (_instance->_panel.region () != region) {
		_instance->_panel.set_region (track, region);
	}
	_instance->set_title (string_compose (_("Chord Editor - %1"), region->name ()));
	_instance->present ();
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
	/* the panel holds the region of the closing session: the window goes with it */
	ArdourWindow::session_going_away ();
	_panel.clear (); /* now, not when the window is deleted: the session is gone by then */
	hide ();
	if (_instance == this) {
		_instance = 0;
	}
	delete_when_idle (this);
}

void
ChordEditorPanel::clear ()
{
	_lane.set_region (std::shared_ptr<MidiRegion> ());
	_pads.set_track (std::shared_ptr<MidiTrack> ());
	_region.reset ();
	_track.reset ();
}

void
ChordEditorPanel::output_from_track ()
{
	std::shared_ptr<ChordGenerator> g = _track ? _track->chord_generator () : std::shared_ptr<ChordGenerator> ();
	_updating_output = true;
	const int ch = g ? g->channel () : 0;
	_channel_dropdown.set_text (std::to_string (ch + 1));
	_velocity_adj.set_value (g ? g->velocity () : 100);
	_pads.set_channel (ch);
	_updating_output = false;
}

void
ChordEditorPanel::set_channel (int ch)
{
	std::shared_ptr<ChordGenerator> g = _track ? _track->chord_generator () : std::shared_ptr<ChordGenerator> ();
	if (!g) {
		return;
	}
	g->set_channel ((uint8_t) ch);
	_channel_dropdown.set_text (std::to_string (ch + 1));
	_pads.set_channel (ch);
	if (Session* s = ARDOUR_UI::instance ()->the_session ()) {
		s->set_dirty ();
	}
}

void
ChordEditorPanel::velocity_changed ()
{
	std::shared_ptr<ChordGenerator> g = _track ? _track->chord_generator () : std::shared_ptr<ChordGenerator> ();
	if (_updating_output || !g) {
		return;
	}
	g->set_velocity ((uint8_t) lrint (_velocity_adj.get_value ()));
	if (Session* s = ARDOUR_UI::instance ()->the_session ()) {
		s->set_dirty ();
	}
}
