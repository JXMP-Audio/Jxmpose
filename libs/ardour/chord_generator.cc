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
#include "ardour/chord_generator.h"
#include "ardour/midi_buffer.h"
#include "ardour/midi_source.h"
#include "ardour/file_source.h"
#include "ardour/region_factory.h"
#include "ardour/playlist.h"
#include "ardour/region.h"
#include "ardour/session.h"
#include "ardour/track.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

ChordGenerator::ChordGenerator (Session& s, Track& t)
	: Processor (s, X_("Chord Generator"), Temporal::TimeDomainProvider (Temporal::BeatTime))
	, _track (t)
	, _timeline (new Timeline)
	, _channel (0)
	, _velocity (100)
	, _sounding_channel (0)
	, _next_start (-1)
{
	std::fill (_sounding, _sounding + 128, false);

	_track.PlaylistChanged.connect_same_thread (_connections, std::bind (&ChordGenerator::playlist_changed, this));
	Temporal::TempoMap::MapChanged.connect_same_thread (_connections, std::bind (&ChordGenerator::rebuild, this));

	playlist_changed ();
}

ChordGenerator::~ChordGenerator ()
{
	_region_connections.drop_connections ();
	_playlist_connections.drop_connections ();
	_connections.drop_connections ();
}

bool
ChordGenerator::can_support_io_configuration (const ChanCount& in, ChanCount& out)
{
	out = in;
	return true;
}

void
ChordGenerator::set_channel (uint8_t c)
{
	_channel = std::min<uint8_t> (c, 15);
	Changed (); /* EMIT SIGNAL */
}

void
ChordGenerator::set_velocity (uint8_t v)
{
	_velocity = std::max<uint8_t> (1, std::min<uint8_t> (v, 127));
	Changed (); /* EMIT SIGNAL */
}

XMLNode&
ChordGenerator::state () const
{
	XMLNode& node (Processor::state ());
	node.set_property ("type", "chordgenerator");
	node.set_property ("channel", (uint32_t) _channel.load ());
	node.set_property ("velocity", (uint32_t) _velocity.load ());
	return node;
}

int
ChordGenerator::set_state (const XMLNode& node, int version)
{
	Processor::set_state (node, version);
	uint32_t v;
	if (node.get_property ("channel", v)) {
		set_channel ((uint8_t) std::min<uint32_t> (v, 15));
	}
	if (node.get_property ("velocity", v)) {
		set_velocity ((uint8_t) std::min<uint32_t> (v, 127));
	}
	return 0;
}

std::vector<ChordTheory::Event>
ChordGenerator::region_events (std::shared_ptr<Region> r)
{
	if (!r) {
		return std::vector<ChordTheory::Event> ();
	}
	return ChordTheory::events_from_string (r->chords ());
}

void
ChordGenerator::set_region_events (std::shared_ptr<Region> r, std::vector<ChordTheory::Event> const& ev)
{
	if (r) {
		r->set_chords (ChordTheory::events_to_string (ev));
	}
}

std::shared_ptr<Region>
ChordGenerator::render_region (Session& session, std::shared_ptr<Region> r, uint8_t channel, uint8_t velocity)
{
	std::vector<ChordTheory::Event> ev = region_events (r);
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
	int64_t        end = r->start ().beats ().to_ticks () + r->length ().beats ().to_ticks ();
	for (size_t i = 0; i < ev.size (); ++i) {
		int64_t e = ev[i].start + ev[i].length;
		if (i + 1 < ev.size ()) {
			e = std::min (e, ev[i + 1].start); /* a chord ends where the next one starts */
		}
		if (e <= ev[i].start) {
			continue;
		}
		for (int p : ChordTheory::chord_pitches (ev[i].chord)) {
			notes.push_back (N { ev[i].start, true, (uint8_t) p });
			notes.push_back (N { e, false, (uint8_t) p });
		}
		end = std::max (end, e);
	}
	std::stable_sort (notes.begin (), notes.end (), [] (N const& a, N const& b) {
		return a.t < b.t || (a.t == b.t && !a.on && b.on);
	});

	std::shared_ptr<MidiSource> ms = session.create_midi_source_for_session (r->name ());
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
	plist.add (Properties::name, r->name ());
	plist.add (Properties::whole_file, true);
	plist.add (Properties::external, false);
	std::shared_ptr<Region> whole = RegionFactory::create (sources, plist);

	/* the copy in the playlist shows what the chord region shows */
	PropertyList plist2;
	plist2.add (Properties::start, r->start ());
	plist2.add (Properties::length, r->length ());
	plist2.add (Properties::name, r->name ());
	plist2.add (Properties::whole_file, false);
	plist2.add (Properties::muted, r->muted ());
	plist2.add (Properties::opaque, r->opaque ());
	return RegionFactory::create (whole, plist2);
}

/* ---- timeline (outside the process thread) ---- */

void
ChordGenerator::playlist_changed ()
{
	_playlist_connections.drop_connections ();
	std::shared_ptr<Playlist> pl = _track.playlist ();
	if (pl) {
		pl->ContentsChanged.connect_same_thread (_playlist_connections, [this] () { connect_regions (); rebuild (); });
		pl->LayeringChanged.connect_same_thread (_playlist_connections, std::bind (&ChordGenerator::rebuild, this));
	}
	connect_regions ();
	rebuild ();
}

void
ChordGenerator::connect_regions ()
{
	_region_connections.drop_connections ();
	std::shared_ptr<Playlist> pl = _track.playlist ();
	if (!pl) {
		return;
	}
	std::shared_ptr<RegionList> rl = pl->region_list ();
	for (auto const& r : *rl) {
		r->PropertyChanged.connect_same_thread (_region_connections, std::bind (&ChordGenerator::region_property_changed, this, std::placeholders::_1));
	}
}

void
ChordGenerator::region_property_changed (PropertyChange const& what)
{
	if (what.contains (Properties::chords) || what.contains (Properties::muted) || what.contains (Properties::start) ||
	    what.contains (Properties::length) || what.contains (Properties::layer) ||
	    what.contains (Properties::opaque)) {
		rebuild ();
	}
}

void
ChordGenerator::rebuild ()
{
	/* flatten: regions from the lowest layer up, an upper (opaque) region replaces what lies under it */
	std::map<samplepos_t, Span> flat; /* by start, never overlapping */

	auto paint = [&flat] (Span const& s) {
		if (s.end <= s.start) {
			return;
		}
		/* cut what overlaps [s.start, s.end) */
		auto it = flat.lower_bound (s.start);
		if (it != flat.begin ()) {
			auto prev = std::prev (it);
			if (prev->second.end > s.start) {
				Span tail = prev->second;
				prev->second.end = s.start;
				if (tail.end > s.end) {
					tail.start = s.end;
					flat[tail.start] = tail;
				}
			}
		}
		it = flat.lower_bound (s.start);
		while (it != flat.end () && it->first < s.end) {
			if (it->second.end > s.end) {
				Span tail  = it->second;
				tail.start = s.end;
				flat.erase (it);
				flat[tail.start] = tail;
				break;
			}
			it = flat.erase (it);
		}
		flat[s.start] = s;
	};

	std::shared_ptr<Playlist> pl = _track.playlist ();
	if (pl) {
		std::shared_ptr<RegionList> rl = pl->region_list ();
		std::vector<std::shared_ptr<Region>> regions (rl->begin (), rl->end ());
		std::stable_sort (regions.begin (), regions.end (), [] (std::shared_ptr<Region> const& a, std::shared_ptr<Region> const& b) {
			return a->layer () < b->layer ();
		});

		for (auto const& r : regions) {
			if (r->muted ()) {
				continue;
			}
			const samplepos_t r0 = r->position ().samples ();
			const samplepos_t r1 = r->end_position ().samples ();
			std::vector<ChordTheory::Event> ev = region_events (r);
			for (size_t i = 0; i < ev.size (); ++i) {
				int64_t end_ticks = ev[i].start + ev[i].length;
				if (i + 1 < ev.size ()) {
					end_ticks = std::min (end_ticks, ev[i + 1].start); /* a chord ends where the next one starts */
				}
				Span s;
				s.start = std::max (r0, r->source_beats_to_absolute_time (Temporal::Beats::ticks (ev[i].start)).samples ());
				s.end   = std::min (r1, r->source_beats_to_absolute_time (Temporal::Beats::ticks (end_ticks)).samples ());
				if (s.end <= s.start) {
					continue;
				}
				std::vector<int> p = ChordTheory::chord_pitches (ev[i].chord);
				s.n                = 0;
				for (int n : p) {
					if (s.n < sizeof (s.pitch)) {
						s.pitch[s.n++] = (uint8_t) n;
					}
				}
				paint (s);
			}
		}
	}

	std::shared_ptr<Timeline> tl = _timeline.write_copy ();
	tl->clear ();
	tl->reserve (flat.size ());
	for (auto const& f : flat) {
		tl->push_back (f.second);
	}
	_timeline.update (tl);

	Changed (); /* EMIT SIGNAL */
}

uint64_t
ChordGenerator::fingerprint () const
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
ChordGenerator::note (MidiBuffer& buf, samplepos_t when, uint8_t pitch, bool on)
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
ChordGenerator::all_off (MidiBuffer& buf, samplepos_t when)
{
	for (int p = 0; p < 128; ++p) {
		if (_sounding[p]) {
			note (buf, when, (uint8_t) p, false);
			_sounding[p] = false; /* even when the buffer was full */
		}
	}
}

void
ChordGenerator::run (BufferSet& bufs, samplepos_t start_sample, samplepos_t end_sample, double speed, pframes_t nframes, bool)
{
	if (bufs.count ().n_midi () == 0 || nframes == 0) {
		return;
	}
	MidiBuffer& buf = bufs.get_midi (0);

	std::shared_ptr<Timeline const> tl = _timeline.reader ();
	const uint8_t                   ch = _channel.load ();

	if (!check_active () || speed <= 0 || end_sample <= start_sample) {
		/* stopped, reversed or bypassed: silence */
		all_off (buf, 0);
		_next_start = -1;
		_playing    = tl;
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
		if (it->end < end_sample) {
			const samplepos_t o = offset (it->end);
			for (uint8_t i = 0; i < it->n; ++i) {
				if (_sounding[it->pitch[i]]) {
					note (buf, o, it->pitch[i], false);
				}
			}
		}
	}

	_next_start = end_sample;
}
