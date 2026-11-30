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

#include <memory>

#include <ytkmm/box.h>
#include <ytkmm/scrolledwindow.h>
#include <ytkmm/spinbutton.h>

#include "widgets/ardour_dropdown.h"

#include "ardour_window.h"
#include "chord_lane.h"
#include "chord_pads.h"

namespace ARDOUR {
	class MidiRegion;
	class MidiTrack;
	class Session;
}

/** The editor of a chord-track region (bottom pane, opened by a click on the region): the region's chords as
 *  a row of blocks on top, the chord pads under it. Edits go to the editor's undo history. */
class ChordEditorPanel : public Gtk::VBox
{
public:
	ChordEditorPanel ();
	~ChordEditorPanel ();

	void set_session (ARDOUR::Session*);
	void set_region (std::shared_ptr<ARDOUR::MidiTrack>, std::shared_ptr<ARDOUR::MidiRegion>);
	std::shared_ptr<ARDOUR::MidiRegion> region () const { return _region; }
	/** let go of the track and the region (the session closes) */
	void clear ();

	/** Delete, arrows, copy / paste of chords, undo / redo; true if used */
	bool handle_key (GdkEventKey*);

	/** the key of a region's pads, kept in the session's GUI state (the score uses it as key signature) */
	static bool load_key (std::shared_ptr<ARDOUR::MidiRegion>, int& root, int& scale);
	static void save_key (std::shared_ptr<ARDOUR::MidiRegion>, int root, int scale);

private:
	std::shared_ptr<ARDOUR::MidiRegion> _region;
	std::shared_ptr<ARDOUR::MidiTrack>  _track;

	ChordPads           _pads;
	ChordLane           _lane;
	Gtk::ScrolledWindow _lane_scroller;

	/* the chord track's output: MIDI channel and velocity of its notes (ChordGenerator) */
	ArdourWidgets::ArdourDropdown _channel_dropdown;
	Gtk::Adjustment               _velocity_adj;
	Gtk::SpinButton               _velocity_spin;
	bool                          _updating_output;
	void output_from_track ();
	void set_channel (int);
	void velocity_changed ();

	void insert_at_playhead (int pad);
	void key_changed ();
};

/** The chord editor in its own window, opened by a double-click on a chord region (one window, it follows
 *  the region double-clicked last) */
class ChordEditorWindow : public ArdourWindow
{
public:
	static void open (ARDOUR::Session*, std::shared_ptr<ARDOUR::MidiTrack>, std::shared_ptr<ARDOUR::MidiRegion>);

	bool on_key_press_event (GdkEventKey*);
	bool on_delete_event (GdkEventAny*);

protected:
	void session_going_away ();

private:
	ChordEditorWindow ();
	ChordEditorPanel          _panel;
	static ChordEditorWindow* _instance;
};
