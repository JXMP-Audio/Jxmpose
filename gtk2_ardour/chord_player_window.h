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

#include <ytkmm/adjustment.h>
#include <ytkmm/spinbutton.h>

#include "widgets/ardour_button.h"
#include "widgets/ardour_dropdown.h"

#include "ardour_window.h"

namespace ARDOUR {
	class ChordPlayer;
	class Route;
	class Session;
}

/** Controls of a ChordPlayer insert: channel, velocity and octave of its notes */
class ChordPlayerWindow : public ArdourWindow
{
public:
	ChordPlayerWindow (ARDOUR::Session*, std::shared_ptr<ARDOUR::Route>, std::shared_ptr<ARDOUR::ChordPlayer>);

	/** the chords as plain notes on a new MIDI track below, with the same instrument; the player is bypassed
	 *  then, so they do not sound twice */
	static void render_chords_to_midi (ARDOUR::Session*, std::shared_ptr<ARDOUR::Route>, std::shared_ptr<ARDOUR::ChordPlayer>);

private:
	std::weak_ptr<ARDOUR::Route>       _route;
	std::weak_ptr<ARDOUR::ChordPlayer> _player;
	PBD::ScopedConnectionList          _player_connections;
	bool                               _updating;

	ArdourWidgets::ArdourDropdown _channel;
	Gtk::Adjustment               _velocity_adj;
	Gtk::SpinButton               _velocity;
	Gtk::Adjustment               _octave_adj;
	Gtk::SpinButton               _octave;
	ArdourWidgets::ArdourButton   _edit;
	ArdourWidgets::ArdourButton   _render;

	void update ();
	void change (std::function<void (ARDOUR::ChordPlayer&)> const&);
};
