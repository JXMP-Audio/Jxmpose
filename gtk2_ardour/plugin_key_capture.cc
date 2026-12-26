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

#ifdef WAF_BUILD
#include "gtk2ardour-config.h"
#endif

#include <set>

#include <ytkmm/window.h>

#include "plugin_key_capture.h"

#if defined PLATFORM_WINDOWS
#include <ydk/gdkwin32.h>
#elif !defined __APPLE__
#include <ydk/gdkx.h> /* must come later than glibmm/object.h */
#endif

#ifdef PLATFORM_WINDOWS

static std::set<HWND> capturing_windows;
static HHOOK          message_hook = 0;

/* Runs for every message that the GUI thread takes from its queue, before it is
 * translated and dispatched. A key for a plugin's window is readdressed to the
 * window of ours that the plugin is in; GDK then handles it like any other key.
 */
static LRESULT CALLBACK
plugin_key_hook (int code, WPARAM wparam, LPARAM lparam)
{
	if (code == HC_ACTION) {
		MSG* msg = reinterpret_cast<MSG*> (lparam);
		switch (msg->message) {
			case WM_KEYDOWN:
			case WM_KEYUP:
			case WM_SYSKEYDOWN:
			case WM_SYSKEYUP:
				if (!gdk_win32_handle_table_lookup ((GdkNativeWindow) msg->hwnd)) {
					HWND root = GetAncestor (msg->hwnd, GA_ROOT);
					if (capturing_windows.find (root) != capturing_windows.end ()) {
						msg->hwnd = root;
					}
				}
				break;
			default:
				break;
		}
	}
	return CallNextHookEx (message_hook, code, wparam, lparam);
}

#endif

PluginKeyCapture::PluginKeyCapture (Gtk::Window& w)
	: _window (w)
	, _enabled (true)
	, _native (0)
{
	_window.signal_realize ().connect (sigc::mem_fun (*this, &PluginKeyCapture::window_realized));
	_window.signal_unrealize ().connect (sigc::mem_fun (*this, &PluginKeyCapture::window_unrealized), false);
}

PluginKeyCapture::~PluginKeyCapture ()
{
	/* X11 forgets the grab together with the window */
#ifdef PLATFORM_WINDOWS
	apply (false);
#endif
}

void
PluginKeyCapture::set_enabled (bool yn)
{
	_enabled = yn;
	apply (yn);
}

void
PluginKeyCapture::window_realized ()
{
	GdkWindow* win = GTK_WIDGET (_window.gobj ())->window;
#if defined PLATFORM_WINDOWS
	_native = (uintptr_t) gdk_win32_drawable_get_handle (win);
#elif !defined __APPLE__
	_native = (uintptr_t) GDK_WINDOW_XID (win);
#else
	(void) win;
#endif
	apply (_enabled);
}

void
PluginKeyCapture::window_unrealized ()
{
	apply (false);
	_native = 0;
}

void
PluginKeyCapture::apply (bool yn)
{
	if (!_native) {
		return;
	}

#if defined PLATFORM_WINDOWS

	if (yn) {
		capturing_windows.insert ((HWND) _native);
		if (!message_hook) {
			message_hook = SetWindowsHookEx (WH_GETMESSAGE, plugin_key_hook, 0, GetCurrentThreadId ());
		}
	} else {
		capturing_windows.erase ((HWND) _native);
		if (capturing_windows.empty () && message_hook) {
			UnhookWindowsHookEx (message_hook);
			message_hook = 0;
		}
	}

#elif !defined __APPLE__

	/* A passive grab: while a key is down and this window (or one inside it) has
	 * the focus, the key is reported to this window. Windows elsewhere, also the
	 * plugin's own menus and dialogs, keep their keys.
	 */
	Display* dpy = GDK_DISPLAY_XDISPLAY (gdk_display_get_default ());

	gdk_error_trap_push ();
	if (yn) {
		XGrabKey (dpy, AnyKey, AnyModifier, (Window) _native, False, GrabModeAsync, GrabModeAsync);
	} else {
		XUngrabKey (dpy, AnyKey, AnyModifier, (Window) _native);
	}
	gdk_flush ();
	gdk_error_trap_pop ();

#else
	(void) yn;
#endif
}
