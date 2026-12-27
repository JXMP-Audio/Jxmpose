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

#include "ardour/session.h"

#include "widgets/tooltips.h"

#include "plugin_panel.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace ArdourWidgets;

PluginPanel::PluginPanel ()
	: _search (_("Search"))
	, _list (false, false)
	, _filter_open (false)
{
	_search.set_width_chars (8);
	set_tooltip (_search, _("Search all plugins by name, maker or type"));

	_filter_button.set_name ("generic button");
	_filter_button.set_alignment (0.0, 0.5);
	_filter_button.set_text_ellipsize (Pango::ELLIPSIZE_END);
	set_tooltip (_filter_button, _("Which plugins to list"));

	_group_scroller.add (_groups);
	_group_scroller.set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
	_filter_page.set_spacing (3);
	_filter_page.pack_start (_kinds, false, false);
	_filter_page.pack_start (_group_scroller, true, true);

	_list_scroller.add (_list);
	_list_scroller.set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);

	_hint.set_name ("EditorInfoLine");
	_hint.set_alignment (0, 0.5);
	_hint.set_ellipsize (Pango::ELLIPSIZE_END);

	set_spacing (3);
	set_border_width (2);
	pack_start (_search, false, false);
	pack_start (_filter_button, false, false);
	pack_start (_filter_page, true, true);
	pack_start (_list_scroller, true, true);
	pack_start (_hint, false, false);
	show_all ();
	/* the pages show in turns, whatever the parent does */
	_filter_page.set_no_show_all ();
	_list_scroller.set_no_show_all ();

	_search.signal_search_string_updated ().connect (sigc::mem_fun (*this, &PluginPanel::search_changed));
	_filter_button.signal_clicked.connect ([this] () { open_filter (!_filter_open); });
	_kinds.Picked.connect ([this] (PluginCatalog::Kind k) {
		_filter.kind = k;
		_kinds.set_kind (k);
		_groups.show_groups (_filter);
		refill ();
	});
	_groups.Picked.connect ([this] (PluginCatalog::Group g, std::string const& maker) {
		_filter.group = g;
		_filter.maker = maker;
		open_filter (false);
		if (!_filter.search.empty ()) {
			_search.reset ();
		}
		refill ();
	});
	_list.Refilled.connect (sigc::mem_fun (*this, &PluginPanel::show_hint));
	_list.Chosen.connect (sigc::mem_fun (*this, &PluginPanel::chosen));

	open_filter (false);
	refill ();
}

void
PluginPanel::open_filter (bool yn)
{
	_filter_open = yn;
	if (yn) {
		_kinds.set_kind (_filter.kind);
		_groups.show_groups (_filter);
	}
	_filter_page.set_visible (yn);
	_list_scroller.set_visible (!yn);
	_filter_button.set_active (yn);
}

void
PluginPanel::refill ()
{
	_filter_button.set_text (PluginCatalog::group_name (_filter) + u8" \u00B7 " + PluginCatalog::kind_name (_filter.kind) + u8"  \u25BE");
	_list.show_plugins (_filter);
}

void
PluginPanel::show_hint ()
{
	_hint.set_text (_list.n_plugins () == 0 ? _("Nothing found") : _("Double-click or drag to add"));
}

void
PluginPanel::search_changed (std::string const& s)
{
	if (_filter.search == s) {
		return;
	}
	_filter.search = s;
	if (_filter_open) {
		open_filter (false);
	}
	refill ();
}

void
PluginPanel::chosen (PluginInfoPtr pip, bool)
{
	if (!_session) {
		return;
	}
	int const n = PluginCatalog::add_to_selected (*_session, pip);
	if (n > 0) {
		show_hint ();
	} else {
		_hint.set_text (n < 0 ? _("Select a track first") : _("The plugin could not be added"));
	}
}
