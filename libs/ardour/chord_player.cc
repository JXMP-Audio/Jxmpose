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
#include <map>

#include "pbd/xml++.h"

#include "temporal/tempo.h"

#include "evoral/Event.h"
#include "evoral/EventList.h"

#include "ardour/buffer_set.h"
#include "ardour/chord_player.h"
#include "ardour/file_source.h"
#include "ardour/midi_buffer.h"
#include "ardour/midi_source.h"
#include "ardour/region.h"
#include "ardour/region_factory.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

ChordPlayer::ChordPlayer (Session& s)
	: Processor (s, _("Chord Player"), Temporal::TimeDomainProvider (Temporal::BeatTime))
	, _timeline (new Timeline)
	, _channel (0)
	, _velocity (100)
	, _octave (0)
	, _sounding_channel (0)
	, _next_start (-1)
	, _audition_serial (0)
	, _audition_seen (0)
	, _audition_channel (0)
	, _quiet (true)
	, _held (false)
{
	_audition[0] = 0;
	_audition[1] = 0;
	std::fill (_auditioning, _auditioning + 128, false);
	std::fill (_sounding, _sounding + 128, false);

	s.harmony ().ChordsChanged.connect_same_thread (_connections, std::bind (&ChordPlayer::rebuild, this));
	Temporal::TempoMap::MapChanged.connect_same_thread (_connections, std::bind (&ChordPlayer::rebuild, this));

	rebuild ();
}

ChordPlayer::~ChordPlayer ()
{
	_connections.drop_connections ();
}

bool
ChordPlayer::can_support_io_configuration (const ChanCount& in, ChanCount& out)
{
	out = in;
	if (out.n_midi () == 0) {
		/* on an audio track, or after an instrument */
		out.set (DataType::MIDI, 1);
	}
	return true;
}

void
ChordPlayer::set_channel (uint8_t c)
{
	_channel = std::min<uint8_t> (c, 15);
	Changed (); /* EMIT SIGNAL */
}

void
ChordPlayer::set_velocity (uint8_t v)
{
	_velocity = std::max<uint8_t> (1, std::min<uint8_t> (v, 127));
	Changed (); /* EMIT SIGNAL */
}

void
ChordPlayer::set_octave (int o)
{
	o = std::max (-3, std::min (3, o));
	if (o != _octave) {
		_octave = o;
		rebuild ();
	}
}

XMLNode&
ChordPlayer::state () const
{
	XMLNode& node (Processor::state ());
	node.set_property ("type", "chordplayer");
	node.set_property ("channel", (uint32_t) _channel.load ());
	node.set_property ("velocity", (uint32_t) _velocity.load ());
	node.set_property ("octave", (int32_t) _octave.load ());
	return node;
}

int
ChordPlayer::set_state (const XMLNode& node, int version)
{
	Processor::set_state (node, version);
	uint32_t v;
	if (node.get_property ("channel", v)) {
		set_channel ((uint8_t) std::min<uint32_t> (v, 15));
	}
	if (node.get_property ("velocity", v)) {
		set_velocity ((uint8_t) std::min<uint32_t> (v, 127));
	}
	int32_t o;
	if (node.get_property ("octave", o)) {
		set_octave (o);
	}
	return 0;
}

/** the notes of a chord, those out of the MIDI range left out */
static std::vector<int>
pitches_at (ChordTheory::Chord const& c, int octave)
{
	std::vector<int> out;
	for (int p : ChordTheory::chord_pitches (c)) {
		p += 12 * octave;
		if (p >= 0 && p < 128) {
			out.push_back (p);
		}
	}
	return out;
}

std::shared_ptr<Region>
ChordPlayer::render (Session& session, std::vector<ChordTheory::Event> const& ev, int64_t length, std::string const& name,
                     uint8_t channel, uint8_t velocity, int octave)
{
	if (ev.empty ()) {
		return std::shared_ptr<Region> ();
	}
	channel  = std::min<uint8_t> (channel, 15);
	velocity = std::max<uint8_t> (1, std::min<uint8_t> (velocity, 127));

	/* note on/off in source ticks; at the same time the offs come first */
	struct N {
		int64_t t;
		bool    on;
		uint8_t pitch;
	};
	std::vector<N> notes;
	int64_t        end = length;
	for (size_t i = 0; i < ev.size (); ++i) {
		int64_t e = ev[i].start + ev[i].length;
		if (i + 1 < ev.size ()) {
			e = std::min (e, ev[i + 1].start); /* a chord ends where the next one starts */
		}
		if (e <= ev[i].start) {
			continue;
		}
		for (int p : pitches_at (ev[i].chord, octave)) {
			notes.push_back (N { ev[i].start, true, (uint8_t) p });
			notes.push_back (N { e, false, (uint8_t) p });
		}
		end = std::max (end, e);
	}
	std::stable_sort (notes.begin (), notes.end (), [] (N const& a, N const& b) {
		return a.t < b.t || (a.t == b.t && !a.on && b.on);
	});

	std::shared_ptr<MidiSource> ms = session.create_midi_source_for_session (name);
	if (!ms) {
		return std::shared_ptr<Region> ();
	}
	{
		MidiSource::WriterLock lock (ms->mutex ());
		ms->mark_streaming_midi_write_started (lock, Sustained);
		for (N const& n : notes) {
			uint8_t d[3] = { (uint8_t) ((n.on ? 0x90 : 0x80) | channel), (uint8_t) (n.pitch & 0x7f), (uint8_t) (n.on ? velocity : 0) };
			ms->append_event_beats (lock, Evoral::Event<Temporal::Beats> (Evoral::MIDI_EVENT, Temporal::Beats::ticks (n.t), 3, d));
		}
		ms->mark_streaming_write_completed (lock, timecnt_t (Temporal::Beats::ticks (end)));
		ms->load_model (lock);
	}

	SourceList sources;
	sources.push_back (ms);

	PropertyList plist;
	plist.add (Properties::start, timepos_t (Temporal::Beats ()));
	plist.add (Properties::length, timecnt_t (Temporal::Beats::ticks (end)));
	plist.add (Properties::name, name);
	plist.add (Properties::whole_file, true);
	plist.add (Properties::external, false);
	std::shared_ptr<Region> whole = RegionFactory::create (sources, plist);

	PropertyList plist2;
	plist2.add (Properties::name, name);
	plist2.add (Properties::whole_file, false);
	return RegionFactory::create (whole, plist2);
}

/* ---- timeline (outside the process thread) ---- */

void
ChordPlayer::rebuild ()
{
	Timeline flat;
	for (auto const& e : session ().harmony ().chords ()) { /* sorted, never overlapping */
		Span s;
		s.start = timepos_t (Temporal::Beats::ticks (e.start)).samples ();
		s.end   = timepos_t (Temporal::Beats::ticks (e.start + e.length)).samples ();
		if (s.end <= s.start) {
			continue;
		}
		s.n = 0;
		for (int p : pitches_at (e.chord, _octave)) {
			if (s.n < sizeof (s.pitch)) {
				s.pitch[s.n++] = (uint8_t) p;
			}
		}
		flat.push_back (s);
	}

	std::shared_ptr<Timeline> tl = _timeline.write_copy ();
	tl->swap (flat);
	_timeline.update (tl);

	Changed (); /* EMIT SIGNAL */
}

void
ChordPlayer::retire ()
{
	deactivate ();
	wait_until_quiet ();
}

void
ChordPlayer::hold ()
{
	_held = true;
	wait_until_quiet ();
}

void
ChordPlayer::wait_until_quiet ()
{
	/* the process thread ends the notes; without a running engine nothing sounds */
	for (int i = 0; i < 50 && !_quiet; ++i) {
		g_usleep (5000);
	}
}

uint64_t
ChordPlayer::fingerprint () const
{
	std::shared_ptr<Timeline const> tl = _timeline.reader ();

	uint64_t h   = 14695981039346656037ull; /* FNV-1a */
	auto     add = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };

	add (_channel.load ());
	add (_velocity.load ());
	for (auto const& s : *tl) {
		add (s.start);
		add (s.end);
		for (uint8_t i = 0; i < s.n; ++i) {
			add (s.pitch[i]);
		}
	}
	return h;
}

/* ---- process thread ---- */

void
ChordPlayer::note (MidiBuffer& buf, samplepos_t when, uint8_t pitch, bool on)
{
	uint8_t d[3];
	d[0] = (on ? 0x90 : 0x80) | (_sounding_channel & 0x0f);
	d[1] = pitch & 0x7f;
	d[2] = on ? _velocity.load () : 0;
	if (buf.insert_event (Evoral::Event<samplepos_t> (Evoral::MIDI_EVENT, when, 3, d))) {
		_sounding[pitch & 0x7f] = on;
	}
}

void
ChordPlayer::all_off (MidiBuffer& buf, samplepos_t when)
{
	for (int p = 0; p < 128; ++p) {
		if (_sounding[p]) {
			note (buf, when, (uint8_t) p, false);
			_sounding[p] = false; /* even when the buffer was full */
		}
	}
}

void
ChordPlayer::update_quiet ()
{
	_quiet = std::find (_sounding, _sounding + 128, true) == _sounding + 128
	         && std::find (_auditioning, _auditioning + 128, true) == _auditioning + 128;
}

void
ChordPlayer::audition (std::vector<int> const& notes)
{
	uint64_t bits[2] = { 0, 0 };
	for (int n : notes) {
		n += 12 * _octave;
		if (n >= 0 && n < 128) {
			bits[n / 64] |= uint64_t (1) << (n % 64);
		}
	}
	_audition[0] = bits[0];
	_audition[1] = bits[1];
	++_audition_serial;
}

void
ChordPlayer::run_audition (MidiBuffer& buf, bool active)
{
	const uint32_t serial = _audition_serial.load ();
	if (serial == _audition_seen && active) {
		return;
	}
	_audition_seen = serial;

	uint8_t d[3];
	for (int p = 0; p < 128; ++p) {
		if (_auditioning[p]) {
			_auditioning[p] = false;
			if (!_sounding[p]) { /* the song plays it too: it goes on */
				d[0] = 0x80 | _audition_channel;
				d[1] = p;
				d[2] = 0;
				buf.insert_event (Evoral::Event<samplepos_t> (Evoral::MIDI_EVENT, 0, 3, d));
			}
		}
	}
	if (!active) {
		return;
	}
	_audition_channel = _channel.load ();
	for (int p = 0; p < 128; ++p) {
		if (_audition[p / 64].load () & (uint64_t (1) << (p % 64))) {
			d[0] = 0x90 | _audition_channel;
			d[1] = p;
			d[2] = _velocity.load ();
			_auditioning[p] = buf.insert_event (Evoral::Event<samplepos_t> (Evoral::MIDI_EVENT, 0, 3, d));
		}
	}
}

void
ChordPlayer::run (BufferSet& bufs, samplepos_t start_sample, samplepos_t end_sample, double speed, pframes_t nframes, bool)
{
	if (nframes == 0) {
		return;
	}
	if (bufs.count ().n_midi () == 0) {
		if (bufs.available ().n_midi () == 0) {
			return;
		}
		/* the channel that it adds, see can_support_io_configuration () */
		bufs.set_count (ChanCount::max (bufs.count (), ChanCount (DataType::MIDI, 1)));
		bufs.get_midi (0).clear ();
	}
	MidiBuffer& buf = bufs.get_midi (0);

	std::shared_ptr<Timeline const> tl = _timeline.reader ();
	const uint8_t                   ch = _channel.load ();

	const bool active = check_active () && !_held;
	run_audition (buf, active);

	if (!active || speed <= 0 || end_sample <= start_sample) {
		/* stopped, reversed or bypassed: silence */
		all_off (buf, 0);
		_next_start = -1;
		_playing    = tl;
		update_quiet ();
		return;
	}

	const bool resync = tl != _playing || start_sample != _next_start || ch != _sounding_channel;
	if (resync) {
		all_off (buf, 0);
		_playing          = tl;
		_sounding_channel = ch;
	}

	const double scale = (double) nframes / (double) (end_sample - start_sample);
	auto offset = [&] (samplepos_t t) {
		samplepos_t o = (samplepos_t) floor ((double) (t - start_sample) * scale);
		return std::max<samplepos_t> (0, std::min<samplepos_t> (o, nframes - 1));
	};

	/* spans are sorted and never overlap, so their ends are sorted too */
	Timeline::const_iterator it = std::upper_bound (tl->begin (), tl->end (), start_sample,
	                                                [] (samplepos_t t, Span const& s) { return t < s.end; });

	for (; it != tl->end () && it->start < end_sample; ++it) {
		if (it->start < start_sample) {
			/* sounding already, or (after a jump) chase it */
			if (resync) {
				for (uint8_t i = 0; i < it->n; ++i) {
					note (buf, 0, it->pitch[i], true);
				}
			}
		} else {
			const samplepos_t o = offset (it->start);
			for (uint8_t i = 0; i < it->n; ++i) {
				note (buf, o, it->pitch[i], true);
			}
		}
		if (it->end <= end_sample) { /* right at the end of the cycle too: the next one starts behind this chord */
			const samplepos_t o = offset (it->end);
			for (uint8_t i = 0; i < it->n; ++i) {
				if (_sounding[it->pitch[i]]) {
					note (buf, o, it->pitch[i], false);
				}
			}
		}
	}

	_next_start = end_sample;
	update_quiet ();
}
