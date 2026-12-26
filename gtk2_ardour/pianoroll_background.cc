/*
 * Copyright (C) 2006-2014 David Robillard <d@drobilla.net>
 * Copyright (C) 2007 Doug McLain <doug@nostar.net>
 * Copyright (C) 2008-2017 Paul Davis <paul@linuxaudiosystems.com>
 * Copyright (C) 2009-2012 Carl Hetherington <carl@carlh.net>
 * Copyright (C) 2016-2017 Robin Gareus <robin@gareus.org>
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

#include "ardour/smf_source.h"
#include "ardour/midi_region.h"
#include "ardour/midi_track.h"
#include "ardour/scale.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "midi_view.h"
#include "pianoroll.h"
#include "pianoroll_background.h"
#include "pianoroll_midi_view.h"

PianorollMidiBackground::PianorollMidiBackground (ArdourCanvas::Item* parent, Pianoroll& pr)
	: MidiViewBackground (parent, pr)
	, pianoroll (pr)
	, _width (0)
	, _height (0)
{
}

PianorollMidiBackground::~PianorollMidiBackground ()
{
}

void
PianorollMidiBackground::set_size (int w, int h)
{
	_width = w;
	_height = h;

	update_contents_height ();

	HeightChanged (); /* EMIT SIGNAL */
}

int
PianorollMidiBackground::contents_height() const
{
	return _height;
}

int
PianorollMidiBackground::height() const
{
	return _height;
}

int
PianorollMidiBackground::width() const
{
	return _width;
}

ARDOUR::InstrumentInfo*
PianorollMidiBackground::instrument_info () const
{
	return pianoroll.instrument_info ();
}

uint8_t
PianorollMidiBackground::get_preferred_midi_channel () const
{
	return pianoroll.visible_channel ();
}

void
PianorollMidiBackground::set_note_highlight (uint8_t note)
{
	pianoroll.set_note_highlight (note);
}

void
PianorollMidiBackground::record_layer_check (std::shared_ptr<ARDOUR::Region>, samplepos_t)
{
}

void
PianorollMidiBackground::apply_note_range_to_children ()
{
	pianoroll. apply_note_range (lowest_note(), highest_note());
}

std::shared_ptr<ARDOUR::MidiTrack>
PianorollMidiBackground::midi_track() const
{
	return pianoroll.midi_track();
}

/** The scale of the song can change inside the edited region. The editor starts with the source of the region,
 * and so do the lines. */
std::vector<std::pair<double, ARDOUR::MusicalKey const*>>
PianorollMidiBackground::lines_keys () const
{
	MidiView const* v = pianoroll.midi_view ();
	if (!v || !v->midi_region ()) {
		return { { 0., midi_track ()->key () } };
	}

	std::shared_ptr<ARDOUR::MidiRegion> r (v->midi_region ());
	if (midi_track ()->own_scale () || !r->playlist ()) {
		/* one scale, or a clip that has no place in the song */
		return { { 0., midi_track ()->key_at (r->position ()) } };
	}

	std::vector<std::pair<double, ARDOUR::MusicalKey const*>> keys;
	int64_t const start = r->source_beats_to_absolute_beats (Temporal::Beats ()).to_ticks ();
	keys.push_back (std::make_pair (0., r->session ().harmony ().key_at (start)));

	EC_LOCAL_TEMPO_SCOPE_ARG (pianoroll);
	for (auto const& c : r->session ().harmony ().scales ()) {
		if (c.tick > start) {
			Temporal::timepos_t const p (Temporal::Beats::ticks (c.tick - start));
			keys.push_back (std::make_pair (pianoroll.sample_to_pixel (p.samples ()), r->session ().harmony ().key_at (c.tick)));
		}
	}
	return keys;
}
