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

#include <ydk/gdkkeysyms.h>
#include <ytkmm/alignment.h>
#include <ytkmm/frame.h>
#include <ytkmm/separator.h>

#include "pbd/compose.h"

#include "ardour/plugin_manager.h"
#include "ardour/session.h"

#include "gtkmm2ext/gui_thread.h"
#include "gtkmm2ext/keyboard.h"
#include "gtkmm2ext/utils.h"

#include "widgets/tooltips.h"

#include "ardour_message.h"
#include "ardour_ui.h"
#include "plugin_picker.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace ArdourWidgets;
using Gtkmm2ext::Keyboard;

PluginPicker&
PluginPicker::instance ()
{
	/* lives until the program ends, like the other shared popups */
	static PluginPicker* p = 0;
	if (!p) {
		p = new PluginPicker;
	}
	return *p;
}

PluginPicker::PluginPicker ()
	: Gtk::Window (Gtk::WINDOW_TOPLEVEL)
	, _search (_("Search name, maker or type"))
	, _list (true, true)
	, _none (_("No instrument"))
	, _manage (_("Manage plugins..."))
	, _picker_session (0)
{
	float const scale = UIConfiguration::instance ().get_ui_scale ();

	set_title (_("Add plugin"));
	set_name ("ArdourWindow");
	set_decorated (false);
	set_resizable (false);
	set_skip_taskbar_hint (true);
	set_skip_pager_hint (true);
	set_type_hint (Gdk::WINDOW_TYPE_HINT_DIALOG);

	_group_scroller.add (_groups);
	_group_scroller.set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
	_group_scroller.set_size_request (rintf (186 * scale), -1);
	_list_scroller.add (_list);
	_list_scroller.set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);

	_heading.set_alignment (0, 0.5);
	_heading.set_padding (6, 4);
	_where.set_alignment (0, 0.5);
	_where.set_ellipsize (Pango::ELLIPSIZE_END);
	_none.set_name ("generic button");
	_manage.set_name ("generic button");
	set_tooltip (_manage, _("Hide plugins, fix plugins that do not load, choose folders"));

	Gtk::HBox* top = Gtk::manage (new Gtk::HBox (false, 8));
	top->pack_start (_search, true, true);
	top->pack_start (_kinds, false, false);

	Gtk::VBox* right = Gtk::manage (new Gtk::VBox (false, 2));
	right->pack_start (_heading, false, false);
	right->pack_start (_list_scroller, true, true);

	Gtk::HBox* middle = Gtk::manage (new Gtk::HBox (false, 8));
	middle->pack_start (_group_scroller, false, false);
	middle->pack_start (*right, true, true);

	Gtk::HBox* bottom = Gtk::manage (new Gtk::HBox (false, 8));
	bottom->pack_start (_where, true, true);
	bottom->pack_start (_none, false, false);
	bottom->pack_start (_manage, false, false);

	Gtk::VBox* all = Gtk::manage (new Gtk::VBox (false, 8));
	all->set_border_width (10);
	all->pack_start (*top, false, false);
	all->pack_start (*middle, true, true);
	all->pack_start (*bottom, false, false);

	Gtk::Frame* frame = Gtk::manage (new Gtk::Frame);
	frame->set_shadow_type (Gtk::SHADOW_OUT);
	frame->add (*all);
	frame->set_size_request (rintf (720 * scale), rintf (600 * scale));
	add (*frame);
	frame->show_all ();

	_search.signal_search_string_updated ().connect (sigc::mem_fun (*this, &PluginPicker::search_changed));
	_kinds.Picked.connect ([this] (PluginCatalog::Kind k) {
		_filter.kind = k;
		refill (true);
	});
	_groups.Picked.connect ([this] (PluginCatalog::Group g, std::string const& maker) {
		_filter.group = g;
		_filter.maker = maker;
		_filter.search.clear ();
		_search.set_text ("");
		refill (false);
	});
	_list.Chosen.connect (sigc::mem_fun (*this, &PluginPicker::chosen));
	_none.signal_clicked.connect ([this] () { chosen (PluginInfoPtr (), false); });
	_manage.signal_clicked.connect (sigc::mem_fun (*this, &PluginPicker::manage_plugins));
	PluginCatalog::Release.connect (sigc::mem_fun (*this, &PluginPicker::close));
}

void
PluginPicker::add_plugin (Session& s, Gtk::Widget& from, PluginCatalog::Kind kind, std::string const& where, UsePlugins use)
{
	PluginPicker& p (instance ());
	p.close ();
	p._picker_session = &s;
	p._use_plugins    = use;
	p._filter.kind    = kind;
	p._where.set_text (where);
	p._none.hide ();
	p._manage.show ();
	p._kinds.show ();
	s.DropReferences.connect (p._session_connection, invalidator (p), std::bind (&PluginPicker::close, &p), gui_context ());
	p.open (from);
}

void
PluginPicker::choose_instrument (Gtk::Widget& from, bool allow_none, UseInstrument use)
{
	PluginPicker& p (instance ());
	p.close ();
	p._use_instrument = use;
	p._filter.kind    = PluginCatalog::Instruments;
	p._where.set_text (_("Click an instrument to use it"));
	p._none.set_visible (allow_none);
	/* may be opened from a dialog that blocks the other windows */
	p._manage.hide ();
	p._kinds.hide ();
	p.open (from);
}

void
PluginPicker::open (Gtk::Widget& from)
{
	/* a maker of effects may have no instruments; an empty list helps nobody */
	_filter.search.clear ();
	_search.set_text ("");
	if (PluginCatalog::list (_filter).empty ()) {
		_filter.group = PluginCatalog::AllPlugins;
		_filter.maker.clear ();
	}
	refill (true);

	Gtk::Window* parent = dynamic_cast<Gtk::Window*> (from.get_toplevel ());
	if (parent) {
		set_transient_for (*parent);
	}

	/* at the mouse, but inside of the monitor */
	Glib::RefPtr<Gdk::Screen> screen = from.get_screen ();
	int                       x, y;
	Gdk::ModifierType         mask;
	from.get_display ()->get_pointer (x, y, mask);
	Gdk::Rectangle mon;
	screen->get_monitor_geometry (screen->get_monitor_at_point (x, y), mon);
	Gtk::Requisition const r = size_request ();
	x = std::max (mon.get_x (), std::min (x, mon.get_x () + mon.get_width () - r.width));
	y = std::max (mon.get_y (), std::min (y, mon.get_y () + mon.get_height () - r.height));

	move (x, y);
	present ();
	move (x, y);
	_search.grab_focus ();
	/* clicks in the other windows of the program come here and close this,
	 * also when a dialog has the grab
	 */
	gtk_grab_add (GTK_WIDGET (gobj ()));
}

void
PluginPicker::close ()
{
	if (get_visible ()) {
		gtk_grab_remove (GTK_WIDGET (gobj ()));
		hide ();
		unset_transient_for ();
	}
	_session_connection.disconnect ();
	_use_plugins    = UsePlugins ();
	_use_instrument = UseInstrument ();
	_picker_session = 0;
}

void
PluginPicker::refill (bool groups)
{
	_kinds.set_kind (_filter.kind);
	if (groups) {
		_groups.show_groups (_filter);
	} else if (!_filter.search.empty ()) {
		_groups.get_selection ()->unselect_all ();
	}
	_list.show_plugins (_filter);

	std::string heading;
	if (_list.n_plugins () == 0) {
		heading = _("Nothing found");
	} else if (!_filter.search.empty ()) {
		heading = _("Results in all plugins");
	} else {
		heading = PluginCatalog::group_name (_filter);
	}
	_heading.set_markup ("<b>" + Gtkmm2ext::markup_escape_text (heading) + "</b>");
}

void
PluginPicker::search_changed (std::string const& s)
{
	if (_filter.search == s) {
		return;
	}
	_filter.search = s;
	/* back from a search: the group is selected again */
	refill (s.empty ());
}

void
PluginPicker::chosen (PluginInfoPtr pip, bool more)
{
	if (!_use_instrument.empty ()) {
		UseInstrument use = _use_instrument;
		close ();
		use (pip);
		return;
	}

	if (_use_plugins.empty () || !_picker_session || !pip) {
		close ();
		return;
	}

	UsePlugins use     = _use_plugins;
	Session*   session = _picker_session;
	if (!more) {
		close ();
	}

	PluginPtr p = pip->load (*session);
	if (!p) {
		close ();
		ArdourMessageDialog msg (string_compose (_("The plugin \"%1\" could not be loaded."), pip->name), false, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
		msg.run ();
		return;
	}
	SelectedPlugins plugins;
	plugins.push_back (p);
	use (plugins);
}

void
PluginPicker::manage_plugins ()
{
	close ();
	ARDOUR_UI::instance ()->show_plugin_manager ();
}

bool
PluginPicker::on_key_press_event (GdkEventKey* ev)
{
	switch (ev->keyval) {
		case GDK_Escape:
			close ();
			return true;
		case GDK_Up:
		case GDK_KP_Up:
			_list.move_selection (-1);
			return true;
		case GDK_Down:
		case GDK_KP_Down:
			_list.move_selection (1);
			return true;
		case GDK_Return:
		case GDK_KP_Enter:
			_list.choose_selected (Keyboard::modifier_state_contains (ev->state, Keyboard::PrimaryModifier));
			return true;
		case GDK_a:
			if (Keyboard::modifier_state_equals (ev->state, Keyboard::PrimaryModifier)) {
				_search.select_region (0, -1);
				return true;
			}
			break;
		default:
			break;
	}
	return Gtk::Window::on_key_press_event (ev);
}

bool
PluginPicker::on_button_press_event (GdkEventButton* ev)
{
	if (get_window () && gdk_window_get_toplevel (ev->window) != get_window ()->gobj ()) {
		close ();
		return true;
	}
	return Gtk::Window::on_button_press_event (ev);
}

bool
PluginPicker::on_focus_out_event (GdkEventFocus* ev)
{
	bool const rv = Gtk::Window::on_focus_out_event (ev);
	close ();
	return rv;
}

bool
PluginPicker::on_delete_event (GdkEventAny*)
{
	close ();
	return true;
}

/* ****************************************************************************/

InstrumentButton::InstrumentButton (bool allow_none)
	: _allow_none (allow_none)
	, _user_choice (false)
	, _instrument (PluginCatalog::default_instrument ())
{
	_label.set_alignment (0, 0.5);
	_label.set_ellipsize (Pango::ELLIPSIZE_END);
	_label.set_width_chars (16);
	_label.show ();
	add (_label);
	update_label ();

	PluginManager::instance ().PluginListChanged.connect (_manager_connection, invalidator (*this), std::bind (&InstrumentButton::plugins_changed, this), gui_context ());
	PluginCatalog::Release.connect (sigc::mem_fun (*this, &InstrumentButton::release));
}

std::string
InstrumentButton::selected_instrument_name () const
{
	return _instrument ? _instrument->name : "";
}

void
InstrumentButton::on_clicked ()
{
	Gtk::Button::on_clicked ();
	PluginPicker::choose_instrument (*this, _allow_none, sigc::mem_fun (*this, &InstrumentButton::set_instrument));
}

void
InstrumentButton::set_instrument (PluginInfoPtr p)
{
	_user_choice = true;
	if (p == _instrument) {
		return;
	}
	_instrument = p;
	update_label ();
	_changed (); /* EMIT SIGNAL */
}

void
InstrumentButton::plugins_changed ()
{
	/* the scan made new objects for the same plugins */
	PluginInfoPtr p;
	if (_instrument) {
		p = PluginCatalog::find (_instrument->type, _instrument->unique_id);
	}
	if (!p && (_instrument || !_user_choice)) {
		p = PluginCatalog::default_instrument ();
	}
	if (p != _instrument) {
		_instrument = p;
		update_label ();
		_changed (); /* EMIT SIGNAL */
	}
}

void
InstrumentButton::update_label ()
{
	_label.set_text ((_instrument ? PluginCatalog::display_name (_instrument) : std::string (_("No instrument"))) + u8"  \u25BE");
}
