/*
 * Copyright (C) 2023 Paul Davis <paul@linuxaudiosystems.com>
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

#include <set>

#include "ytkmm/drawingarea.h"
#include "ytkmm/label.h"
#include "ytkmm/scrollbar.h"

#include "pbd/stateful_diff_command.h"
#include "pbd/string_convert.h"
#include "pbd/unwind.h"

#include "ardour/instrument_info.h"
#include "ardour/midi_model.h"
#include "ardour/midi_region.h"
#include "ardour/midi_track.h"
#include "ardour/quantize.h"
#include "ardour/region_factory.h"
#include "ardour/smf_source.h"

#include "canvas/box.h"
#include "canvas/button.h"
#include "canvas/canvas.h"
#include "canvas/container.h"
#include "canvas/debug.h"
#include "canvas/line_set.h"
#include "canvas/rect_set.h"
#include "canvas/scroll_group.h"
#include "canvas/rectangle.h"
#include "canvas/widget.h"

#include "gtkmm2ext/actions.h"
#include "gtkmm2ext/colors.h"
#include "gtkmm2ext/rgb_macros.h"
#include "gtkmm2ext/utils.h"

#include "widgets/ardour_button.h"
#include "widgets/ardour_dropdown.h"
#include "widgets/metabutton.h"
#include "widgets/tooltips.h"

#include "ardour_ui.h"
#include "canvas_icon.h"
#include "chord_box.h"
#include "control_point.h"
#include "cross_cursor.h"
#include "editing_convert.h"
#include "editor_cursors.h"
#include "editor_drag.h"
#include "gui_thread.h"
#include "keyboard.h"
#include "midi_inspector.h"
#include "midi_util.h"
#include "paste_context.h"
#include "pianoroll_background.h"
#include "pianoroll.h"
#include "pianoroll_midi_view.h"
#include "pitch_color_dialog.h"
#include "public_editor.h"
#include "quantize_dialog.h"
#include "note_base.h"
#include "prh.h"
#include "timers.h"
#include "ui_config.h"
#include "verbose_cursor.h"

#include "pbd/i18n.h"

#undef PIANOROLL_USER_BUTTONS

using namespace PBD;
using namespace ARDOUR;
using namespace ArdourCanvas;
using namespace ArdourWidgets;
using namespace Gtkmm2ext;
using namespace Temporal;

std::map<std::string,std::string> Pianoroll::controller_name_map;


Pianoroll::Pianoroll (std::string const & name, bool with_transport, bool expandabl, bool singl_region)
	: CueEditor (name, with_transport)
	, prh (nullptr)
	, _editing_policy (ActiveView)
	, _color_mode (UIConfiguration::instance().get_default_midi_note_color_mode())
	, size_button (ArdourButton::default_elements, true)
	, automation_button (_("A"))
	, expandable (expandabl)
	, single_region (singl_region)
	, no_toggle (false)
	, bg (nullptr)
	, _active_view (nullptr)
	, _vzoom_adjustment (0., 0., 1., .02, .1)
	, _hzoom_adjustment (0., 0., 1., .02, .1)
	, _ignore_zoom_sliders (false)
	, bbt_metric (*this)
	, _visible_channel (0)
	, ignore_channel_changes (false)
	, xcursor (nullptr)
	, more_button (u8"\u22ef")
	, _time_lines (nullptr)
	, _beat_shades (nullptr)
	, midi_inspector (nullptr)
	, inspector_scroller (nullptr)
	, inspector_button (_("<"))
	, empty_view (nullptr)
{
	if (controller_name_map.empty()) {
		build_midi_controller_name_map ();
	}

	autoscroll_vertical_allowed = false;

	load_bindings ();
	register_actions ();

	size_button.set_icon (ArdourIcon::ZoomFull);
	size_button.signal_clicked.connect ([&]() { toggle_size (); });

	automation_button.signal_clicked.connect ([&]() { automation_button_clicked(); });

	using namespace Gtk::Menu_Helpers;

	policy_dropdown.add_menu_elem (MenuElem (_("All Regions"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_editing_policy), AllViews)));
	policy_dropdown.add_menu_elem (MenuElem (_("Active Region"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_editing_policy), ActiveView)));
	set_editing_policy (ActiveView);

	/* Ordering must match enum declaration order */
	colors_dropdown.add_menu_elem (MenuElem (_("Velocity"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_color_mode), ARDOUR::MeterColors)));
	colors_dropdown.add_menu_elem (MenuElem (_("Channel"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_color_mode), ARDOUR::ChannelColors)));
	colors_dropdown.add_menu_elem (MenuElem (_("Track"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_color_mode), ARDOUR::TrackColor)));
	colors_dropdown.add_menu_elem (MenuElem (_("Pitch"), sigc::bind (sigc::mem_fun (*this, &Pianoroll::set_color_mode), ARDOUR::PitchColors)));
	colors_dropdown.add_menu_elem (MenuElem (_("Setup"), sigc::mem_fun (*this, &Pianoroll::setup_colors)));
	colors_dropdown.set_active ((int) _color_mode);
	ArdourWidgets::set_tooltip (colors_dropdown, _("Color Scheme for MIDI events"));

	/* We always need the MIDI inspector to exist, but we don't pack it by default */

	midi_inspector = manage (new MidiInspector (*this));
	midi_inspector->chord_box->ReplaceChord.connect ([this](std::vector<int> intervals) { replace_chord (intervals); });
	midi_inspector->chord_box->InvertChord.connect ([this](bool up) { invert_selected_chord (up); });
	midi_inspector->chord_box->DropChord.connect ([this](std::vector<int> which_notes) { drop_selected_chord (which_notes); });

	inspector_button.signal_clicked.connect (sigc::mem_fun (*this, &Pianoroll::inspector_button_clicked));
	ArdourWidgets::set_tooltip (inspector_button, _("Expand/Collapse MIDI tools"));

	build_upper_toolbar ();
	build_grid_type_menu ();
	build_draw_midi_menus();
	build_lower_toolbar ();
	build_canvas ();

	set_action_defaults ();
	set_mouse_mode (Editing::MouseContent, true);

	UIConfiguration::instance().ParameterChanged.connect (sigc::mem_fun (*this, &Pianoroll::parameter_changed));
}

Pianoroll::~Pianoroll ()
{
	for (auto & [region,view] : region_view_map) {
		delete view;
	}

	for (auto & [param,lane] : automation_lanes) {
		delete lane;
	}

	if (!inspector_scroller) {
		/* the inspector was never packed, and so GTKmm mechanisms
		   based on manage (Widget) won't take care of this for us.
		*/
		delete midi_inspector;
	}

	delete inspector_scroller;

	view_connections.drop_connections ();
	_update_connection.disconnect ();
	selection_connection.disconnect ();

	drop_grid (); // unparent gridlines before deleting _canvas_viewport

	delete bg;
	delete xcursor;
}

void
Pianoroll::inspector_button_clicked ()
{
	if (inspector_scroller) {
		set_inspector_visibility (!inspector_scroller->is_visible());
	} else {
		set_inspector_visibility (true);
	}
}

void
Pianoroll::set_inspector_visibility (bool yn)
{
	if (!inspector_scroller) {

		if (!yn) {
			/* nothing to do */
			return;
		}

		inspector_scroller = new Gtk::ScrolledWindow; /* Note: not managed, must be explicitly deleted */
		inspector_scroller->add (*midi_inspector);
		inspector_scroller->set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);

		UIConfiguration::instance().DPIReset.connect ([this]() { inspector_scroller->queue_resize(); });

		midi_inspector->show_all ();
	}

	if (yn) {
		if (!inspector_scroller->get_parent()) {
			_hpacker.pack_start (*inspector_scroller, false, false);
			_hpacker.reorder_child (*inspector_scroller, 0);
		}
		inspector_scroller->show();
	} else {
		if (inspector_scroller->get_parent()) {
			_hpacker.remove (*inspector_scroller);
		}
		inspector_scroller->hide();
	}

	instant_save ();
}

void
Pianoroll::toggle_size()
{
	PublicEditor::instance().toggle_main ();
}

void
Pianoroll::setup_colors ()
{
	PitchColorDialog pcd;

	pcd.ColorsChanged.connect ([this]() { update_pitch_colors(); });

	pcd.present ();
	pcd.run();
}

void
Pianoroll::update_pitch_colors ()
{
	for (auto & [region,view] : region_view_map) {
		view->color_handler ();
	}

	NoteBase::save_colors ();
}

void
Pianoroll::set_editing_policy (EditingPolicy ep)
{
	if (_editing_policy == AllViews && ep == ActiveView) {
		/* clear selection to avoid keeping things that we won't be able to interact with */
		for (auto & [region,view] : region_view_map) {
			if (view != _active_view) {
				view->clear_selection ();
			}
		}
	}

	_editing_policy = ep;
	std::string txt;
	switch (_editing_policy) {
	case AllViews:
		txt = _("All Regions");
		break;
	case ActiveView:
		txt = _("Active Region");
		break;
	}

	policy_dropdown.set_text (txt);

	set_sensitivities ();
}

void
Pianoroll::set_sensitivities ()
{
	if (_editing_policy == ActiveView) {
		for (auto & [region,view] : region_view_map) {
			bool is_active = (view == _active_view);
			view->set_sensitive (is_active);
			view->show_start (is_active);
			view->show_end (is_active);
		}
	} else {
		for (auto & [region,view] : region_view_map) {
			view->set_sensitive (true);
			view->show_start (false);
			view->show_end (false);
		}
	}
}

void
Pianoroll::set_show_source (bool yn)
{
	EC_LOCAL_TEMPO_SCOPE;

	CueEditor::set_show_source (yn);
	for (auto & [region,view] : region_view_map) {
		view->set_show_source (yn);
	}
}

void
Pianoroll::toggle_automation (Evoral::Parameter param)
{
	if (no_toggle) {
		return;
	}

	if (automation_lanes.find (param) == automation_lanes.end()){
		add_automation_lane (param);
	} else {
		remove_automation_lane (param);
	}
}

void
Pianoroll::add_single_controller_item (Gtk::Menu_Helpers::MenuList& ctl_items,
                                       int                     ctl,
                                       const std::string&      name)
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Gtk::Menu_Helpers;

	const uint16_t selected_channels = 0xffff;
	for (uint8_t chn = 0; chn < 16; chn++) {

		if (selected_channels & (0x0001 << chn)) {

			Evoral::Parameter fully_qualified_param (MidiCCAutomation, chn, ctl);
			std::string menu_text (string_compose ("%1: %2", ctl, parameter_name (fully_qualified_param)));

			ctl_items.push_back (CheckMenuElem (menu_text, [this,fully_qualified_param]() { toggle_automation (fully_qualified_param); }));

			if (automation_lanes.find (fully_qualified_param) != automation_lanes.end()) {
				Gtk::CheckMenuItem* cmi = static_cast<Gtk::CheckMenuItem*> (&ctl_items.back());
				PBD::Unwinder<bool> uw (no_toggle, true);
				cmi->set_active();
			}

			/* one channel only */
			break;
		}
	}
}

void
Pianoroll::add_multi_controller_item (Gtk::Menu_Helpers::MenuList& menulist,
                                      const uint16_t          channels,
                                      int                     ctl,
                                      const std::string&      name)
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Gtk;
	using namespace Gtk::Menu_Helpers;

	Menu* chn_menu = manage (new Menu);
	MenuList& chn_items (chn_menu->items());
	std::string menu_text (string_compose ("%1: %2", ctl, name));

	/* Build the channel sub-menu */

	Evoral::Parameter param_without_channel (MidiCCAutomation, 0, ctl);

	for (uint8_t chn = 0; chn < 16; chn++) {
		if (channels & (0x0001 << chn)) {

			/* for each selected channel, add a menu item for this controller */

			Evoral::Parameter fully_qualified_param (MidiCCAutomation, chn, ctl);


			chn_items.push_back (CheckMenuElem (string_compose (_("Channel %1"), chn+1),
			                                    [this,fully_qualified_param]() { toggle_automation (fully_qualified_param); }));


			if (automation_lanes.find (fully_qualified_param) != automation_lanes.end()) {
				Gtk::CheckMenuItem* cmi = static_cast<Gtk::CheckMenuItem*>(&chn_items.back());
				PBD::Unwinder<bool> uw (no_toggle, true);
				cmi->set_active();
			}
		}
	}

	/* add an item to metabutton's menu that will connect to the
	 * per-channel submenu we built above.
	 */

	menulist.push_back (MenuElem (menu_text, *chn_menu));
}

void
Pianoroll::build_lower_toolbar ()
{
	EC_LOCAL_TEMPO_SCOPE;
	Gtk::RadioButtonGroup edit_group;

	horizontal_adjustment.signal_value_changed().connect (sigc::mem_fun (*this, &Pianoroll::scrolled));

	_toolbox.pack_start (*_canvas_hscrollbar, false, false);
}

void
Pianoroll::pack_inner (Gtk::Box& box)
{
	EC_LOCAL_TEMPO_SCOPE;

	box.pack_start (snap_box, false, false);
}

void
Pianoroll::pack_outer (Gtk::Box& box)
{
	EC_LOCAL_TEMPO_SCOPE;

	box.pack_start (inspector_button, false, false);

	if (with_transport_controls) {
		box.pack_start (play_box, false, false, 12);
	}

	box.pack_start (rec_box, false, false);
	box.pack_start (note_mode_button, false, false);
}

void
Pianoroll::pack_right (Gtk::Box& box)
{
	EC_LOCAL_TEMPO_SCOPE;

	ArdourWidgets::set_tooltip (automation_button, _("Select visible MIDI automation"));
	box.pack_start (automation_button, false, false);

	more_button.set_name ("mouse mode button");
	more_button.signal_clicked.connect (sigc::mem_fun (*this, &Pianoroll::popup_more_menu));
	ArdourWidgets::set_tooltip (more_button, _("More: channel, new notes, regions, colours, view"));
	box.pack_start (more_button, false, false);

	if (expandable) {
		box.pack_start (size_button, false, false);
	}
}

void
Pianoroll::popup_more_menu ()
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Gtk::Menu_Helpers;
	using namespace Editing;

	MenuList& items = more_menu.items ();
	items.clear ();
	more_menu.set_name ("ArdourContextMenu");

	auto choice = [] (Gtk::Menu& m, std::string const& label, bool active, sigc::slot<void> chosen) {
		Gtk::CheckMenuItem* i = Gtk::manage (new Gtk::CheckMenuItem (label, false));
		i->set_draw_as_radio ();
		i->set_active (active);
		i->signal_activate ().connect (chosen);
		i->show ();
		m.append (*i);
	};

	auto submenu = [&items] (std::string const& name, std::string const& value) {
		Gtk::Menu* m = Gtk::manage (new Gtk::Menu);
		m->set_name ("ArdourContextMenu");
		Gtk::MenuItem* i = Gtk::manage (new Gtk::MenuItem (string_compose (X_("%1: %2"), name, value), false));
		i->set_submenu (*m);
		i->show ();
		items.push_back (*i);
		return m;
	};

	auto action_choice = [&choice] (Gtk::Menu& m, Glib::RefPtr<Gtk::RadioAction> act) {
		choice (m, act->get_short_label (), act->get_active (), [act] () { act->set_active (true); });
	};

	Gtk::Menu* m = submenu (_("Channel"), PBD::to_string (_visible_channel + 1));
	for (int c = 0; c < 16; ++c) {
		choice (*m, PBD::to_string (c + 1), c == _visible_channel, [this, c] () { set_visible_channel (c); });
	}

	m = submenu (_("Length of new notes"), draw_length_selector.get_text ());
	for (auto g : { GridTypeNone, GridTypeBeat, GridTypeBeatDiv2, GridTypeBeatDiv4, GridTypeBeatDiv8, GridTypeBeatDiv16, GridTypeBeatDiv32 }) {
		action_choice (*m, draw_length_actions[g]);
	}

	m = submenu (_("Velocity of new notes"), draw_velocity_selector.get_text ());
	for (auto v : { DRAW_VEL_AUTO, 8, 32, 64, 82, 100, 127 }) {
		action_choice (*m, draw_velocity_actions[v]);
	}

	items.push_back (SeparatorElem ());

	if (!single_region) {
		m = submenu (_("Edit"), _editing_policy == AllViews ? _("All Regions") : _("Active Region"));
		choice (*m, _("All Regions"), _editing_policy == AllViews, [this] () { set_editing_policy (AllViews); });
		choice (*m, _("Active Region"), _editing_policy == ActiveView, [this] () { set_editing_policy (ActiveView); });

		if (!region_view_map.empty ()) {
			m = submenu (_("Region"), _region ? _region->name () : std::string (X_("-")));
			for (auto & [region,view] : region_view_map) {
				std::weak_ptr<ARDOUR::Region> wr (region);
				choice (*m, region->name (), region == _region, [this, wr] () {
					std::shared_ptr<ARDOUR::Region> rr (wr.lock ());
					if (rr) {
						set_region (rr);
					}
				});
			}
		}
		items.push_back (SeparatorElem ());
	}

	struct { ARDOUR::ColorMode mode; std::string name; } const colors[] = {
		{ ARDOUR::MeterColors, _("Velocity") },
		{ ARDOUR::ChannelColors, _("Channel") },
		{ ARDOUR::TrackColor, _("Track") },
		{ ARDOUR::PitchColors, _("Pitch") },
	};
	std::string color_name;
	for (auto const & c : colors) {
		if (c.mode == _color_mode) {
			color_name = c.name;
		}
	}
	m = submenu (_("Note colours"), color_name);
	for (auto const & c : colors) {
		ARDOUR::ColorMode const mode = c.mode;
		choice (*m, c.name, mode == _color_mode, [this, mode] () { set_color_mode (mode); });
	}
	m->items ().push_back (SeparatorElem ());
	m->items ().push_back (MenuElem (_("Setup"), sigc::mem_fun (*this, &Pianoroll::setup_colors)));

	m = submenu (_("Zoom focus"), zoom_focus_strings[(int) zoom_focus ()]);
	for (auto z : { Editing::ZoomFocusLeft, Editing::ZoomFocusRight, Editing::ZoomFocusCenter, Editing::ZoomFocusMouse }) {
		Glib::RefPtr<Gtk::RadioAction> act = zoom_focus_actions[z];
		choice (*m, zoom_focus_strings[(int) z], act->get_active (), [act] () { act->set_active (true); });
	}

	Gtk::CheckMenuItem* follow = Gtk::manage (new Gtk::CheckMenuItem (_("Follow Playhead"), false));
	follow->set_active (follow_playhead_action->get_active ());
	follow->signal_activate ().connect ([this] () { follow_playhead_action->set_active (!follow_playhead_action->get_active ()); });
	follow->show ();
	items.push_back (*follow);

	Gtkmm2ext::anchored_menu_popup (&more_menu, &more_button, "", 1, gtk_get_current_event_time ());
}

void
Pianoroll::automation_button_clicked ()
{
	Gtk::Menu* am = build_automation_menu ();
	if (!am) {
		return;
	}

	am->popup (1, 0);
}

void
Pianoroll::set_color_mode (ARDOUR::ColorMode cm)
{
	if (_color_mode == cm) {
		return;
	}

	_color_mode = cm;
	colors_dropdown.set_active ((int) cm);

	if (bg) {
		bg->set_color_mode (cm);
	}

	for (auto & [region,view] : region_view_map) {
		view->color_handler ();
	}
}

void
Pianoroll::set_visible_channel (int n)
{
	EC_LOCAL_TEMPO_SCOPE;

	PBD::Unwinder<bool> uw (ignore_channel_changes, true);

	_visible_channel = n;
	visible_channel_selector.set_active (string_compose ("%1", _visible_channel + 1));

	for (auto & [region,view] : region_view_map) {
		view->set_visible_channel (n);
		view->swap_automation_channel (n);
	}

	prh->instrument_info_change ();
	update_drum_rows ();
}

void
Pianoroll::build_canvas ()
{
	EC_LOCAL_TEMPO_SCOPE;

	_canvas.MouseMotion.connect ([this](ArdourCanvas::Duple const & pos) { motion_track (pos); });
	_canvas.set_background_color (UIConfiguration::instance().color ("arrange base"));
	_canvas.signal_event().connect (sigc::mem_fun (*this, &Pianoroll::canvas_pre_event), false);

	_canvas.PreRender.connect (sigc::mem_fun(*this, &EditingContext::pre_render));

	/* scroll group for items that should not automatically scroll
	 *  (e.g verbose cursor). It shares the canvas coordinate space.
	*/
	no_scroll_group = new ArdourCanvas::Container (_canvas.root());

	h_scroll_group = new ArdourCanvas::ScrollGroup (_canvas.root(), ArdourCanvas::ScrollGroup::ScrollsHorizontally);
	CANVAS_DEBUG_NAME (h_scroll_group, "pianoroll h scroll");
	_canvas.add_scroller (*h_scroll_group);


	v_scroll_group = new ArdourCanvas::ScrollGroup (_canvas.root(), ArdourCanvas::ScrollGroup::ScrollsVertically);
	CANVAS_DEBUG_NAME (v_scroll_group, "pianoroll v scroll");
	_canvas.add_scroller (*v_scroll_group);

	hv_scroll_group = new ArdourCanvas::ScrollGroup (_canvas.root(),
	                                                 ArdourCanvas::ScrollGroup::ScrollSensitivity (ArdourCanvas::ScrollGroup::ScrollsVertically|
		                ArdourCanvas::ScrollGroup::ScrollsHorizontally));
	CANVAS_DEBUG_NAME (hv_scroll_group, "pianoroll hv scroll");
	_canvas.add_scroller (*hv_scroll_group);

	cursor_scroll_group = new ArdourCanvas::ScrollGroup (_canvas.root(), ArdourCanvas::ScrollGroup::ScrollsHorizontally);
	CANVAS_DEBUG_NAME (cursor_scroll_group, "pianoroll cursor scroll");
	_canvas.add_scroller (*cursor_scroll_group);

	/*a group to hold global rects like punch/loop indicators */
	global_rect_group = new ArdourCanvas::Container (hv_scroll_group);
	CANVAS_DEBUG_NAME (global_rect_group, "pianoroll global rect group");

        transport_loop_range_rect = new ArdourCanvas::Rectangle (global_rect_group, ArdourCanvas::Rect (0.0, 0.0, 0.0, ArdourCanvas::COORD_MAX));
	CANVAS_DEBUG_NAME (transport_loop_range_rect, "pianoroll loop rect");
	transport_loop_range_rect->hide();

	/* a group to hold time (measure) lines
	 * (see update_grid ())
	 */
	time_line_group = new ArdourCanvas::Container (h_scroll_group);
	CANVAS_DEBUG_NAME (time_line_group, "pianoroll time line group");
	_beat_shades = new ArdourCanvas::RectSet (time_line_group);
	CANVAS_DEBUG_NAME (_beat_shades, "pianoroll beat shades");
	_time_lines = new ArdourCanvas::LineSet (time_line_group, ArdourCanvas::LineSet::Vertical);
	_time_lines->set_extent (ArdourCanvas::COORD_MAX);
	CANVAS_DEBUG_NAME (_time_lines, "pianoroll time lines");

	n_timebars = 0;

#if 0 /* these can't be used for anything useful, so don't display them until they can */
	meter_bar = new ArdourCanvas::Rectangle (h_scroll_group, ArdourCanvas::Rect (0., 0, ArdourCanvas::COORD_MAX, timebar_height * (n_timebars+1)));
	CANVAS_DEBUG_NAME (meter_bar, "Meter Bar");
	meter_bar->set_fill(true);
	meter_bar->set_outline(true);
	meter_bar->set_outline_what(ArdourCanvas::Rectangle::BOTTOM);
	meter_bar->set_fill_color (UIConfiguration::instance().color_mod ("meter bar", "marker bar"));
	meter_bar->set_outline_color (UIConfiguration::instance().color ("marker bar separator"));
	meter_bar->set_outline_what (ArdourCanvas::Rectangle::BOTTOM);

	n_timebars++;

	tempo_bar = new ArdourCanvas::Rectangle (h_scroll_group, ArdourCanvas::Rect (0.0, timebar_height * n_timebars, ArdourCanvas::COORD_MAX, timebar_height * (n_timebars+1)));
	CANVAS_DEBUG_NAME (tempo_bar, "Tempo Bar");
	tempo_bar->set_fill(true);
	tempo_bar->set_outline(true);
	tempo_bar->set_outline_what(ArdourCanvas::Rectangle::BOTTOM);
	tempo_bar->set_fill_color (UIConfiguration::instance().color_mod ("tempo bar", "marker bar"));
	tempo_bar->set_outline_color (UIConfiguration::instance().color ("marker bar separator"));
	meter_bar->set_outline_what (ArdourCanvas::Rectangle::BOTTOM);

	n_timebars++;
#endif

	bbt_ruler = new ArdourCanvas::Ruler (h_scroll_group, &bbt_metric, ArdourCanvas::Rect (0, timebar_height * n_timebars, ArdourCanvas::COORD_MAX, timebar_height * (n_timebars+1)));
	bbt_ruler->set_font_description (UIConfiguration::instance().get_NormalBoldFont());
	bbt_ruler->set_minor_font_description (UIConfiguration::instance().get_SmallFont());
	Gtkmm2ext::Color base = UIConfiguration::instance().color ("ruler base");
	Gtkmm2ext::Color text = UIConfiguration::instance().color ("ruler text");
	bbt_ruler->set_fill_color (base);
	bbt_ruler->set_outline_color (text);
	CANVAS_DEBUG_NAME (bbt_ruler, "cue bbt ruler");

	n_timebars++;

	bbt_ruler->Event.connect (sigc::mem_fun (*this, &CueEditor::ruler_event));

	data_group = new ArdourCanvas::Container (hv_scroll_group);
	CANVAS_DEBUG_NAME (data_group, "cue data group");

	data_group->Event.connect (sigc::mem_fun (*this, &Pianoroll::data_group_event_handler));

	// covers the whole area, for its events
	ArdourCanvas::Rectangle* bg_rect = new ArdourCanvas::Rectangle (data_group, ArdourCanvas::Rect (0., 0., ArdourCanvas::COORD_MAX,  ArdourCanvas::COORD_MAX));
	bg_rect->set_fill_color (0x00000000); /* neutral: only the notes have a colour */
	bg_rect->set_outline(false);

	bg = new PianorollMidiBackground (data_group, *this);
	bg->set_color_mode (_color_mode);
	_canvas_viewport.signal_size_allocate().connect (sigc::mem_fun(*this, &Pianoroll::canvas_allocate), false);

	// used as rubberband rect
	rubberband_rect = new ArdourCanvas::Rectangle (data_group, ArdourCanvas::Rect (0.0, 0.0, 0.0, 0.0));
	rubberband_rect->hide();
	rubberband_rect->set_outline_color (UIConfiguration::instance().color ("rubber band rect"));
	rubberband_rect->set_fill_color (UIConfiguration::instance().color_mod ("rubber band rect", "selection rect"));
	CANVAS_DEBUG_NAME (rubberband_rect, X_("cue rubberband rect"));

	prh = new ArdourCanvas::PianoRollHeader (v_scroll_group, *bg);
	prh->SetNoteSelection.connect (sigc::mem_fun (*this, &Pianoroll::set_note_selection));
	prh->AddNoteSelection.connect (sigc::mem_fun (*this, &Pianoroll::add_note_selection));
	prh->ExtendNoteSelection.connect (sigc::mem_fun (*this, &Pianoroll::extend_note_selection));
	prh->ToggleNoteSelection.connect (sigc::mem_fun (*this, &Pianoroll::toggle_note_selection));

	/* Position groups vertically (horizontal position will depend
	 * on the presence of automation lanes
	 */
	prh->set_y_position (n_timebars * timebar_height);
	no_scroll_group->set_y_position (timebar_height * n_timebars);
	cursor_scroll_group->set_y_position (0);
	h_scroll_group->set_y_position (0.);
	hv_scroll_group->set_y_position (timebar_height * n_timebars);

	_verbose_cursor.reset (new VerboseCursor (*this));

	// _playhead_cursor = new EditorCursor (*this, &Editor::canvas_playhead_cursor_event, X_("playhead"));
	_playhead_cursor = new EditorCursor (*this, X_("playhead"));
	_playhead_cursor->set_sensitive (UIConfiguration::instance().get_sensitize_playhead());
	_playhead_cursor->set_color (UIConfiguration::instance().color ("play head"));

	_canvas.set_name ("MidiCueCanvas");
	_canvas.add_events (Gdk::POINTER_MOTION_HINT_MASK | Gdk::SCROLL_MASK | Gdk::KEY_PRESS_MASK | Gdk::KEY_RELEASE_MASK);
	_canvas.set_can_focus ();
	_canvas.signal_show().connect (sigc::mem_fun (*this, &CueEditor::catch_pending_show_region));

	Gtk::HBox* canvas_box = manage (new Gtk::HBox);
	canvas_box->pack_start (_canvas_viewport, true, true);
	canvas_box->pack_start (build_zoom_sliders (), false, false);
	canvas_box->show ();

	_toolbox.pack_start (*canvas_box, true, true);
	_toolbox.reorder_child (*canvas_box, 1);
}

/** finest zoom of the slider (samples per pixel); Ctrl+wheel can go further */
static const double finest_slider_zoom = 16.;

namespace {

/** A quiet vertical slider (0..1, up = larger): grey, lighter under the mouse */
class ZoomSlider : public Gtk::DrawingArea
{
public:
	ZoomSlider (Gtk::Adjustment& a)
		: _adj (a)
		, _hover (false)
		, _drag (false)
		, _grab (0)
	{
		double const scale = UIConfiguration::instance ().get_ui_scale ();
		_thumb = rint (22 * scale);
		set_size_request (rint (18 * scale), rint (30 * scale));
		add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::SCROLL_MASK | Gdk::ENTER_NOTIFY_MASK | Gdk::LEAVE_NOTIFY_MASK);
		_adj.signal_value_changed ().connect (sigc::mem_fun (*this, &Gtk::Widget::queue_draw));
	}

protected:
	double range () const { return std::max (1., (double) get_height () - _thumb); }
	double thumb_y () const { return (1. - _adj.get_value ()) * range (); }

	void move_to (double y) { _adj.set_value (std::max (0., std::min (1., 1. - y / range ()))); }

	bool on_expose_event (GdkEventExpose* ev)
	{
		Cairo::RefPtr<Cairo::Context> cr = get_window ()->create_cairo_context ();
		cr->rectangle (ev->area.x, ev->area.y, ev->area.width, ev->area.height);
		cr->clip ();

		Gtkmm2ext::Color const c = UIConfiguration::instance ().color ("gtk_foreground");
		double const w = get_width ();
		double const tw = rint (w * .6);

		Gtkmm2ext::set_source_rgba (cr, Gtkmm2ext::change_alpha (c, .15));
		cr->rectangle (rint (w / 2.) - 1., _thumb / 2., 2., range ());
		cr->fill ();

		Gtkmm2ext::set_source_rgba (cr, Gtkmm2ext::change_alpha (c, (_hover || _drag) ? .9 : .4));
		Gtkmm2ext::rounded_rectangle (cr, rint ((w - tw) / 2.), rint (thumb_y ()), tw, _thumb, 3.);
		cr->fill ();
		return true;
	}

	bool on_button_press_event (GdkEventButton* ev)
	{
		if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS) {
			return true;
		}
		double const t = thumb_y ();
		if (ev->y < t || ev->y > t + _thumb) {
			/* beside the thumb: it jumps there */
			_grab = _thumb / 2.;
			move_to (ev->y - _grab);
		} else {
			_grab = ev->y - t;
		}
		_drag = true;
		queue_draw ();
		return true;
	}

	bool on_motion_notify_event (GdkEventMotion* ev)
	{
		if (_drag) {
			move_to (ev->y - _grab);
		}
		return true;
	}

	bool on_button_release_event (GdkEventButton* ev)
	{
		if (ev->button == 1) {
			_drag = false;
			queue_draw ();
		}
		return true;
	}

	bool on_scroll_event (GdkEventScroll* ev)
	{
		if (ev->direction == GDK_SCROLL_UP) {
			_adj.set_value (std::min (1., _adj.get_value () + _adj.get_page_increment () / 2.));
		} else if (ev->direction == GDK_SCROLL_DOWN) {
			_adj.set_value (std::max (0., _adj.get_value () - _adj.get_page_increment () / 2.));
		}
		return true;
	}

	bool on_enter_notify_event (GdkEventCrossing*) { _hover = true; queue_draw (); return false; }
	bool on_leave_notify_event (GdkEventCrossing*) { _hover = false; queue_draw (); return false; }

private:
	Gtk::Adjustment& _adj;
	bool             _hover;
	bool             _drag;
	double           _grab;
	double           _thumb;
};

} // namespace

Gtk::Widget&
Pianoroll::build_zoom_sliders ()
{
	/* one above the other, the same height */
	Gtk::VBox* box     = manage (new Gtk::VBox);
	Gtk::VBox* sliders = manage (new Gtk::VBox (true, 6));

	struct { Gtk::Adjustment& adj; const char* symbol; const char* tip; } const defs[] = {
		{ _vzoom_adjustment, u8"\u2195", _("Height of the note rows (also Alt+mouse wheel)") },
		{ _hzoom_adjustment, u8"\u2194", _("Length: zoom in time (also Ctrl+mouse wheel)") },
	};

	for (auto const & d : defs) {
		Gtk::VBox*  column = manage (new Gtk::VBox);
		Gtk::Label* label  = manage (new Gtk::Label (d.symbol));
		ZoomSlider* slider = manage (new ZoomSlider (d.adj));

		ArdourWidgets::set_tooltip (*slider, d.tip);

		column->pack_start (*label, false, false, 2);
		column->pack_start (*slider, true, true);
		sliders->pack_start (*column, true, true);
	}

	box->pack_start (*sliders, true, true);
	box->pack_start (full_zoom_button, false, false, 4);
	box->set_border_width (2);

	_vzoom_adjustment.signal_value_changed().connect (sigc::mem_fun (*this, &Pianoroll::vzoom_slider_moved));
	_hzoom_adjustment.signal_value_changed().connect (sigc::mem_fun (*this, &Pianoroll::hzoom_slider_moved));

	/* follow the mouse wheel, the zoom buttons etc. */
	bg->NoteRangeChanged.connect (sigc::mem_fun (*this, &Pianoroll::update_zoom_sliders));
	ZoomChanged.connect (sigc::mem_fun (*this, &Pianoroll::update_zoom_sliders));

	box->show_all ();
	return *box;
}

/** Bars stand out, beats are faint, finer divisions appear only when there is
 * room for them. The drum view has no beat lines: every other beat is shaded.
 */
void
Pianoroll::update_grid ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_session || !_time_lines) {
		return;
	}

	ArdourCanvas::LineSet::ResetRAII lr (*_time_lines);
	ArdourCanvas::RectSet::ResetRAII rr (*_beat_shades);

	if (grid_type () == Editing::GridTypeNone || _track_canvas_width <= 0) {
		return;
	}

	uint32_t bar_mod  = 0;
	uint32_t beat_div = 1;

	switch (bbt_ruler_scale) {
	case bbt_show_many:            bar_mod = 128; break;
	case bbt_show_64:              bar_mod = 64; break;
	case bbt_show_16:              bar_mod = 16; break;
	case bbt_show_4:               bar_mod = 4; break;
	case bbt_show_1:               bar_mod = 1; break;
	case bbt_show_quarters:        beat_div = 1; break;
	case bbt_show_eighths:         beat_div = 2; break;
	case bbt_show_sixteenths:      beat_div = 4; break;
	case bbt_show_thirtyseconds:   beat_div = 8; break;
	case bbt_show_sixtyfourths:    beat_div = 16; break;
	case bbt_show_onetwentyeighths: beat_div = 32; break;
	}

	Temporal::TempoMap::SharedPtr tmap (Temporal::TempoMap::use ());
	samplecnt_t const sr    = _session->sample_rate ();
	samplepos_t const right = _leftmost_sample + current_page_samples ();
	Beats const       first = std::max (Beats (), tmap->quarters_at_sample (_leftmost_sample).round_down_to_beat ());

	/* finer divisions only with enough space between the lines */
	double const beat_px  = sample_to_pixel_unrounded (tmap->sample_at (first + Beats (1, 0)) - tmap->sample_at (first));
	double const ui_scale = UIConfiguration::instance ().get_ui_scale ();
	while (beat_div > 1 && beat_px / beat_div < 16. * ui_scale) {
		beat_div /= 2;
	}

	Temporal::TempoMapPoints grid;
	tmap->get_grid (grid, std::max (tmap->superclock_at (first), (superclock_t) 0), samples_to_superclock (right, sr), bar_mod, beat_div);

	bool const             drums = bg->note_mode () == ARDOUR::Percussive;
	Gtkmm2ext::Color const line  = UIConfiguration::instance ().color ("piano roll white");
	Gtkmm2ext::Color const bar   = UINT_RGBA_CHANGE_A (line, 0x80);
	Gtkmm2ext::Color const beat  = UINT_RGBA_CHANGE_A (line, 0x30);
	Gtkmm2ext::Color const fine  = UINT_RGBA_CHANGE_A (line, 0x18);
	Gtkmm2ext::Color const shade = UINT_RGBA_CHANGE_A (line, 0x14);

	double shade_from = -1.;

	for (auto const & p : grid) {
		Temporal::BBT_Time const bbt (p.bbt ());
		double const             x = sample_to_pixel (p.sample_is_dangerous (sr));

		if (bbt.ticks == 0 && shade_from >= 0.) {
			_beat_shades->add_rect (0, ArdourCanvas::Rect (shade_from, 0., x, ArdourCanvas::COORD_MAX), shade);
			shade_from = -1.;
		}

		if (bbt.is_bar ()) {
			_time_lines->add_coord (x, 1.0, bar);
		} else if (bar_mod) {
			continue;
		} else if (bbt.ticks != 0) {
			_time_lines->add_coord (x, 1.0, fine);
		} else if (!drums) {
			_time_lines->add_coord (x, 1.0, beat);
		}

		if (drums && !bar_mod && bbt.ticks == 0 && bbt.beats % 2 == 0) {
			shade_from = x;
		}
	}

	if (shade_from >= 0.) {
		_beat_shades->add_rect (0, ArdourCanvas::Rect (shade_from, 0., sample_to_pixel (right), ArdourCanvas::COORD_MAX), shade);
	}
}

samplecnt_t
Pianoroll::coarsest_zoom () const
{
	EC_LOCAL_TEMPO_SCOPE;

	/* same limit as temporal_zoom_step_scale () */
	std::pair<timepos_t, timepos_t> ext = max_zoom_extent ();
	return (ext.second.samples() - ext.first.samples()) / std::max (1., (double) _track_canvas_width);
}

samplecnt_t
Pianoroll::hzoom_slider_to_spp () const
{
	double const coarsest = std::max (finest_slider_zoom, (double) coarsest_zoom ());
	return llrint (coarsest * pow (finest_slider_zoom / coarsest, _hzoom_adjustment.get_value ()));
}

void
Pianoroll::vzoom_slider_moved ()
{
	if (_ignore_zoom_sliders) {
		return;
	}
	PBD::Unwinder<bool> uw (_ignore_zoom_sliders, true);
	bg->set_vertical_zoom (_vzoom_adjustment.get_value ());
}

void
Pianoroll::hzoom_slider_moved ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_ignore_zoom_sliders || !_session || _track_canvas_width <= 0) {
		return;
	}

	samplecnt_t const spp = hzoom_slider_to_spp ();

	if (zoom_focus () == Editing::ZoomFocusMouse) {
		/* the mouse is on the slider, not on the notes: keep the middle */
		PBD::Unwinder<bool> uw (temporary_zoom_focus_change, true);
		set_zoom_focus (Editing::ZoomFocusCenter);
		temporal_zoom (spp);
		set_zoom_focus (Editing::ZoomFocusMouse);
	} else {
		temporal_zoom (spp);
	}
}

void
Pianoroll::update_zoom_sliders ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_ignore_zoom_sliders || _track_canvas_width <= 0) {
		return;
	}

	PBD::Unwinder<bool> uw (_ignore_zoom_sliders, true);

	_vzoom_adjustment.set_value (bg->vertical_zoom ());

	/* zoom levels are whole numbers: leave a slider that already stands for
	 * this one alone, it would jump under the mouse
	 */
	if (hzoom_slider_to_spp () != samples_per_pixel) {
		double const coarsest = coarsest_zoom ();
		double       v        = 0.;
		if (coarsest > finest_slider_zoom) {
			v = log (coarsest / std::max ((double) samples_per_pixel, 1.)) / log (coarsest / finest_slider_zoom);
		}
		_hzoom_adjustment.set_value (std::max (0., std::min (1., v)));
	}
}

bool
Pianoroll::data_group_event_handler (GdkEvent* ev)
{
	EC_LOCAL_TEMPO_SCOPE;
	return typed_event (data_group, ev, StreamItem);
}

void
Pianoroll::replace_chord (std::vector<int> intervals)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_active_view) {
		_active_view->replace_chord (intervals);
	}
}

void
Pianoroll::invert_selected_chord (bool up)
{
	if (_editing_policy == ActiveView) {

		if (!_active_view) {
			return;
		}

		_active_view->invert_selected_chord (up);

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			view->invert_selected_chord (up);
		}
	}
}

void
Pianoroll::drop_selected_chord (std::vector<int> which_notes)
{
	if (_editing_policy == ActiveView) {

		if (!_active_view) {
			return;
		}

		_active_view->drop_selected_chord (which_notes);

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			view->drop_selected_chord (which_notes);
		}
	}
}

Quantize*
Pianoroll::get_quantize_op ()
{
	EC_LOCAL_TEMPO_SCOPE;

	QuantizeWidget* qw (midi_inspector->quantize_widget);

	return new Quantize (qw->snap_start(),
	                     qw->snap_end(),
	                     qw->start_grid_size(),
	                     qw->end_grid_size(),
	                     qw->strength(),
	                     qw->swing(),
	                     qw->threshold());
}

void
Pianoroll::visible_channel_changed ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (ignore_channel_changes) {
		/* We're changing it */
		return;
	}

	/* Something else changed it */

	if (!_active_view) {
		return; /* Ought to be impossible */
	}

	_visible_channel = _active_view->visible_channel();
	visible_channel_selector.set_active (string_compose ("%1", _active_view->visible_channel() + 1));
}

void
Pianoroll::bindings_changed ()
{
	EC_LOCAL_TEMPO_SCOPE;

	bindings.clear ();
	load_shared_bindings ();
}

void
Pianoroll::maybe_update ()
{
	EC_LOCAL_TEMPO_SCOPE;

	ARDOUR::TriggerPtr playing_trigger;

	if (ref.trigger()) {

		/* Trigger editor */

		playing_trigger = ref.box()->currently_playing ();

		if (!playing_trigger) {

			if (_drags->active() || !_active_view || !_active_view->midi_track()->triggerbox()) {
				return;
			}

			if (_track->triggerbox()->record_enabled() == Recording) {
				_playhead_cursor->set_position (data_capture_duration);
			}

		} else {
			if (playing_trigger->active ()) {
				if (playing_trigger->the_region()) {
					_playhead_cursor->set_position (playing_trigger->current_pos().samples() + playing_trigger->the_region()->start().samples());
				}
			} else {
				_playhead_cursor->set_position (0);
			}
		}

	} else if (_active_view && _active_view->midi_region()) {

		/* Timeline region editor */

		if (!_session) {
			return;
		}

		position_playhead_cursor (_session->audible_sample());

	} else {
		_playhead_cursor->set_position (0);
	}

	assert (_session);
	if (_session && _session->transport_rolling() && follow_playhead() && !_scroll_drag) {
		reset_x_origin_to_follow_playhead ();
	}
}

void
Pianoroll::position_playhead_cursor (samplepos_t pos)
{
	samplepos_t spos;

	if (_active_view && _active_view->midi_region()) {

		Temporal::TempoMap::SharedPtr global_tempo_map (Temporal::TempoMap::global_fetch());
		Temporal::TempoMap::SharedPtr local_tempo_map (Temporal::TempoMap::use());

		/* find out the beat time represented by pos in the global map,
		 * convert back to sample position with the local map
		 */

		pos = local_tempo_map->sample_at (global_tempo_map->quarters_at (timepos_t (pos)));

		/* Do the same for the source position */

		spos = local_tempo_map->sample_at (global_tempo_map->quarters_at (_active_view->midi_region()->source_position()));

	} else {

		spos = pos;
	}

	if (pos < spos) {
		_playhead_cursor->set_position (0);
	} else {
		_playhead_cursor->set_position (pos - spos);
	}
}

bool
Pianoroll::canvas_enter_leave (GdkEventCrossing* ev)
{
	EC_LOCAL_TEMPO_SCOPE;

	switch (ev->type) {
	case GDK_ENTER_NOTIFY:
		if (ev->detail != GDK_NOTIFY_INFERIOR) {
			_canvas.grab_focus ();
			ActionManager::set_sensitive (_midi_actions, true);
			within_track_canvas = true;
		}
		break;
	case GDK_LEAVE_NOTIFY:
		if (ev->detail != GDK_NOTIFY_INFERIOR) {
			ActionManager::set_sensitive (_midi_actions, false);
			within_track_canvas = false;
			ARDOUR_UI::instance()->reset_focus (&_canvas_viewport);
			gdk_window_set_cursor (_canvas_viewport.get_window()->gobj(), nullptr);
			if (xcursor) {
				xcursor->hide();
			}
		}
	default:
		break;
	}
	return false;
}

void
Pianoroll::partition_height ()
{
	/* XXX: partition_height() does a little more than it's name suggest,
	 * 		it could be worth splitting or renaming it.
	 */

	double timebars = n_timebars * timebar_height;
	double data_height = _visible_canvas_height - timebars;
	double note_area_height = automation_lanes.empty() ? data_height : floor (2 * data_height / 3.);
	double automation_height = data_height - note_area_height;

	/* We need a wide scroomer if there are any automation lanes shown
	 * otherthise there won't be enough space for lane labels
	 */
	prh->set_force_show_scroomer (!automation_lanes.empty());

	_track_canvas_width = _visible_canvas_width - prh->x1();
	_timeline_origin = prh->x1();

	h_scroll_group->set_x_position (_timeline_origin);
	hv_scroll_group->set_x_position (_timeline_origin);
	no_scroll_group->set_x_position (_timeline_origin);
	cursor_scroll_group->set_x_position (_timeline_origin);

	bg->set_size (_visible_canvas_width, note_area_height);
	prh->set (ArdourCanvas::Rect (0, 0, prh->x1(), note_area_height));

	if (automation_lanes.empty()) {
		for (auto & [region,view] : region_view_map) {
			view->set_height (data_height);
		}
		return;
	}

	double ay = note_area_height;
	double per_lane = automation_height / automation_lanes.size();

	for (auto & [param, lane] : automation_lanes) {
		lane->group->set_position (ArdourCanvas::Duple (0., ay));
		lane->group->set (ArdourCanvas::Rect (0., 0., ArdourCanvas::COORD_MAX, per_lane));
		lane->label_group->set_position (ArdourCanvas::Duple (0., ay + timebars));
		ay += per_lane;
	}

	for (auto & [region,view] : region_view_map) {
		view->partition_height ();
		view->set_height (data_height);
	}
}

Evoral::Parameter
Pianoroll::automation_by_y (double y)
{
	ArdourCanvas::Duple d (0., y);
	double timebars = n_timebars * timebar_height;

	for (auto & [param,lane] : automation_lanes) {
		ArdourCanvas::Rect r (lane->group->get().translate (lane->group->position()).translate (ArdourCanvas::Duple (0, timebars)));
		if (r.contains (d)) {
			return param;
		}
	}

	return Evoral::Parameter (NullAutomation);
}

void
Pianoroll::canvas_allocate (Gtk::Allocation alloc)
{
	EC_LOCAL_TEMPO_SCOPE;

	_visible_canvas_width = alloc.get_width();
	_visible_canvas_height = alloc.get_height();

	partition_height ();

	if (!xcursor) {
		xcursor = new CrossCursor (_canvas.root());
		xcursor->set_line_width (5);
		xcursor->set_outline_color (UIConfiguration::instance().color_mod ("verbose canvas cursor", "verbose canvas cursor"));
		xcursor->hide (); /* for now, it will become visible on first motion */
	}

	xcursor->set_extents (_visible_canvas_width, _visible_canvas_height);

	if (zoom_in_allocate) {

		if (!_active_view || !maybe_set_from_rsu (_active_view->midi_region()->id())) {
			zoom_to_show (get_context_extent());
		}
		if (_region) {
			/* XXXX */
		}
		zoom_in_allocate = false;
	}

	update_zoom_sliders ();
	update_grid ();

	instant_save ();
}

timepos_t
Pianoroll::snap_to_grid (timepos_t const & presnap, Temporal::RoundMode direction, SnapPref gpref) const
{
	EC_LOCAL_TEMPO_SCOPE;

	/* BBT time only */
	return snap_to_bbt (presnap, direction, gpref);
}

void
Pianoroll::snap_to_internal (timepos_t& start, Temporal::RoundMode direction, SnapPref pref, bool ensure_snap) const
{
	EC_LOCAL_TEMPO_SCOPE;

	UIConfiguration const& uic (UIConfiguration::instance ());

	timepos_t post (snap_to_grid (start, direction, pref));

	/* now check "magnetic" state: is the grid within reasonable on-screen distance to trigger a snap?
	 * this also helps to avoid snapping to somewhere the user can't see.  (i.e.: I clicked on a region and it disappeared!!)
	 * ToDo: Perhaps this should only occur if EditPointMouse?
	 */
	samplecnt_t snap_threshold_s = pixel_to_sample (uic.get_snap_threshold ());

	if (!ensure_snap && ::llabs (post.distance (start).samples()) > snap_threshold_s) {
		return;
	}

	start = post;
}

void
Pianoroll::set_samples_per_pixel (samplecnt_t spp)
{
	EC_LOCAL_TEMPO_SCOPE;

	assert (spp > 0);
#ifndef NDEBUG
	if (spp < 1) {
		spp = 1;
	}
#endif

	CueEditor::set_samples_per_pixel (spp);

	for (auto & [region,view] : region_view_map) {
		view->set_samples_per_pixel (spp);
	}
	update_scale_changes ();

	update_tempo_based_rulers ();

	horizontal_adjustment.set_upper (max_zoom_extent().second.samples() / samples_per_pixel);
	horizontal_adjustment.set_page_size (current_page_samples()/ samples_per_pixel / 10);
	horizontal_adjustment.set_page_increment (current_page_samples()/ samples_per_pixel / 20);
	horizontal_adjustment.set_step_increment (current_page_samples() / samples_per_pixel / 100);

	instant_save ();
}

samplecnt_t
Pianoroll::current_page_samples() const
{
	EC_LOCAL_TEMPO_SCOPE;

	return (samplecnt_t) _track_canvas_width * samples_per_pixel;
}

bool
Pianoroll::canvas_bg_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, RegionItem);
}

bool
Pianoroll::canvas_control_point_event (GdkEvent* event, ArdourCanvas::Item* item, ControlPoint* cp)
{
	EC_LOCAL_TEMPO_SCOPE;

	clicked_control_point = cp;

	return typed_event (item, event, ControlPointItem);
}

bool
Pianoroll::canvas_note_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, NoteItem);
}

bool
Pianoroll::canvas_velocity_base_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, VelocityBaseItem);
}

bool
Pianoroll::canvas_velocity_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, VelocityItem);
}

bool
Pianoroll::canvas_cue_start_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, ClipStartItem);
}

bool
Pianoroll::canvas_cue_end_event (GdkEvent* event, ArdourCanvas::Item* item)
{
	EC_LOCAL_TEMPO_SCOPE;

	return typed_event (item, event, ClipEndItem);
}

Gtk::Widget&
Pianoroll::contents ()
{
	EC_LOCAL_TEMPO_SCOPE;

	return _contents;
}

bool
Pianoroll::idle_data_captured ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!ref.box()) {
		return false;
	}

	CueEditor::idle_data_captured ();

	if (_active_view) {
		_active_view->clip_data_recorded (data_capture_duration);
	}

	return false;
}

bool
Pianoroll::button_press_handler (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (event->type != GDK_BUTTON_PRESS) {
		return false;
	}

	button_selection (item, event, item_type);

	if (!_drags->active () && (Keyboard::is_delete_event (&event->button))) {

		/* handled by button release */
		return true;
	}

	switch (event->button.button) {
	case 1:
		return button_press_handler_1 (item, event, item_type);
		break;

	case 2:
		return button_press_handler_2 (item, event, item_type);
		break;

	case 3:
		return button_press_handler_3 (item, event, item_type);
		break;

	default:
		return button_press_dispatch (&event->button);
		break;

	}

	return false;
}

bool
Pianoroll::button_press_handler_1 (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	EC_LOCAL_TEMPO_SCOPE;

	NoteBase* note = nullptr;
	Evoral::Parameter param = automation_by_y (event->button.y);
	Editing::MouseMode mouse_mode = current_mouse_mode();

	_mouse_changed_selection = false;

	switch (item_type) {
	case StreamItem:
		if (Keyboard::modifier_state_equals (event->button.state, ArdourKeyboard::slip_contents_modifier ())) {
			std::list<SlipDraggable*> sdl;
			sdl.push_back (this);
			_drags->set (new RegionSlipContentsDrag (*this, item, this, sdl, Temporal::AudioTime), event);
			return true;
		}
		return false;

	case NoteItem:
		/* Existing note: allow trimming/motion */
		if ((note = reinterpret_cast<NoteBase*> (item->get_data ("notebase")))) {
			if (note->big_enough_to_trim() && note->mouse_near_ends()) {
				_drags->set (new NoteResizeDrag (*this, item), event, get_canvas_cursor());
			} else {
				_drags->set (new NoteDrag (*this, item), event);
			}
		}
		return true;

	case ControlPointItem: {
		_drags->set (new ControlPointDrag (*this, item), event);
		return true;
		break;
	}
	case VelocityItem:
		/* mouse mode independent - always allow drags */
		_drags->set (new LollipopDrag (*this, item), event);
		return true;
		break;

	case VelocityBaseItem:
		switch (mouse_mode) {
		case Editing::MouseContent:
			{
				/* rubberband drag to select lollipops
				 * this will fallback to control points
				 */
				_drags->set (new MidiLollipopsSelectDrag (*this, item, [&](GdkEvent* ev, timepos_t const & pos) { midi_action(&PianorollMidiView::clear_selection); return true; }), event);
				break;
			}
		case Editing::MouseDraw:
			_drags->set (new VelocityLineDrag (*this, *static_cast<ArdourCanvas::Rectangle*>(item), false, Temporal::BeatTime), event);
			break;
		default:
			break;
		}
		return true;
		break;

	case AutomationTrackItem:
		switch (mouse_mode) {
		case Editing::MouseContent: {
			/* rubberband drag to select automation points
			 * We use MidiRubberbandSelectDrag here to allow selecting notes too
			 * and fallback to control points if no note is selected
			 */
			if (param.type () != NullAutomation) {
				_drags->set (new MidiRubberbandSelectDrag (*this, _active_view, [this,param](GdkEvent* ev,timepos_t const & pos) { return _active_view->automation_rb_click (ev, pos, param); }), event);
			}
			break;
		}
		case Editing::MouseDraw: {
			if (param.type () != NullAutomation) {
				_drags->set (new AutomationDrawDrag (*this, nullptr, *static_cast<ArdourCanvas::Rectangle*>(item), false, Temporal::BeatTime,
				                                     [this,param](GdkEvent* ev, timepos_t const & pos) { return _active_view->automation_rb_click (ev, pos, param); }), event);
			}
			break;
		}
		default:
			break;
		}
		return true;
		break;

	case EditorAutomationLineItem:
		if (param.type () != NullAutomation) {
			if (mouse_mode == Editing::MouseContent) {
				_drags->set (new LineDrag (*this, item, [this,param](GdkEvent* ev,timepos_t const & pos, double) { _active_view->automation_rb_click (ev, pos, param); }), event);
			} else if (mouse_mode == Editing::MouseDraw) {
				_drags->set (new AutomationDrawDrag (*this, nullptr, *static_cast<ArdourCanvas::Rectangle*>(item), false, Temporal::BeatTime,
													 [this,param](GdkEvent* ev, timepos_t const & pos) { return _active_view->automation_rb_click (ev, pos, param); }), event);
			}
			return true;
		}
		break;
	case ClipStartItem: {
		ArdourCanvas::Rectangle* r = dynamic_cast<ArdourCanvas::Rectangle*> (item);
		if (r) {
			switch (current_mouse_mode()) {
			case Editing::MouseContent:
				_drags->set (new ClipStartDrag (*this, *r), event);
				break;
			default:
				return false;
			}
		}
		return true;
		break;
	}

	case ClipEndItem: {
		ArdourCanvas::Rectangle* r = dynamic_cast<ArdourCanvas::Rectangle*> (item);
		if (r) {
			switch (current_mouse_mode()) {
			case Editing::MouseContent:
				_drags->set (new ClipEndDrag (*this, *r), event);
				break;
			default:
				return false;
			}
		}
		return true;
		break;
	}

	default:
		break;
	}

	return false;
}

bool
Pianoroll::button_press_handler_2 (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	/* For now we treat middle-clicks like left-clicks
	 * and let the Drag decide what to do with it (e.g. axis constraint)
	 */
	return button_press_handler_1 (item, event, item_type);
}

bool
Pianoroll::button_press_handler_3 (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	if (Keyboard::is_context_menu_event (&event->button)) {

		switch (item_type) {
		case VelocityItem:
			[[fallthrough]];
		case NoteItem:
			popup_note_context_menu (item, event);
			break;
		case ControlPointItem:
			popup_control_point_context_menu (item, event);
			break;
		case EditorAutomationLineItem:
			break;
		default:
			popup_region_context_menu (item, event);
			break;
		}

		return true;
	}

	return false;
}


bool
Pianoroll::button_release_handler (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	EC_LOCAL_TEMPO_SCOPE;

	NoteBase* note;
	ControlPoint* control_point;

	if (!Keyboard::is_context_menu_event (&event->button)) {

		/* see if we're finishing a drag */

		if (_drags->active ()) {
			bool const r = _drags->end_grab (event);
			if (r) {
				/* grab dragged, so do nothing else */
				return true;
			}
		}

	}

	if (!_drags->active () && Keyboard::is_delete_event (&event->button)) {

		switch (item_type) {
		case VelocityItem:
			[[fallthrough]];
		case NoteItem:
			note = reinterpret_cast<NoteBase*> (item->get_data ("notebase"));
			if (note) {
				note->midi_view().delete_note (note->note());
			}
			break;
		case ControlPointItem:
			control_point = reinterpret_cast<ControlPoint *> (item->get_data ("control_point"));
			if (control_point) {
				control_point->line().remove_point (*control_point);
			}
			break;
		default:
			break;
		}
		return true;

	}

	if (event->button.button == 1) {
		/* do any (de)selection operations that should occur on button release */
		button_selection (item, event, item_type);
	}

	return false;
}


void
Pianoroll::popup_control_point_context_menu (ArdourCanvas::Item* item, GdkEvent* event)
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Gtk;
	using namespace Menu_Helpers;

	Menu* m = new Menu;
	MenuList& items (m->items());

	items.push_back (MenuElem (_("Edit..."), sigc::bind (sigc::mem_fun (*this, &EditingContext::edit_control_point), item)));
	items.push_back (MenuElem (_("Delete"), sigc::bind (sigc::mem_fun (*this, &EditingContext::remove_control_point), item)));

	m->popup (event->button.button, event->button.time);
}

void
Pianoroll::popup_region_context_menu (ArdourCanvas::Item* item, GdkEvent* event)
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Gtk;
	using namespace Menu_Helpers;

	Menu* m = new Menu;
	MenuList& items (m->items());

	items.push_back (MenuElem (_("Quantize..."), sigc::mem_fun (*this, &EditingContext::quantize_region)));
	items.push_back (MenuElem (_("Legatize"), sigc::bind(sigc::mem_fun (*this, &EditingContext::legatize_region), false)));
	items.push_back (MenuElem (_("Transform..."), sigc::mem_fun (*this, &EditingContext::transform_region)));
	items.push_back (MenuElem (_("Remove Overlap"), sigc::bind(sigc::mem_fun (*this, &EditingContext::legatize_region), true)));
	// items.push_back (MenuElem (_("Insert Patch Change..."), sigc::bind (sigc::mem_fun (*this, &EditingContext::insert_patch_change), false)));
	// items.push_back (MenuElem (_("Insert Patch Change..."), sigc::bind (sigc::mem_fun (*this, &EditingContext::insert_patch_change), true)));

	Menu* am = build_automation_menu ();
	if (am) {
		items.push_back (MenuElem (_("Automation"), *am));
	}

	m->popup (event->button.button, event->button.time);
}

bool
Pianoroll::button_press_dispatch (GdkEventButton* ev)
{
	EC_LOCAL_TEMPO_SCOPE;

	/* this function is intended only for buttons 4 and above. */

	Gtkmm2ext::MouseButton b (ev->state, ev->button);
	return button_bindings->activate (b, Gtkmm2ext::Bindings::Press);
}

bool
Pianoroll::button_release_dispatch (GdkEventButton* ev)
{
	EC_LOCAL_TEMPO_SCOPE;

	/* this function is intended only for buttons 4 and above. */

	Gtkmm2ext::MouseButton b (ev->state, ev->button);
	return button_bindings->activate (b, Gtkmm2ext::Bindings::Release);
}

void
Pianoroll::note_entered ()
{
	assert (xcursor);
	xcursor->hide ();
}

void
Pianoroll::note_left ()
{
}

void
Pianoroll::motion_track (ArdourCanvas::Duple const & pos)
{
	if (!UIConfiguration::instance().get_use_cross_cursor()) {
		return;
	}

	assert (xcursor);

	if (!_drags->active()) {
		xcursor->hide ();
		return;
	}

	if (_drags->dragging_lollipop()) {
		xcursor->hide ();
		return;
	}

	auto res = automation_lanes.find (MidiVelocityAutomation);
	if (res != automation_lanes.end()) {
		double y0 = res->second->group->position().y;
		double y1 = y0 + res->second->group->get().height();
		Duple cp0 (res->second->group->parent()->item_to_canvas (Duple (0, y0)));
		Duple cp1 (res->second->group->parent()->item_to_canvas (Duple (0, y1)));

		if (pos.y >= cp0.y && pos.y < cp1.y) {
			xcursor->hide ();
			return;
		}
	}

	xcursor->show ();

	ArdourCanvas::Duple xc (pos);

	ArdourCanvas::Item const * bounds = _drags->drags().front()->bounding_item();

	if (bounds) {
		ArdourCanvas::Rect rect (bounds->item_to_window (bounds->bounding_box()));
		xc.x = std::max (xc.x, rect.x0);
		xc.x = std::min (xc.x, rect.x1);
		xc.y = std::max (xc.y, rect.y0);
		xc.y = std::min (xc.y, rect.y1);
	}

	xcursor->set_position (xc);
}

bool
Pianoroll::motion_handler (ArdourCanvas::Item* item, GdkEvent* event, bool from_autoscroll)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_drags->active ()) {
		//drags change the snapped_cursor location, because we are snapping the thing being dragged, not the actual mouse cursor
		return _drags->motion_handler (event, from_autoscroll);
	}

	return true;
}

bool
Pianoroll::key_press_handler (ArdourCanvas::Item*, GdkEvent* ev, ItemType)
{
	EC_LOCAL_TEMPO_SCOPE;

	return true;
}

bool
Pianoroll::key_release_handler (ArdourCanvas::Item*, GdkEvent*, ItemType)
{
	EC_LOCAL_TEMPO_SCOPE;

	return true;
}

void
Pianoroll::midi_action (void (MidiView::*method)())
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_editing_policy == ActiveView) {

		if (!_active_view) {
			return;
		}

		(_active_view->*method) ();

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			(view->*method) ();
		}
	}
}

void
Pianoroll::midi_action (void (PianorollMidiView::*method)())
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_editing_policy == ActiveView) {

		if (!_active_view) {
			return;
		}

		(_active_view->*method) ();

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			(view->*method) ();
		}
	}
}

void
Pianoroll::escape ()
{
	EC_LOCAL_TEMPO_SCOPE;

	midi_action (&PianorollMidiView::clear_selection);
}

Gdk::Cursor*
Pianoroll::which_track_cursor () const
{
	EC_LOCAL_TEMPO_SCOPE;

	return _cursors->grabber;
}

Gdk::Cursor*
Pianoroll::which_mode_cursor () const
{
	EC_LOCAL_TEMPO_SCOPE;

	Gdk::Cursor* mode_cursor = MouseCursors::invalid_cursor ();

	switch (current_mouse_mode()) {
	case Editing::MouseContent:
		mode_cursor = _cursors->grabber;
		break;

	case Editing::MouseDraw:
		mode_cursor = _cursors->midi_pencil;
		break;

	default:
		break;
	}

	return mode_cursor;
}

Gdk::Cursor*
Pianoroll::which_trim_cursor (bool left_side) const
{
	EC_LOCAL_TEMPO_SCOPE;

	abort ();
	/*NOTREACHED*/
	return nullptr;
}


Gdk::Cursor*
Pianoroll::which_canvas_cursor (ItemType type) const
{
	EC_LOCAL_TEMPO_SCOPE;

	Gdk::Cursor* cursor = which_mode_cursor ();
	Editing::MouseMode mouse_mode = current_mouse_mode ();

	if (mouse_mode == Editing::MouseContent) {

		/* find correct cursor to use in object/smart mode */
		switch (type) {
		case AutomationTrackItem:
			cursor = which_track_cursor ();
			break;
		case PlayheadCursorItem:
			cursor = _cursors->grabber;
			break;
		case SelectionItem:
			cursor = _cursors->selector;
			break;
		case ControlPointItem:
			cursor = _cursors->fader;
			break;
		case GainLineItem:
			cursor = _cursors->cross_hair;
			break;
		case EditorAutomationLineItem:
			cursor = _cursors->cross_hair;
			break;
		case StartSelectionTrimItem:
			cursor = _cursors->left_side_trim;
			break;
		case EndSelectionTrimItem:
			cursor = _cursors->right_side_trim;
			break;
		case NoteItem:
			cursor = _cursors->grabber_note;
			break;
		case RegionItem:
			cursor = nullptr; /* default cursor */
			break;
		case VelocityItem:
			cursor = _cursors->up_down;
			break;

		case ClipEndItem:
		case ClipStartItem:
			cursor = _cursors->expand_left_right;
			break;

		default:
			break;
		}

	} else if (mouse_mode == Editing::MouseDraw) {

		/* ControlPointItem is not really specific to region gain mode
		   but it is the same cursor so don't worry about this for now.
		   The result is that we'll see the fader cursor if we enter
		   non-region-gain-line control points while in MouseDraw
		   mode, even though we can't edit them in this mode.
		*/

		switch (type) {
		case ControlPointItem:
			cursor = _cursors->fader;
			break;
		case NoteItem:
			cursor = _cursors->grabber_note;
			break;
		case ClipEndItem:
		case ClipStartItem:
			cursor = _cursors->midi_pencil;
			break;
		case RegionItem:
			cursor = _cursors->midi_pencil;
			break;
		case VelocityItem:
			cursor = _cursors->up_down;
			break;
		default:
			break;
		}
	}

	return cursor;
}

bool
Pianoroll::enter_handler (ArdourCanvas::Item* item, GdkEvent* ev, ItemType item_type)
{
	EC_LOCAL_TEMPO_SCOPE;

	choose_canvas_cursor_on_entry (item_type);

	switch (item_type) {
	case AutomationTrackItem:
		break;

	case EditorAutomationLineItem:
		{
			ArdourCanvas::Line *line = dynamic_cast<ArdourCanvas::Line *> (item);

			if (line) {
				line->set_outline_color (UIConfiguration::instance().color ("entered automation line"));
			}
		}
		break;
	default:
		break;
	}

	return true;
}

bool
Pianoroll::leave_handler (ArdourCanvas::Item* item, GdkEvent* ev, ItemType item_type)
{
	EC_LOCAL_TEMPO_SCOPE;

	EditorAutomationLine* al;

	set_canvas_cursor (which_mode_cursor());

	switch (item_type) {
	case ControlPointItem:
		_verbose_cursor->hide ();
		break;

	case EditorAutomationLineItem:
		al = reinterpret_cast<EditorAutomationLine*> (item->get_data ("line"));
		{
			ArdourCanvas::Line *line = dynamic_cast<ArdourCanvas::Line *> (item);
			if (line) {
				line->set_outline_color (al->get_line_color());
			}
		}
		break;

	default:
		break;
	}


	return true;
}

std::list<SelectableOwner*>
Pianoroll::selectable_owners()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_active_view) {
		return _active_view->selectable_owners();
	}

	return std::list<SelectableOwner*> ();
}

void
Pianoroll::trigger_prop_change (PBD::PropertyChange const & what_changed)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (what_changed.contains (Properties::region)) {
		clear_regions ();
		unset_region ();
		if (ref.trigger()) {
			set_region (ref.trigger()->the_region());
		}
	}
}

void
Pianoroll::make_a_region ()
{
	EC_LOCAL_TEMPO_SCOPE;

	std::shared_ptr<MidiSource> new_source = _session->create_midi_source_for_session (_track->name());
	SourceList sources;
	sources.push_back (new_source);

	PropertyList plist;
	plist.add (ARDOUR::Properties::start, timepos_t (Temporal::Beats ()));
	plist.add (ARDOUR::Properties::length, timepos_t (Temporal::Beats::beats (32)));
	plist.add (ARDOUR::Properties::name, new_source->name());
	plist.add (ARDOUR::Properties::whole_file, true);

	std::shared_ptr<MidiRegion> mr = std::dynamic_pointer_cast<MidiRegion> (RegionFactory::create (sources, plist, true));

	plist.remove (ARDOUR::Properties::whole_file);
	mr = std::dynamic_pointer_cast<MidiRegion> (RegionFactory::create (mr, timecnt_t::zero (Temporal::BeatTime), plist, true));

	if (ref.trigger()) {
		ref.trigger()->set_region (mr);
	}

	add_region (mr, _track);
	set_region (mr);
}

void
Pianoroll::region_prop_change (PBD::PropertyChange const & what_changed)
{
	PBD::PropertyChange interests;
	interests.add (ARDOUR::Properties::start);
	interests.add (ARDOUR::Properties::length); /* sent for moves, too */

	if (what_changed.contains (interests)) {
		/* other scales of the song */
		update_scale_changes ();
	}
}

/** the scale can change along the region: its rows depend on place and zoom */
void
Pianoroll::update_scale_changes ()
{
	if (bg && midi_track ()) {
		bg->setup_note_lines ();
	}
}

void
Pianoroll::unset_region ()
{
	/* no local tempo map scope, since it depends on the the region */

	if (region_view_map.empty()) {
		CueEditor::unset_region ();
		// _active_view->set_region (nullptr);
	}
}

void
Pianoroll::unset_trigger ()
{
	/* no local tempo map scope, since it depends on the the region */

	CueEditor::unset_trigger ();
}

void
Pianoroll::replace_region (std::shared_ptr<ARDOUR::Region> region, std::shared_ptr<ARDOUR::MidiTrack> track)
{
	/* no local tempo map scope, since it depends on the the region */

	view_connections.drop_connections ();
	for (auto & [region,view] : region_view_map) {
		delete view;
	}
	region_view_map.clear ();
	_active_view = nullptr;

	add_region (region, track);
	set_region (region);
}

void
Pianoroll::set_region (std::shared_ptr<ARDOUR::Region> region)
{
	/* no local tempo map scope, since it depends on the the region */

	CueEditor::set_region (region);

	if (_visible_pending_region) {
		return;
	}

	/* unset everything */

	for (auto & [param,lane] : automation_lanes) {
		(void) lane->group->set_data ("linemerger", nullptr);
	}

	_active_view = nullptr;
	view_connections.drop_connections ();
	_update_connection.disconnect ();
	selection_connection.disconnect ();
	midi_inspector->set_region (_session, nullptr);
	bg->disconnect_property_changes ();

	if (!region) {
		clear_regions ();

		std::shared_ptr<ARDOUR::MidiTrack> track (std::dynamic_pointer_cast<ARDOUR::MidiTrack> (_track));
		empty_view = new PianorollMidiView (track, *data_group, *no_scroll_group, *this, *bg);
		set_inspector_visibility (false);

		/* make sure note names can be used */
		prh->instrument_info_change ();
		return;
	}

	_update_connection = Timers::super_rapid_connect (sigc::mem_fun (*this, &CueEditor::maybe_update));

	std::shared_ptr<MidiRegion> r (std::dynamic_pointer_cast<ARDOUR::MidiRegion> (region));

	auto rvm = region_view_map.find (region);

	if (rvm == region_view_map.end()) {
		error << _("Attempt to set pianoroll region that was not added!") << endmsg;
		return;
	}

	/* OK, time to switch the "active" view */

	_active_view = rvm->second;
	CueEditor::set_track (_active_view->midi_track());
	bg->connect_property_changes ();

	set_sensitivities ();

	_active_view->VisibleChannelChanged.connect (view_connections, invalidator (*this), std::bind (&Pianoroll::visible_channel_changed, this), gui_context());
	selection_connection = _active_view->SelectionChanged.connect ([this]() { our_midi_view_selection_changed (); });

	set_visible_channel (_active_view->pick_visible_channel());

	for (auto & [param,lane] : automation_lanes) {
		lane->group->set_data ("linemerger", _active_view);
	}

	/* Visible note range should always span all regions on display */

	uint8_t lowest_note = 127;
	uint8_t highest_note = 0;

	for (auto & [region,view] : region_view_map) {
		std::shared_ptr<ARDOUR::SMFSource> smf (std::dynamic_pointer_cast<ARDOUR::SMFSource> (region->source()));
		assert (smf);
		lowest_note = std::min (lowest_note, smf->model()->lowest_note());
		highest_note = std::max (highest_note, smf->model()->highest_note());
	}

	(void) bg->update_data_note_range (lowest_note, highest_note);
	bg->apply_note_range (lowest_note, highest_note, true);
	update_scale_changes (); /* the range can be the same, but not the scales */

	if (!_active_view || !maybe_set_from_rsu (_active_view->midi_region()->id())) {
		/* Compute zoom level to show entire source plus some margin if possible */
		zoom_to_show (get_context_extent());
	}

	if (region_view_map.size() > 1) {
		show_automation_for_all ();
	}

	if (r->source()->empty()) {
		std::shared_ptr<MidiTrack> mt (std::dynamic_pointer_cast<ARDOUR::MidiTrack> (_track));
		if (mt) {
			note_mode_actions[mt->note_mode()]->set_active (true);
		}
	}

	region_dropdown.set_active (region->name());
	midi_inspector->set_region (_session, _active_view->midi_region());

	if (automation_lanes.empty()) {
		/* if no automation lane is added, partition_height() is not called
		 * and we might end up with the wrong prh width
		 */
		partition_height ();
	}

	update_drum_rows ();
}

void
Pianoroll::update_used_notes ()
{
	std::set<uint8_t> used;

	for (auto & [region,view] : region_view_map) {
		std::shared_ptr<ARDOUR::MidiRegion> mr (std::dynamic_pointer_cast<ARDOUR::MidiRegion> (region));
		std::shared_ptr<ARDOUR::MidiModel> model (mr ? mr->model () : std::shared_ptr<ARDOUR::MidiModel> ());
		if (!model) {
			continue;
		}
		ARDOUR::MidiModel::ReadLock lm (model->read_lock ());
		for (auto const & n : model->notes ()) {
			used.insert (n->note ());
		}
	}

	bg->set_used_notes (used);
	if (prh) {
		prh->redraw ();
	}
}

void
Pianoroll::update_drum_rows ()
{
	if (!bg) {
		return;
	}

	if (bg->note_mode () != ARDOUR::Percussive) {
		bg->set_rows (std::vector<uint8_t> ());
		if (prh) {
			prh->redraw ();
		}
		return;
	}

	/* drum map: the notes that the regions use plus a basic kit; with
	 * "all drums" every named drum sound of the instrument (or the
	 * General MIDI percussion map). */
	std::set<uint8_t> notes;
	update_used_notes ();
	for (int n = 0; n < 128; ++n) {
		if (bg->note_used (n)) {
			notes.insert (n);
		}
	}

	if (_show_all_drums) {
		std::set<uint8_t> named;
		if (ARDOUR::InstrumentInfo* ii = instrument_info ()) {
			for (int n = 0; n < 128; ++n) {
				if (!ii->get_note_name (0, 0, visible_channel (), n).empty ()) {
					named.insert (n);
				}
			}
		}
		if (named.empty ()) {
			for (int n = 35; n <= 81; ++n) {
				named.insert (n);
			}
		}
		notes.insert (named.begin (), named.end ());
	} else {
		/* always offer a basic kit to write into:
		 * kick, side stick, snare, clap, toms, hi-hats, crash, ride */
		for (uint8_t n : { 36, 37, 38, 39, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51 }) {
			notes.insert (n);
		}
	}

	/* kick at the top, like a drum map */
	bg->set_rows (std::vector<uint8_t> (notes.begin (), notes.end ()));
	if (prh) {
		prh->instrument_info_change ();
		prh->redraw ();
	}
}

void
Pianoroll::add_region (std::shared_ptr<ARDOUR::Region> region, std::shared_ptr<ARDOUR::Track> tr)
{
	/* no local tempo map scope, since it depends on the the region */

	std::shared_ptr<ARDOUR::MidiTrack> track (std::dynamic_pointer_cast<ARDOUR::MidiTrack> (tr));

	if (single_region && !region_view_map.empty()) {
		replace_region (region, track);
		return;
	}

	if (!region || !track) {
		/* this happens when used in on the cue page, and
		   CueEditor::set_trigger() is called with an empty slot (no
		   region, but the track is known). We need an empty MidiView
		   so that we can edit using NoteCreateDrags (for
		   example). When a NoteCreateDrag starts, it will call
		   ::make_a_region(), and when it is finished, it will call
		   ::add_region() with the region thus created.
		*/
		empty_view = new PianorollMidiView (track, *data_group, *no_scroll_group, *this, *bg);
		set_inspector_visibility (false);
		return;
	}

	if (region_view_map.find (region) != region_view_map.end ()) {
		/* already shown (the bottom pane adds the selection again on every change): a second view would
		 * not be in the map, never be deleted and keep following the region after this editor is gone
		 * (crash in MidiView::region_resized -> size_start_rect on the deleted background) */
		return;
	}

	PianorollMidiView* new_view;

	if (empty_view) {
		/* Take over the empty view - CueEditor case */
		new_view = empty_view;
		empty_view = nullptr;
	} else {
		/* need a new MidiView - editor bottom pane/pianoroll window cases */
		new_view = new PianorollMidiView (track, *data_group, *no_scroll_group, *this, *bg);
	}

	std::shared_ptr<ARDOUR::MidiRegion> mr (std::dynamic_pointer_cast<ARDOUR::MidiRegion> (region));
	assert (mr);

	new_view->set_region (mr);
	new_view->set_show_source (show_source);
	new_view->show_start (true);
	new_view->show_end (true);

	auto res = region_view_map.insert (std::make_pair (region, new_view));
	if (res.second) {
		rebuild_region_dropdown ();
	}

	region->DropReferences.connect (view_connections, invalidator (*this), sigc::bind (sigc::mem_fun (*this, &Pianoroll::region_going_away), std::weak_ptr<ARDOUR::Region> (region)), gui_context());
}

void
Pianoroll::remove_regions ()
{
	EC_LOCAL_TEMPO_SCOPE;

	set_region (nullptr);
	clear_regions ();
}

void
Pianoroll::clear_regions ()
{
	EC_LOCAL_TEMPO_SCOPE;

	std::vector<MidiView*> mvs;

	if (empty_view) {
		delete empty_view;
		empty_view = nullptr;
	}

	for (auto & [region,view] : region_view_map) {
		mvs.push_back (view);
	}

	region_view_map.clear ();

	for (auto & mv : mvs) {
		delete mv;
	}
}

void
Pianoroll::remove_region (std::shared_ptr<ARDOUR::Region> region)
{
	EC_LOCAL_TEMPO_SCOPE;

	auto rvm = region_view_map.find (region);
	if (rvm == region_view_map.end()) {
		return;
	}

	MidiView* mv (rvm->second);
	region_view_map.erase (rvm);

	if (_active_view == mv) {
		set_region (nullptr);
	}

	delete mv;
}

void
Pianoroll::rebuild_region_dropdown ()
{
	EC_LOCAL_TEMPO_SCOPE;

	region_dropdown.clear_items ();
	for (auto & [region,view] : region_view_map) {
		std::weak_ptr<ARDOUR::Region> wr (region);

		region_dropdown.add_menu_elem (Gtk::Menu_Helpers::MenuElem (region->name(), [this,wr]() { std::shared_ptr<ARDOUR::Region> r (wr.lock()); if (r) set_region (r); }));
	}
}

void
Pianoroll::region_going_away (std::weak_ptr<ARDOUR::Region> wr)
{
	EC_LOCAL_TEMPO_SCOPE;

	std::shared_ptr<ARDOUR::Region> region (wr.lock());
	if (!region) {
		return;
	}

	auto rvm = region_view_map.find (region);
	if (rvm == region_view_map.end()) {
		return;
	}

	bool switch_views = (_active_view == rvm->second);

	/* Clean up the view */
	delete rvm->second;
	region_view_map.erase (rvm);
	rebuild_region_dropdown ();

	if (switch_views) {
		if (region_view_map.empty()) {
			set_region (nullptr);
		} else {
			set_region (region_view_map.begin()->first);
		}
	}
}

void
Pianoroll::apply_note_range (uint8_t lowest, uint8_t highest)
{
	EC_LOCAL_TEMPO_SCOPE;

	for (auto & [region,view] : region_view_map) {
		view->apply_note_range (lowest, highest);
	}
}

Pianoroll::AutomationLane::AutomationLane (Evoral::Parameter const & param, Pianoroll const & pr, ArdourCanvas::Item* parent, uint32_t nth)
	: group (new ArdourCanvas::Rectangle (parent))
	, label_group (new ArdourCanvas::Container (parent->canvas()->root()))
	, label (new ArdourCanvas::Text (label_group))
	, label_separator (new ArdourCanvas::Line (label_group))
	, close_x (new ArdourCanvas::Icon (label_group, ArdourWidgets::ArdourIcon::CloseCross))
	, clear_button ((param.type() == MidiVelocityAutomation) ? nullptr : new ArdourCanvas::Button (label_group, _("Clear"), UIConfiguration::instance().get_SmallFont()))
{
	group->set_outline_what(ArdourCanvas::Rectangle::TOP);
	group->set_outline_color(UIConfiguration::instance().color ("track separator"));
	CANVAS_DEBUG_NAME (group, std::string ("pr auto group for ") + pr.parameter_name (param));

	label->set (pr.parameter_name (param));
	label->set_color (UIConfiguration::instance().color (X_("gtk_foreground")));
	label->set_font_description (UIConfiguration::instance().get_SmallFont());

	double scale = UIConfiguration::instance().get_ui_scale();
	int spacing = 4 * scale;
	int close_x_size = label->height();

	label->set_position (ArdourCanvas::Duple (spacing * 2 + close_x_size, spacing));
	label_separator->set_outline_color(UIConfiguration::instance().color ("track separator"));
	label_separator->set (ArdourCanvas::Duple (0., 0.), ArdourCanvas::Duple (pr.prh->x1(), 0.));

	close_x->set (ArdourCanvas::Rect (spacing, spacing, spacing + close_x_size, spacing + close_x_size));
	close_x->set_outline_color (UIConfiguration::instance().color (X_("gtk_foreground")));

	int label_width = pr.prh->get().width() - spacing * 3 - close_x_size;

	if (clear_button) {
		clear_button->text()->set_color (UIConfiguration::instance().color (X_("gtk_foreground")));
		clear_button->set_highlight (true);
		clear_button->set_padding (2 * scale);
		clear_button->set_position (ArdourCanvas::Duple (pr.prh->get().width() - (clear_button->size().x + spacing), spacing));
		label_width -= spacing + clear_button->size().x;
	}

	label->clamp_width (label_width);
}

Pianoroll::AutomationLane::~AutomationLane ()
{
	delete group;
	delete label_group;
}

void
Pianoroll::AutomationLane::deduce_color (uint32_t nth)
{
	if (nth % 2 != 0) {
		group->set_fill_color (UIConfiguration::instance().color_mod ("midi automation track fill", "automation track fill"));
	} else {
		Gtkmm2ext::HSV hsv (UIConfiguration::instance().color ("midi automation track fill"));
		hsv = hsv.lighter (0.1);
		hsv = Gtkmm2ext::change_alpha (hsv, UIConfiguration::instance().modifier ("automation track fill").a());
		group->set_fill_color (hsv.color());
	}
}


std::string
Pianoroll::parameter_name (Evoral::Parameter const & param) const
{
	EC_LOCAL_TEMPO_SCOPE;

	std::string str = midi_track()->get_parameter_name (param);
	auto res = controller_name_map.find (str);

	/* Try to find a short name */

	if (res != controller_name_map.end()) {
		str = res->second;
	}

	return str;
}

bool
Pianoroll::automation_clear_event (GdkEvent* ev, Evoral::Parameter param)
{
	EC_LOCAL_TEMPO_SCOPE;

	switch (ev->type) {
	case GDK_BUTTON_PRESS:
		return true;
	case GDK_BUTTON_RELEASE:
		clear_automation_lane (param);
		return true;
	default:
		break;
	}
	return true;
}

bool
Pianoroll::automation_close_event (GdkEvent* ev, Evoral::Parameter param)
{
	EC_LOCAL_TEMPO_SCOPE;

	switch (ev->type) {
	case GDK_BUTTON_PRESS:
		return true;
	case GDK_BUTTON_RELEASE:
		remove_automation_lane (param);
		return true;
	default:
		break;
	}
	return false;
}

void
Pianoroll::add_automation_lane (Evoral::Parameter const & param)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (automation_lanes.find (param) != automation_lanes.end()) {
		return;
	}

	/* make sure the lane"s content will be laid out according to the scroomer size */
	prh->set_force_show_scroomer(true);

	AutomationLane* lane = new AutomationLane (param, *this, data_group, automation_lanes.size());;
	lane->group->Event.connect ([this,param](GdkEvent* event) { return automation_group_event (event, param); });
	lane->close_x->Event.connect ([this,param](GdkEvent* event) { return automation_close_event (event, param); });
	if (lane->clear_button) {
		lane->clear_button->Event.connect ([this,param](GdkEvent* event) { return automation_clear_event (event, param); });
	}

	if (_active_view) {
		lane->group->set_data ("linemerger", _active_view);
	}

	automation_lanes.insert (std::make_pair (param, lane));

	partition_height ();

	for (auto & [region,view] : region_view_map) {
		view->add_automation_lane (param, *lane);
	}

	/* recolor lane backgrounds, since ordering may have changed */

	uint32_t n = 0;
	for (auto & [param,lane] : automation_lanes) {
		lane->deduce_color (n++);
	}

	instant_save ();
}

void
Pianoroll::remove_automation_lane (Evoral::Parameter const & param)
{
	EC_LOCAL_TEMPO_SCOPE;

	auto existing = automation_lanes.find (param);

	if (existing == automation_lanes.end()) {
		return;
	}

	AutomationLane* lane = existing->second;
	automation_lanes.erase (existing);

	partition_height ();

	for (auto & [region,view] : region_view_map) {
		view->remove_automation_lane (param, *lane);
	}

	delete lane;

	/* recolor lane backgrounds, since ordering has changed */

	uint32_t n = 0;
	for (auto & [param,lane] : automation_lanes) {
		lane->deduce_color (n++);
	}

	instant_save ();
}

void
Pianoroll::clear_automation_lane (Evoral::Parameter const & param)
{
	EC_LOCAL_TEMPO_SCOPE;

	auto res = automation_lanes.find (param);
	if (res == automation_lanes.end()) {
		return;
	}

	if (_editing_policy == ActiveView) {

		_active_view->clear_automation_lane (param);

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			view->clear_automation_lane (param);
		}
	}
}

bool
Pianoroll::automation_group_event (GdkEvent* event, Evoral::Parameter param)
{
	EC_LOCAL_TEMPO_SCOPE;

	switch (event->type) {
	case GDK_ENTER_NOTIFY:
		for (auto & [region,view] : region_view_map) {
			view->set_active_automation (param);
		}
		break;
	case GDK_LEAVE_NOTIFY:
		if (event->crossing.detail != GDK_NOTIFY_INFERIOR) {
			for (auto & [region,view] : region_view_map) {
				view->set_active_automation (NullAutomation);
			}
		}
		break;
	default:
		break;
	}
	return false;
}

ARDOUR::NoteMode
Pianoroll::note_mode () const
{
	return bg->note_mode();
}

void
Pianoroll::note_mode_chosen (ARDOUR::NoteMode mode)
{
	EC_LOCAL_TEMPO_SCOPE;

	/* this is driven by a toggle on a radio group, and so is invoked twice,
	   once for the item that became inactive and once for the one that became
	   active.
	*/

	Glib::RefPtr<Gtk::RadioAction> ract = note_mode_actions[mode];

	if (!ract->get_active()) {
		return;
	}

	if (mode != bg->note_mode()) {
		bg->set_note_mode (mode);
		update_drum_rows ();
		/* the header is wider in the drum view (drum names) */
		if (prh) {
			prh->resize ();
			partition_height ();
		}
		update_grid ();
		if (bg->note_mode() == Percussive) {
			note_mode_button.set_active_state (Gtkmm2ext::ExplicitActive);
		} else {
			note_mode_button.set_active_state (Gtkmm2ext::Off);
		}
	}

	instant_save ();
}

void
Pianoroll::note_mode_clicked ()
{
	EC_LOCAL_TEMPO_SCOPE;

	assert (bg);


	if (bg->note_mode() == Sustained) {
		note_mode_actions[Percussive]->set_active (true);
	} else {
		note_mode_actions[Sustained]->set_active (true);
	}
}

void
Pianoroll::point_selection_changed ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_editing_policy == ActiveView && _active_view) {

		_active_view->point_selection_changed ();

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			view->point_selection_changed ();
		}
	}
}

void
Pianoroll::delete_ ()
{
	EC_LOCAL_TEMPO_SCOPE;

	/* Editor has a lot to do here, potentially. But we don't */
	cut_copy (Editing::Delete);
}

void
Pianoroll::paste (float times, bool from_context_menu)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_active_view) {
		// _active_view->paste (Editing::Cut);
	}
}

void
Pianoroll::keyboard_paste ()
{
	if (!_active_view || !_region) {
		return;
	}

	EC_LOCAL_TEMPO_SCOPE;

	timepos_t source_where (get_preferred_edit_position (Editing::EDIT_IGNORE_NONE, false, false));
	timepos_t absolute_where (_region->source_beats_to_absolute_beats (source_where.beats()));

	PasteContext pc (0, 1, ItemCounts(), true);
	begin_reversible_command (string_compose (_("paste %1"), X_("MIDI")));
	_active_view->paste (absolute_where, get_cut_buffer(), pc);
	commit_reversible_command ();
}

/** Cut, copy or clear selected regions, automation points or a time range.
 * @param op Operation (Delete, Cut, Copy or Clear)
 */

void
Pianoroll::cut_copy (Editing::CutCopyOp op)
{
	EC_LOCAL_TEMPO_SCOPE;

	using namespace Editing;

	/* only cancel selection if cut/copy is successful.*/

	std::string opname;

	switch (op) {
	case Delete:
		opname = _("delete");
		break;
	case Cut:
		opname = _("cut");
		break;
	case Copy:
		opname = _("copy");
		break;
	case Clear:
		opname = _("clear");
		break;
	}

	/* if we're deleting something, and the mouse is still pressed,
	   the thing we started a drag for will be gone when we release
	   the mouse button(s). avoid this. see part 2 at the end of
	   this function.
	*/

	if (op == Delete || op == Cut || op == Clear) {
		if (_drags->active ()) {
			_drags->abort ();
		}
	}

	if (op != Delete) { //"Delete" doesn't change copy/paste buf
		cut_buffer->clear ();
	}

	switch (current_mouse_mode()) {
	case MouseDraw:
	case MouseContent:
		if (_active_view) {
			begin_reversible_command (opname + ' ' + X_("MIDI"));
			_active_view->cut_copy_clear (*selection, op);
			commit_reversible_command ();
		}
		return;
	default:
		break;
	}


	if (op == Delete || op == Cut || op == Clear) {
		_drags->abort ();
	}
}

void
Pianoroll::select_all_within (Temporal::timepos_t const & start, Temporal::timepos_t const & end, double y0, double y1, std::list<SelectableOwner*> const & ignored, ARDOUR::SelectionOperation op, bool preserve_if_selected)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_editing_policy == ActiveView && !_active_view) {
		return;
	}

	std::list<Selectable*> found;

	ArdourCanvas::Rect select_rect (0., y0, 0, y1);

	for (auto & [param,lane] : automation_lanes) {

		if (param.type() == MidiVelocityAutomation || param.type() == NullAutomation) {
			continue;
		}

		ArdourCanvas::Rect lane_rect (lane->group->get().translate (lane->group->position()));

		if (lane_rect.intersection (select_rect)) {

			/* translate y0 and y1 to use the top of the automation area as the * origin */
			double automation_origin = lane->group->position().y;

			double topfrac = 1.0 - ((y0 - automation_origin) / lane->height());
			double botfrac = 1.0 - ((y1 - automation_origin) / lane->height());

			/* clamping merely for aesthetic, it is not really needed here */
			if (topfrac > 1.0) topfrac = 1.0;
			if (botfrac < 0.0) botfrac = 0.0;

			if (_editing_policy == ActiveView) {
				_active_view->get_selectables (param, start, end, botfrac, topfrac, found);
			} else if (_editing_policy == AllViews) {
				for (auto & [region,view] : region_view_map) {
					view->get_selectables (param, start, end, botfrac, topfrac, found);
				}
			}

		}
	}

	if (found.empty() && op == SelectionSet) {
		if (_editing_policy == ActiveView) {
			_active_view->clear_selection ();
		} else if (_editing_policy == AllViews) {
			for (auto & [region,view] : region_view_map) {
				view->clear_selection ();
			}
		}
		return;
	}

	if (preserve_if_selected && op != SelectionToggle) {
		auto i = found.begin();
		while (i != found.end() && (*i)->selected()) {
			++i;
		}

		if (i == found.end()) {
			return;
		}
	}

	switch (op) {
	case SelectionAdd:
		begin_reversible_selection_op (X_("add select all within"));
		selection->add (found);
		commit_reversible_selection_op ();
		break;
	case SelectionToggle:
		begin_reversible_selection_op (X_("toggle select all within"));
		selection->toggle (found);
		commit_reversible_selection_op ();
		break;
	case SelectionSet:
		begin_reversible_selection_op (X_("select all within"));
		selection->set (found);
		commit_reversible_selection_op ();
		break;
	default:
		return;
	}

	point_selection_changed ();
}

bool
Pianoroll::set_selected_control_point_from_click (bool press, SelectionOperation op)
{
	if (!clicked_control_point) {
		return false;
	}

	bool ret = false;

	switch (op) {
	case SelectionSet:
		if (!selection->selected (clicked_control_point)) {
			selection->set (clicked_control_point);
			ret = true;
		} else {
			/* clicked on an already selected point */
			if (press) {
				break;
			} else {
				if (selection->points.size() > 1) {
					selection->set (clicked_control_point);
					ret = true;
				}
			}
		}
		break;

	case SelectionAdd:
		if (press) {
			selection->add (clicked_control_point);
			ret = true;
		}
		break;
	case SelectionToggle:

		/* This is a bit of a hack; if we Primary-Click-Drag a control
		   point (for push drag) we want the point we clicked on to be
		   selected, otherwise we end up confusingly dragging an
		   unselected point.  So here we ensure that the point is selected
		   after the press, and if we subsequently get a release (meaning no
		   drag occurred) we set things up so that the toggle has happened.
		*/
		if (press && !selection->selected (clicked_control_point)) {
			/* This is the button press, and the control point is not selected; make it so,
			   in case this press leads to a drag.  Also note that having done this, we don't
			   need to toggle again on release.
			*/
			selection->toggle (clicked_control_point);
			_control_point_toggled_on_press = true;
			ret = true;
		} else if (!press && !_control_point_toggled_on_press) {
			/* This is the release, and the point wasn't toggled on the press, so do it now */
			selection->toggle (clicked_control_point);
			ret = true;
		} else {
			/* Reset our flag */
			_control_point_toggled_on_press = false;
		}
		break;
	case SelectionExtend:
		/* XXX */
		break;
	default:
		break;
	}

	return ret;
}

void
Pianoroll::button_selection (ArdourCanvas::Item* item, GdkEvent* event, ItemType item_type)
{
	/* see Editor::button_selection in editor_mouse.cc */

	EC_LOCAL_TEMPO_SCOPE;

	auto eff_mouse_mode = effective_mouse_mode ();

	if (event->type == GDK_BUTTON_PRESS || event->type == GDK_BUTTON_RELEASE) {

		if ((event->button.state & Keyboard::RelevantModifierKeyMask) && event->button.button != 1) {

			/* almost no selection action on modified button-2 or button-3 events */

			if ((item_type != RegionItem && event->button.button != 2)
			    /* for selection of control points prior to delete (shift-right click) */
			    && !(item_type == ControlPointItem && event->button.button == 3 && event->type == GDK_BUTTON_PRESS)) {
				return;
			}
		}
	}

	SelectionOperation op = ArdourKeyboard::selection_type (event->button.state);
	bool press = (event->type == GDK_BUTTON_PRESS);

	if (press) {
		_mouse_changed_selection = false;
	}

	switch (item_type) {
		case ControlPointItem:
			midi_action(&PianorollMidiView::clear_note_selection);
			if (event->button.button != 3) {
				_mouse_changed_selection |= set_selected_control_point_from_click (press, op);
			} else {
				_mouse_changed_selection |= set_selected_control_point_from_click (press, SelectionSet);
			}
			break;
		case EditorAutomationLineItem:
			if (eff_mouse_mode != Editing::MouseDraw) {
				select_automation_line (&event->button, item, op);
			}
			break;
		case VelocityItem:
			[[fallthrough]];
		case NoteItem:
			if (press && event->button.button == 3) {
				NoteBase* cnote = reinterpret_cast<NoteBase*> (item->get_data ("notebase"));
				assert (cnote);
				if (cnote->midi_view().selection_size() == 0 || !cnote->selected()) {
					selection->clear_points();
					cnote->midi_view().unique_select (cnote);
					/* we won't get the release, so store the selection change now */
					begin_reversible_selection_op (X_("Button 3 Note Selection"));
					commit_reversible_selection_op ();
				}
			}
			break;
		case StreamItem:
			[[fallthrough]];
		case AutomationTrackItem:
			[[fallthrough]];
		case VelocityBaseItem:
			if (press && eff_mouse_mode == Editing::MouseContent && op == SelectionSet) {
				midi_action(&PianorollMidiView::clear_selection);
			}
			break;
		default:
			break;
	}

	if ((!press) && _mouse_changed_selection) {
		begin_reversible_selection_op (X_("Button Selection"));
		commit_reversible_selection_op ();
		_mouse_changed_selection = false;
	}
}

void
Pianoroll::set_session (ARDOUR::Session* s)
{
	EC_LOCAL_TEMPO_SCOPE;

	CueEditor::set_session (s);

	if (with_transport_controls) {
		if (_session) {
			_session->TransportStateChange.connect (_session_connections, invalidator (*this), std::bind (&Pianoroll::map_transport_state, this), gui_context());
			_session->Located.connect (_session_connections, invalidator (*this), std::bind (&Pianoroll::session_located, this), gui_context());
		} else {
			_session_connections.drop_connections();
		}

		map_transport_state ();
	}

	if (_session) {
		zoom_to_show (get_context_extent());
	}
}

void
Pianoroll::session_going_away ()
{
	_update_connection.disconnect ();
	selection_connection.disconnect ();

	CueEditor::session_going_away ();
}

void
Pianoroll::map_transport_state ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_session) {
		loop_button.unset_active_state ();
		play_button.unset_active_state ();
		return;
	}

	if (_session->transport_rolling()) {

		/* we're rolling */

		if (_session->get_play_loop ()) {

			loop_button.set_active (true);

			if (Config->get_loop_is_mode()) {
				play_button.set_active (true);
			} else {
				play_button.set_active (false);
			}
		} else {
			play_button.set_active (true);
			loop_button.set_active (false);
		}
	} else {
		play_button.set_active (false);

		if (Config->get_loop_is_mode()) {
			loop_button.set_active (true);
		} else {
			loop_button.set_active (false);
		}

		hide_count_in ();
	}
}

void
Pianoroll::session_located ()
{
	/* find out the beat time represented by pos in the global map,
	 * convert back to sample position with the local map
	 */

	if (!_session) {
		return;
	}

	position_playhead_cursor (_session->audible_sample());

	if (_session && follow_playhead() && !_scroll_drag) {
		reset_x_origin_to_follow_playhead ();
	}
}

bool
Pianoroll::allow_trim_cursors () const
{
	EC_LOCAL_TEMPO_SCOPE;

	auto mouse_mode = current_mouse_mode ();
	return mouse_mode == Editing::MouseContent || mouse_mode == Editing::MouseTimeFX;
}

void
Pianoroll::shift_contents (timepos_t const & t, bool model)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view) {
		return;
	}

	_active_view->shift_midi (t, model);
}

InstrumentInfo*
Pianoroll::instrument_info () const
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view || !_active_view->midi_track()) {
		/* use CueEditor::_track instead */
		if (_track) {
			return &std::dynamic_pointer_cast<MidiTrack> (_track)->instrument_info();
		}
		return nullptr;
	}

	return &_active_view->midi_track()->instrument_info ();
}

std::shared_ptr<ARDOUR::MidiTrack>
Pianoroll::midi_track() const
{
	return std::dynamic_pointer_cast<ARDOUR::MidiTrack> (_track);
}

void
Pianoroll::update_tempo_based_rulers ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_session) {
		return;
	}

	bbt_metric.units_per_pixel = samples_per_pixel;
	compute_bbt_ruler_scale (_leftmost_sample, _leftmost_sample + current_page_samples());
	bbt_ruler->set_range (_leftmost_sample, _leftmost_sample+current_page_samples());
}

void
Pianoroll::set_note_selection (uint8_t note)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view) {
		return;
	}

	uint16_t chn_mask = _active_view->midi_track()->get_playback_channel_mask();

	begin_reversible_selection_op (X_("Set Note Selection"));
	_active_view->select_matching_notes (note, chn_mask, false, false);
	commit_reversible_selection_op();
}

void
Pianoroll::add_note_selection (uint8_t note)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view) {
		return;
	}

	const uint16_t chn_mask = _active_view->midi_track()->get_playback_channel_mask();

	begin_reversible_selection_op (X_("Add Note Selection"));
	_active_view->select_matching_notes (note, chn_mask, true, false);
	commit_reversible_selection_op();
}

void
Pianoroll::extend_note_selection (uint8_t note)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view) {
		return;
	}

	const uint16_t chn_mask = _active_view->midi_track()->get_playback_channel_mask();

	begin_reversible_selection_op (X_("Extend Note Selection"));
	_active_view->select_matching_notes (note, chn_mask, true, true);
	commit_reversible_selection_op();
}

void
Pianoroll::toggle_note_selection (uint8_t note)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (!_active_view) {
		return;
	}

	const uint16_t chn_mask = _active_view->midi_track()->get_playback_channel_mask();

	begin_reversible_selection_op (X_("Toggle Note Selection"));
	_active_view->toggle_matching_notes (note, chn_mask);
	commit_reversible_selection_op();
}

void
Pianoroll::set_note_highlight (uint8_t note)
{
	if (prh) {
		prh->set_note_highlight (note);
	}
}

void
Pianoroll::begin_write ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_active_view) {
		_active_view->begin_write ();
	}
}

void
Pianoroll::end_write ()
{
	EC_LOCAL_TEMPO_SCOPE;

	if (_active_view) {
		_active_view->end_write ();
	}
}

void
Pianoroll::manage_possible_header (Gtk::Allocation& alloc)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (prh) {
		double w, h;
		prh->size_request (w, h);
		alloc.set_width (alloc.get_width() - w);
		alloc.set_x (alloc.get_x() + w);
	}
}

void
Pianoroll::set_from_rsu (RegionUISettings& region_ui_settings)
{
	assert (_active_view);

	note_mode_actions[region_ui_settings.note_mode]->set_active (true);
	set_inspector_visibility (region_ui_settings.inspector_visible);

	CueEditor::set_from_rsu (region_ui_settings);

	if (region_view_map.size() > 1) {
		return;
	}

	/* there's only 1 region, show it's automation */
	show_automation_for_all ();
}

void
Pianoroll::show_automation_for_all ()
{
	for (auto & [region,view] : region_view_map) {
		view->remove_all_automation ();
	}

	for (auto & [param,lane] : automation_lanes) {
		delete lane;
	}

	automation_lanes.clear ();

	std::set<Evoral::Parameter> params_for_automation;

	for (auto & [region,view] : region_view_map) {
		RegionUISettingsManager::iterator rsu = ARDOUR_UI::instance()->region_ui_settings_manager.find (region->id());
		if (rsu != ARDOUR_UI::instance()->region_ui_settings_manager.end()) {

			if (!rsu->second.automation) {
				continue;
			}

			/* We can't add the automation lanes as we iterate over the automation
			 * node children, because adding automation lanes will modify that node
			 * in place. So get the parameters out of the XMLNodes, and then add
			 * them.
			 */


			for (auto const & n : rsu->second.automation->children()) {
				std::string val;
				if (n->get_property (X_("param"), val)) {
					params_for_automation.insert (ARDOUR::EventTypeMap::instance().from_symbol (val));
				}
			}
		}
	}

	for (auto & param : params_for_automation) {
		add_automation_lane (param);
	}
}


void
Pianoroll::instant_save ()
{
	EC_LOCAL_TEMPO_SCOPE;

	for (auto & [region,view] : region_view_map) {
		RegionUISettings rus;
		initialize_region_ui_settings (rus);

		rus.draw_length = draw_length();
		rus.draw_velocity = draw_velocity();
		rus.channel = draw_channel();
		rus.note_min = bg->lowest_note ();
		rus.note_max = bg->highest_note();
		rus.note_mode = note_mode ();
		rus.color_mode = color_mode ();
		rus.inspector_visible = inspector_scroller ? bool (inspector_scroller->get_parent ()) : false;

		XMLNode* as (view->automation_state());
		if (as) {
			rus.automation.reset (as);
		}

		add_region_ui_settings (region->id(), rus);
	}
}

void
Pianoroll::parameter_changed (std::string param)
{
	EC_LOCAL_TEMPO_SCOPE;

	if (param == X_("note-name-display")) {
		if (prh) {
			prh->instrument_info_change ();
		}
	}
}

timepos_t
Pianoroll::source_to_timeline (timepos_t const & source_pos) const
{
	assert (midi_view());

	if (midi_view()->show_source()) {
		return midi_view()->source_beats_to_timeline (source_pos.beats());
	}

	return source_pos;
}

Gtk::Menu*
Pianoroll::build_automation_menu ()
{
	using namespace Gtk;
	using namespace Menu_Helpers;

	if (!_track) {
		return nullptr;
	}

	Menu* automation_menu = new Menu;
	int mask = (1 << _visible_channel);
	std::vector<Evoral::Parameter> params {
		MidiVelocityAutomation,
		MidiPitchBenderAutomation,
		MidiChannelPressureAutomation,
		MidiNotePressureAutomation };

	for (auto p : params) {
		automation_menu->items().push_back (CheckMenuElem (parameter_name(p), [this,p]() { toggle_automation (p); }));
		if (automation_lanes.find (p) != automation_lanes.end()) {
			Gtk::CheckMenuItem* cmi = static_cast<Gtk::CheckMenuItem*> (&automation_menu->items().back());
			PBD::Unwinder<bool> uw (no_toggle, true);
			cmi->set_active();
		}
	}

	build_controller_menu (*automation_menu, _track->instrument_info(), mask,
	                       sigc::mem_fun (*this, &Pianoroll::add_single_controller_item),
	                       sigc::mem_fun (*this, &Pianoroll::add_multi_controller_item),
	                       20);

	return automation_menu;
}

EditingContext::MidiViews
Pianoroll::midiviews_from_region_selection (RegionSelection const &) const
{
	MidiViews mv;

	if (_editing_policy == ActiveView) {

		if (_active_view) {
			mv.push_back (_active_view);
		}

	} else if (_editing_policy == AllViews) {

		for (auto & [region,view] : region_view_map) {
			mv.push_back (view);
		}
	}

	return mv;
}

void
Pianoroll::our_midi_view_selection_changed ()
{
	if (!_active_view) {
		midi_inspector->chord_box->show_chord ("");
		return;
	}

	MidiView::Selection const & sel (_active_view->selection());
	if (sel.size() < 2) {
		midi_inspector->chord_box->show_chord ("");
		return;
	}

	std::vector<int> pitches;

	for (auto const & s : sel) {
		pitches.push_back (s->note()->note());
	}

	std::sort (pitches.begin(), pitches.end());
	std::string name = midi_inspector->chord_box->identify_chord (pitches);
	midi_inspector->chord_box->show_chord (name);

	/* ensure control points vs note exclusivity */
	midi_action(&PianorollMidiView::clear_point_selection);
}

bool
Pianoroll::get_midi_chord (int root_pitch, std::vector<int>& pitches, bool& arpeggiate) const
{
	if (!_active_view) {
		return false;
	}

	return midi_inspector->chord_box->get_midi_chord (root_pitch, pitches, arpeggiate);
}

/*----*/

using namespace ArdourWidgets;

ControllerControls::ControllerControls (int num, std::string const & str, Gtk::RadioButtonGroup& group)
	: number (num)
{
	using namespace Gtk;

	ArdourButton::Element elements = ArdourButton::Element (ArdourButton::VectorIcon|ArdourButton::Edge|ArdourButton::Body);

	show_hide_button = new ArdourButton (elements);
	edit_button = new ArdourButton (elements);
	name.set_text (str);

	show_hide_button->set_icon (ArdourIcon::HideEye);
	edit_button->set_icon (ArdourIcon::ToolDraw);

	show_hide_button->signal_clicked.connect (sigc::mem_fun (show_clicked, &sigc::signal<void>::emit));
	edit_button->signal_clicked.connect (sigc::mem_fun (edit_clicked, &sigc::signal<void>::emit));

	Gtkmm2ext::Color c = UIConfiguration::instance().color (X_("alert:yellow"));
	show_hide_button->set_active_color (c);
	show_hide_button->set_act_on_release (false);
	show_hide_button->set_fallthrough_to_parent (false);

	edit_button->set_active_color (c);
	edit_button->set_act_on_release (false);
	edit_button->set_fallthrough_to_parent (false);

	set_spacing (6);
	pack_start (*show_hide_button, false, false);
	pack_start (*edit_button, false, false);
	pack_start (name, false, false, 6);
	show_all ();
}

ControllerControls::~ControllerControls ()
{
}

bool
ControllerControls::showing() const
{
	return show_hide_button->active_state() != Gtkmm2ext::Off;
}

bool
ControllerControls::editing() const
{
	return edit_button->get_active();
}

void
ControllerControls::set_showing (bool yn)
{
	show_hide_button->set_active_state (yn ? Gtkmm2ext::ExplicitActive : Gtkmm2ext::Off);
	if (!yn) {
		show_hide_button->set_icon (ArdourIcon::EditorShowAutoOnTouch);
	} else {
		show_hide_button->set_icon (ArdourIcon::HideEye);
	}
}

void
ControllerControls::set_editing (bool yn)
{
	edit_button->set_active_state (yn ? Gtkmm2ext::ExplicitActive : Gtkmm2ext::Off);
}

void
Pianoroll::build_midi_controller_name_map ()
{
	/* Maps names from MIDNAM/MIDI standard names for controllers to shorter
	   versions. Anything missing here means "use the given name as
	   is". The map keys come from somewhere that is non-translatable, but
	   the map values are translatable.
	*/
	using namespace std;

	controller_name_map.insert (make_pair<string,string> (X_("Modulation Wheel or Lever"), _("Modulation")));
	controller_name_map.insert (make_pair<string,string> (X_("Breath Controller"), _("Breath Ctrlr")));
	controller_name_map.insert (make_pair<string,string> (X_("Foot Controller"), _("Foot Ctrlr")));
	controller_name_map.insert (make_pair<string,string> (X_("Portamento Time"), _("Portamento Time")));
	controller_name_map.insert (make_pair<string,string> (X_("Data Entry MSB"), _("Data Entry MSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Channel Volume"), _("Channel Volume")));
	controller_name_map.insert (make_pair<string,string> (X_("Expression Controller"), _("Expression Ctrlr")));
	controller_name_map.insert (make_pair<string,string> (X_("Effect Control 1"), _("Effect Control 1")));
	controller_name_map.insert (make_pair<string,string> (X_("Effect Control 2"), _("Effect Control 2")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 1"), _("Gen. Ctrlr 1")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 2"), _("Gen. Ctrlr 2")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 3"), _("Gen. Ctrlr 3")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 4"), _("Gen. Ctrlr 4")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 0 (Bank Select) (Fine)"), _("CC 0 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 1 (Modulation Wheel or Lever) (Fine)"), _("Modulation LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 2 (Breath Controller) (Fine)"), _("Breath LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 3 (Undefined) (Fine)"), _("CC 3 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 4 (Foot Controller) (Fine)"), _("Foot LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 5 (Portamento Time) (Fine)"), _("Portamento LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 6 (Data Entry) (Fine)"), _("Data LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 7 (Channel Volume) (Fine)"), _("Chn. Vol LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 8 (Balance) (Fine)"), _("Balance LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 9 (Undefined) (Fine)"), _("CC 9 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 10 (Pan) (Fine)"), _("CC 10 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 11 (Expression Controller) (Fine)"), _("CC 11 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 12 (Effect control 1) (Fine)"), _("CC 12 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 13 (Effect control 2) (Fine)"), _("CC 13 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 14 (Undefined) (Fine)"), _("CC 14 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 15 (Undefined) (Fine)"), _("CC 15 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 16 (General Purpose Controller 1) (Fine)"), _("CC 16 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 17 (General Purpose Controller 2) (Fine)"), _("CC 17 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 18 (General Purpose Controller 3) (Fine)"), _("CC 18 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 19 (General Purpose Controller 4) (Fine)"), _("CC 19 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 20 (Undefined) (Fine)"), _("CC 20 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 21 (Undefined) (Fine)"), _("CC 21 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 22 (Undefined) (Fine)"), _("CC 22 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 23 (Undefined) (Fine)"), _("CC 23 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 24 (Undefined) (Fine)"), _("CC 24 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 25 (Undefined) (Fine)"), _("CC 25 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 26 (Undefined) (Fine)"), _("CC 26 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 27 (Undefined) (Fine)"), _("CC 27 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 28 (Undefined) (Fine)"), _("CC 28 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 29 (Undefined) (Fine)"), _("CC 29 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 30 (Undefined) (Fine)"), _(_("CC 30 LSB"))));
	controller_name_map.insert (make_pair<string,string> (X_("LSB for Control 31 (Undefined) (Fine)"), _("CC 31 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Damper Pedal on/off (Sustain) ≤63 off, ≥64 on"), _("Sustain on/off")));
	controller_name_map.insert (make_pair<string,string> (X_("Portamento On/Off ≤63 off, ≥64 on"), _("Portamento on/off")));
	controller_name_map.insert (make_pair<string,string> (X_("Sostenuto On/Off ≤63 off, ≥64 on"), _("Sostenuto on/off")));
	controller_name_map.insert (make_pair<string,string> (X_("Soft Pedal On/Off ≤63 off, ≥64 on"), _("Soft Pedal on/off")));
	controller_name_map.insert (make_pair<string,string> (X_("Legato Footswitch ≤63 Normal, ≥64 Legato"), _("Legato Footswitch")));
	controller_name_map.insert (make_pair<string,string> (X_("Hold 2 ≤63 off, ≥64 on"), _("Hold 2 ≤63 off, ≥64 on")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 1 (default: Sound Variation) (Fine)"), _("Sound Ctrlr 1")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 2 (default: Timbre/Harmonic Intens.) (Fine)"), _("Sound Ctrlr 2")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 3 (default: Release Time) (Fine)"), _("Sound Ctrlr 3")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 4 (default: Attack Time) (Fine)"), _("Sound Ctrlr 4")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 5 (default: Brightness) (Fine)"), _("Sound Ctrlr 5")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 6 (default: Decay Time) (Fine)"), _("Sound Ctrlr 6")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 7 (default: Vibrato Rate) (Fine)"), _("Sound Ctrlr 7")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 8 (default: Vibrato Depth) (Fine)"), _("Sound Ctrlr 8")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 9 (default: Vibrato Delay) (Fine)"), _("Sound Ctrlr 9")));
	controller_name_map.insert (make_pair<string,string> (X_("Sound Controller 10 (default undefined) (Fine)"), _("Sound Ctrlr 10")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 5 (Fine)"), _("Gen. Ctrlr 5 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 6 (Fine)"), _("Gen. Ctrlr 6 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 7 (Fine)"), _("Gen. Ctrlr 7 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("General Purpose Controller 8 (Fine)"), _("Gen. Ctrlr 8 LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Portamento Control (Fine)"), _("Portamento (Fine)")));
	controller_name_map.insert (make_pair<string,string> (X_("High Resolution Velocity Prefix (Velocity LSB)"), _("Hi-Res Velo. Prefix")));
	controller_name_map.insert (make_pair<string,string> (X_("Effects 1 Depth (default: Reverb Send Level)"), _("Effects 1 Depth")));
	controller_name_map.insert (make_pair<string,string> (X_("Data Increment (Data Entry +1)"), _("Data Increment")));
	controller_name_map.insert (make_pair<string,string> (X_("Data Decrement (Data Entry -1)"), _("Data Decrement")));
	controller_name_map.insert (make_pair<string,string> (X_("Non-Registered Parameter Number LSB"), _("NRPN LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Non-Registered Parameter Number MSB"), _("NPRN MSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Registered Parameter Number LSB"), _("RPN LSB")));
	controller_name_map.insert (make_pair<string,string> (X_("Registered Parameter Number MSB"), _("RPN MSB")));
}
