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

#include <string>

#include <ytkmm/box.h>
#include <ytkmm/button.h>
#include <ytkmm/label.h>
#include <ytkmm/scrolledwindow.h>
#include <ytkmm/window.h>

#include "pbd/signals.h"

#include "widgets/ardour_button.h"
#include "widgets/searchbar.h"

#include "plugin_interest.h"
#include "plugin_views.h"

namespace ARDOUR {
	class Session;
}

/** The small window that opens at the mouse to add a plugin or to choose an
 * instrument. It closes after the choice (Ctrl+click: stays open to add
 * more), with Escape, or with a click anywhere else.
 */
class PluginPicker : public Gtk::Window
{
public:
	typedef sigc::slot<bool, SelectedPlugins const&>    UsePlugins;
	typedef sigc::slot<void, ARDOUR::PluginInfoPtr>     UseInstrument;

	/** @param where shown at the bottom, tells where the plugin goes
	 *  @param use is not called once the object it belongs to is gone
	 */
	static void add_plugin (ARDOUR::Session&, Gtk::Widget& from, PluginCatalog::Kind, std::string const& where, UsePlugins use);
	static void choose_instrument (Gtk::Widget& from, bool allow_none, UseInstrument use);

	/** a plugin is being added while the list stays open for more: the window of
	 *  the plugin would take the focus, and with it close the list */
	static bool adding_more () { return _adding_more; }

protected:
	bool on_key_press_event (GdkEventKey*);
	bool on_button_press_event (GdkEventButton*);
	bool on_focus_out_event (GdkEventFocus*);
	bool on_delete_event (GdkEventAny*);

private:
	PluginPicker ();

	static PluginPicker& instance ();

	void open (Gtk::Widget& from);
	void close ();
	void refill ();
	void search_changed (std::string const&);
	void chosen (ARDOUR::PluginInfoPtr, bool more);
	void manage_plugins ();

	ArdourWidgets::SearchBar    _search;
	PluginKindButtons           _kinds;
	PluginGroupView             _groups;
	PluginListView              _list;
	Gtk::ScrolledWindow         _group_scroller;
	Gtk::ScrolledWindow         _list_scroller;
	Gtk::Label                  _heading;
	Gtk::Label                  _where;
	ArdourWidgets::ArdourButton _none;
	ArdourWidgets::ArdourButton _manage;

	static bool _adding_more;

	PluginCatalog::Filter _filter;
	UsePlugins            _use_plugins;
	UseInstrument         _use_instrument;
	ARDOUR::Session*      _picker_session;
	PBD::ScopedConnection _session_connection;
};

/** Shows the chosen instrument, a click opens the PluginPicker */
class InstrumentButton : public Gtk::Button
{
public:
	/** @param allow_none the user may choose no instrument */
	InstrumentButton (bool allow_none);

	ARDOUR::PluginInfoPtr selected_instrument () const { return _instrument; }
	std::string           selected_instrument_name () const;

	sigc::signal<void>& signal_changed () { return _changed; }

protected:
	void on_clicked ();

private:
	void set_instrument (ARDOUR::PluginInfoPtr);
	void plugins_changed ();
	void release () { _instrument.reset (); }
	void update_label ();

	Gtk::Label            _label;
	bool                  _allow_none;
	bool                  _user_choice;
	ARDOUR::PluginInfoPtr _instrument;
	sigc::signal<void>    _changed;
	PBD::ScopedConnection _manager_connection;
};
