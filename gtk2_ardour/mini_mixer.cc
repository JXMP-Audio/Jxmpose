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

#include <algorithm>
#include <cmath>

#include <ytkmm/eventbox.h>
#include <ytkmm/frame.h>
#include <ytkmm/viewport.h>

#include "ardour/amp.h"
#include "ardour/audio_track.h"
#include "ardour/meter.h"
#include "ardour/midi_track.h"
#include "ardour/mute_control.h"
#include "ardour/rc_configuration.h"
#include "ardour/route.h"
#include "ardour/route_group.h"
#include "ardour/selection.h"
#include "ardour/session.h"
#include "ardour/solo_control.h"
#include "ardour/utils.h"
#include "ardour/vca.h"
#include "ardour/vca_manager.h"

#include "gtkmm2ext/utils.h"

#include "widgets/ardour_button.h"
#include "widgets/binding_proxy.h"
#include "widgets/tooltips.h"

#include "gain_meter.h"
#include "gui_thread.h"
#include "keyboard.h"
#include "mini_mixer.h"
#include "route_ui.h"
#include "timers.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace ArdourWidgets;
using Gtkmm2ext::Keyboard;
using namespace PBD;

static int
px (float v)
{
	return (int) rintf (v * std::max (1.f, UIConfiguration::instance ().get_ui_scale ()));
}

/** Fader, meter and dB scale, with the values of the fader and of the highest peak below */
class MiniGainMeter : public GainMeter
{
public:
	MiniGainMeter (Session* s)
		: GainMeter (s, 40) /* the shortest fader, it grows with the panel */
	{
		set_width (Wide);
	}

	void set_stripable (std::shared_ptr<Stripable> s)
	{
		std::shared_ptr<Route> r = std::dynamic_pointer_cast<Route> (s);

		if (s) {
			set_controls (s, s->peak_meter (), r ? r->amp () : std::shared_ptr<Amp> (), s->gain_control ());
			show_all ();
			peak_display.set_visible (0 != _meter);
			meter_ticks1_area.hide ();
			meter_ticks2_area.hide ();
			reorder_child (*gain_display.get_parent (), -1);
		} else {
			set_controls (std::shared_ptr<Stripable> (), std::shared_ptr<PeakMeter> (), std::shared_ptr<Amp> (), std::shared_ptr<GainControl> ());
		}
	}
};

/* ****************************************************************************/

class MiniMixerStrip : public Gtk::EventBox
{
public:
	MiniMixerStrip (Session&, std::shared_ptr<Stripable>);
	~MiniMixerStrip ();

	std::shared_ptr<Stripable> stripable () const { return _stripable; }

	void update_meter () { _gain_meter.update_meters (); }
	void update_selected ();

	sigc::signal<void, MiniMixerStrip*> GoingAway;

protected:
	bool on_button_press_event (GdkEventButton*);

private:
	bool mute_press (GdkEventButton*);
	bool solo_press (GdkEventButton*);
	void update_mute_solo ();
	void update_solo_text ();
	void update_active ();
	void property_changed (PropertyChange const&);
	void parameter_changed (std::string const&);

	Session&                   _session;
	std::shared_ptr<Stripable> _stripable;

	Gtk::Frame    _frame;
	Gtk::VBox     _vbox;
	Gtk::HBox     _button_box;
	ArdourButton  _name;
	ArdourButton  _mute;
	ArdourButton  _solo;
	MiniGainMeter _gain_meter;

	PBD::ScopedConnectionList _connections;
};

MiniMixerStrip::MiniMixerStrip (Session& s, std::shared_ptr<Stripable> st)
	: _session (s)
	, _stripable (st)
	, _button_box (true, 2)
	, _gain_meter (&s)
{
	_name.set_name ("mixer strip button");
	_name.set_text_ellipsize (Pango::ELLIPSIZE_END);
	_name.set_fallthrough_to_parent (true);
	_name.signal_size_allocate ().connect ([this] (Gtk::Allocation& a) { _name.set_layout_ellipsize_width (a.get_width () * PANGO_SCALE); });

	_mute.set_name ("mute button");
	_mute.set_text (S_("Mute|M"));
	_mute.set_controllable (st->mute_control ());
	_mute.signal_button_press_event ().connect (sigc::mem_fun (*this, &MiniMixerStrip::mute_press), false);
	set_tooltip (_mute, _("Mute"));
	_button_box.pack_start (_mute, true, true);

	if (!st->is_master ()) {
		_solo.set_name ("solo button");
		_solo.set_controllable (st->solo_control ());
		_solo.signal_button_press_event ().connect (sigc::mem_fun (*this, &MiniMixerStrip::solo_press), false);
		_button_box.pack_start (_solo, true, true);
		update_solo_text ();
	}

	if (std::dynamic_pointer_cast<MidiTrack> (st)) {
		_gain_meter.set_fader_name ("MidiTrackFader");
	} else if (std::dynamic_pointer_cast<AudioTrack> (st)) {
		_gain_meter.set_fader_name ("AudioTrackFader");
	} else {
		_gain_meter.set_fader_name ("AudioBusFader");
	}
	_gain_meter.set_stripable (st);
	_gain_meter.show ();

	_vbox.set_spacing (px (3));
	_vbox.set_border_width (px (2));
	_vbox.pack_start (_name, false, false);
	_vbox.pack_start (_button_box, false, false);
	_vbox.pack_start (_gain_meter, true, true);

	_frame.add (_vbox);
	add (_frame);
	set_size_request (px (90), -1);

	_name.show ();
	_button_box.show_all ();
	_vbox.show ();
	_frame.show ();

	st->DropReferences.connect (_connections, invalidator (*this), [this] () { GoingAway (this); }, gui_context ());
	st->PropertyChanged.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::property_changed, this, _1), gui_context ());
	st->presentation_info ().PropertyChanged.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::property_changed, this, _1), gui_context ());
	st->mute_control ()->Changed.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::update_mute_solo, this), gui_context ());
	if (st->solo_control ()) {
		st->solo_control ()->Changed.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::update_mute_solo, this), gui_context ());
	}
	/* soloing another track mutes this one */
	_session.SoloChanged.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::update_mute_solo, this), gui_context ());
	Config->ParameterChanged.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::parameter_changed, this, _1), gui_context ());

	std::shared_ptr<Route> r = std::dynamic_pointer_cast<Route> (st);
	if (r) {
		r->active_changed.connect (_connections, invalidator (*this), std::bind (&MiniMixerStrip::update_active, this), gui_context ());
	}

	PropertyChange all;
	all.add (Properties::name);
	all.add (Properties::color);
	property_changed (all);
	update_mute_solo ();
	update_active ();
	update_selected ();
}

MiniMixerStrip::~MiniMixerStrip ()
{
	_connections.drop_connections ();
	_gain_meter.set_stripable (std::shared_ptr<Stripable> ());
}

void
MiniMixerStrip::property_changed (PropertyChange const& what)
{
	if (what.contains (Properties::name)) {
		_name.set_text (_stripable->name ());
		set_tooltip (_name, Gtkmm2ext::markup_escape_text (_stripable->name ()));
	}
	if (what.contains (Properties::color)) {
		uint32_t const c = _stripable->presentation_info ().color ();
		_name.set_fixed_colors (c, c);
	}
}

void
MiniMixerStrip::parameter_changed (std::string const& p)
{
	if (p == "solo-control-is-listen-control" || p == "listen-position") {
		update_solo_text ();
		update_mute_solo ();
	} else if (p == "show-solo-mutes") {
		update_mute_solo ();
	}
}

void
MiniMixerStrip::update_solo_text ()
{
	if (!Config->get_solo_control_is_listen_control ()) {
		_solo.set_text (S_("Solo|S"));
		set_tooltip (_solo, _("Solo"));
	} else if (Config->get_listen_position () == AfterFaderListen) {
		_solo.set_text (S_("AfterFader|A"));
		set_tooltip (_solo, _("After-fade listen (AFL)"));
	} else {
		_solo.set_text (S_("PreFader|P"));
		set_tooltip (_solo, _("Pre-fade listen (PFL)"));
	}
}

void
MiniMixerStrip::update_mute_solo ()
{
	_mute.set_active_state (RouteUI::mute_active_state (&_session, _stripable));
	_solo.set_active_state (RouteUI::solo_active_state (_stripable));
}

void
MiniMixerStrip::update_active ()
{
	std::shared_ptr<Route> r = std::dynamic_pointer_cast<Route> (_stripable);
	_vbox.set_sensitive (!r || r->active ());
}

void
MiniMixerStrip::update_selected ()
{
	bool const yn = _stripable->is_selected ();
	_frame.set_shadow_type (yn ? Gtk::SHADOW_ETCHED_OUT : Gtk::SHADOW_IN);
	_frame.set_name (yn ? "MixerStripSelectedFrame" : "MixerStripFrame");
	_frame.queue_draw ();
}

bool
MiniMixerStrip::on_button_press_event (GdkEventButton* ev)
{
	if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS) {
		return false;
	}
	bool const toggle = Keyboard::modifier_state_equals (ev->state, Keyboard::PrimaryModifier);
	_session.selection ().select_stripable_and_maybe_group (_stripable, toggle ? SelectionToggle : SelectionSet, true, false);
	return true;
}

/* A click on M or S does the same as in the mixer: it also applies to the
 * track's group, or to all selected tracks if this is one of them.
 */

bool
MiniMixerStrip::mute_press (GdkEventButton* ev)
{
	if (ev->type != GDK_BUTTON_PRESS) {
		return true;
	}
	if (BindingProxy::is_bind_action (ev) || ev->button != 1) {
		return false;
	}

	StripableList sl;
	_session.selection ().get_stripables_for_op (sl, _stripable, &RouteGroup::is_mute);
	_session.set_controls (stripable_list_to_control_list (sl, &Stripable::mute_control), _stripable->mute_control ()->muted_by_self () ? 0.0 : 1.0, Controllable::NoGroup);
	return false;
}

bool
MiniMixerStrip::solo_press (GdkEventButton* ev)
{
	if (ev->type != GDK_BUTTON_PRESS) {
		return true;
	}
	if (BindingProxy::is_bind_action (ev) || ev->button != 1) {
		return false;
	}

	bool const             soloed = _stripable->solo_control ()->self_soloed ();
	std::shared_ptr<Route> r      = std::dynamic_pointer_cast<Route> (_stripable);

	if (r && !soloed && Config->get_exclusive_solo ()) {
		_session.prepare_momentary_solo (0, true, r);
		_session.set_control (r->solo_control (), 1.0, Controllable::NoGroup);
		return false;
	}

	StripableList sl;
	_session.selection ().get_stripables_for_op (sl, _stripable, &RouteGroup::is_solo);
	_session.set_controls (stripable_list_to_control_list (sl, &Stripable::solo_control), soloed ? 0.0 : 1.0, Controllable::NoGroup);
	return false;
}

/* ****************************************************************************/

MiniMixer::MiniMixer ()
	: _dirty (true)
{
	_strip_box.set_spacing (px (2));
	_scroller.set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_NEVER);
	_scroller.add (_strip_box);

	Gtk::Viewport* viewport = (Gtk::Viewport*) _scroller.get_child ();
	viewport->set_shadow_type (Gtk::SHADOW_NONE);
	viewport->set_border_width (0);

	set_spacing (px (6));
	pack_start (_scroller, true, true);
	pack_start (_master_box, false, false);

	_strip_box.show ();
	_scroller.show ();
	_master_box.show ();

	PresentationInfo::Change.connect (_presentation_connection, invalidator (*this), std::bind (&MiniMixer::presentation_info_changed, this, _1), gui_context ());
}

MiniMixer::~MiniMixer ()
{
	_meter_connection.disconnect ();
	clear ();
}

void
MiniMixer::set_session (Session* s)
{
	clear ();
	SessionHandlePtr::set_session (s);

	if (!_session) {
		return;
	}

	_session->RouteAdded.connect (_session_connections, invalidator (*this), std::bind (&MiniMixer::queue_refill, this), gui_context ());
	_session->vca_manager ().VCAAdded.connect (_session_connections, invalidator (*this), std::bind (&MiniMixer::queue_refill, this), gui_context ());
	queue_refill ();
}

void
MiniMixer::session_going_away ()
{
	ENSURE_GUI_THREAD (*this, &MiniMixer::session_going_away);
	clear ();
	SessionHandlePtr::session_going_away ();
}

void
MiniMixer::clear ()
{
	_refill_connection.disconnect ();
	for (auto const& s : _strips) {
		delete s;
	}
	_strips.clear ();
	_dirty = true;
}

void
MiniMixer::on_map ()
{
	if (_dirty) {
		refill ();
	}
	Gtk::HBox::on_map ();
	_meter_connection.disconnect ();
	_meter_connection = Timers::super_rapid_connect (sigc::mem_fun (*this, &MiniMixer::update_meters));
}

void
MiniMixer::on_unmap ()
{
	_meter_connection.disconnect ();
	Gtk::HBox::on_unmap ();
}

void
MiniMixer::update_meters ()
{
	if (!_session || UIConfiguration::instance ().get_no_strobe ()) {
		return;
	}
	for (auto const& s : _strips) {
		s->update_meter ();
	}
}

void
MiniMixer::presentation_info_changed (PropertyChange const& what)
{
	if (what.contains (Properties::order) || what.contains (Properties::hidden)) {
		queue_refill ();
	}
	if (what.contains (Properties::selected)) {
		for (auto const& s : _strips) {
			s->update_selected ();
		}
	}
}

/** Many tracks can be added or moved at once: do the work once, and only if it is seen */
void
MiniMixer::queue_refill ()
{
	_dirty = true;
	if (get_mapped () && !_refill_connection.connected ()) {
		_refill_connection = Glib::signal_idle ().connect (sigc::mem_fun (*this, &MiniMixer::idle_refill));
	}
}

bool
MiniMixer::idle_refill ()
{
	if (get_mapped ()) {
		refill ();
	}
	return false;
}

void
MiniMixer::refill ()
{
	if (!_session || _session->deletion_in_progress ()) {
		return;
	}

	_dirty = false;

	StripableList all;
	_session->get_stripables (all);
	all.sort (Stripable::Sorter ());

	StripableList wanted;
	StripableList vcas;

	for (auto const& s : all) {
		if (s->is_auditioner () || s->is_monitor () || s->is_foldbackbus () || s->is_surround_master ()) {
			continue;
		}
		if (s->presentation_info ().hidden () && !s->is_master ()) {
			continue;
		}
		if (std::dynamic_pointer_cast<VCA> (s)) {
			vcas.push_back (s);
		} else {
			wanted.push_back (s);
		}
	}
	wanted.splice (wanted.end (), vcas);

	/* keep the strips that stay, a fader may be held right now */
	Strips old;
	old.swap (_strips);

	for (auto const& s : wanted) {
		Strips::iterator i = std::find_if (old.begin (), old.end (), [&s] (MiniMixerStrip* m) { return m->stripable () == s; });
		MiniMixerStrip*  strip;

		if (i != old.end ()) {
			strip = *i;
			old.erase (i);
		} else {
			strip = new MiniMixerStrip (*_session, s);
			strip->GoingAway.connect (sigc::mem_fun (*this, &MiniMixer::strip_going_away));
			(s->is_master () ? _master_box : _strip_box).pack_start (*strip, false, false);
			strip->show ();
		}
		if (!s->is_master ()) {
			_strip_box.reorder_child (*strip, -1);
		}
		_strips.push_back (strip);
	}

	for (auto const& s : old) {
		delete s;
	}
}

void
MiniMixer::strip_going_away (MiniMixerStrip* s)
{
	_strips.remove (s);
	delete s;
}
