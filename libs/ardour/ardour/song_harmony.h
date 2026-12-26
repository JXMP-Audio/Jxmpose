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

#include <cstdint>
#include <memory>
#include <vector>

#include "pbd/mutex.h"
#include "pbd/rcu.h"
#include "pbd/signals.h"
#include "pbd/stateful.h"
#include "pbd/statefuldestructible.h"

#include "ardour/chord_theory.h"
#include "ardour/libardour_visibility.h"
#include "ardour/scale.h"
#include "ardour/types.h"

namespace ARDOUR {

/** a scale of the song, valid from its place up to the next one */
struct LIBARDOUR_API ScaleChange {
	int64_t                           tick; ///< from the start of the session
	std::shared_ptr<MusicalKey const> key;
};

/** The chords and the scale of the song: one list of each per session, in ticks (Temporal::Beats::PPQN per
 *  beat) from the start of the session. ChordPlayer plays the chords, Session::key_at () answers from the
 *  scales. Lists are replaced as a whole; undo keeps the state before and after (MementoCommand). */
class LIBARDOUR_API SongHarmony : public PBD::StatefulDestructible
{
public:
	SongHarmony ();
	~SongHarmony ();

	std::vector<ChordTheory::Event> chords () const;
	/** sorted, one chord per place (the later one in the list wins), each ending where the next one starts */
	void set_chords (std::vector<ChordTheory::Event>);

	/** put chords (moved, pasted) into others: those starting under them go, one sounding into them ends there */
	static std::vector<ChordTheory::Event> place (std::vector<ChordTheory::Event> const& others, std::vector<ChordTheory::Event> const& placed);

	std::vector<ScaleChange> scales () const;
	void set_scales (std::vector<ScaleChange>);
	/** set the scale from a place on (replacing the change that is there) */
	void set_scale_at (int64_t tick, MusicalKey const&);

	/** the key at a place, C major where none is set. For any thread; the key lives as long as this object */
	MusicalKey const* key_at (int64_t tick) const;
	bool              has_scales () const;

	/** range section edits (Session::cut_copy_section), true if something changed. `to` is a place after
	 *  the range was cut, as for playlists */
	bool section_edit (int64_t start, int64_t end, int64_t to, SectionOperation);
	bool insert_time (int64_t pos, int64_t len);
	bool remove_time (int64_t pos, int64_t len);

	/** the chord pads have scales of their own (ChordTheory::scales, seven notes each) */
	static bool       valid_pad_scale (int root, int scale);
	static MusicalKey key_of_pads (int root, int scale);
	/** the pads' scale with the notes of a key; false if there is none */
	static bool pads_of_key (MusicalKey const&, int& root, int& scale);

	XMLNode& get_state () const;
	int      set_state (XMLNode const&, int version);

	static const char* xml_node_name;

	PBD::Signal<void()> ChordsChanged;
	PBD::Signal<void()> ScalesChanged;

private:
	typedef std::vector<ChordTheory::Event> Chords;
	typedef std::vector<ScaleChange>        Scales;

	struct Piece {
		int64_t from, to; ///< a part of the song as it is; from < 0: empty time as long as `to`
	};

	SerializedRCUManager<Chords> _chords;
	SerializedRCUManager<Scales> _scales;

	/* every key that was ever set: key_at () hands out plain pointers, also to the process thread */
	std::shared_ptr<MusicalKey const>              _default_key;
	std::vector<std::shared_ptr<MusicalKey const>> _keys;
	PBD::Mutex                                     _keys_lock;

	std::shared_ptr<MusicalKey const> keep_key (std::shared_ptr<MusicalKey const>);
	bool                              compose (std::vector<Piece> const&);
};

} // namespace ARDOUR
