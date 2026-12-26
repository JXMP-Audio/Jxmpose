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

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include <sigc++/trackable.h>

#include "pbd/signals.h"

#include "ardour/chord_theory.h"
#include "ardour/song_harmony.h"

namespace ArdourCanvas {
	class Container;
	class Item;
	class Rectangle;
}
namespace ARDOUR {
	class Session;
}
namespace Gtk {
	class Menu;
}

class PublicEditor;

/** The Scale and the Chords row of the editor's rulers: what SongHarmony holds. Both are drawn anew when it, the
 *  zoom or the tempo map changes; the bars take the events, so nothing under the mouse goes away meanwhile. */
class HarmonyRows : public sigc::trackable
{
public:
	HarmonyRows (PublicEditor&, ArdourCanvas::Container* scale_group, ArdourCanvas::Container* chord_group, double height);
	~HarmonyRows ();

	void set_session (ARDOUR::Session*);
	void set_height (double);
	void set_colors ();
	void redisplay ();

	/** delete the selected chords and scale changes; false if there are none */
	bool delete_selected ();
	void clear_selection ();

	/** a one-bar chord at a place, shown in the chord editor */
	void add_chord (int64_t tick);
	/** ask for the scale from a place on (the one that is set there, or a new one) */
	void edit_scale (int64_t tick);

	/** "C Minor", "B♭ Major" */
	static std::string key_name (ARDOUR::MusicalKey const&);

private:
	enum Row { Scales, Chords };
	enum DragKind { None, Move, Left, Right };

	PublicEditor&             _editor;
	ARDOUR::Session*          _session;
	PBD::ScopedConnectionList _connections;
	double                    _height;
	bool                      _clearing;
	Gtk::Menu*                _menu;

	ArdourCanvas::Container* _group[2];
	ArdourCanvas::Rectangle* _bar[2];
	ArdourCanvas::Container* _items[2];

	std::vector<ChordTheory::Event>  _chords; ///< as shown: with the drag that is going on
	std::vector<ARDOUR::ScaleChange> _scales;
	std::vector<double>              _scale_x1; ///< right ends of the labels, their hit area
	std::set<int64_t>                _selected[2]; ///< by place

	DragKind _drag;
	Row      _drag_row;
	double   _drag_x0;
	int64_t  _drag_tick; ///< the place that was grabbed
	int64_t  _drag_delta;
	bool     _dragged;
	bool     _press_in_selection;

	bool    event (GdkEvent*, Row);
	bool    press (GdkEventButton*, Row);
	bool    double_click (GdkEventButton*, Row);
	void    motion (GdkEventMotion*, Row);
	void    release (Row);
	void    popup (GdkEventButton*, Row, int hit, int64_t tick);
	int     hit (Row, double x, DragKind& edge) const;
	int64_t place (Row, int i) const;
	int64_t tick_at (double x) const;
	double  x_at (int64_t tick) const;
	bool    any_drag () const { return _drag != None && _dragged && _drag_delta != 0; }

	std::vector<ChordTheory::Event>  dragged_chords (std::set<int64_t>* places = 0) const;
	std::vector<ARDOUR::ScaleChange> dragged_scales (std::set<int64_t>* places = 0) const;

	void draw_chords ();
	void draw_scales ();
	void tempo_map_changed ();
};
