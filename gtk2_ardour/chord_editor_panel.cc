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

#include "ardour/midi_region.h"
#include "ardour/midi_track.h"
#include "ardour/session.h"

#include "pbd/compose.h"

#include "gtkmm2ext/doi.h"
#include "gtkmm2ext/keyboard.h"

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
{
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
	hide ();
	if (_instance == this) {
		_instance = 0;
	}
	delete_when_idle (this);
}
