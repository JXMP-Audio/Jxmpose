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
#include <string>
#include <vector>

#include "pbd/rcu.h"
#include "pbd/signals.h"

#include "ardour/chord_theory.h"
#include "ardour/processor.h"
#include "ardour/types.h"

namespace ARDOUR {

class Region;

/** The chord player, an insert at any place of a track or bus: plays the chords of the song (SongHarmony) as MIDI notes
 *  for the instrument after it, added to the notes that pass through. Where there is no MIDI it adds a MIDI channel.
 *  The chords are flattened to a timeline in samples outside the process thread (RCU); run() only walks it.
 *  Starting inside a chord sounds it at once (chase); a jump, stop or timeline change ends all sounding notes. */
class LIBARDOUR_API ChordPlayer : public Processor
{
public:
	ChordPlayer (Session&);
	~ChordPlayer ();

	bool display_to_user () const { return true; }
	void run (BufferSet& bufs, samplepos_t start_sample, samplepos_t end_sample, double speed, pframes_t nframes, bool result_required);
	bool can_support_io_configuration (const ChanCount& in, ChanCount& out);

	int set_state (const XMLNode&, int version);

	/** MIDI channel of the generated notes, 0 .. 15 */
	uint8_t channel () const { return _channel.load (); }
	void    set_channel (uint8_t);
	uint8_t velocity () const { return _velocity.load (); }
	void    set_velocity (uint8_t);
	/** octaves up or down, -3 .. 3 */
	int  octave () const { return _octave.load (); }
	void set_octave (int);

	/** sound notes now (the chord pads), also while the transport is stopped, on the channel, velocity and octave
	 *  of the player; they replace the ones before. Until end_audition () or bypass. GUI thread */
	void audition (std::vector<int> const& notes);
	void end_audition () { audition (std::vector<int> ()); }

	/** end the notes that sound and play no more, before it is taken out of a track (not from the process thread) */
	void retire ();

	/** end the notes that sound and be silent until release (), while it moves to another place in its track:
	 *  the instrument that got the note-ons must get the note-offs (not from the process thread) */
	void hold ();
	void release () { _held = false; }

	/** a plain MIDI region with the notes of some chords, in a new MIDI source of the session. Times of the
	 *  chords are from the start of the source, `length` in ticks; null without chords */
	static std::shared_ptr<Region> render (Session&, std::vector<ChordTheory::Event> const&, int64_t length, std::string const& name,
	                                       uint8_t channel, uint8_t velocity, int octave);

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

	SerializedRCUManager<Timeline> _timeline;
	std::atomic<uint8_t>           _channel;
	std::atomic<uint8_t>           _velocity;
	std::atomic<int>               _octave;

	/* process thread only */
	std::shared_ptr<Timeline const> _playing; ///< the timeline the sounding notes came from
	bool                            _sounding[128];
	uint8_t                         _sounding_channel;
	samplepos_t                     _next_start; ///< where the next cycle continues, -1 after a stop

	/* audition (): the wanted notes as bits; the process thread acts when the number changes */
	std::atomic<uint64_t> _audition[2];
	std::atomic<uint32_t> _audition_serial;
	uint32_t              _audition_seen;
	bool                  _auditioning[128];
	uint8_t               _audition_channel;

	std::atomic<bool> _quiet; ///< no note sounds (written by the process thread)

	PBD::ScopedConnectionList _connections;

	std::atomic<bool> _held;  ///< see hold ()

	void wait_until_quiet ();
	void rebuild ();
	void all_off (MidiBuffer&, samplepos_t when);
	void note (MidiBuffer&, samplepos_t when, uint8_t pitch, bool on);
	void run_audition (MidiBuffer&, bool active);
	void update_quiet ();
};

} // namespace ARDOUR
