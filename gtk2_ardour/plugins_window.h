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

#include <ytkmm/liststore.h>
#include <ytkmm/scrolledwindow.h>
#include <ytkmm/treeview.h>

#include "pbd/signals.h"

#include "ardour/plugin_manager.h"
#include "ardour/plugin_scan_result.h"

#include "widgets/ardour_button.h"
#include "widgets/searchbar.h"

#include "ardour_window.h"

/** Manage plugins: which files were found, what is wrong with them, and
 * which of them the lists show.
 */
class PluginsWindow : public ArdourWindow
{
public:
	PluginsWindow ();

private:
	enum Show {
		All,
		Problems,
		Hidden
	};

	enum Action {
		Nothing,
		Hide,
		Unhide,
		Rescan,
		Forget
	};

	struct Columns : public Gtk::TreeModel::ColumnRecord {
		Columns ()
		{
			add (name);
			add (maker);
			add (type);
			add (status);
			add (action_text);
			add (action);
			add (tip);
			add (entry);
			add (plugin);
		}
		Gtk::TreeModelColumn<std::string>                                 name;
		Gtk::TreeModelColumn<std::string>                                 maker;
		Gtk::TreeModelColumn<std::string>                                 type;
		Gtk::TreeModelColumn<std::string>                                 status;
		Gtk::TreeModelColumn<std::string>                                 action_text;
		Gtk::TreeModelColumn<int>                                         action;
		Gtk::TreeModelColumn<std::string>                                 tip;
		Gtk::TreeModelColumn<std::shared_ptr<ARDOUR::PluginScanLogEntry>> entry;
		Gtk::TreeModelColumn<ARDOUR::PluginInfoPtr>                       plugin;
	};

	void refill ();
	void refresh ();
	void set_show (Show);
	void add_row (std::shared_ptr<ARDOUR::PluginScanLogEntry>, ARDOUR::PluginInfoPtr);
	bool list_button_press (GdkEventButton*);
	void act (Action, std::shared_ptr<ARDOUR::PluginScanLogEntry>, ARDOUR::PluginInfoPtr);
	void scan ();
	void edit_folders (std::string const& title, std::string const& dflt, sigc::slot<std::string> get, sigc::slot<bool, std::string> set);
	void release ();

	Columns                      _columns;
	Glib::RefPtr<Gtk::ListStore> _model;
	Gtk::TreeView                _list;
	Gtk::TreeViewColumn*         _action_column;
	Gtk::ScrolledWindow          _scroller;
	ArdourWidgets::SearchBar     _search;
	ArdourWidgets::ArdourButton  _show_buttons[3];
	Show                         _show;
	std::string                  _needle;
	PBD::ScopedConnectionList    _manager_connections;
};
