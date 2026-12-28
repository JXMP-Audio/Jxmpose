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

#include "pbd/compose.h"

#include "ardour/plugin_manager.h"

#include "gtkmm2ext/gui_thread.h"
#include "gtkmm2ext/keyboard.h"
#include "gtkmm2ext/utils.h"

#include "plugin_views.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace Gtkmm2ext;

PluginListView::PluginListView (bool wide, bool one_click)
	: _star_column (0)
	, _one_click (one_click)
{
	_model = Gtk::ListStore::create (_columns);
	set_model (_model);

	Gtk::CellRendererText* star = Gtk::manage (new Gtk::CellRendererText);
	_star_column = Gtk::manage (new Gtk::TreeViewColumn ("", *star));
	_star_column->add_attribute (star->property_text (), _columns.star);
	_star_column->add_attribute (star->property_foreground (), _columns.star_color);
	append_column (*_star_column);

	Gtk::CellRendererText* name = Gtk::manage (new Gtk::CellRendererText);
	name->property_ellipsize () = Pango::ELLIPSIZE_END;
	Gtk::TreeViewColumn* name_column = Gtk::manage (new Gtk::TreeViewColumn ("", *name));
	name_column->add_attribute (name->property_text (), _columns.name);
	name_column->set_expand (true);
	append_column (*name_column);

	if (wide) {
		Gtk::CellRendererText* info = Gtk::manage (new Gtk::CellRendererText);
		info->property_xalign ()     = 1.0;
		info->property_foreground () = "#A4A9AD";
		Gtk::TreeViewColumn* info_column = Gtk::manage (new Gtk::TreeViewColumn ("", *info));
		info_column->add_attribute (info->property_text (), _columns.info);
		append_column (*info_column);
	}

	set_name ("EditGroupList");
	set_headers_visible (false);
	set_can_focus (false);
	set_enable_search (false);
	get_selection ()->set_mode (Gtk::SELECTION_SINGLE);
	if (UIConfiguration::instance ().get_use_tooltips ()) {
		set_tooltip_column (_columns.tip.index ());
	}

	if (!one_click) {
		add_object_drag (_columns.plugin.index (), "x-ardour/plugin.favorite", Gtk::TARGET_SAME_APP);
		set_drag_column (1); /* the name: the place in the view, not in the model */
	}

	PluginManager& mgr (PluginManager::instance ());
	mgr.PluginListChanged.connect (_manager_connections, invalidator (*this), std::bind (&PluginListView::refill, this), gui_context ());
	mgr.PluginStatusChanged.connect (_manager_connections, invalidator (*this), std::bind (&PluginListView::status_changed, this), gui_context ());
	mgr.PluginStatsChanged.connect (_manager_connections, invalidator (*this), [this] () {
		if (_filter.group == PluginCatalog::Recent) {
			refill ();
		}
	}, gui_context ());
	PluginCatalog::Release.connect (sigc::mem_fun (*this, &PluginListView::release));
}

void
PluginListView::release ()
{
	_manager_connections.drop_connections ();
	_model->clear ();
}

void
PluginListView::show_plugins (PluginCatalog::Filter const& f)
{
	_filter = f;
	refill ();
	if (get_realized ()) {
		scroll_to_point (0, 0);
	}
}

void
PluginListView::set_star (Gtk::TreeModel::Row const& row)
{
	PluginPresetPtr ppp = row[_columns.plugin];
	bool const      fav = PluginCatalog::is_favorite (ppp->_pip);

	row[_columns.star]       = fav ? u8"\u2605" : u8"\u2606";
	row[_columns.star_color] = fav ? "#F2C94C" : "#8B8F93";
}

void
PluginListView::refill ()
{
	_model->clear ();
	for (auto const& p : PluginCatalog::list (_filter)) {
		Gtk::TreeModel::Row row  = *_model->append ();
		std::string const   info = PluginCatalog::maker (p) + (p->category.empty () ? "" : u8" \u00B7 " + p->category);

		row[_columns.name]   = PluginCatalog::display_name (p);
		row[_columns.info]   = info;
		row[_columns.tip]    = markup_escape_text (p->name + "\n" + info + u8" \u00B7 " + PluginManager::plugin_type_name (p->type));
		row[_columns.plugin] = PluginPresetPtr (new PluginPreset (p));
		set_star (row);
	}
	Refilled (); /* EMIT SIGNAL */
}

void
PluginListView::status_changed ()
{
	/* a plugin may have been hidden or shown again: then the rows change */
	std::vector<PluginInfoPtr> const now = PluginCatalog::list (_filter);

	bool same = now.size () == _model->children ().size ();
	size_t n  = 0;
	for (auto i = _model->children ().begin (); same && i != _model->children ().end (); ++i, ++n) {
		PluginPresetPtr ppp = (*i)[_columns.plugin];
		same = ppp->_pip == now[n];
	}
	if (!same) {
		refill ();
		return;
	}
	for (auto const& row : _model->children ()) {
		set_star (row);
	}
}

void
PluginListView::move_selection (int by)
{
	int const n = n_plugins ();
	if (n == 0) {
		return;
	}
	Gtk::TreeModel::iterator i   = get_selection ()->get_selected ();
	int                      pos = i ? _model->get_path (i)[0] + by : 0;

	Gtk::TreeModel::Path path;
	path.push_back (std::max (0, std::min (n - 1, pos)));
	get_selection ()->select (path);
	scroll_to_row (path);
}

void
PluginListView::choose_selected (bool more)
{
	Gtk::TreeModel::iterator i = get_selection ()->get_selected ();
	if (!i) {
		i = _model->children ().begin ();
	}
	if (!i) {
		return;
	}
	PluginPresetPtr ppp = (*i)[_columns.plugin];
	Chosen (ppp->_pip, more); /* EMIT SIGNAL */
}

bool
PluginListView::on_button_press_event (GdkEventButton* ev)
{
	Gtk::TreeModel::Path path;
	Gtk::TreeViewColumn* column;
	int                  cx, cy;

	if (ev->button != 1 || !get_path_at_pos ((int) ev->x, (int) ev->y, path, column, cx, cy)) {
		return DnDTreeView::on_button_press_event (ev);
	}

	if (column == _star_column) {
		if (ev->type == GDK_BUTTON_PRESS) {
			PluginPresetPtr ppp = (*_model->get_iter (path))[_columns.plugin];
			PluginCatalog::set_favorite (ppp->_pip, !PluginCatalog::is_favorite (ppp->_pip));
		}
		return true;
	}

	if (ev->type == (_one_click ? GDK_BUTTON_PRESS : GDK_2BUTTON_PRESS)) {
		get_selection ()->select (path);
		choose_selected (Keyboard::modifier_state_contains (ev->state, Keyboard::PrimaryModifier));
		return true;
	}

	return DnDTreeView::on_button_press_event (ev);
}

/* ****************************************************************************/

PluginGroupView::PluginGroupView ()
{
	_model = Gtk::ListStore::create (_columns);
	set_model (_model);

	Gtk::CellRendererText* name = Gtk::manage (new Gtk::CellRendererText);
	name->property_ellipsize () = Pango::ELLIPSIZE_END;
	Gtk::TreeViewColumn* name_column = Gtk::manage (new Gtk::TreeViewColumn ("", *name));
	name_column->add_attribute (name->property_text (), _columns.name);
	name_column->set_expand (true);
	append_column (*name_column);

	Gtk::CellRendererText* count = Gtk::manage (new Gtk::CellRendererText);
	count->property_xalign ()     = 1.0;
	count->property_foreground () = "#A4A9AD";
	Gtk::TreeViewColumn* count_column = Gtk::manage (new Gtk::TreeViewColumn ("", *count));
	count_column->add_attribute (count->property_text (), _columns.count);
	append_column (*count_column);

	set_name ("EditGroupList");
	set_headers_visible (false);
	set_can_focus (false);
	set_enable_search (false);
	get_selection ()->set_mode (Gtk::SELECTION_SINGLE);

	PluginManager& mgr (PluginManager::instance ());
	auto           changed = [this] () {
		/* a closed list is filled when it opens */
		if (get_mapped ()) {
			refill ();
		}
	};
	mgr.PluginListChanged.connect (_manager_connections, invalidator (*this), changed, gui_context ());
	mgr.PluginStatusChanged.connect (_manager_connections, invalidator (*this), std::bind (changed), gui_context ());
	mgr.PluginStatsChanged.connect (_manager_connections, invalidator (*this), changed, gui_context ());
	PluginCatalog::Release.connect (sigc::mem_fun (*this, &PluginGroupView::release));
}

void
PluginGroupView::release ()
{
	_manager_connections.drop_connections ();
}

void
PluginGroupView::show_groups (PluginCatalog::Filter const& f)
{
	_filter = f;
	refill ();
}

void
PluginGroupView::refill ()
{
	struct Line {
		std::string name;
		std::string count;
		int         group;
		std::string maker;
	};

	std::vector<Line> lines;
	for (auto const& g : PluginCatalog::groups (_filter.kind)) {
		if (g.first.group == PluginCatalog::Maker && lines.back ().group != PluginCatalog::Maker) {
			lines.push_back (Line { _("Makers:"), "", -1, "" });
		}
		lines.push_back (Line { PluginCatalog::group_name (g.first), string_compose ("%1", g.second), g.first.group, g.first.maker });
	}

	/* mostly only the numbers change: then the list stays where it is scrolled to */
	bool   same = lines.size () == _model->children ().size ();
	size_t n    = 0;
	for (auto i = _model->children ().begin (); same && i != _model->children ().end (); ++i, ++n) {
		std::string const name = (*i)[_columns.name];
		same = name == lines[n].name;
	}
	if (!same) {
		_model->clear ();
		for (size_t i = 0; i < lines.size (); ++i) {
			_model->append ();
		}
	}

	get_selection ()->unselect_all ();
	n = 0;
	for (auto i = _model->children ().begin (); i != _model->children ().end (); ++i, ++n) {
		Line const&         l   = lines[n];
		Gtk::TreeModel::Row row = *i;
		row[_columns.name]      = l.name;
		row[_columns.count]     = l.count;
		row[_columns.group]     = l.group;
		row[_columns.heading]   = l.group < 0;
		if (l.group == _filter.group && l.maker == _filter.maker && _filter.search.empty ()) {
			get_selection ()->select (row);
		}
	}
}

bool
PluginGroupView::on_button_press_event (GdkEventButton* ev)
{
	Gtk::TreeModel::Path path;
	Gtk::TreeViewColumn* column;
	int                  cx, cy;

	if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS || !get_path_at_pos ((int) ev->x, (int) ev->y, path, column, cx, cy)) {
		return true;
	}
	Gtk::TreeModel::Row row = *_model->get_iter (path);
	if (row[_columns.heading]) {
		return true;
	}
	get_selection ()->select (path);
	/* copies: the slot may refill the list */
	int const         group = row[_columns.group];
	std::string const name  = row[_columns.name];
	Picked (PluginCatalog::Group (group), group == PluginCatalog::Maker ? name : std::string ()); /* EMIT SIGNAL */
	return true;
}

/* ****************************************************************************/

PluginKindButtons::PluginKindButtons ()
	: Gtk::HBox (false, 1)
{
	for (int i = 0; i < 3; ++i) {
		PluginCatalog::Kind const k = PluginCatalog::Kind (i);
		_buttons[i].set_text (PluginCatalog::kind_name (k));
		_buttons[i].set_name ("tab button");
		_buttons[i].set_corner_radius (2);
		_buttons[i].signal_clicked.connect ([this, k] () { Picked (k); /* EMIT SIGNAL */ });
		pack_start (_buttons[i], true, true);
	}
	set_kind (PluginCatalog::Effects);
	show_all ();
}

void
PluginKindButtons::set_kind (PluginCatalog::Kind k)
{
	for (int i = 0; i < 3; ++i) {
		_buttons[i].set_active (i == k);
	}
}
