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

#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "pbd/rcu.h"
#include "pbd/signals.h"

#include "ardour/chord_theory.h"
#include "ardour/processor.h"
#include "ardour/types.h"

namespace ARDOUR {

class Region;
class Track;

/** The engine of a chord track: plays the chord events of the track's regions (Region "chords" property) as
 *  MIDI notes into the track, right after the disk reader, so instruments and MIDI outputs get plain notes.
 *  The chords are flattened to a timeline in samples outside the process thread (RCU); run() only walks it.
 *  Starting inside a chord sounds it at once (chase); a jump, stop or timeline change ends all sounding notes. */
class LIBARDOUR_API ChordGenerator : public Processor
{
public:
	ChordGenerator (Session&, Track&);
	~ChordGenerator ();

	bool display_to_user () const { return false; }
	void run (BufferSet& bufs, samplepos_t start_sample, samplepos_t end_sample, double speed, pframes_t nframes, bool result_required);
	bool can_support_io_configuration (const ChanCount& in, ChanCount& out);

	int set_state (const XMLNode&, int version);

	/** MIDI channel of the generated notes, 0 .. 15 */
	uint8_t channel () const { return _channel.load (); }
	void    set_channel (uint8_t);
	uint8_t velocity () const { return _velocity.load (); }
	void    set_velocity (uint8_t);

	/** the chord events of a region (empty for a region without chords) */
	static std::vector<ChordTheory::Event> region_events (std::shared_ptr<Region>);
	/** replace the chord events of a region (the caller wraps it in clear_changes / StatefulDiffCommand for undo) */
	static void set_region_events (std::shared_ptr<Region>, std::vector<ChordTheory::Event> const&);

	/** a plain MIDI region with the notes of a chord region (same start, length, position and name), in a new
	 *  MIDI source of the session; null for a region without chords */
	static std::shared_ptr<Region> render_region (Session&, std::shared_ptr<Region>, uint8_t channel, uint8_t velocity);

	/** rebuild the timeline from the track's playlist now (called on its own on playlist, region and tempo changes) */
	void rebuild ();

	/** a number that changes with the notes that are played */
	uint64_t fingerprint () const;

	/** the notes that are played may have changed (emitted in the thread that changed them) */
	PBD::Signal<void()> Changed;

protected:
	XMLNode& state () const;

private:
	struct Span {
		samplepos_t start;
		samplepos_t end;
		uint8_t     n;
		uint8_t     pitch[16];
	};
	typedef std::vector<Span> Timeline;

	Track&                         _track;
	SerializedRCUManager<Timeline> _timeline;
	std::atomic<uint8_t>           _channel;
	std::atomic<uint8_t>           _velocity;

	/* process thread only */
	std::shared_ptr<Timeline const> _playing; ///< the timeline the sounding notes came from
	bool                            _sounding[128];
	uint8_t                         _sounding_channel;
	samplepos_t                     _next_start; ///< where the next cycle continues, -1 after a stop

	PBD::ScopedConnectionList _connections;          ///< track, tempo map
	PBD::ScopedConnectionList _playlist_connections; ///< the playlist
	PBD::ScopedConnectionList _region_connections;   ///< the playlist's regions

	void playlist_changed ();
	void connect_regions ();
	void region_property_changed (PBD::PropertyChange const&);

	void all_off (MidiBuffer&, samplepos_t when);
	void note (MidiBuffer&, samplepos_t when, uint8_t pitch, bool on);
};

} // namespace ARDOUR
