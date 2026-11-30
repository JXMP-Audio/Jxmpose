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
#include <functional>
#include <set>

#include <glibmm/main.h>
#include <pango/pangocairo.h>
#include <ytkmm/drawingarea.h>
#include <ytkmm/table.h>

#include "pbd/compose.h"

#include "ardour/midi_track.h"

#include "widgets/tooltips.h"

#include "ardour_window.h"
#include "chord_pads.h"
#include "ui_config.h"
#include "ardour/chord_theory.h"

#include "pbd/i18n.h"

using namespace ArdourWidgets;
using namespace ChordTheory;

namespace {

const char* const note_names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* const flat_names[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
const char* const key_menu_names[12] = { "C", "C# / Db", "D", "D# / Eb", "E", "F", "F# / Gb", "G", "G# / Ab", "A", "A# / Bb", "B" };

const struct { const char* label; int64_t ticks; } lengths[] = {
	{ "1/1", 7680 }, { "1/2", 3840 }, { "1/4", 1920 }, { "1/8", 960 },
};
const int n_lengths = sizeof (lengths) / sizeof (lengths[0]);

/* a size in pixels times the UI scale of the preferences */
int
sc (double px)
{
	return (int) lrint (px * UIConfiguration::instance ().get_ui_scale ());
}

ArdourButton*
small_button (std::string const& label, int width = 40)
{
	ArdourButton* b = manage (new ArdourButton (label));
	b->set_name ("tab button");
	b->set_corner_radius (2);
	b->set_size_request (sc (width), sc (28));
	return b;
}

Gtk::Label*
header (std::string const& text, float yalign = 1.0)
{
	Gtk::Label* l = manage (new Gtk::Label ());
	l->set_markup ("<span weight='bold' foreground='#9aa3ad'>" + text + "</span>");
	l->set_alignment (0.0, yalign);
	return l;
}

void
set_rgb (cairo_t* cr, uint32_t rgb, double a = 1.0)
{
	cairo_set_source_rgba (cr, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0, a);
}

void
rounded (cairo_t* cr, double x, double y, double w, double h, double r)
{
	cairo_new_sub_path (cr);
	cairo_arc (cr, x + w - r, y + r, r, -M_PI / 2, 0);
	cairo_arc (cr, x + w - r, y + h - r, r, 0, M_PI / 2);
	cairo_arc (cr, x + r, y + h - r, r, M_PI / 2, M_PI);
	cairo_arc (cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
	cairo_close_path (cr);
}

/* centred text with pango */
void
text (cairo_t* cr, Gtk::Widget& w, std::string const& s, char const* font, double cx, double cy, uint32_t rgb, double align = 0.5)
{
	Glib::RefPtr<Pango::Layout> l = w.create_pango_layout ("");
	l->set_text (s);
	Pango::FontDescription fd (font);
	l->set_font_description (fd);
	int tw, th;
	l->get_pixel_size (tw, th);
	set_rgb (cr, rgb);
	cairo_move_to (cr, cx - tw * align, cy - th / 2.0);
	pango_cairo_show_layout (cr, l->gobj ());
}

/* centred pango markup */
void
markup (cairo_t* cr, Gtk::Widget& w, std::string const& m, char const* font, double cx, double cy, uint32_t rgb)
{
	Glib::RefPtr<Pango::Layout> l = w.create_pango_layout ("");
	l->set_markup (m);
	Pango::FontDescription fd (font);
	l->set_font_description (fd);
	int tw, th;
	l->get_pixel_size (tw, th);
	set_rgb (cr, rgb);
	cairo_move_to (cr, cx - tw / 2.0, cy - th / 2.0);
	pango_cairo_show_layout (cr, l->gobj ());
}

/* sharps and flats as the music signs */
std::string
signs (std::string s)
{
	std::string out;
	for (size_t i = 0; i < s.size (); ++i) {
		if (s[i] == '#') {
			out += "\u266f";
		} else if (s[i] == 'b') { /* lower case b is always a flat here (the note is B) */
			out += "\u266d";
		} else {
			out += s[i];
		}
	}
	return out;
}

bool
is_black (int n)
{
	const int pc = n % 12;
	return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

/* a piano keyboard from `lo` (a C) to `hi` (exclusive) in the box; `fill (note)` gives a key colour or 0,
 * `hit` (optional) receives the key under (px, py) */
int
draw_keys (cairo_t* cr, double x, double y, double w, double h, int lo, int hi, std::function<uint32_t (int)> fill,
           double px = -1, double py = -1)
{
	int whites = 0;
	for (int n = lo; n < hi; ++n) {
		whites += is_black (n) ? 0 : 1;
	}
	const double kw = w / std::max (1, whites);
	int          hit = -1;

	/* white keys */
	int wi = 0;
	for (int n = lo; n < hi; ++n) {
		if (is_black (n)) {
			continue;
		}
		const double kx = x + wi * kw;
		if (cr) {
			const uint32_t c = fill (n);
			cairo_rectangle (cr, kx + 0.5, y, kw - 1, h);
			set_rgb (cr, c ? c : 0xdfe2e6);
			cairo_fill (cr);
		}
		if (px >= kx && px < kx + kw && py >= y && py < y + h) {
			hit = n;
		}
		++wi;
	}
	/* black keys on top */
	wi = 0;
	for (int n = lo; n < hi; ++n) {
		if (!is_black (n)) {
			++wi;
			continue;
		}
		const double kx = x + wi * kw - kw * 0.3;
		const double bw = kw * 0.6;
		const double bh = h * 0.6;
		if (cr) {
			const uint32_t c = fill (n);
			cairo_rectangle (cr, kx, y, bw, bh);
			set_rgb (cr, c ? c : 0x24262a);
			cairo_fill (cr);
		}
		if (px >= kx && px < kx + bw && py >= y && py < y + bh) {
			hit = n;
		}
	}
	return hit;
}

const uint32_t blue   = 0x4a90e2;
const uint32_t orange = 0xf0a040;

/* how well a chord follows the last one (ChordPads::fit): best, good, possible */
uint32_t
fit_colour (int level)
{
	switch (level) {
	case 3: return 0x34b360;
	case 2: return 0xd2b33a;
	case 1: return 0xd77a34;
	default: return 0;
	}
}

std::string
chord_data (ChordPads::Chord const& c)
{
	return "c" + std::to_string (c.root) + ":" + std::to_string (c.type) + ":" + std::to_string (c.tension) + ":" + std::to_string (c.octave);
}

bool
parse_chord_data (std::string const& s, ChordPads::Chord& c)
{
	c = ChordPads::Chord { 0, 0, 0, -1, 0, 0 };
	return s.size () > 1 && s[0] == 'c' && sscanf (s.c_str () + 1, "%d:%d:%d:%d", &c.root, &c.type, &c.tension, &c.octave) == 4
	       && c.root >= 0 && c.root < 12;
}

} // namespace

/* ------------------------------------------------------------------------------------------------------ */

/** The pads, laid out like Cubase's: nine in the lower row, seven above them shifted by half a pad (2 + 3 + 2).
 *  Grey tiles with the chord name and its degree; a coloured bar at the bottom shows how well the chord would
 *  follow the one heard last (by the circle of fifths). */
class ChordPads::PadGrid : public Gtk::DrawingArea
{
public:
	PadGrid (ChordPads& o) : _o (o), _hover (-1), _press (-1)
	{
		add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK);
		set_size_request (sc (520), sc (190));
		std::vector<Gtk::TargetEntry> targets;
		targets.push_back (Gtk::TargetEntry (drag_target (), Gtk::TARGET_SAME_APP));
		drag_source_set (targets, Gdk::BUTTON1_MASK, Gdk::ACTION_COPY);
		/* a chord of the circle (or another pad) dropped on a pad goes there */
		drag_dest_set (targets, Gtk::DEST_DEFAULT_ALL, Gdk::ACTION_COPY);
	}

	/* the box of a pad: 0 .. 8 lower row, 9 .. 15 upper row */
	void pad_rect (int i, double& x, double& y, double& w, double& h) const
	{
		static const double upper[7] = { 1, 2, 4, 5, 6, 8, 9 };
		const double gap  = sc (10);
		const double slot = (get_width () + gap) / 9.5;
		w = slot - gap;
		/* not taller than wide (a tall window would stretch them), centred in the height */
		h = std::min ((get_height () - gap) / 2.0, std::max ((double) sc (90), w * 0.8));
		const double top = std::max (0.0, (get_height () - 2 * h - gap) / 2.0);
		if (i < 9) {
			x = i * slot;
			y = top + h + gap;
		} else {
			x = upper[i - 9] * slot - slot / 2;
			y = top;
		}
	}

	int pad_at (double px, double py) const
	{
		for (int i = 0; i < n_pads; ++i) {
			double x, y, w, h;
			pad_rect (i, x, y, w, h);
			if (px >= x && px < x + w && py >= y && py < y + h) {
				return i;
			}
		}
		return -1;
	}

protected:
	bool on_expose_event (GdkEventExpose*)
	{
		cairo_t*     cr = gdk_cairo_create (get_window ()->gobj ());
		const double r  = sc (8);
		for (int i = 0; i < n_pads; ++i) {
			double x, y, w, h;
			pad_rect (i, x, y, w, h);
			const bool   sel = i == _o._sel;
			Chord const& c   = _o._pads[i];
			const int    lvl = _o._has_last && !sel ? fit (_o._last, c) : 0;

			/* the tile: a slight gradient, blue when selected, lighter under the mouse, darker while held */
			if (sel) {
				rounded (cr, x, y, w, h, r);
				set_rgb (cr, i == _press ? 0x285fa4 : 0x2f6fc0);
				cairo_fill_preserve (cr);
				set_rgb (cr, 0xffffff);
				cairo_set_line_width (cr, sc (2));
				cairo_stroke (cr);
			} else {
				const uint32_t top = i == _press ? 0x37393d : (i == _hover ? 0x585b62 : 0x4d5056);
				const uint32_t bot = i == _press ? 0x2f3134 : (i == _hover ? 0x484b51 : 0x3d4045);
				cairo_pattern_t* g = cairo_pattern_create_linear (0, y, 0, y + h);
				cairo_pattern_add_color_stop_rgb (g, 0, ((top >> 16) & 0xff) / 255.0, ((top >> 8) & 0xff) / 255.0, (top & 0xff) / 255.0);
				cairo_pattern_add_color_stop_rgb (g, 1, ((bot >> 16) & 0xff) / 255.0, ((bot >> 8) & 0xff) / 255.0, (bot & 0xff) / 255.0);
				rounded (cr, x, y, w, h, r);
				cairo_set_source (cr, g);
				cairo_fill_preserve (cr);
				cairo_pattern_destroy (g);
				set_rgb (cr, 0x232528);
				cairo_set_line_width (cr, 1);
				cairo_stroke (cr);
			}

			if (fit_colour (lvl)) {
				const double bh = sc (7);
				rounded (cr, x + sc (6), y + h - bh - sc (6), w - sc (12), bh, bh / 2);
				set_rgb (cr, fit_colour (lvl));
				cairo_fill (cr);
			}
			const std::string m = chord_markup (c);
			markup (cr, *this, m, m.size () > 14 ? "Sans Bold 12" : "Sans Bold 15", x + w / 2, y + h / 2 + sc (2), 0xffffff);
			std::string const deg = degree (c);
			if (!deg.empty ()) {
				text (cr, *this, deg, "Sans 10", x + sc (9), y + sc (14), sel ? 0xdce9fa : 0xb4bbc4, 0.0);
			}
		}
		cairo_destroy (cr);
		return true;
	}

	bool on_button_press_event (GdkEventButton* ev)
	{
		if (ev->button != 1) {
			return false;
		}
		if (ev->type == GDK_2BUTTON_PRESS) {
			/* double-click: the chord goes after the last one */
			const int p = pad_at (ev->x, ev->y);
			if (p >= 0) {
				_o.silence ();
				_o.AppendRequested (p);
			}
			return true;
		}
		if (ev->type != GDK_BUTTON_PRESS) {
			return false;
		}
		_press = pad_at (ev->x, ev->y);
		if (_press >= 0) {
			_o.pad_pressed (_press);
		}
		queue_draw ();
		return false; /* the drag source needs it too */
	}

	bool on_button_release_event (GdkEventButton* ev)
	{
		if (ev->button == 1) {
			_press = -1;
			_o.pad_released ();
			queue_draw ();
		}
		return false;
	}

	bool on_motion_notify_event (GdkEventMotion* ev)
	{
		const int h = pad_at (ev->x, ev->y);
		if (h != _hover) {
			_hover = h;
			queue_draw ();
		}
		return false;
	}

	bool on_leave_notify_event (GdkEventCrossing*)
	{
		_hover = -1;
		queue_draw ();
		return false;
	}

	void on_drag_begin (Glib::RefPtr<Gdk::DragContext> const& ctx)
	{
		_o.silence ();
		Gtk::DrawingArea::on_drag_begin (ctx);
	}

	void on_drag_end (Glib::RefPtr<Gdk::DragContext> const&)
	{
		_press = -1;
		queue_draw ();
	}

	void on_drag_data_get (Glib::RefPtr<Gdk::DragContext> const&, Gtk::SelectionData& data, guint, guint)
	{
		std::string const s = std::to_string (std::max (0, _o._sel));
		data.set (drag_target (), 8, (const guint8*) s.c_str (), s.size ());
	}

	void on_drag_data_received (Glib::RefPtr<Gdk::DragContext> const& ctx, int x, int y, Gtk::SelectionData const& data, guint, guint time)
	{
		const int   pad = pad_at (x, y);
		std::string d   = data.get_length () > 0 ? data.get_data_as_string () : std::string ();
		Chord       c;
		bool        ok  = false;
		if (pad >= 0 && parse_chord_data (d, c)) {
			_o._pads[pad] = c;
			ok            = true;
		} else if (pad >= 0 && !d.empty () && isdigit (d[0])) {
			const int src = atoi (d.c_str ());
			if (src >= 0 && src < n_pads && src != pad) {
				_o._pads[pad] = _o._pads[src]; /* a pad dropped on another one: copied there */
				ok            = true;
			}
		}
		if (ok) {
			_o.select_pad (pad);
		}
		ctx->drag_finish (ok, false, time);
	}

private:
	ChordPads& _o;
	int        _hover;
	int        _press;
};

/** The notes of the selected chord on a keyboard (the bass note in its own colour). A click plays the chord,
 *  a double-click writes it after the last chord. */
class ChordPads::ChordKeys : public Gtk::DrawingArea
{
public:
	ChordKeys ()
	{
		add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK);
		set_size_request (-1, sc (88));
	}
	void set (std::vector<int> const& notes, bool with_bass)
	{
		_notes = notes;
		_bass  = with_bass;
		queue_draw ();
	}
	sigc::signal<void> Pressed;
	sigc::signal<void> Released;
	sigc::signal<void> DoubleClicked;

protected:
	bool on_button_press_event (GdkEventButton* ev)
	{
		if (ev->button != 1) {
			return false;
		}
		if (ev->type == GDK_2BUTTON_PRESS) {
			DoubleClicked ();
		} else if (ev->type == GDK_BUTTON_PRESS) {
			Pressed ();
		}
		return true;
	}
	bool on_button_release_event (GdkEventButton* ev)
	{
		if (ev->button == 1) {
			Released ();
		}
		return true;
	}

	bool on_expose_event (GdkEventExpose*)
	{
		cairo_t*     cr    = gdk_cairo_create (get_window ()->gobj ());
		const double names = sc (18); /* the row of note names under the keys */
		const double kh    = get_height () - names;
		int          lo = 36, hi = 72; /* C2 .. B4 */
		if (!_notes.empty ()) {
			lo = std::min (lo, _notes.front () / 12 * 12);
			hi = std::max (hi, (_notes.back () / 12 + 1) * 12);
		}
		rounded (cr, 0, 0, get_width (), kh, sc (6));
		cairo_save (cr);
		cairo_clip (cr);
		draw_keys (cr, 0, 0, get_width (), kh, lo, hi, [this] (int n) -> uint32_t {
			for (size_t i = 0; i < _notes.size (); ++i) {
				if (_notes[i] == n) {
					return (i == 0 && _bass) ? orange : blue;
				}
			}
			return 0;
		});
		cairo_restore (cr);
		int all = 0;
		for (int n = lo; n < hi; ++n) {
			all += is_black (n) ? 0 : 1;
		}
		const double kw = get_width () / (double) std::max (1, all);
		/* the centre of a key */
		auto key_x = [&] (int note) {
			int wi = 0;
			for (int n = lo; n < note; ++n) {
				wi += is_black (n) ? 0 : 1;
			}
			return is_black (note) ? wi * kw : wi * kw + kw / 2;
		};
		/* the octaves, on their C keys */
		for (int n = lo; n < hi; n += 12) {
			if (n % 12 == 0) {
				text (cr, *this, "C" + std::to_string (n / 12 - 1), "Sans 8", key_x (n), kh - sc (8), n == 60 ? 0x30343a : 0x7c838c);
			}
		}
		/* the notes of the chord, named under the keys */
		for (size_t i = 0; i < _notes.size (); ++i) {
			const int    n  = _notes[i];
			std::string  nm = signs (pc_name (n % 12)) + std::to_string (n / 12 - 1);
			const double x  = key_x (n);
			text (cr, *this, nm, "Sans Bold 9", x, kh + names / 2 + 1, (i == 0 && _bass) ? orange : 0xe6eaef);
		}
		cairo_destroy (cr);
		return true;
	}

private:
	std::vector<int> _notes;
	bool             _bass = false;
};

/* ------------------------------------------------------------------------------------------------------ */

/** The circle of fifths: majors on the outer ring (C at the top, G to the right), their relative minors on the
 *  middle ring, the leading-tone (diminished) chords on the inner one, rings and spokes drawn between them.
 *  The colour of a chord shows how well it follows the one heard last; that one is blue with a white edge.
 *  A click puts the chord on the selected pad and plays it, a drag takes it onto a pad or the chord row. */
class ChordPads::Circle : public Gtk::DrawingArea
{
public:
	Circle (ChordPads& o) : _o (o), _hover (-1), _press (-1)
	{
		add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK);
		set_size_request (sc (360), sc (360));
		std::vector<Gtk::TargetEntry> targets;
		targets.push_back (Gtk::TargetEntry (drag_target (), Gtk::TARGET_SAME_APP));
		drag_source_set (targets, Gdk::BUTTON1_MASK, Gdk::ACTION_COPY);
	}

protected:
	struct Dot {
		double      x, y, r;
		Chord       c;
		std::string label;
		int         font; ///< 0 outer, 1 middle, 2 inner
	};
	std::vector<Dot> _dots;

	/* centre and the unit (the radius of the whole circle is 168 units, as in the mockup) */
	void geometry (double& cx, double& cy, double& u) const
	{
		cx = get_width () / 2.0;
		cy = get_height () / 2.0;
		u  = (std::min (get_width (), get_height ()) / 2.0 - 1) / 168.0;
	}

	Chord ref_chord () const
	{
		if (_o._has_last) {
			return _o._last;
		}
		int const* st = scales[_scale].st;
		return Chord { _key_root, st[2] == 3 ? 1 : 0, 0, -1, 0, 0 };
	}

	void layout ()
	{
		_dots.clear ();
		double cx, cy, u;
		geometry (cx, cy, u);
		static const double R[3] = { 142, 98, 58 }, D[3] = { 38, 32, 26 };
		for (int ring = 0; ring < 3; ++ring) {
			for (int i = 0; i < 12; ++i) {
				const int    maj = (i * 7) % 12;
				const double a   = -M_PI / 2 + i * M_PI / 6;
				Dot          d;
				d.font = ring;
				d.r    = D[ring] * u / 2;
				d.x    = cx + R[ring] * u * std::cos (a);
				d.y    = cy + R[ring] * u * std::sin (a);
				/* the conventional spelling: the flat side of the circle (F Bb Eb Ab Db Gb, Dm .. Ebm) with flats */
				if (ring == 0) {
					d.c     = Chord { maj, 0, 0, -1, 0, 0 };
					d.label = signs (i >= 6 ? flat_names[maj] : note_names[maj]);
				} else if (ring == 1) {
					d.c     = Chord { (maj + 9) % 12, 1, 0, -1, 0, 0 };
					d.label = signs (i >= 7 ? flat_names[d.c.root] : note_names[d.c.root]) + "m";
				} else {
					d.c     = Chord { (maj + 11) % 12, 2, 0, -1, 0, 0 };
					d.label = signs (note_names[d.c.root]) + "°";
				}
				d.c.octave = d.c.root >= 7 ? -1 : 0;
				_dots.push_back (d);
			}
		}
	}

	int dot_at (double x, double y) const
	{
		for (size_t i = 0; i < _dots.size (); ++i) {
			Dot const& d = _dots[i];
			if ((x - d.x) * (x - d.x) + (y - d.y) * (y - d.y) <= d.r * d.r) {
				return (int) i;
			}
		}
		return -1;
	}

	/* a chord name in its dot: the size follows the circle, a long name shrinks to fit */
	void label (cairo_t* cr, std::string const& m, double px, double max_w, double cx, double cy, uint32_t rgb)
	{
		Glib::RefPtr<Pango::Layout> l = create_pango_layout ("");
		l->set_markup (m);
		Pango::FontDescription fd ("Sans Bold");
		fd.set_absolute_size (std::max (6.0, px) * PANGO_SCALE);
		l->set_font_description (fd);
		int tw, th;
		l->get_pixel_size (tw, th);
		if (tw > max_w && tw > 0) {
			fd.set_absolute_size (std::max (6.0, px * max_w / tw) * PANGO_SCALE);
			l->set_font_description (fd);
			l->get_pixel_size (tw, th);
		}
		cairo_new_path (cr);
		set_rgb (cr, rgb);
		cairo_move_to (cr, cx - tw / 2.0, cy - th / 2.0);
		pango_cairo_show_layout (cr, l->gobj ());
		cairo_new_path (cr);
	}

	bool on_expose_event (GdkEventExpose*)
	{
		layout ();
		cairo_t* cr = gdk_cairo_create (get_window ()->gobj ());
		double   cx, cy, u;
		geometry (cx, cy, u);

		/* the rings (darker outside) and the spokes between the twelve keys */
		static const double   rr[4] = { 168, 119, 76, 42 };
		static const uint32_t rf[4] = { 0x1b1d20, 0x1f2125, 0x232529, 0x26292e };
		for (int i = 0; i < 4; ++i) {
			cairo_new_path (cr);
			cairo_arc (cr, cx, cy, rr[i] * u, 0, 2 * M_PI);
			set_rgb (cr, rf[i]);
			cairo_fill_preserve (cr);
			set_rgb (cr, 0x3a3e45);
			cairo_set_line_width (cr, i == 0 ? 1.5 : 1);
			cairo_stroke (cr);
		}
		set_rgb (cr, 0x34373d);
		cairo_set_line_width (cr, 1);
		cairo_new_path (cr);
		for (int k = 0; k < 12; ++k) {
			const double a = -M_PI / 2 + (k + 0.5) * M_PI / 6;
			cairo_move_to (cr, cx + 42 * u * std::cos (a), cy + 42 * u * std::sin (a));
			cairo_line_to (cr, cx + 168 * u * std::cos (a), cy + 168 * u * std::sin (a));
		}
		cairo_stroke (cr);

		const Chord ref = ref_chord ();
		for (size_t i = 0; i < _dots.size (); ++i) {
			Dot const& d    = _dots[i];
			const bool now  = d.c.root == ref.root && d.c.type == ref.type;
			const int  lvl  = now ? -1 : fit (ref, d.c);
			uint32_t   fill = now ? 0x2f6fc0 : (fit_colour (lvl) ? fit_colour (lvl) : 0x2c2f35);
			if ((int) i == _hover && !now) {
				fill = fit_colour (lvl) ? fill : 0x3a3e45;
			}
			/* a fresh path: the text before leaves a current point, the arc would draw a line from there */
			cairo_new_path (cr);
			cairo_arc (cr, d.x, d.y, d.r, 0, 2 * M_PI);
			set_rgb (cr, fill);
			cairo_fill_preserve (cr);
			if (now) {
				set_rgb (cr, 0xffffff);
				cairo_set_line_width (cr, sc (2));
			} else {
				set_rgb (cr, (int) i == _hover ? 0xd6dae0 : (fit_colour (lvl) ? fill : 0x3a3e45));
				cairo_set_line_width (cr, 1);
			}
			cairo_stroke (cr);
			const uint32_t fg = now ? 0xffffff : (fit_colour (lvl) ? 0x111214 : 0xc9ced5);
			label (cr, d.label, (d.font == 0 ? 14 : (d.font == 1 ? 12 : 10)) * u, d.r * 2 - 4, d.x, d.y, fg);
		}
		cairo_destroy (cr);
		return true;
	}

	bool on_button_press_event (GdkEventButton* ev)
	{
		if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS) {
			return false;
		}
		_press = dot_at (ev->x, ev->y);
		if (_press >= 0) {
			_pressed = _dots[_press].c;
			_o.play_chord (_pressed);
		}
		return false;
	}

	bool on_button_release_event (GdkEventButton* ev)
	{
		if (ev->button == 1) {
			_o.silence ();
			if (_press >= 0) {
				/* a click (no drag) puts the chord on the selected pad */
				_o.circle_picked (_pressed);
			}
			_press = -1;
		}
		return false;
	}

	bool on_motion_notify_event (GdkEventMotion* ev)
	{
		const int h = dot_at (ev->x, ev->y);
		if (h != _hover) {
			_hover = h;
			queue_draw ();
		}
		return false;
	}

	bool on_leave_notify_event (GdkEventCrossing*)
	{
		_hover = -1;
		queue_draw ();
		return false;
	}

	void on_drag_begin (Glib::RefPtr<Gdk::DragContext> const& ctx)
	{
		_o.silence ();
		_press = -1; /* dragged, not clicked */
		Gtk::DrawingArea::on_drag_begin (ctx);
	}

	void on_drag_end (Glib::RefPtr<Gdk::DragContext> const&)
	{
		_press = -1;
	}

	void on_drag_data_get (Glib::RefPtr<Gdk::DragContext> const&, Gtk::SelectionData& data, guint, guint)
	{
		std::string const s = chord_data (_pressed);
		data.set (drag_target (), 8, (const guint8*) s.c_str (), s.size ());
	}

private:
	ChordPads& _o;
	int        _hover;
	int        _press;
	Chord      _pressed;
};

/* a rounded panel behind its children (the cards of the chord editor) */
class ChordPads::Card : public Gtk::VBox
{
public:
	Card (std::string const& title)
	{
		set_spacing (sc (12));
		set_border_width (sc (14));
		Gtk::Label* l = manage (new Gtk::Label ());
		l->set_markup ("<span weight='bold' foreground='#ffffff'>" + Glib::Markup::escape_text (title) + "</span>");
		l->set_alignment (0.0, 0.5);
		pack_start (*l, false, false);
	}

protected:
	bool on_expose_event (GdkEventExpose* ev)
	{
		cairo_t*              cr = gdk_cairo_create (get_window ()->gobj ());
		Gtk::Allocation const a  = get_allocation ();
		rounded (cr, a.get_x () + 0.5, a.get_y () + 0.5, a.get_width () - 1, a.get_height () - 1, sc (10));
		set_rgb (cr, 0x24272c);
		cairo_fill_preserve (cr);
		set_rgb (cr, 0x33363c);
		cairo_set_line_width (cr, 1);
		cairo_stroke (cr);
		cairo_destroy (cr);
		return Gtk::VBox::on_expose_event (ev);
	}
};

/* ------------------------------------------------------------------------------------------------------ */

/* filled from the key (C major) when the first chord pads open */
std::vector<ChordPads::Chord> ChordPads::_pads;
int  ChordPads::_len       = 0;
int  ChordPads::_key_root  = 0;
int  ChordPads::_scale     = 0;

const char*
ChordPads::pc_name (int pc)
{
	/* the spelling (sharps or flats) that names the seven notes of the scale with seven different letters;
	 * when both do (or neither), flats for the flat keys */
	static int cache_root = -1, cache_scale = -1;
	static bool flats = false;
	if (cache_root != _key_root || cache_scale != _scale) {
		cache_root  = _key_root;
		cache_scale = _scale;
		auto letters = [] (const char* const* names) {
			std::set<char> l;
			for (int i = 0; i < 7; ++i) {
				l.insert (names[(_key_root + scales[_scale].st[i]) % 12][0]);
			}
			return (int) l.size ();
		};
		const int sharp_letters = letters (note_names);
		const int flat_letters  = letters (flat_names);
		if (sharp_letters != flat_letters) {
			flats = flat_letters > sharp_letters;
		} else {
			/* F and the black keys read as flat keys (F, Bb, Eb, Ab, Db, Gb) */
			flats = _key_root == 5 || _key_root == 10 || _key_root == 3 || _key_root == 8 || _key_root == 1 || _key_root == 6;
		}
	}
	pc = ((pc % 12) + 12) % 12;
	return flats ? flat_names[pc] : note_names[pc];
}

ChordPads::ChordPads ()
	: _sel (0)
	, _sounding_ch (0)
	, _channel (0)
	, _has_last (false)
	, _grid (manage (new PadGrid (*this)))
	, _circle (manage (new Circle (*this)))
	, _chord_keys (manage (new ChordKeys ()))
	, _fill_button (_("Fill Pads from Key"))
	, _edit_button (_("Edit this chord"))
	, _tab_pads (_("Chord Pads"))
	, _tab_edit (_("Edit Chord"))
	, _no_bass_button (_("No extra bass note"))
	, _oct_down ("−")
	, _oct_up ("+")
	, _insert_button (_("Insert at Playhead"))
{
	/* ---- header: the selected chord, its length and Insert at Playhead (both tabs) ---- */
	Gtk::HBox* head = manage (new Gtk::HBox ());
	head->set_spacing (sc (16));
	_title.set_alignment (0.0, 0.5);
	_notes_label.set_alignment (0.0, 0.5);
	head->pack_start (_title, false, false);
	head->pack_start (_notes_label, false, false);

	Gtk::HBox* lens = manage (new Gtk::HBox (true, 0));
	for (int i = 0; i < n_lengths; ++i) {
		ArdourButton* b = small_button (lengths[i].label, 44);
		ArdourWidgets::set_tooltip (*b, _("Length of a written chord"));
		b->signal_clicked.connect ([this, i] () {
			_len = i;
			update ();
		});
		lens->pack_start (*b, true, true);
		_length_buttons.push_back (b);
	}
	_insert_button.set_name ("generic button");
	_insert_button.set_corner_radius (4);
	_insert_button.set_size_request (-1, sc (32));
	ArdourWidgets::set_tooltip (_insert_button, _("Write the selected chord at the playhead"));
	_insert_button.signal_clicked.connect ([this] () { InsertRequested (_sel); });
	head->pack_end (_insert_button, false, false);
	head->pack_end (*lens, false, false);
	head->pack_end (*header (_("Length"), 0.5), false, false);

	/* ---- the two tabs ---- */
	Gtk::HBox* tabs = manage (new Gtk::HBox ());
	tabs->set_spacing (2);
	for (ArdourButton* b : { &_tab_pads, &_tab_edit }) {
		b->set_name ("tab button");
		b->set_corner_radius (3);
		b->set_size_request (sc (120), sc (28));
		tabs->pack_start (*b, false, false);
	}
	_tab_pads.signal_clicked.connect ([this] () { show_tab (0); });
	_tab_edit.signal_clicked.connect ([this] () { show_tab (1); });

	/* ---- tab 1: the pads ---- */
	Gtk::HBox* top = manage (new Gtk::HBox ());
	top->set_spacing (sc (8));
	top->pack_start (*header (_("Key"), 0.5), false, false);
	for (int i = 0; i < 12; ++i) {
		_key_dropdown.add_menu_elem (Gtk::Menu_Helpers::MenuElem (key_menu_names[i], [this, i] () {
			_key_root = i;
			fill_from_key (); /* like Cubase: the pads follow the key */
			KeyChanged ();
		}));
	}
	_key_dropdown.set_name ("generic button");
	_key_dropdown.set_size_request (sc (56), -1);
	top->pack_start (_key_dropdown, false, false);
	top->pack_start (*header (_("Scale"), 0.5), false, false);
	for (int i = 0; i < n_scales; ++i) {
		if (!scales[i].name[0]) {
			_scale_dropdown.add_separator ();
			continue;
		}
		_scale_dropdown.add_menu_elem (Gtk::Menu_Helpers::MenuElem (_(scales[i].name), [this, i] () {
			_scale = i;
			fill_from_key ();
			KeyChanged ();
		}));
	}
	_scale_dropdown.set_name ("generic button");
	_scale_dropdown.set_size_request (sc (150), -1);
	ArdourWidgets::set_tooltip (_scale_dropdown, _("Scale of the key: picking it puts its chords on the pads, they show their degree in it"));
	top->pack_start (_scale_dropdown, false, false);
	_fill_button.set_name ("generic button");
	_fill_button.set_corner_radius (4);
	ArdourWidgets::set_tooltip (_fill_button, _("Put the chords of the key back on the pads: triads in the lower row, seventh chords above"));
	_fill_button.signal_clicked.connect (sigc::mem_fun (*this, &ChordPads::fill_from_key));
	top->pack_start (_fill_button, false, false, sc (4));
	Gtk::Label* hint = manage (new Gtk::Label ());
	hint->set_markup (std::string ("<span foreground='#8d95a0'>")
	                  + _("Click: hear and select  ·  double-click: add after the last chord  ·  drag into the chord row") + "</span>");
	hint->set_ellipsize (Pango::ELLIPSIZE_END);
	hint->set_alignment (1.0, 0.5);
	top->pack_end (*hint, true, true);
	ArdourWidgets::set_tooltip (*_grid, _("Hold a pad to hear the chord, double-click to add it after the last chord, drag it into the chord row"));

	Gtk::HBox* bar = manage (new Gtk::HBox ());
	bar->set_spacing (sc (16));
	_sel_label.set_alignment (0.0, 0.5);
	bar->pack_start (_sel_label, false, false);
	Gtk::Label* legend = manage (new Gtk::Label ());
	legend->set_markup (std::string ("<span foreground='#c9ced5'><span foreground='#34b360'>▬</span> ") + _("fits best")
	                    + "   <span foreground='#d2b33a'>▬</span> " + _("good")
	                    + "   <span foreground='#d77a34'>▬</span> " + _("possible") + "</span>");
	bar->pack_start (*legend, false, false);
	_edit_button.set_name ("generic button");
	_edit_button.set_corner_radius (4);
	ArdourWidgets::set_tooltip (_edit_button, _("Change the chord of the selected pad: root, quality, added notes, bass, voicing"));
	_edit_button.signal_clicked.connect ([this] () { show_tab (1); });
	bar->pack_end (_edit_button, false, false);

	_pads_page.set_spacing (sc (10));
	_pads_page.pack_start (*top, false, false);
	_pads_page.pack_start (*_grid, true, true);
	_pads_page.pack_start (*bar, false, false);

	/* ---- tab 2: the chord editor of the selected pad ---- */
	Gtk::VBox* left = manage (new Gtk::VBox ());
	left->set_spacing (sc (6));
	left->pack_start (*_chord_keys, false, false);
	_chord_keys->Pressed.connect ([this] () { audition (_sel, 8000); });
	_chord_keys->Released.connect (sigc::mem_fun (*this, &ChordPads::silence));
	_chord_keys->DoubleClicked.connect ([this] () { silence (); AppendRequested (_sel); });
	ArdourWidgets::set_tooltip (*_chord_keys, _("Click to hear the chord, double-click to add it after the last chord"));
	Gtk::Label* khint = manage (new Gtk::Label ());
	khint->set_markup (std::string ("<span foreground='#8d95a0'>")
	                   + _("Click the keyboard to hear the chord  ·  double-click adds it after the last chord") + "</span>");
	khint->set_alignment (0.0, 0.5);
	left->pack_start (*khint, false, false);

	Gtk::HBox* cards = manage (new Gtk::HBox ());
	cards->set_spacing (sc (14));

	/* card: the chord */
	Card* cc = manage (new Card (_("Chord")));
	{
		Gtk::VBox* g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("ROOT")), false, false);
		Gtk::Table* t = manage (new Gtk::Table (2, 6, true));
		t->set_spacings (sc (4));
		for (int i = 0; i < 12; ++i) {
			ArdourButton* b = small_button (pc_name (i), 40);
			b->signal_clicked.connect ([this, i] () { edit (0, i); });
			t->attach (*b, i % 6, i % 6 + 1, i / 6, i / 6 + 1, Gtk::FILL | Gtk::EXPAND, Gtk::SHRINK);
			_root_buttons.push_back (b);
		}
		g->pack_start (*t, false, false);
		cc->pack_start (*g, false, false);

		g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("QUALITY")), false, false);
		Gtk::HBox* row = manage (new Gtk::HBox (true, 0));
		for (int i = 0; i < n_types; ++i) {
			ArdourButton* b = small_button (types[i].label, 44);
			ArdourWidgets::set_tooltip (*b, _(types[i].tip));
			b->signal_clicked.connect ([this, i] () { edit (1, i); });
			row->pack_start (*b, true, true);
			_type_buttons.push_back (b);
		}
		g->pack_start (*row, false, false);
		cc->pack_start (*g, false, false);

		g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("ADDED NOTES")), false, false);
		_tension_buttons.assign (n_tensions, nullptr);
		static const struct { const char* label; int t[4]; } groups[] = {
			{ N_("Plain"),       { 0, -1, -1, -1 } },
			{ N_("6th / 7th"),   { 1, 2, 3, 4 } },
			{ N_("9th"),         { 5, 6, 7, 14 } },
			{ N_("11th / 13th"), { 8, 9, -1, -1 } },
			{ N_("Altered"),     { 10, 11, 12, 13 } },
		};
		Gtk::Table* t2 = manage (new Gtk::Table (5, 5, false));
		t2->set_spacings (sc (4));
		for (int r = 0; r < 5; ++r) {
			Gtk::Label* l = manage (new Gtk::Label ());
			l->set_markup (std::string ("<span foreground='#9aa3ad'>") + _(groups[r].label) + "</span>");
			l->set_alignment (0.0, 0.5);
			l->set_size_request (sc (84), -1);
			t2->attach (*l, 0, 1, r, r + 1, Gtk::FILL, Gtk::SHRINK);
			for (int k = 0; k < 4; ++k) {
				const int i = groups[r].t[k];
				if (i < 0 || i >= n_tensions) {
					continue;
				}
				ArdourButton* b = small_button (i == 0 ? std::string (_("None")) : std::string (tensions[i].label), 52);
				if (i == 0) {
					ArdourWidgets::set_tooltip (*b, _("No added notes"));
				}
				b->signal_clicked.connect ([this, i] () { edit (2, i); });
				t2->attach (*b, k + 1, k + 2, r, r + 1, Gtk::FILL | Gtk::EXPAND, Gtk::SHRINK);
				_tension_buttons[i] = b;
			}
		}
		g->pack_start (*t2, false, false);
		cc->pack_start (*g, false, false);
	}
	cards->pack_start (*cc, true, true);

	/* card: bass and voicing */
	Card* bc = manage (new Card (_("Bass & voicing")));
	{
		Gtk::VBox* g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("BASS NOTE")), false, false);
		Gtk::Table* t = manage (new Gtk::Table (2, 6, true));
		t->set_spacings (sc (4));
		for (int i = 0; i < 12; ++i) {
			ArdourButton* b = small_button (pc_name (i), 40);
			b->signal_clicked.connect ([this, i] () { edit (3, i); });
			t->attach (*b, i % 6, i % 6 + 1, i / 6, i / 6 + 1, Gtk::FILL | Gtk::EXPAND, Gtk::SHRINK);
			_bass_buttons.push_back (b);
		}
		g->pack_start (*t, false, false);
		_no_bass_button.set_name ("tab button");
		_no_bass_button.set_corner_radius (3);
		_no_bass_button.set_size_request (-1, sc (28));
		ArdourWidgets::set_tooltip (_no_bass_button, _("No separate bass note (the chord's own lowest note is the bass)"));
		_no_bass_button.signal_clicked.connect ([this] () { edit (3, -1); });
		g->pack_start (_no_bass_button, false, false);
		bc->pack_start (*g, false, false);

		g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("INVERSION")), false, false);
		Gtk::HBox* row = manage (new Gtk::HBox (true, 0));
		const char* inv[] = { _("Root"), _("1st"), _("2nd"), _("3rd") };
		const char* tip[] = { _("Root position"), _("First inversion: the lowest note goes up an octave"),
		                      _("Second inversion"), _("Third inversion (chords with four or more notes)") };
		for (int i = 0; i < 4; ++i) {
			ArdourButton* b = small_button (inv[i], 44);
			ArdourWidgets::set_tooltip (*b, tip[i]);
			b->signal_clicked.connect ([this, i] () { edit (4, i); });
			row->pack_start (*b, true, true);
			_inversion_buttons.push_back (b);
		}
		g->pack_start (*row, false, false);
		bc->pack_start (*g, false, false);

		g = manage (new Gtk::VBox ());
		g->set_spacing (sc (4));
		g->pack_start (*header (_("OCTAVE")), false, false);
		row = manage (new Gtk::HBox ());
		row->set_spacing (sc (6));
		for (ArdourButton* b : { &_oct_down, &_oct_up }) {
			b->set_name ("tab button");
			b->set_corner_radius (3);
			b->set_size_request (sc (36), sc (28));
		}
		_oct_down.signal_clicked.connect ([this] () { edit (5, -1); });
		_oct_up.signal_clicked.connect ([this] () { edit (5, 1); });
		_oct_label.set_size_request (sc (36), -1);
		row->pack_start (_oct_down, false, false);
		row->pack_start (_oct_label, false, false);
		row->pack_start (_oct_up, false, false);
		g->pack_start (*row, false, false);
		bc->pack_start (*g, false, false);
	}
	bc->set_size_request (sc (320), -1);
	cards->pack_start (*bc, false, false);
	left->pack_start (*cards, false, false, sc (8));

	/* card: the circle of fifths */
	Card* fc = manage (new Card (_("Circle of fifths")));
	{
		fc->pack_start (*_circle, true, true);
		Gtk::Label* lg = manage (new Gtk::Label ());
		lg->set_markup (std::string ("<span foreground='#c9ced5'><span foreground='#4a90e2'>●</span> ") + _("now")
		                + "   <span foreground='#34b360'>●</span> " + _("fits best")
		                + "   <span foreground='#d2b33a'>●</span> " + _("good")
		                + "   <span foreground='#d77a34'>●</span> " + _("possible") + "</span>");
		fc->pack_start (*lg, false, false);
		Gtk::Label* ex = manage (new Gtk::Label ());
		ex->set_markup (std::string ("<span foreground='#8d95a0'>")
		                + _("Outer ring major, middle minor, inner diminished. Colours show what fits after the current chord. "
		                    "Click to pick and hear, drag onto a pad or the chord row.") + "</span>");
		ex->set_line_wrap (true);
		ex->set_justify (Gtk::JUSTIFY_CENTER);
		ex->set_size_request (sc (360), -1);
		fc->pack_start (*ex, false, false);
	}

	Gtk::HBox* edit_row = manage (new Gtk::HBox ());
	edit_row->set_spacing (sc (16));
	edit_row->pack_start (*left, true, true);
	edit_row->pack_start (*fc, false, false);
	_edit_page.pack_start (*edit_row, true, true);

	/* the pages scroll when the bottom pane is low */
	for (Gtk::ScrolledWindow* s : { &_pads_scroller, &_edit_scroller }) {
		s->set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
		s->set_shadow_type (Gtk::SHADOW_NONE);
	}
	_pads_page.set_border_width (sc (4));
	_edit_page.set_border_width (sc (4));
	_pads_scroller.add (_pads_page);
	_edit_scroller.add (_edit_page);

	Gtk::HBox* tabrow = manage (new Gtk::HBox ());
	tabrow->pack_start (*tabs, false, false);

	pack_start (*head, false, false);
	pack_start (*tabrow, false, false);
	pack_start (_pads_scroller, true, true);
	pack_start (_edit_scroller, true, true);
	set_spacing (sc (8));
	set_border_width (sc (6));
	show_all ();
	/* only show_tab () shows a page: a show_all () of the window (opening it) would show both */
	_pads_scroller.set_no_show_all (true);
	_edit_scroller.set_no_show_all (true);
	if ((int) _pads.size () != n_pads) {
		fill_from_key (); /* the first time: the chords of C major */
	} else {
		update ();
	}
	show_tab (0); /* the pads first */
}

ChordPads::~ChordPads ()
{
	silence ();
}

void
ChordPads::show_tab (int t)
{
	_tab = t;
	_tab_pads.set_active (t == 0);
	_tab_edit.set_active (t == 1);
	if (t == 0) {
		_edit_scroller.hide ();
		_pads_scroller.show ();
	} else {
		_pads_scroller.hide ();
		_edit_scroller.show ();
	}
}

void
ChordPads::circle_picked (Chord const& c)
{
	Chord& p    = _pads[_sel];
	p.root      = c.root;
	p.type      = c.type;
	p.tension   = c.tension;
	p.bass      = -1;
	p.inversion = 0;
	p.octave    = c.octave;
	set_last (p);
	update ();
}

void
ChordPads::set_track (std::shared_ptr<ARDOUR::MidiTrack> t)
{
	silence ();
	_track = t;
}

std::vector<int>
ChordPads::chord_pitches (Chord const& c)
{
	return ChordTheory::chord_pitches (c);
}

std::string
ChordPads::chord_name (Chord const& c)
{
	const int   type = std::max (0, std::min (n_types - 1, c.type));
	std::string tn   = c.tension > 0 && c.tension < n_tensions ? tensions[c.tension].label : "";
	std::string s    = pc_name (c.root);

	switch (type) {
	case 0: /* major */
		s += tn;
		break;
	case 1: /* minor */
		s += tn == "maj7" ? std::string ("m(maj7)") : "m" + tn;
		break;
	case 2: /* diminished: with a minor seventh it is half diminished */
		if (tn == "7") {
			s += "m7b5";
		} else if (tn == "dim7") {
			s += "dim7";
		} else {
			s += tn.empty () ? std::string ("dim") : "dim(" + tn + ")";
		}
		break;
	case 3:
		s += "+" + tn;
		break;
	case 4:
	case 5: {
		std::string const sus = type == 4 ? "sus2" : "sus4";
		if (tn.empty ()) {
			s += sus;
		} else if (tn == "add9" || tn == "6" || tn == "6/9") {
			s += sus + "(" + tn + ")";
		} else {
			s += tn + sus;
		}
		break;
	}
	default:
		s += tn.empty () ? std::string ("5") : "5(" + tn + ")";
		break;
	}
	if (c.bass >= 0 && c.bass != c.root) {
		s += std::string ("/") + pc_name (c.bass);
	}
	return s;
}

std::string
ChordPads::chord_markup (Chord const& c, int spelling)
{
	auto nm = [spelling] (int pc) -> std::string {
		return spelling < 0 ? pc_name (pc) : (spelling ? flat_names[((pc % 12) + 12) % 12] : note_names[((pc % 12) + 12) % 12]);
	};
	/* Cubase-like: B♭min<sup>7</sup>, D♭maj<sup>7</sup>, Gdim, Cmin<sup>7♭5</sup> */
	const int   type = std::max (0, std::min (n_types - 1, c.type));
	std::string tn   = c.tension > 0 && c.tension < n_tensions ? tensions[c.tension].label : "";
	std::string q, sup;
	switch (type) {
	case 0:
		if (tn == "maj7" || tn == "maj9") {
			q   = "maj";
			sup = tn.substr (3);
		} else {
			sup = tn;
		}
		break;
	case 1:
		q   = "min";
		sup = tn;
		break;
	case 2:
		if (tn == "7") {
			q   = "min";
			sup = "7b5";
		} else if (tn == "dim7") {
			q   = "dim";
			sup = "7";
		} else {
			q   = "dim";
			sup = tn;
		}
		break;
	case 3: q = "aug"; sup = tn; break;
	case 4: q = "sus2"; sup = tn; break;
	case 5: q = "sus4"; sup = tn; break;
	default: q = "5"; sup = tn; break;
	}
	std::string m = signs (nm (c.root)) + q;
	if (!sup.empty ()) {
		m += "<sup>" + signs (sup) + "</sup>";
	}
	if (c.bass >= 0 && c.bass != c.root) {
		m += "/" + signs (nm (c.bass));
	}
	return m;
}

std::string
ChordPads::degree (Chord const& c)
{
	static const char* const roman[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
	int const*  scale = scales[_scale].st;
	const int   rel   = (c.root - _key_root + 12) % 12;
	int         d     = -1;
	std::string acc;
	for (int i = 0; i < 7; ++i) {
		if (scale[i] == rel) {
			d = i;
		}
	}
	/* a root outside the scale: flat of the degree above it (bVII), else sharp of the one below */
	for (int i = 0; d < 0 && i < 7; ++i) {
		if (scale[i] == (rel + 1) % 12) {
			d   = i;
			acc = "b";
		}
	}
	for (int i = 0; d < 0 && i < 7; ++i) {
		if (scale[i] == (rel + 11) % 12) {
			d   = i;
			acc = "#";
		}
	}
	if (d < 0) {
		return std::string ();
	}
	std::string r = roman[d];
	if (c.type == 1 || c.type == 2) {
		std::transform (r.begin (), r.end (), r.begin (), ::tolower);
	}
	std::string const tn = c.tension > 0 && c.tension < n_tensions ? tensions[c.tension].label : "";
	if (c.type == 2) {
		r += tn == "7" ? "ø7" : "°" + (tn == "dim7" ? std::string ("7") : tn);
	} else if (c.type == 3) {
		r += "+" + tn;
	} else {
		r += tn;
	}
	return acc + r;
}

std::vector<uint8_t>
ChordPads::pitches (int pad) const
{
	std::vector<uint8_t> v;
	if (pad >= 0 && pad < (int) _pads.size ()) {
		for (int n : chord_pitches (_pads[pad])) {
			v.push_back ((uint8_t) n);
		}
	}
	return v;
}

std::string
ChordPads::name (int pad) const
{
	return pad >= 0 && pad < (int) _pads.size () ? chord_name (_pads[pad]) : std::string ();
}

Temporal::Beats
ChordPads::length () const
{
	return Temporal::Beats::ticks (lengths[std::max (0, std::min (n_lengths - 1, _len))].ticks);
}

void
ChordPads::select_pad (int i)
{
	_sel = i;
	update ();
}

void
ChordPads::edit (int what, int value)
{
	Chord& c = _pads[_sel];
	switch (what) {
	case 0: c.root = value; break;
	case 1: c.type = value; break;
	case 2: c.tension = value; break;
	case 3: c.bass = value; break;
	case 4: c.inversion = value; break;
	case 5: c.octave = std::max (-3, std::min (3, c.octave + value)); break;
	}
	update ();
	/* let the change be heard, like a pad press */
	set_last (_pads[_sel]);
	audition (_sel, 700);
}

void
ChordPads::set_key (int root, int scale)
{
	if (root < 0 || root > 11 || scale < 0 || scale >= n_scales || !scales[scale].name[0]) {
		return;
	}
	if (root == _key_root && scale == _scale) {
		return;
	}
	_key_root = root;
	_scale    = scale;
	fill_from_key ();
}

uint16_t
ChordPads::key_pitch_classes () const
{
	uint16_t m = 0;
	for (int i = 0; i < 7; ++i) {
		m |= 1 << ((_key_root + scales[_scale].st[i]) % 12);
	}
	return m;
}

void
ChordPads::fill_from_key ()
{
	_pads = ChordTheory::key_chords (_key_root, _scale);
	update ();
}

void
ChordPads::update ()
{
	Chord const& c = _pads[_sel];
	for (int i = 0; i < (int) _root_buttons.size (); ++i) {
		_root_buttons[i]->set_text (signs (pc_name (i)));
		_root_buttons[i]->set_active (i == c.root);
	}
	for (int i = 0; i < (int) _bass_buttons.size (); ++i) {
		_bass_buttons[i]->set_text (signs (pc_name (i)));
		_bass_buttons[i]->set_active (i == c.bass);
	}
	_no_bass_button.set_active (c.bass < 0);
	for (int i = 0; i < (int) _type_buttons.size (); ++i) {
		_type_buttons[i]->set_active (i == c.type);
	}
	for (int i = 0; i < (int) _tension_buttons.size (); ++i) {
		if (_tension_buttons[i]) {
			_tension_buttons[i]->set_active (i == c.tension);
		}
	}
	for (int i = 0; i < (int) _inversion_buttons.size (); ++i) {
		_inversion_buttons[i]->set_active (i == c.inversion);
	}
	for (int i = 0; i < (int) _length_buttons.size (); ++i) {
		_length_buttons[i]->set_active (i == _len);
	}
	_oct_label.set_text (c.octave > 0 ? "+" + std::to_string (c.octave) : std::to_string (c.octave));
	_key_dropdown.set_text (pc_name (_key_root));
	_scale_dropdown.set_text (_(scales[_scale].name));

	/* the header: the chord big, its notes beside it */
	std::vector<int> const p = chord_pitches (c);
	_title.set_markup ("<span size='xx-large' weight='bold' foreground='#ffffff'>" + chord_markup (c) + "</span>");
	std::string nn;
	for (size_t i = 0; i < p.size (); ++i) {
		nn += (i ? "  ·  " : "") + signs (pc_name (p[i] % 12)) + std::to_string (p[i] / 12 - 1);
	}
	_notes_label.set_markup ("<span foreground='#c9ced5'>" + nn + "</span>\n<span size='small' foreground='#8d95a0'>"
	                         + string_compose (_("%1 notes"), p.size ()) + "</span>");
	_sel_label.set_markup (std::string ("<span foreground='#c9ced5'>") + _("Selected pad:") + " <b><span foreground='#ffffff'>"
	                       + chord_markup (c) + "</span></b></span>");

	_chord_keys->set (p, c.bass >= 0);
	_grid->queue_draw ();
	_circle->queue_draw ();
}

void
ChordPads::audition (int pad, int ms)
{
	sound (pad);
	_stop_timer = Glib::signal_timeout ().connect ([this] () { silence (); return false; }, ms);
}

void
ChordPads::pad_pressed (int pad)
{
	select_pad (pad);
	set_last (_pads[pad]);
	/* sounds while held; the timer is for a release that never comes (a drag took it) */
	audition (pad, 8000);
}

void
ChordPads::pad_released ()
{
	silence ();
}

int
ChordPads::fit (Chord const& last, Chord const& next)
{
	return ChordTheory::fit (last, next);
}

void
ChordPads::set_last (Chord const& c)
{
	_last     = c;
	_has_last = true;
	_grid->queue_draw ();
	_circle->queue_draw ();
}

bool
ChordPads::drag_chord (std::string const& data, std::vector<uint8_t>& notes, std::string& name) const
{
	notes.clear ();
	Chord c;
	if (parse_chord_data (data, c)) {
		for (int n : chord_pitches (c)) {
			notes.push_back ((uint8_t) n);
		}
		name = chord_name (c);
	} else if (!data.empty () && isdigit (data[0])) {
		const int pad = atoi (data.c_str ());
		notes         = pitches (pad);
		name          = this->name (pad);
	}
	return !notes.empty ();
}

bool
ChordPads::drag_chord (std::string const& data, ChordTheory::Chord& c) const
{
	if (parse_chord_data (data, c)) {
		return true;
	}
	if (!data.empty () && isdigit (data[0])) {
		const int pad = atoi (data.c_str ());
		if (pad >= 0 && pad < (int) _pads.size ()) {
			c = _pads[pad];
			return true;
		}
	}
	return false;
}

void
ChordPads::sound (int pad)
{
	if (pad >= 0 && pad < (int) _pads.size ()) {
		play_chord (_pads[pad]);
	}
}

void
ChordPads::play_chord (Chord const& c)
{
	silence ();
	if (!_track) {
		return;
	}
	_sounding_ch = (uint8_t) std::max (0, std::min (15, _channel));
	for (int n : chord_pitches (c)) {
		uint8_t ev[3] = { (uint8_t) (0x90 | _sounding_ch), (uint8_t) n, 100 };
		_track->write_immediate_event (Evoral::MIDI_EVENT, 3, ev);
		_sounding.push_back ((uint8_t) n);
	}
}

bool
ChordPads::identify (std::vector<int> const& notes, Chord& out)
{
	return ChordTheory::identify (notes, out);
}

std::string
ChordPads::notes_markup (std::vector<int> const& notes)
{
	Chord c;
	if (identify (notes, c)) {
		return chord_markup (c);
	}
	std::string s;
	std::set<int> seen;
	for (int n : notes) {
		if (seen.insert (n % 12).second) {
			s += (s.empty () ? "" : " ") + signs (pc_name (n % 12));
		}
	}
	return s;
}

void
ChordPads::play_notes (std::vector<int> const& notes)
{
	silence ();
	if (!_track) {
		return;
	}
	_sounding_ch = (uint8_t) std::max (0, std::min (15, _channel));
	for (int n : notes) {
		uint8_t ev[3] = { (uint8_t) (0x90 | _sounding_ch), (uint8_t) n, 100 };
		_track->write_immediate_event (Evoral::MIDI_EVENT, 3, ev);
		_sounding.push_back ((uint8_t) n);
	}
	Chord c;
	if (identify (notes, c)) {
		set_last (c);
	}
}

void
ChordPads::silence ()
{
	_stop_timer.disconnect ();
	if (_track) {
		for (uint8_t n : _sounding) {
			uint8_t ev[3] = { (uint8_t) (0x80 | _sounding_ch), n, 0 };
			_track->write_immediate_event (Evoral::MIDI_EVENT, 3, ev);
		}
	}
	_sounding.clear ();
}
