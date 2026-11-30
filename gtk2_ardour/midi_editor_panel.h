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
#include <string>
#include <vector>

#include <ytkmm/box.h>
#include <ytkmm/label.h>
#include <ytkmm/menu.h>
#include <ytkmm/scrolledwindow.h>
#include <ytkmm/separator.h>

#include "widgets/ardour_button.h"

#include "chord_lane.h"
#include "chord_pads.h"
#include "score_view.h"

namespace ARDOUR {
	class MidiRegion;
	class MidiTrack;
	class Session;
}

class Pianoroll;

/** The MIDI editor: Key | Drum | Score | Chord Pads views of the same region with their tool bar.
 *  Used by the MIDI editor window and by the editor's bottom pane, so both behave the same. */
class MidiEditorPanel : public Gtk::VBox
{
public:
	/** `expandable`: the pianoroll offers its size button (bottom pane) */
	MidiEditorPanel (std::string const& name, bool with_transport, bool expandable);
	~MidiEditorPanel ();

	enum EditorMode {
		KeyEditor,
		DrumEditor,
		ScoreEditor,
		ChordEditor, ///< chord pads above the key editor
	};

	Pianoroll& pianoroll () { return *_pianoroll; }
	void set_session (ARDOUR::Session*);

	/** show `region` (added first); the view follows the track's note mode unless the score is shown */
	void set_region (std::shared_ptr<ARDOUR::MidiTrack>, std::shared_ptr<ARDOUR::MidiRegion>);
	void add_region (std::shared_ptr<ARDOUR::MidiTrack>, std::shared_ptr<ARDOUR::MidiRegion>);
	void replace_region (std::shared_ptr<ARDOUR::MidiTrack>, std::shared_ptr<ARDOUR::MidiRegion>);
	void remove_regions ();
	void set_show_source (bool);

	void       set_editor_mode (EditorMode);
	EditorMode editor_mode () const { return _mode; }

	/** score editing keys (note values, Delete, arrows, undo); true if used */
	bool handle_key (GdkEventKey*);

private:
	Gtk::HBox           mode_bar;
	Gtk::HBox           hpacker;
	Gtk::VBox           score_placeholder;
	Gtk::ScrolledWindow score_scroller;
	ScoreView           score_view;
	std::shared_ptr<ARDOUR::MidiRegion> _region;
	std::shared_ptr<ARDOUR::MidiTrack>  _track;
	Pianoroll*          _pianoroll;
	EditorMode          _mode;

	ArdourWidgets::ArdourButton key_button;
	ArdourWidgets::ArdourButton drum_button;
	ArdourWidgets::ArdourButton score_button;
	ArdourWidgets::ArdourButton chord_button;
	ChordPads                   chord_pads;
	/** in the chord mode the region shows as a row of chords instead of the piano roll */
	ChordLane                   chord_lane;
	Gtk::ScrolledWindow         chord_lane_scroller;
	/** write a pad's chord at a position of the region's source (beats) */
	void insert_chord (int pad, Temporal::Beats source_start);
	void insert_notes (std::vector<uint8_t> const&, std::string const& name, Temporal::Beats source_start);
	void insert_chord_at_playhead (int pad);
	void load_region_key ();
	void save_region_key ();
	void chord_dropped (Glib::RefPtr<Gdk::DragContext> const&, int x, int y, Gtk::SelectionData const&, guint, guint);
	ArdourWidgets::ArdourButton all_drums_button;
	ArdourWidgets::ArdourButton drum_notation_button;

	/* score input: note input mode (N) and the value of entered notes */
	Gtk::HBox note_value_box;
	ArdourWidgets::ArdourButton input_button;
	std::vector<std::pair<ArdourWidgets::ArdourButton*, int64_t>> note_value_buttons;
	ArdourWidgets::ArdourButton dot_button;
	ArdourWidgets::ArdourButton rest_button;
	ArdourWidgets::ArdourButton acc_buttons[5]; ///< double flat .. double sharp
	ArdourWidgets::ArdourButton tie_button;
	ArdourWidgets::ArdourButton triplet_button;
	ArdourWidgets::ArdourButton quint_button;
	/* dynamics: pp .. ff, hairpins, the others in a menu */
	ArdourWidgets::ArdourButton dyn_buttons[6];
	ArdourWidgets::ArdourButton cresc_button;
	ArdourWidgets::ArdourButton dim_button;
	ArdourWidgets::ArdourButton more_dyn_button;
	Gtk::Menu                   more_dyn_menu;

	/* MuseScore-like status bar under the score: selection info and zoom */
	Gtk::HBox                   status_bar;
	Gtk::Label                  status_label;
	Gtk::Label                  zoom_label;
	ArdourWidgets::ArdourButton zoom_out_button;
	ArdourWidgets::ArdourButton zoom_in_button;
	ArdourWidgets::ArdourButton view_mode_button;
	void update_status ();
	int64_t _note_base;    ///< picked value (ticks)
	bool    _input;        ///< note input mode
	bool    _note_dot;
	bool    _note_triplet;
	bool    _note_quint;
	/** pick a note value: outside note input it sets the length of the
	 *  selected notes (MuseScore), with nothing selected it starts note input */
	void set_note_value (int64_t ticks);
	void set_input (bool);
	void apply_note_value (bool to_selection);

	bool score_focus_in (GdkEventFocus*);
	bool score_focus_out (GdkEventFocus*);
	bool score_key_press (GdkEventKey*);
	bool _magic_focus;
};
