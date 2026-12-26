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
#include <ytkmm/label.h>
#include <ytkmm/scrollbar.h>

#include "widgets/ardour_button.h"

#include "ardour_window.h"
#include "chord_lane.h"
#include "chord_pads.h"
#include "instrument_selector.h"
#include "key_follower.h"

namespace ARDOUR {
	class Session;
}

/** The chord editor: the chords of the song as a row of blocks, below it the chord pads. The key of the pads is
 *  the scale of the song at the selected chord, or at the playhead once that passes a scale change. The pads sound through the first active Chord Player. */
class ChordEditorPanel : public Gtk::VBox
{
public:
	ChordEditorPanel ();
	~ChordEditorPanel ();

	void set_session (ARDOUR::Session*);
	/** select the chord at a place; the pads get the key there */
	void show_tick (int64_t);

	/** Delete, arrows, copy / paste of chords, undo / redo; true if used */
	bool handle_key (GdkEventKey*);

private:
	ARDOUR::Session*          _session;
	PBD::ScopedConnectionList _connections;
	sigc::connection          _timer;

	ChordPads       _pads;
	ChordLane       _lane;
	Gtk::HScrollbar _scrollbar;

	int64_t _tick; ///< the place whose key the pads have
	int64_t _seen_selection;

	KeyFollower _follower;
	int64_t     playhead_tick () const;
	int64_t     scale_start (int64_t tick) const; ///< where the scale that counts at a place starts
	void        reset_follower ();
	bool        mouse_button_held ();

	Gtk::Label _scale_note; ///< the scale has no pads of its own

	/* no track plays the chords: offer one */
	Gtk::HBox                 _no_player;
	Gtk::Label                _no_player_label;
	InstrumentSelector        _instrument;
	ArdourWidgets::ArdourButton _add_track;
	void add_track ();

	void insert_at_playhead (int pad);
	void key_changed ();
	void show_key ();
	bool idle_update ();
	void find_player ();
};

/** The window of the chord editor, opened from the Chords row (one window) */
class ChordEditorWindow : public ArdourWindow
{
public:
	static void open (ARDOUR::Session*, int64_t tick);

	bool on_key_press_event (GdkEventKey*);
	bool on_delete_event (GdkEventAny*);

protected:
	void session_going_away ();

private:
	ChordEditorWindow ();
	ChordEditorPanel          _panel;
	static ChordEditorWindow* _instance;
};
