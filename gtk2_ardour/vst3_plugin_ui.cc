/*
 * Copyright (C) 2020 Robin Gareus <robin@gareus.org>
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

#include <glibmm/main.h>

#include "ardour/plug_insert_base.h"
#include "ardour/session.h"
#include "ardour/vst3_plugin.h"

#include <ydk/gdkkeysyms.h>

#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"

#include "gtkmm2ext/gui_thread.h"

#include "timers.h"
#include "ui_config.h"
#include "vst3_plugin_ui.h"

using namespace ARDOUR;
using namespace Steinberg;

#ifdef PLATFORM_WINDOWS
DEF_CLASS_IID (Presonus::IPlugInViewScaling)
#endif
DEF_CLASS_IID (IPlugViewContentScaleSupport)

VST3PluginUI::VST3PluginUI (std::shared_ptr<PlugInsertBase> pib, std::shared_ptr<VST3Plugin> vst3)
	: PlugUIBase (pib)
	, _vst3 (vst3)
	, _req_width (0)
	, _req_height (0)
	, _resize_in_progress (false)
	, _view_realized (false)
{
	_ardour_buttons_box.set_spacing (6);
	_ardour_buttons_box.set_border_width (6);

	add_common_widgets (&_ardour_buttons_box);

	_vst3->OnResizeView.connect (_resize_connection, invalidator (*this), std::bind (&VST3PluginUI::resize_callback, this, _1, _2), gui_context());
	//pib->plugin()->PresetLoaded.connect (*this, invalidator (*this), std::bind (&VST3PluginUI::queue_port_update, this), gui_context ());

	UIConfiguration::instance ().DPIReset.connect (sigc::mem_fun (*this, &VST3PluginUI::set_content_scale));

	pack_start (_ardour_buttons_box, false, false);
	_ardour_buttons_box.show_all ();
}

VST3PluginUI::~VST3PluginUI ()
{
}

gint
VST3PluginUI::get_preferred_height ()
{
	IPlugView* view = _vst3->view ();
	ViewRect rect;
	if (view && view->getSize (&rect) == kResultOk){
		return rect.bottom - rect.top;
	}
	return 0;
}

gint
VST3PluginUI::get_preferred_width ()
{
	IPlugView* view = _vst3->view ();
	ViewRect rect;
	if (view && view->getSize (&rect) == kResultOk){
		return rect.right - rect.left;
	}
	return 0;
}

bool
VST3PluginUI::resizable ()
{
	IPlugView* view = _vst3->view ();
	return view && view->canResize () == kResultTrue;
}

bool
VST3PluginUI::non_gtk_gui() const
{
	return true;
}

int
VST3PluginUI::package (Gtk::Window& win)
{
	win.signal_map_event().connect (sigc::mem_fun(*this, &VST3PluginUI::start_updating));
	win.signal_unmap_event().connect (sigc::mem_fun(*this, &VST3PluginUI::stop_updating));

	set_content_scale ();

	return 0;
}

void
VST3PluginUI::set_content_scale ()
{
	IPlugView* view = _vst3->view ();
	if (!view) {
		return;
	}

	const float scale = UIConfiguration::instance().get_ui_scale ();

	/* the interface of the VST3 SDK, most plugins have this one */
	FUnknownPtr<IPlugViewContentScaleSupport> cs (view);
	if (cs) {
		cs->setContentScaleFactor (scale);
		return;
	}

	FUnknownPtr<Presonus::IPlugInViewScaling> vs (view);
	if (vs) {
		vs->setContentScaleFactor (scale);
	}
}

bool
VST3PluginUI::start_updating (GdkEventAny*)
{
	_update_connection.disconnect();
	_update_connection = Timers::super_rapid_connect (sigc::mem_fun(*this, &VST3PluginUI::parameter_update));
	return false;
}

bool
VST3PluginUI::stop_updating (GdkEventAny*)
{
	_update_connection.disconnect();
	return false;
}

void
VST3PluginUI::parameter_update ()
{
	// XXX replicated plugins, too ?!
	_vst3->update_contoller_param ();
}

/* VirtualKeyCodes of the VST3 SDK (pluginterfaces/base/keycodes.h, not in our copy) */
static int16
vst3_virtual_key (guint keyval)
{
	switch (keyval) {
		case GDK_BackSpace: return 1;
		case GDK_Tab:       return 2;
		case GDK_Return:    return 4;
		case GDK_Escape:    return 6;
		case GDK_space:     return 7;
		case GDK_End:       return 9;
		case GDK_Home:      return 10;
		case GDK_Left:      return 11;
		case GDK_Up:        return 12;
		case GDK_Right:     return 13;
		case GDK_Down:      return 14;
		case GDK_Page_Up:   return 15;
		case GDK_Page_Down: return 16;
		case GDK_KP_Enter:  return 19;
		case GDK_Insert:    return 21;
		case GDK_Delete:    return 22;
		default:            return 0;
	}
}

void
VST3PluginUI::forward_key_event (GdkEventKey* ev)
{
	/* NB VST3NSViewPluginUI overrides this */
	IPlugView* view = _vst3->view ();
	if (!view) {
		return;
	}

	const int16  code = vst3_virtual_key (ev->keyval);
	const char16 key  = gdk_keyval_to_unicode (ev->keyval);
	if (!code && !key) {
		return;
	}

	/* KeyModifier: shift, alt, command (Ctrl on Windows and Linux) */
	int16 mods = 0;
	if (ev->state & GDK_SHIFT_MASK) {
		mods |= 1 << 0;
	}
	if (ev->state & GDK_MOD1_MASK) {
		mods |= 1 << 1;
	}
	if (ev->state & GDK_CONTROL_MASK) {
		mods |= 1 << 2;
	}

	if (ev->type == GDK_KEY_PRESS) {
		view->onKeyDown (key, code, mods);
	} else {
		view->onKeyUp (key, code, mods);
	}
}

bool
VST3PluginUI::forward_scroll_event (GdkEventScroll* ev)
{
	IPlugView* view = _vst3->view ();
	switch (ev->direction) {
		case GDK_SCROLL_UP:
		case GDK_SCROLL_LEFT:
			return view->onWheel (-1) == kResultTrue;
			break;
		case GDK_SCROLL_DOWN:
		case GDK_SCROLL_RIGHT:
			return view->onWheel (-1) == kResultTrue;
			break;
	}
	return false;
}
