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
#include <set>
#include <vector>

#include <ytkmm/drawingarea.h>

#include "pbd/signals.h"

#include "temporal/beats.h"

#include "ardour/chord_theory.h"

namespace ARDOUR {
	class MidiRegion;
	class Session;
}
namespace PBD {
	class HistoryOwner;
}

class ChordPads;

/** The chord events of a chord-track region as a row of chord blocks (the Chord Editor). Blocks are moved
 *  and resized with the mouse, Delete removes one, pads and chords of the circle dropped here are written at
 *  the drop position (onto a block: replace it). Ctrl+wheel zooms, a click on the ruler moves the playhead. */
class ChordLane : public Gtk::DrawingArea
{
public:
	ChordLane (ChordPads&);

	static int lane_h (); /* ruler + one row of chord blocks, times the UI scale */
	~ChordLane ();

	void set_session (ARDOUR::Session* s) { _session = s; }
	void set_region (std::shared_ptr<ARDOUR::MidiRegion>);
	void set_history (PBD::HistoryOwner* h) { _history = h; }

	/** write a chord at a position of the region's timeline (ticks from the start of its first bar) */
	void insert_chord (ChordTheory::Chord const&, int64_t tick, int64_t len);
	/** write a chord at the playhead (snapped to the beat; outside the region at its start) */
	void insert_at_playhead (ChordTheory::Chord const&, int64_t len);
	/** write a chord right after the last one (at the region start when it has none) */
	void append_chord (ChordTheory::Chord const&, int64_t len);
	/** Delete removes the selected chords, Left/Right select the neighbours, Ctrl+A/C/X/V/D select all,
	 *  copy, cut, paste (at the mouse, outside the lane after the selection or at the playhead) and duplicate, Escape deselects */
	bool handle_key (GdkEventKey*);

protected:
	bool on_expose_event (GdkEventExpose*);
	bool on_button_press_event (GdkEventButton*);
	bool on_button_release_event (GdkEventButton*);
	bool on_motion_notify_event (GdkEventMotion*);
	bool on_scroll_event (GdkEventScroll*);
	bool on_key_press_event (GdkEventKey*);
	bool on_focus_in_event (GdkEventFocus*);
	bool on_focus_out_event (GdkEventFocus*);
	bool on_leave_notify_event (GdkEventCrossing*);
	bool on_enter_notify_event (GdkEventCrossing*);
	void on_drag_data_received (Glib::RefPtr<Gdk::DragContext> const&, int, int, Gtk::SelectionData const&, guint, guint);
	bool on_drag_motion (Glib::RefPtr<Gdk::DragContext> const&, int, int, guint);
	void on_drag_leave (Glib::RefPtr<Gdk::DragContext> const&, guint);

private:
	struct Block {
		int64_t            start, end; ///< ticks from _origin
		ChordTheory::Chord chord;
		std::vector<int>   pitches;    ///< sorted
	};

	ChordPads&                          _pads;
	ARDOUR::Session*                    _session;
	std::shared_ptr<ARDOUR::MidiRegion> _region;
	PBD::HistoryOwner*                  _history;
	PBD::ScopedConnectionList           _connections;
	sigc::connection                    _timer;

	std::vector<Block> _blocks;
	int64_t            _origin;              ///< absolute ticks of the first bar line
	int64_t            _r_start, _r_end;     ///< the region, ticks from _origin
	int                _bar_ticks;
	int                _first_bar;
	double             _ppb;                 ///< pixels per beat
	int64_t            _playhead;            ///< ticks from _origin, -1 outside

	int                _sel;       ///< the chord clicked or stepped to last (anchor of Shift-click ranges)
	std::set<int64_t>  _selection; ///< starts of the selected chords

	struct ClipChord {
		int64_t            off, len; ///< from the start of the copied chords
		ChordTheory::Chord chord;
	};
	static std::vector<ClipChord> _clipboard;
	static int64_t               _clip_span;

	bool    is_sel (int i) const { return i >= 0 && i < (int) _blocks.size () && _selection.count (_blocks[i].start); }
	void    select_only (int i);
	void    copy_selection (std::vector<ClipChord>&, int64_t& span) const;
	void    paste (std::vector<ClipChord> const&, int64_t span, int64_t at, std::string const& what);
	int64_t selection_end () const;
	void    select_starting (int64_t from, int64_t to);
	int     _hover;
	int     _drag;       ///< 0 none, 1 move, 2 left edge, 3 right edge, 4 ruler, 5 rubber band
	double  _band_x1, _band_y0, _band_y1;
	double  _mouse_x;    ///< where Ctrl+V pastes, while the pointer is over the lane
	bool    _mouse_in;
	std::set<int64_t> _band_base; ///< selection before a Ctrl rubber band
	int     _drag_block;
	double  _drag_x0;
	int64_t _drag_delta;
	bool    _dragged;
	bool    _press_in_selection; ///< a click on a selected chord: on release without a drag only it stays selected
	bool    drags (int i) const { return _drag_block >= 0 && (i == _drag_block || (is_sel (_drag_block) && is_sel (i))); }
	int64_t _drop_tick;  ///< where a dragged chord would land, -1 none

	static int ruler_h ();

	void    rebuild ();
	void    queue_resize_width ();
	double  tick_x (int64_t t) const { return 8 + (double) (t - _r_start) * _ppb / Temporal::Beats::PPQN; }
	int64_t x_tick (double x) const { return _r_start + (int64_t) ((x - 8) * Temporal::Beats::PPQN / _ppb); }
	int64_t snap (int64_t t, bool fine) const;
	int     block_at (double x, double y, int& edge) const;
	bool    tick_timer ();

	Temporal::Beats source_beats (int64_t tick) const;
	int64_t         lane_tick (int64_t source_ticks) const; ///< a chord event's time on the lane
	/** write the blocks as the region's chord events (one undo step) */
	void            commit (std::string const& what, std::vector<Block> blocks);

	void apply_drag ();
	void delete_selected ();
};
