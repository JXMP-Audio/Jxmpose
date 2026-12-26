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

#include <sigc++/trackable.h>

namespace Gtk {
	class Window;
}

/** Who gets the keys pressed in a plugin window.
 *
 * The editor of a plugin is a window of the operating system inside ours. Once
 * it is clicked (on X11 even when the mouse is just over it) the system sends
 * the keys straight to it and GTK never sees them. While the capture is on
 * they go to our window instead, so that the shortcuts of the DAW work.
 */
class PluginKeyCapture : public sigc::trackable
{
public:
	PluginKeyCapture (Gtk::Window&);
	~PluginKeyCapture ();

	/** @param yn true: keys go to our window, false: the plugin has them */
	void set_enabled (bool yn);

private:
	void window_realized ();
	void window_unrealized ();
	void apply (bool);

	Gtk::Window& _window;
	bool         _enabled;
	uintptr_t    _native; /* the system's window, 0 while there is none */
};
