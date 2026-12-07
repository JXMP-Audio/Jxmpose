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

#include <list>
#include <memory>

#include <ytkmm/box.h>
#include <ytkmm/scrolledwindow.h>

#include "pbd/properties.h"
#include "pbd/signals.h"

#include "ardour/session_handle.h"

namespace ARDOUR {
	class Session;
	class Stripable;
}

class MiniMixerStrip;

/** The small mix in the bottom panel of the editor: name, mute, solo, fader
 * and meter of every track that the mixer shows, the master at the right.
 *
 * The strips are made when the mix is first seen, and the meters only move
 * while it is visible.
 */
class MiniMixer : public Gtk::HBox, public ARDOUR::SessionHandlePtr
{
public:
	MiniMixer ();
	~MiniMixer ();

	void set_session (ARDOUR::Session*);

protected:
	void on_map ();
	void on_unmap ();

private:
	typedef std::list<MiniMixerStrip*> Strips;

	void session_going_away ();
	void clear ();
	void queue_refill ();
	bool idle_refill ();
	void refill ();
	void strip_going_away (MiniMixerStrip*);
	void presentation_info_changed (PBD::PropertyChange const&);
	void update_meters ();

	Gtk::ScrolledWindow _scroller;
	Gtk::HBox           _strip_box;
	Gtk::HBox           _master_box;
	Strips              _strips;
	bool                _dirty;

	sigc::connection          _refill_connection;
	sigc::connection          _meter_connection;
	PBD::ScopedConnection     _presentation_connection;
};
