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

#include <ytkmm/box.h>
#include <ytkmm/label.h>
#include <ytkmm/scrolledwindow.h>

#include "ardour/session_handle.h"

#include "widgets/ardour_button.h"
#include "widgets/searchbar.h"

#include "plugin_views.h"

/** The narrow list of plugins beside the editor and the mixer. A double
 * click adds the plugin to the selected tracks, a drag puts it anywhere.
 */
class PluginPanel : public Gtk::VBox, public ARDOUR::SessionHandlePtr
{
public:
	PluginPanel ();

private:
	void open_filter (bool);
	void refill ();
	void show_hint ();
	void search_changed (std::string const&);
	void chosen (ARDOUR::PluginInfoPtr, bool);

	ArdourWidgets::SearchBar    _search;
	ArdourWidgets::ArdourButton _filter_button;
	PluginKindButtons           _kinds;
	PluginGroupView             _groups;
	PluginListView              _list;
	Gtk::VBox                   _filter_page;
	Gtk::ScrolledWindow         _group_scroller;
	Gtk::ScrolledWindow         _list_scroller;
	Gtk::Label                  _hint;
	PluginCatalog::Filter       _filter;
	bool                        _filter_open;
};
