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

#include <glibmm/miscutils.h>
#include <ytkmm/label.h>

#include "pbd/compose.h"
#include "pbd/enumwriter.h"

#include "ardour/rc_configuration.h"
#include "ardour/types_convert.h"

#include "gtkmm2ext/gui_thread.h"
#include "gtkmm2ext/utils.h"

#include "widgets/paths_dialog.h"
#include "widgets/tooltips.h"

#include "ardour_message.h"
#include "plugin_catalog.h"
#include "plugin_scan_dialog.h"
#include "plugins_window.h"
#include "search_words.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace ArdourWidgets;

namespace {

/** what is wrong with the file, empty if nothing */
std::string
problem (PluginScanLogEntry const& e)
{
	if (!e.recent ()) {
		return _("File is missing");
	}
	int const r = e.result ();
	if (r & PluginScanLogEntry::Incompatible) {
		return _("Not compatible");
	}
	if (r & PluginScanLogEntry::Error) {
		return _("Does not load");
	}
	if (r & PluginScanLogEntry::TimeOut) {
		return _("Scan took too long");
	}
	if (r & (PluginScanLogEntry::New | PluginScanLogEntry::Updated)) {
		return _("Not scanned yet");
	}
	if (r & PluginScanLogEntry::Blacklisted) {
		return _("Turned off");
	}
	return "";
}

std::string
type_name (PluginType t)
{
	switch (t) {
		case Windows_VST:
		case LXVST:
		case MacVST:
			return X_("VST2");
		default:
			return enum_2_string (t);
	}
}

/** can the scanner try this file once more? */
bool
can_rescan (PluginType t)
{
	return t == Windows_VST || t == LXVST || t == MacVST || t == VST3 || t == AudioUnit;
}

} // namespace

PluginsWindow::PluginsWindow ()
	: ArdourWindow (_("Manage Plugins"))
	, _action_column (0)
	, _search (_("Search name, maker or type"))
	, _show (All)
{
	float const scale = UIConfiguration::instance ().get_ui_scale ();

	_model = Gtk::ListStore::create (_columns);
	_list.set_model (_model);

	struct {
		char const*                              title;
		Gtk::TreeModelColumn<std::string> const& column;
		bool                                     expand;
	} const cols[] = {
		{ _("Name"),   _columns.name,   true },
		{ _("Maker"),  _columns.maker,  false },
		{ _("Type"),   _columns.type,   false },
		{ _("Status"), _columns.status, false },
	};
	for (auto const& c : cols) {
		Gtk::CellRendererText* cell = Gtk::manage (new Gtk::CellRendererText);
		cell->property_ellipsize () = c.expand ? Pango::ELLIPSIZE_END : Pango::ELLIPSIZE_NONE;
		Gtk::TreeViewColumn* col = Gtk::manage (new Gtk::TreeViewColumn (c.title, *cell));
		col->add_attribute (cell->property_text (), c.column);
		col->set_expand (c.expand);
		col->set_sort_column (c.column);
		_list.append_column (*col);
	}

	Gtk::CellRendererText* action = Gtk::manage (new Gtk::CellRendererText);
	action->property_foreground () = "#6AA0F0";
	action->property_underline ()  = Pango::UNDERLINE_SINGLE;
	_action_column = Gtk::manage (new Gtk::TreeViewColumn ("", *action));
	_action_column->add_attribute (action->property_text (), _columns.action_text);
	_list.append_column (*_action_column);

	_list.set_name ("EditGroupList");
	_list.set_headers_visible (true);
	_list.set_enable_search (false);
	_list.set_tooltip_column (_columns.tip.index ());
	_list.signal_button_press_event ().connect (sigc::mem_fun (*this, &PluginsWindow::list_button_press), false);

	_scroller.add (_list);
	_scroller.set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);

	Gtk::HBox* top = Gtk::manage (new Gtk::HBox (false, 8));
	Gtk::HBox* tabs = Gtk::manage (new Gtk::HBox (false, 1));
	char const* const names[] = { _("All"), _("With a problem"), _("Hidden") };
	for (int i = 0; i < 3; ++i) {
		_show_buttons[i].set_text (names[i]);
		_show_buttons[i].set_name ("tab button");
		_show_buttons[i].signal_clicked.connect (sigc::bind (sigc::mem_fun (*this, &PluginsWindow::set_show), Show (i)));
		tabs->pack_start (_show_buttons[i], false, false);
	}
	top->pack_start (*tabs, false, false);
	top->pack_start (_search, true, true);

	Gtk::HBox* bottom = Gtk::manage (new Gtk::HBox (false, 8));
	auto folder_button = [&] (std::string const& text, std::string const& tip) {
		ArdourButton* b = Gtk::manage (new ArdourButton (text));
		b->set_name ("generic button");
		set_tooltip (*b, tip);
		bottom->pack_start (*b, false, false);
		return b;
	};
#ifdef VST3_SUPPORT
	folder_button (_("VST3 folders..."), _("More folders with VST3 plugins, besides the usual ones"))->signal_clicked.connect ([this] () {
		edit_folders (_("VST3 folders"), "",
		              sigc::mem_fun (*Config, &RCConfiguration::get_plugin_path_vst3),
		              sigc::mem_fun (*Config, &RCConfiguration::set_plugin_path_vst3));
	});
#endif
#ifdef WINDOWS_VST_SUPPORT
	folder_button (_("VST2 folders..."), _("Folders with VST2 plugins"))->signal_clicked.connect ([this] () {
		edit_folders (_("VST2 folders"), PluginManager::instance ().get_default_windows_vst_path (),
		              sigc::mem_fun (*Config, &RCConfiguration::get_plugin_path_vst),
		              sigc::mem_fun (*Config, &RCConfiguration::set_plugin_path_vst));
	});
#endif
#ifdef LXVST_SUPPORT
	folder_button (_("VST2 folders..."), _("Folders with VST2 plugins"))->signal_clicked.connect ([this] () {
		edit_folders (_("VST2 folders"), PluginManager::instance ().get_default_lxvst_path (),
		              sigc::mem_fun (*Config, &RCConfiguration::get_plugin_path_lxvst),
		              sigc::mem_fun (*Config, &RCConfiguration::set_plugin_path_lxvst));
	});
#endif
	ArdourButton* scan_button = Gtk::manage (new ArdourButton (_("Scan for new plugins")));
	scan_button->set_name ("generic button");
	scan_button->signal_clicked.connect (sigc::mem_fun (*this, &PluginsWindow::scan));
	bottom->pack_end (*scan_button, false, false);

	Gtk::VBox* all = Gtk::manage (new Gtk::VBox (false, 8));
	all->set_border_width (10);
	all->pack_start (*top, false, false);
	all->pack_start (_scroller, true, true);
	all->pack_start (*bottom, false, false);
	add (*all);
	all->show_all ();
	set_default_size (rintf (820 * scale), rintf (560 * scale));

	_search.signal_search_string_updated ().connect ([this] (std::string const& s) {
		if (s != _needle) {
			_needle = s;
			refill ();
		}
	});

	PluginManager& mgr (PluginManager::instance ());
	mgr.PluginListChanged.connect (_manager_connections, invalidator (*this), std::bind (&PluginsWindow::refresh, this), gui_context ());
	mgr.PluginScanLogChanged.connect (_manager_connections, invalidator (*this), std::bind (&PluginsWindow::refresh, this), gui_context ());
	mgr.PluginStatusChanged.connect (_manager_connections, invalidator (*this), std::bind (&PluginsWindow::refresh, this), gui_context ());
	PluginCatalog::Release.connect (sigc::mem_fun (*this, &PluginsWindow::release));

	set_show (All);
}

void
PluginsWindow::release ()
{
	_manager_connections.drop_connections ();
	_model->clear ();
}

void
PluginsWindow::set_show (Show s)
{
	_show = s;
	for (int i = 0; i < 3; ++i) {
		_show_buttons[i].set_active (i == s);
	}
	refill ();
}

void
PluginsWindow::refill ()
{
	std::vector<std::shared_ptr<PluginScanLogEntry>> log;
	PluginManager::instance ().scan_log (log);

	_model->clear ();
	for (auto const& e : log) {
		if (e->nfo ().empty ()) {
			add_row (e, PluginInfoPtr ());
		}
		for (auto const& p : e->nfo ()) {
			add_row (e, p);
		}
	}
}

/** the same list again: stay at the same place of it */
void
PluginsWindow::refresh ()
{
	Gtk::TreeModel::Path first, last;
	bool const           scrolled = _list.get_realized () && _list.get_visible_range (first, last) && first[0] > 0;

	refill ();

	int const n = _model->children ().size ();
	if (scrolled && n > 0) {
		Gtk::TreeModel::Path path;
		path.push_back (std::min (first[0], n - 1));
		_list.scroll_to_row (path, 0.0);
	}
}

void
PluginsWindow::add_row (std::shared_ptr<PluginScanLogEntry> e, PluginInfoPtr p)
{
	std::string const wrong  = problem (*e);
	bool              hidden = false;

	if (p) {
		PluginManager::PluginStatusType const st = PluginManager::instance ().get_status (p);
		if (p->is_internal () || st == PluginManager::Concealed) {
			return;
		}
		hidden = st == PluginManager::Hidden;
	}
	if ((_show == Problems && wrong.empty ()) || (_show == Hidden && !hidden)) {
		return;
	}

	std::string const name  = p ? PluginCatalog::display_name (p) : Glib::path_get_basename (e->path ());
	std::string const maker = p ? PluginCatalog::maker (p) : "";
	std::string const type  = type_name (e->type ());

	if (!search_words_match (name + " " + maker + " " + type + " " + (p ? p->category : ""), _needle)) {
		return;
	}

	Action      action = Nothing;
	std::string text;
	if (!e->recent ()) {
		action = Forget;
		text   = _("Forget missing");
	} else if (!wrong.empty ()) {
		if (can_rescan (e->type ())) {
			action = Rescan;
			text   = _("Scan again");
		}
	} else if (p) {
		action = hidden ? Unhide : Hide;
		text   = hidden ? _("Show") : _("Hide");
	}

	std::string tip = name;
	if (e->type () != LV2) {
		tip += "\n" + e->path ();
	}
	if (!wrong.empty () && !e->log ().empty ()) {
		tip += "\n\n" + e->log ();
	}

	Gtk::TreeModel::Row row = *_model->append ();
	row[_columns.name]        = name;
	row[_columns.maker]       = maker;
	row[_columns.type]        = type;
	row[_columns.status]      = !wrong.empty () ? wrong : hidden ? _("Hidden") : _("OK");
	row[_columns.action_text] = text;
	row[_columns.action]      = action;
	row[_columns.tip]         = Gtkmm2ext::markup_escape_text (tip);
	row[_columns.entry]       = e;
	row[_columns.plugin]      = p;
}

bool
PluginsWindow::list_button_press (GdkEventButton* ev)
{
	Gtk::TreeModel::Path path;
	Gtk::TreeViewColumn* column;
	int                  cx, cy;

	if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS || !_list.get_path_at_pos ((int) ev->x, (int) ev->y, path, column, cx, cy) || column != _action_column) {
		return false;
	}
	/* copies: the action refills the list */
	Gtk::TreeModel::Row                 row    = *_model->get_iter (path);
	int const                           action = row[_columns.action];
	std::shared_ptr<PluginScanLogEntry> e      = row[_columns.entry];
	PluginInfoPtr                       p      = row[_columns.plugin];
	act (Action (action), e, p);
	return true;
}

void
PluginsWindow::act (Action a, std::shared_ptr<PluginScanLogEntry> e, PluginInfoPtr p)
{
	PluginManager& mgr (PluginManager::instance ());

	switch (a) {
		case Nothing:
			break;
		case Hide:
		case Unhide:
			mgr.set_status (p->type, p->unique_id, a == Hide ? PluginManager::Hidden : PluginManager::Normal);
			mgr.save_statuses ();
			break;
		case Rescan:
			{
				PluginScanDialog psd (false, true, this);
				mgr.rescan_plugin (e->type (), e->path ());
			}
			break;
		case Forget:
			mgr.clear_stale_log ();
			break;
	}
}

void
PluginsWindow::scan ()
{
	PluginScanDialog psd (false, true, this);
	psd.start ();
}

void
PluginsWindow::edit_folders (std::string const& title, std::string const& dflt, sigc::slot<std::string> get, sigc::slot<bool, std::string> set)
{
	PathsDialog pd (*this, title, get (), dflt);
	if (pd.run () != Gtk::RESPONSE_ACCEPT) {
		return;
	}
	pd.hide ();
	set (pd.get_serialized_paths ());
	scan ();
}
