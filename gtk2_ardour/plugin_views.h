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
#include <ytkmm/liststore.h>
#include <ytkmm/treeview.h>

#include "pbd/signals.h"

#include "gtkmm2ext/dndtreeview.h"
#include "widgets/ardour_button.h"

#include "plugin_catalog.h"

/** The plugins of one group: a star for favorites and the name, in a wide
 * list also the maker and the type.
 */
class PluginListView : public Gtkmm2ext::DnDTreeView<ARDOUR::PluginPresetPtr>
{
public:
	/** @param wide show maker and type in the row, else only in the tooltip
	 *  @param one_click a single click chooses the plugin, else a double click
	 */
	PluginListView (bool wide, bool one_click);

	void show_plugins (PluginCatalog::Filter const&);

	/** move the selection, for the arrow keys of a search field */
	void move_selection (int);
	void choose_selected (bool more);
	int  n_plugins () const { return _model->children ().size (); }

	/** a plugin was chosen; true: the user holds Ctrl to choose more of them */
	sigc::signal<void, ARDOUR::PluginInfoPtr, bool> Chosen;

	/** the rows changed, also after a scan */
	sigc::signal<void> Refilled;

protected:
	bool on_button_press_event (GdkEventButton*);

private:
	struct Columns : public Gtk::TreeModel::ColumnRecord {
		Columns ()
		{
			add (star);
			add (star_color);
			add (name);
			add (info);
			add (tip);
			add (plugin);
		}
		Gtk::TreeModelColumn<std::string>             star;
		Gtk::TreeModelColumn<std::string>             star_color;
		Gtk::TreeModelColumn<std::string>             name;
		Gtk::TreeModelColumn<std::string>             info;
		Gtk::TreeModelColumn<std::string>             tip;
		Gtk::TreeModelColumn<ARDOUR::PluginPresetPtr> plugin;
	};

	void refill ();
	void status_changed ();
	void set_star (Gtk::TreeModel::Row const&);
	void release ();

	Columns                      _columns;
	Glib::RefPtr<Gtk::ListStore> _model;
	Gtk::TreeViewColumn*         _star_column;
	PluginCatalog::Filter        _filter;
	bool                         _one_click;
	PBD::ScopedConnectionList    _manager_connections;
};

/** Built-in, Favorites, Recent, All plugins and below them the makers */
class PluginGroupView : public Gtk::TreeView
{
public:
	PluginGroupView ();

	/** fill for the kind of @p f and select its group */
	void show_groups (PluginCatalog::Filter const& f);

	sigc::signal<void, PluginCatalog::Group, std::string> Picked;

protected:
	bool on_button_press_event (GdkEventButton*);

private:
	struct Columns : public Gtk::TreeModel::ColumnRecord {
		Columns ()
		{
			add (name);
			add (count);
			add (group);
			add (heading);
		}
		Gtk::TreeModelColumn<std::string> name;
		Gtk::TreeModelColumn<std::string> count;
		Gtk::TreeModelColumn<int>         group;
		Gtk::TreeModelColumn<bool>        heading;
	};

	void refill ();
	void release ();

	Columns                      _columns;
	Glib::RefPtr<Gtk::ListStore> _model;
	PluginCatalog::Filter        _filter;
	PBD::ScopedConnectionList    _manager_connections;
};

/** Effects | Instruments | All */
class PluginKindButtons : public Gtk::HBox
{
public:
	PluginKindButtons ();

	void set_kind (PluginCatalog::Kind);

	sigc::signal<void, PluginCatalog::Kind> Picked;

private:
	ArdourWidgets::ArdourButton _buttons[3];
};
