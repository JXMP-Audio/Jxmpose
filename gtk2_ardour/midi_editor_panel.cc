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
#include <ytkmm/menu_elems.h>

#include "pbd/compose.h"

#include "ardour/scale.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"
#include "ardour/midi_region.h"
#include "ardour/midi_track.h"

#include "canvas/canvas.h"

#include "gtkmm2ext/colors.h"
#include "gtkmm2ext/keyboard.h"

#include "ardour_ui.h"
#include "gui_object.h"
#include "gui_thread.h"
#include "midi_editor_panel.h"
#include "pianoroll_midi_view.h"
#include "pianoroll.h"
#include "timers.h"
#include "ui_config.h"

#include "widgets/ardour_icon.h"
#include "widgets/tooltips.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace Temporal;

namespace {

/** a toolbar icon: a SMuFL glyph of the Leland font, or a tie (codepoint 0) */
struct NoteGlyph {
	uint32_t codepoint;
	double   size; ///< font size relative to the button height
};

const NoteGlyph glyph_16th    = { 0xE1D9, 0.80 }; /* note16thUp */
const NoteGlyph glyph_8th     = { 0xE1D7, 0.80 }; /* note8thUp */
const NoteGlyph glyph_quarter = { 0xE1D5, 0.80 }; /* noteQuarterUp */
const NoteGlyph glyph_half    = { 0xE1D3, 0.80 }; /* noteHalfUp */
const NoteGlyph glyph_whole   = { 0xE1D2, 0.80 }; /* noteWhole */
const NoteGlyph glyph_dot     = { 0xE1E7, 1.60 }; /* augmentationDot */
const NoteGlyph glyph_rest    = { 0xE4E5, 0.75 }; /* restQuarter */
const NoteGlyph glyph_flat2   = { 0xE264, 0.75 };
const NoteGlyph glyph_flat    = { 0xE260, 0.75 };
const NoteGlyph glyph_natural = { 0xE261, 0.75 };
const NoteGlyph glyph_sharp   = { 0xE262, 0.75 };
const NoteGlyph glyph_sharp2  = { 0xE263, 1.10 };
const NoteGlyph glyph_tie     = { 0, 0 };
const NoteGlyph glyph_tuplet3 = { 0xE883, 1.10 };
const NoteGlyph glyph_tuplet5 = { 0xE885, 1.10 };
const NoteGlyph glyph_cresc   = { 0xE53E, 0.70 }; /* dynamicCrescendoHairpin */
const NoteGlyph glyph_dim     = { 0xE53F, 0.70 }; /* dynamicDiminuendoHairpin */
/* pp .. ff */
const NoteGlyph glyph_dyn[6] = {
	{ 0xE52B, 0.80 }, { 0xE520, 0.80 }, { 0xE52C, 0.80 }, { 0xE52D, 0.80 }, { 0xE522, 0.80 }, { 0xE52F, 0.80 },
};

std::string
glyph_utf8 (uint32_t c)
{
	std::string s;
	s += (char) (0xE0 | (c >> 12));
	s += (char) (0x80 | ((c >> 6) & 0x3F));
	s += (char) (0x80 | (c & 0x3F));
	return s;
}

void
render_note_glyph (cairo_t* cr, int w, int h, uint32_t color, void* data)
{
	NoteGlyph const* g = static_cast<NoteGlyph const*> (data);
	Gtkmm2ext::set_source_rgba (cr, color);
	if (g->codepoint == 0) {
		/* tie: a slim crescent */
		double const x1 = w * 0.22, x2 = w * 0.78, y = h * 0.42, hh = h * 0.22;
		cairo_move_to (cr, x1, y);
		cairo_curve_to (cr, x1 + (x2 - x1) / 3, y + hh, x2 - (x2 - x1) / 3, y + hh, x2, y);
		cairo_curve_to (cr, x2 - (x2 - x1) / 3, y + hh * 0.6, x1 + (x2 - x1) / 3, y + hh * 0.6, x1, y);
		cairo_fill (cr);
		return;
	}
	std::string const t = glyph_utf8 (g->codepoint);
	cairo_select_font_face (cr, "Leland", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size (cr, h * g->size);
	cairo_text_extents_t te;
	cairo_text_extents (cr, t.c_str (), &te);
	if (te.width > w * 0.8) {
		/* wide glyphs (hairpins, ff) fit the button */
		cairo_set_font_size (cr, h * g->size * w * 0.8 / te.width);
		cairo_text_extents (cr, t.c_str (), &te);
	}
	/* centre the ink */
	cairo_move_to (cr, (w - te.width) / 2 - te.x_bearing, (h - te.height) / 2 - te.y_bearing);
	cairo_show_text (cr, t.c_str ());
}

} // namespace

MidiEditorPanel::MidiEditorPanel (std::string const& name, bool with_transport, bool expandable)
	: _pianoroll (new Pianoroll (name, with_transport, expandable))
	, _mode (KeyEditor)
	, key_button (_("Key"))
	, drum_button (_("Drum"))
	, score_button (_("Score"))
	, all_drums_button (_("All Drums"))
	, drum_notation_button (_("Drum Notation"))
	, input_button (_("Note Input"))
	, dot_button (".")
	, triplet_button ("3")
	, quint_button ("5")
	, zoom_out_button ("\u2212")
	, zoom_in_button ("+")
	, _note_base (1920)
	, _input (false)
	, _note_dot (false)
	, _note_triplet (false)
	, _note_quint (false)
	, _magic_focus (false)
{
	hpacker.pack_start (_pianoroll->contents(), true, true);
	_pianoroll->contents().show ();
	_pianoroll->hide_note_mode_button ();

	/* editor switch: three views of the same MIDI data */
	struct { ArdourWidgets::ArdourButton* b; EditorMode m; const char* tip; } modes[] = {
		{ &key_button,   KeyEditor,   _("Notes on a piano keyboard grid") },
		{ &drum_button,  DrumEditor,  _("Drum hits: one row per drum sound, notes as fixed-length hits") },
		{ &score_button, ScoreEditor, _("Music notation of the region, edited like MuseScore: N starts note input, A-G enter notes; Ctrl+wheel zooms") },
	};
	for (auto const& m : modes) {
		m.b->set_name ("tab button");
		m.b->set_corner_radius (2);
		ArdourWidgets::set_tooltip (*m.b, m.tip);
		EditorMode const mode = m.m;
		m.b->signal_clicked.connect ([this, mode] () { set_editor_mode (mode); });
		mode_bar.pack_start (*m.b, false, false);
	}
	/* drum view: used sounds only, or the whole drum map */
	all_drums_button.set_name ("tab button");
	all_drums_button.set_corner_radius (2);
	ArdourWidgets::set_tooltip (all_drums_button, _("Show every drum sound of the instrument, not only the ones used in this pattern"));
	all_drums_button.signal_clicked.connect ([this] () {
		bool const yn = !all_drums_button.get_active ();
		all_drums_button.set_active (yn);
		_pianoroll->set_show_all_drums (yn);
	});
	mode_bar.pack_end (all_drums_button, false, false);

	/* the piano roll's toolbar goes into the same row */
	Gtk::Widget& tb (_pianoroll->toolbar ());
	tb.reference ();
	tb.get_parent ()->remove (tb);
	_pianoroll->toolbar ().set_border_width (0); /* the row is as high as in the score view */
	mode_bar.pack_start (tb, true, true, 6);
	tb.unreference ();

	/* score: pitched grand staff or drum notation */
	drum_notation_button.set_name ("tab button");
	drum_notation_button.set_corner_radius (2);
	ArdourWidgets::set_tooltip (drum_notation_button, _("Write the region as drum notation (one staff, kick and pedal hi-hat stems down, cymbals with x note heads)"));
	drum_notation_button.signal_clicked.connect ([this] () {
		bool const yn = !drum_notation_button.get_active ();
		drum_notation_button.set_active (yn);
		/* the button says what the region is: switched off, the notes are pitched again, so the key
		 * signature and the chord symbols come back (before, they stayed hidden as drum content
		 * until a detour through the Key Editor) */
		score_view.set_drum_content (yn);
		score_view.set_percussion (yn);
	});
	mode_bar.pack_end (drum_notation_button, false, false);

	/* the note input bar, laid out like MuseScore's: input mode | durations |
	 * dot, rest | accidentals | tie | tuplets; icons are music font glyphs */
	double const ui_scale = UIConfiguration::instance ().get_ui_scale ();
	auto style = [&] (ArdourWidgets::ArdourButton& b, NoteGlyph const* g, const char* tip) {
		b.set_name ("tab button");
		b.set_corner_radius (2);
		if (g) {
			b.set_icon (&render_note_glyph, const_cast<NoteGlyph*> (g));
		}
		b.set_size_request ((int) (30 * ui_scale), (int) (28 * ui_scale));
		ArdourWidgets::set_tooltip (b, tip);
	};
	auto separator = [&] () {
		Gtk::VSeparator* sep = manage (new Gtk::VSeparator);
		note_value_box.pack_start (*sep, false, false, 4);
	};

	style (input_button, 0, _("Note input (key: N, Esc leaves it). A-G enter a note at the cursor (Shift: add to the chord), "
	                          "0 a rest, Alt+2..9 an interval above, T a tied note, Left/Right move the cursor. "
	                          "Click adds a note (to the chord there), Shift+click replaces, right click enters a rest.\n"
	                          "Outside note input: click selects (Ctrl toggles, Shift selects a range, drag lassoes), "
	                          "Left/Right select the next chord, Up/Down transpose (Ctrl: octave, Alt+Shift: diatonic), "
	                          "R repeats, T ties to the next note, Q/W halve/double, Ctrl+C/V copy/paste"));
	input_button.set_icon (ArdourWidgets::ArdourIcon::ToolDraw);
	input_button.signal_clicked.connect ([this] () { set_input (!_input); });
	note_value_box.pack_start (input_button, false, false);
	separator ();

	/* short to long, as in MuseScore */
	struct { NoteGlyph const* glyph; int64_t ticks; const char* tip; } values[] = {
		{ &glyph_16th,    480,  _("16th note (key: 3): the value of entered notes, or the length of the selected notes") },
		{ &glyph_8th,     960,  _("Eighth note (key: 4)") },
		{ &glyph_quarter, 1920, _("Quarter note (key: 5)") },
		{ &glyph_half,    3840, _("Half note (key: 6)") },
		{ &glyph_whole,   7680, _("Whole note (key: 7)") },
	};
	for (auto const& v : values) {
		ArdourWidgets::ArdourButton* b = manage (new ArdourWidgets::ArdourButton);
		style (*b, v.glyph, v.tip);
		int64_t const t = v.ticks;
		b->signal_clicked.connect ([this, t] () { set_note_value (t); score_view.grab_focus (); });
		note_value_box.pack_start (*b, false, false);
		note_value_buttons.push_back (std::make_pair (b, v.ticks));
	}
	separator ();

	style (dot_button, &glyph_dot, _("Augmentation dot (key: .)"));
	dot_button.signal_clicked.connect ([this] () { _note_dot = !_note_dot; if (_note_dot) { _note_triplet = _note_quint = false; } apply_note_value (true); score_view.grab_focus (); });
	note_value_box.pack_start (dot_button, false, false);
	style (rest_button, &glyph_rest, _("Rest (key: 0): in note input a rest at the cursor, else the selected notes are removed"));
	rest_button.signal_clicked.connect ([this] () { score_view.rest_or_delete (); score_view.grab_focus (); });
	note_value_box.pack_start (rest_button, false, false);
	separator ();

	static NoteGlyph const* acc_glyphs[5] = { &glyph_flat2, &glyph_flat, &glyph_natural, &glyph_sharp, &glyph_sharp2 };
	static const char* acc_tips[5] = {
		N_("Double flat"), N_("Flat (key: -)"), N_("Natural (key: =)"), N_("Sharp (key: +)"), N_("Double sharp"),
	};
	for (int k = 0; k < 5; ++k) {
		style (acc_buttons[k], acc_glyphs[k], _(acc_tips[k]));
		int const alter = k - 2;
		acc_buttons[k].signal_clicked.connect ([this, alter] () { score_view.accidental (alter); score_view.grab_focus (); });
		note_value_box.pack_start (acc_buttons[k], false, false);
	}
	separator ();

	style (tie_button, &glyph_tie, _("Tie (key: T): in note input the last notes sound one more value, else the selected notes join the next ones of the same pitch"));
	tie_button.signal_clicked.connect ([this] () { score_view.tie (); score_view.grab_focus (); });
	note_value_box.pack_start (tie_button, false, false);
	separator ();

	style (triplet_button, &glyph_tuplet3, _("Triplets: quarter, eighth and sixteenth notes as triplets (key: Ctrl+3)"));
	triplet_button.signal_clicked.connect ([this] () { _note_triplet = !_note_triplet; if (_note_triplet) { _note_dot = _note_quint = false; } apply_note_value (true); score_view.grab_focus (); });
	note_value_box.pack_start (triplet_button, false, false);
	style (quint_button, &glyph_tuplet5, _("Quintuplets: five sixteenth notes in a beat (key: Ctrl+5)"));
	quint_button.signal_clicked.connect ([this] () { _note_quint = !_note_quint; if (_note_quint) { _note_dot = _note_triplet = false; _note_base = 480; } apply_note_value (true); score_view.grab_focus (); });
	note_value_box.pack_start (quint_button, false, false);
	separator ();

	/* dynamics (MuseScore's palette): the velocity of the notes from the selected chord on */
	static const char* dyn_tips[6] = {
		N_("Pianissimo (pp)"), N_("Piano (p)"), N_("Mezzo-piano (mp)"), N_("Mezzo-forte (mf)"), N_("Forte (f)"), N_("Fortissimo (ff)"),
	};
	for (int k = 0; k < 6; ++k) {
		ScoreView::Dynamic const dy = (ScoreView::Dynamic) (ScoreView::PP + k);
		style (dyn_buttons[k], &glyph_dyn[k],
		       string_compose (_("%1: the notes from the selected chord (or the input cursor) on play at velocity %2, "
		                         "up to the next dynamic. With a dynamic selected it changes that one. "
		                         "Click a dynamic or hairpin to select it, Delete removes it"),
		                       _(dyn_tips[k]), ScoreView::dynamic_velocity (dy)).c_str ());
		dyn_buttons[k].signal_clicked.connect ([this, dy] () { score_view.add_dynamic (dy); score_view.grab_focus (); });
		note_value_box.pack_start (dyn_buttons[k], false, false);
	}
	style (more_dyn_button, 0, _("More dynamics"));
	more_dyn_button.set_text ("\u2026");
	{
		using namespace Gtk::Menu_Helpers;
		struct { ScoreView::Dynamic d; const char* name; } more[] = {
			{ ScoreView::PPP, N_("ppp (pianississimo)") },
			{ ScoreView::FFF, N_("fff (fortississimo)") },
			{ ScoreView::SFZ, N_("sfz (sforzato: this chord only)") },
			{ ScoreView::FP,  N_("fp (fortepiano: this chord forte, then piano)") },
		};
		for (auto const& m : more) {
			ScoreView::Dynamic const dy = m.d;
			more_dyn_menu.items ().push_back (MenuElem (_(m.name), [this, dy] () { score_view.add_dynamic (dy); score_view.grab_focus (); }));
		}
		more_dyn_menu.items ().push_back (SeparatorElem ());
		more_dyn_menu.items ().push_back (MenuElem (_("Remove the selected dynamic or hairpin"), [this] () { score_view.remove_selected_mark (); score_view.grab_focus (); }));
	}
	more_dyn_button.signal_clicked.connect ([this] () { more_dyn_menu.popup (1, gtk_get_current_event_time ()); });
	note_value_box.pack_start (more_dyn_button, false, false);
	style (cresc_button, &glyph_cresc, _("Crescendo (key: <): the velocity rises smoothly over the selected notes, "
	                                     "to the dynamic at its end (else one level up)"));
	cresc_button.signal_clicked.connect ([this] () { score_view.add_hairpin (true); score_view.grab_focus (); });
	note_value_box.pack_start (cresc_button, false, false);
	style (dim_button, &glyph_dim, _("Diminuendo (key: >): the velocity falls smoothly over the selected notes, "
	                                 "to the dynamic at its end (else one level down)"));
	dim_button.signal_clicked.connect ([this] () { score_view.add_hairpin (false); score_view.grab_focus (); });
	note_value_box.pack_start (dim_button, false, false);
	note_value_box.set_spacing (1);
	note_value_box.set_border_width (2);
	apply_note_value (false);
	apply_note_value (false);
	mode_bar.set_spacing (2);
	mode_bar.set_border_width (3);

	/* score: notation of the region (read-only for now); Ctrl+wheel zooms */
	/* the vertical bar always shows: with an automatic one the width changes with it, the layout gets taller or
	 * shorter and the bar comes and goes in an endless resize loop (seen in the low bottom pane) */
	score_scroller.set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_ALWAYS);
	score_scroller.add (score_view);
	score_placeholder.pack_start (note_value_box, false, false);
	score_placeholder.pack_start (score_scroller, true, true);

	/* status bar: what is selected (left), zoom (right) */
	status_label.set_alignment (0, 0.5);
	status_label.set_ellipsize (Pango::ELLIPSIZE_END);
	status_bar.pack_start (status_label, true, true, 6);
	for (ArdourWidgets::ArdourButton* b : { &zoom_out_button, &zoom_in_button, &view_mode_button }) {
		b->set_name ("tab button");
		b->set_corner_radius (2);
	}
	ArdourWidgets::set_tooltip (zoom_out_button, _("Zoom out (Ctrl+wheel)"));
	ArdourWidgets::set_tooltip (zoom_in_button, _("Zoom in (Ctrl+wheel)"));
	zoom_out_button.signal_clicked.connect ([this] () { score_view.zoom_step (-1); });
	zoom_in_button.signal_clicked.connect ([this] () { score_view.zoom_step (1); });
	ArdourWidgets::set_tooltip (view_mode_button, _("Page view (pages of A4 shape) or continuous view (one sheet)"));
	view_mode_button.signal_clicked.connect ([this] () { score_view.set_page_view (!score_view.page_view ()); });
	zoom_label.set_width_chars (5);
	status_bar.pack_end (zoom_in_button, false, false);
	status_bar.pack_end (zoom_label, false, false, 2);
	status_bar.pack_end (zoom_out_button, false, false);
	status_bar.pack_end (view_mode_button, false, false, 6);
	status_bar.set_border_width (2);
	score_placeholder.pack_start (status_bar, false, false);
	score_view.StatusChanged.connect (sigc::mem_fun (*this, &MidiEditorPanel::update_status));
	update_status ();

	/* in the bottom pane the score gets the keys first while it has the focus */
	score_view.signal_focus_in_event ().connect (sigc::mem_fun (*this, &MidiEditorPanel::score_focus_in), false);
	score_view.signal_focus_out_event ().connect (sigc::mem_fun (*this, &MidiEditorPanel::score_focus_out), false);
	score_view.signal_key_press_event ().connect (sigc::mem_fun (*this, &MidiEditorPanel::score_key_press), false);

	pack_start (mode_bar, false, false);
	pack_start (hpacker, true, true);
	pack_start (score_placeholder, true, true);
	show_all ();
	/* visibility of the two views is managed by set_editor_mode () */
	score_placeholder.set_no_show_all ();
	score_placeholder.hide ();
	hpacker.set_no_show_all ();
	all_drums_button.set_no_show_all ();
	all_drums_button.hide ();
	drum_notation_button.set_no_show_all ();
	drum_notation_button.hide ();
	note_value_box.set_no_show_all ();
	note_value_box.hide ();
	key_button.set_active (true);

	_playhead_timer = Timers::super_rapid_connect (sigc::mem_fun (*this, &MidiEditorPanel::update_playhead));
}

/** the playhead in the score (the piano roll has its own) */
void
MidiEditorPanel::update_playhead ()
{
	Session* s = _pianoroll->session ();
	if (_mode != ScoreEditor || !s || !_region || !score_view.is_mapped ()) {
		return;
	}
	score_view.set_playhead (timepos_t (s->audible_sample ()).beats ().to_ticks (), s->transport_rolling (), _pianoroll->follow_playhead ());
}

void
MidiEditorPanel::set_editor_mode (EditorMode m)
{
	_mode = m;
	key_button.set_active (m == KeyEditor);
	drum_button.set_active (m == DrumEditor);
	score_button.set_active (m == ScoreEditor);
	if (m == DrumEditor) {
		all_drums_button.show ();
	} else {
		all_drums_button.hide ();
	}
	if (m == ScoreEditor) {
		/* drums (drum view or MIDI channel 10) start as drum notation */
		bool const drums = _pianoroll->note_mode () == ARDOUR::Percussive || _pianoroll->visible_channel () == 9;
		drum_notation_button.set_active (drums);
		score_view.set_drum_content (drums);
		score_view.set_percussion (drums);
		score_view.set_history (&_pianoroll->history ());
		score_view.set_channel (std::max (0, _pianoroll->visible_channel ()));
		drum_notation_button.show ();
		note_value_box.show ();
	} else {
		drum_notation_button.hide ();
		note_value_box.hide ();
	}

	if (m == ScoreEditor) {
		hpacker.hide ();
		_pianoroll->toolbar ().hide ();
		score_view.set_region (_region);
		score_scroller.show_all ();
		score_placeholder.show ();
		return;
	}

	score_placeholder.hide ();
	hpacker.show ();
	_pianoroll->toolbar ().show ();

	/* the drum editor shows notes as hits (percussive note mode) */
	ARDOUR::NoteMode const want = (m == DrumEditor) ? ARDOUR::Percussive : ARDOUR::Sustained;
	if (_pianoroll->note_mode () != want) {
		_pianoroll->note_mode_clicked ();
	}
}

MidiEditorPanel::~MidiEditorPanel ()
{
	_playhead_timer.disconnect ();
	if (_magic_focus) {
		Gtkmm2ext::Keyboard::magic_widget_drop_focus ();
	}
	delete _pianoroll;
}

void
MidiEditorPanel::set_session (ARDOUR::Session* s)
{
	if (!s) {
		_key_connections.drop_connections ();
	}
	_pianoroll->set_session (s);
}

void
MidiEditorPanel::set_show_source (bool yn)
{
	_pianoroll->set_show_source (yn);
}

/* the scales of the song (or the one of the track) give the score its key signatures; with none set the score
 * finds the key from the notes */
void
MidiEditorPanel::load_scales ()
{
	KeySignature::Scales s;
	auto add = [&s] (int64_t tick, MusicalKey const& k) {
		uint16_t m = 0;
		for (int pc = 0; pc < 12; ++pc) {
			if (k.in_key (60 + pc)) {
				m |= 1 << pc;
			}
		}
		s.push_back (std::make_pair (tick, m));
	};
	if (_region && _track) {
		SongHarmony const& h (_region->session ().harmony ());
		if (_track->own_scale ()) {
			add (0, *_track->key ());
		} else if (h.has_scales ()) {
			add (-1, *h.key_at (-1)); /* before the first change */
			for (auto const& c : h.scales ()) {
				add (c.tick, *c.key);
			}
		}
	}
	score_view.set_scales (s);
}

/* the chords of the song are the chord symbols of the score */
void
MidiEditorPanel::load_chords ()
{
	score_view.set_chords (_region ? _region->session ().harmony ().chords () : std::vector<ChordTheory::Event> ());
}

void
MidiEditorPanel::add_region (std::shared_ptr<MidiTrack> track, std::shared_ptr<MidiRegion> region)
{
	_pianoroll->add_region (region, track);
}

void
MidiEditorPanel::set_region (std::shared_ptr<MidiTrack> track, std::shared_ptr<MidiRegion> region)
{
	_pianoroll->add_region (region, track);
	_pianoroll->set_region (region);
	_region = region;
	_track  = track;
	_key_connections.drop_connections ();
	if (_track) {
		_track->PropertyChanged.connect (_key_connections, invalidator (*this), [this] (PBD::PropertyChange const& c) {
			if (c.contains (ARDOUR::Properties::musical_mode)) {
				load_scales ();
			}
		}, gui_context ());
	}
	if (_region) {
		_region->session ().harmony ().ChordsChanged.connect (_key_connections, invalidator (*this), std::bind (&MidiEditorPanel::load_chords, this), gui_context ());
	}
	load_scales ();
	load_chords ();
	score_view.set_track (track);
	if (_mode == ScoreEditor) {
		score_view.set_region (region);
	}
	/* follow the track's note mode (drum tracks open in the drum editor) */
	if (_mode != ScoreEditor) {
		set_editor_mode (_pianoroll->note_mode () == ARDOUR::Percussive ? DrumEditor : KeyEditor);
	}

}

void
MidiEditorPanel::replace_region (std::shared_ptr<MidiTrack> track, std::shared_ptr<MidiRegion> region)
{
	_pianoroll->replace_region (region, track);
	_region = region;
	load_scales ();
	load_chords ();
	if (_mode == ScoreEditor) {
		score_view.set_region (region);
	}
}

void
MidiEditorPanel::remove_regions ()
{
	_pianoroll->remove_regions ();
}

void
MidiEditorPanel::set_note_value (int64_t ticks)
{
	_note_base = ticks;
	if (!_input && !score_view.has_selection ()) {
		/* nothing to change the length of: start entering notes */
		_input = true;
	}
	apply_note_value (true);
}

void
MidiEditorPanel::set_input (bool yn)
{
	_input = yn;
	apply_note_value (false);
	score_view.grab_focus ();
}

void
MidiEditorPanel::apply_note_value (bool to_selection)
{
	int64_t len = _note_base;
	if (len && _note_dot) {
		len = len * 3 / 2;
	} else if (len && _note_quint && len == 480) {
		len = 384;
	} else if (len && _note_triplet && (len == 1920 || len == 960 || len == 480)) {
		len = len * 2 / 3;
	}
	score_view.set_insert_length (_input ? len : 0);
	input_button.set_active (_input);
	for (auto const& b : note_value_buttons) {
		b.first->set_active (b.second == _note_base);
	}
	dot_button.set_active (_note_dot);
	triplet_button.set_active (_note_triplet);
	quint_button.set_active (_note_quint);

	/* MuseScore: outside note input a value changes the selected notes */
	if (to_selection && !_input && score_view.has_selection ()) {
		score_view.set_selection_length (len);
	}
}

bool
MidiEditorPanel::handle_key (GdkEventKey* ev)
{
	if (_mode == ScoreEditor) {
		guint const mods = ev->state & (Gtkmm2ext::Keyboard::PrimaryModifier | Gtkmm2ext::Keyboard::SecondaryModifier);
		/* note input and note values, as in MuseScore: 3 = 16th ... 7 = whole */
		if (!mods) {
			switch (ev->keyval) {
			case GDK_n:
			case GDK_N:
				set_input (!_input);
				return true;
			case GDK_Escape:
				if (_input) {
					set_input (false);
					return true;
				}
				break;
			case GDK_3: set_note_value (480);  return true;
			case GDK_4: set_note_value (960);  return true;
			case GDK_5: set_note_value (1920); return true;
			case GDK_6: set_note_value (3840); return true;
			case GDK_7: set_note_value (7680); return true;
			case GDK_period:
			case GDK_KP_Decimal:
				_note_dot = !_note_dot;
				if (_note_dot) { _note_triplet = _note_quint = false; }
				apply_note_value (true);
				return true;
			default:
				break;
			}
		} else if (mods == Gtkmm2ext::Keyboard::PrimaryModifier) {
			/* tuplets: Ctrl+3 triplet, Ctrl+5 quintuplet (of sixteenths) */
			if (ev->keyval == GDK_3) {
				_note_triplet = !_note_triplet;
				if (_note_triplet) { _note_dot = _note_quint = false; }
				apply_note_value (true);
				return true;
			}
			if (ev->keyval == GDK_5) {
				_note_quint = !_note_quint;
				if (_note_quint) { _note_dot = _note_triplet = false; _note_base = 480; }
				apply_note_value (true);
				return true;
			}
		}
		/* letters, rests, arrows, Delete, copy / paste */
		if (score_view.handle_key (ev)) {
			return true;
		}
		/* undo/redo the region edits here, not in the main editor */
		if (ev->state & Gtkmm2ext::Keyboard::PrimaryModifier) {
			if (ev->keyval == GDK_z || ev->keyval == GDK_Z) {
				if (ev->state & Gtkmm2ext::Keyboard::TertiaryModifier) {
					_pianoroll->redo ();
				} else {
					_pianoroll->undo ();
				}
				return true;
			}
			if (ev->keyval == GDK_y || ev->keyval == GDK_Y) {
				_pianoroll->redo ();
				return true;
			}
		}
	}
	return false;
}

void
MidiEditorPanel::update_status ()
{
	status_label.set_text (score_view.status_text ());
	zoom_label.set_text (string_compose ("%1%%", score_view.zoom_percent ()));
	view_mode_button.set_text (score_view.page_view () ? _("Page view") : _("Continuous view"));
}

bool
MidiEditorPanel::score_focus_in (GdkEventFocus*)
{
	if (!_magic_focus) {
		Gtkmm2ext::Keyboard::magic_widget_grab_focus ();
		_magic_focus = true;
	}
	return false;
}

bool
MidiEditorPanel::score_focus_out (GdkEventFocus*)
{
	if (_magic_focus) {
		Gtkmm2ext::Keyboard::magic_widget_drop_focus ();
		_magic_focus = false;
	}
	return false;
}

bool
MidiEditorPanel::score_key_press (GdkEventKey* ev)
{
	return handle_key (ev);
}


