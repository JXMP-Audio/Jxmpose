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


/* Chord tracks of older sessions become the chords of the song */

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>

#include "pbd/compose.h"
#include "pbd/error.h"
#include "pbd/memento_command.h"

#include "ardour/chord_player.h"
#include "ardour/file_source.h"
#include "ardour/midi_model.h"
#include "ardour/midi_region.h"
#include "ardour/midi_source.h"
#include "ardour/midi_track.h"
#include "ardour/playlist.h"
#include "ardour/region_factory.h"
#include "ardour/session.h"
#include "ardour/session_playlists.h"
#include "ardour/song_harmony.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

typedef std::vector<ChordTheory::Event> Events;

MusicalKey const*
Session::key () const
{
	return _harmony->key_at (0);
}

MusicalKey const*
Session::key_at (Temporal::timepos_t const& pos) const
{
	return _harmony->key_at (pos.beats ().to_ticks ());
}

MusicalKey const*
Session::current_key () const
{
	return _harmony->has_scales () ? key_at (Temporal::timepos_t (_transport_sample)) : key ();
}

void
Session::set_key (MusicalKey const* k)
{
	if (k) {
		_harmony->set_scale_at (0, *k);
		delete k;
	}
}

void
Session::edit_harmony (std::string const& name, std::function<void (SongHarmony&)> const& edit)
{
	XMLNode* before = &_harmony->get_state ();
	edit (*_harmony);
	XMLNode* after = &_harmony->get_state ();
	if (*before == *after) {
		delete before;
		delete after;
		return;
	}
	begin_reversible_command (name);
	add_command (new MementoCommand<SongHarmony> (*_harmony, before, after));
	commit_reversible_command ();
}

static std::vector<std::shared_ptr<Region>>
regions_by_layer (std::shared_ptr<Playlist> pl)
{
	std::shared_ptr<RegionList>          rl = pl->region_list ();
	std::vector<std::shared_ptr<Region>> regions (rl->begin (), rl->end ());
	std::stable_sort (regions.begin (), regions.end (), [] (std::shared_ptr<Region> const& a, std::shared_ptr<Region> const& b) {
		return a->layer () < b->layer ();
	});
	return regions;
}

/** the chords a playlist sounds: from the lowest layer up, an upper chord replaces what lies under it */
static Events
sounding_chords (std::shared_ptr<Playlist> pl)
{
	std::map<int64_t, ChordTheory::Event> flat; /* by start, never overlapping */

	auto paint = [&flat] (ChordTheory::Event const& s) {
		const int64_t end = s.start + s.length;
		/* what starts before and goes on into it, or beyond it */
		auto it = flat.lower_bound (s.start);
		if (it != flat.begin ()) {
			ChordTheory::Event& prev (std::prev (it)->second);
			const int64_t       prev_end = prev.start + prev.length;
			if (prev_end > s.start) {
				ChordTheory::Event tail = prev;
				prev.length             = s.start - prev.start;
				if (prev_end > end) {
					tail.start      = end;
					tail.length     = prev_end - end;
					flat[tail.start] = tail;
				}
			}
		}
		/* what starts inside of it */
		it = flat.lower_bound (s.start);
		while (it != flat.end () && it->first < end) {
			ChordTheory::Event tail     = it->second;
			const int64_t      tail_end = tail.start + tail.length;
			it                          = flat.erase (it);
			if (tail_end > end) {
				tail.start       = end;
				tail.length      = tail_end - end;
				flat[tail.start] = tail;
				break;
			}
		}
		flat[s.start] = s;
	};

	for (auto const& r : regions_by_layer (pl)) {
		if (r->muted ()) {
			continue;
		}
		const int64_t r0 = r->position ().beats ().to_ticks ();
		const int64_t r1 = r->end_position ().beats ().to_ticks ();
		const Events  ev (ChordTheory::events_from_string (r->chords ()));
		for (size_t i = 0; i < ev.size (); ++i) {
			int64_t end = ev[i].start + ev[i].length;
			if (i + 1 < ev.size ()) {
				end = std::min (end, ev[i + 1].start); /* a chord ends where the next one starts */
			}
			ChordTheory::Event e;
			e.start  = std::max (r0, r->source_beats_to_absolute_beats (Temporal::Beats::ticks (ev[i].start)).to_ticks ());
			e.length = std::min (r1, r->source_beats_to_absolute_beats (Temporal::Beats::ticks (end)).to_ticks ()) - e.start;
			e.chord  = ev[i].chord;
			if (e.length > 0) {
				paint (e);
			}
		}
	}

	Events out;
	for (auto const& f : flat) {
		out.push_back (f.second);
	}
	return out;
}

/** a region dragged there from a MIDI track has notes of its own */
static bool
has_notes (std::shared_ptr<Region> r)
{
	std::shared_ptr<MidiRegion> mr = std::dynamic_pointer_cast<MidiRegion> (r);
	if (!mr) {
		return true;
	}
	std::shared_ptr<MidiSource> ms = mr->midi_source ();
	if (!ms->model ()) {
		MidiSource::WriterLock lock (ms->mutex ());
		ms->load_model (lock);
	}
	return !ms->model () || !ms->model ()->notes ().empty ();
}

/** The files of the chord regions are empty, and would go with the regions. But the session on disk, and later
 *  the snapshot of it, still names them. */
static void
keep_files (std::shared_ptr<Region> r)
{
	for (auto const& s : r->sources ()) {
		if (std::shared_ptr<FileSource> fs = std::dynamic_pointer_cast<FileSource> (s)) {
			fs->mark_nonremovable ();
		}
	}
}

/** the chord regions of a playlist become regions of notes */
static void
chords_to_notes (Session& session, std::shared_ptr<Playlist> pl, std::shared_ptr<ChordPlayer> player)
{
	pl->freeze ();
	for (auto const& r : regions_by_layer (pl)) {
		const Events ev (ChordTheory::events_from_string (r->chords ()));
		if (ev.empty ()) {
			continue;
		}
		const int64_t           end   = (r->start ().beats () + r->length ().beats ()).to_ticks ();
		std::shared_ptr<Region> notes = ChordPlayer::render (session, ev, end, r->name (), player ? player->channel () : 0, player ? player->velocity () : 100, 0);
		if (!notes) {
			error << string_compose (_("The chords of region \"%1\" could not be changed into notes"), r->name ()) << endmsg;
			continue;
		}
		const bool   keep = has_notes (r);
		PropertyList plist;
		plist.add (Properties::start, r->start ());
		plist.add (Properties::length, r->length ());
		plist.add (Properties::name, r->name ());
		plist.add (Properties::muted, r->muted ());
		plist.add (Properties::opaque, r->opaque () && !keep);
		const timepos_t pos (r->position ());
		if (keep) {
			r->set_chords ("");
		} else {
			keep_files (r);
			pl->remove_region (r);
		}
		pl->add_region (RegionFactory::create (notes, plist), pos);
	}
	pl->thaw ();
}

/** The first chord track that is not muted gives the song its chords, and plays them with a chord player. The
 *  others get their chords as notes, and so do the playlists that are not in use. The file on disk stays as
 *  it is until the session is saved, then a copy of it is kept (save_state ()). */
void
Session::convert_chord_tracks ()
{
	std::vector<std::shared_ptr<MidiTrack>> tracks;
	{
		std::shared_ptr<RouteList const> rl = routes.reader ();
		RouteList                        sorted (*rl);
		sorted.sort (Stripable::Sorter ());
		for (auto const& r : sorted) {
			std::shared_ptr<MidiTrack> t = std::dynamic_pointer_cast<MidiTrack> (r);
			if (t && t->was_chord_track () && t->playlist ()) {
				tracks.push_back (t);
			}
		}
	}

	if (tracks.empty ()) {
		return;
	}

	std::shared_ptr<MidiTrack> first = tracks.front ();
	for (auto const& t : tracks) {
		if (!t->muted ()) {
			first = t;
			break;
		}
	}

	std::shared_ptr<Playlist> const song = first->playlist ();

	if (_harmony->chords ().empty ()) {
		_harmony->set_chords (sounding_chords (song));
	}

	/* the key was kept with the chord editor's regions, in the state of the GUI */
	XMLNode const* gui = extra_xml (X_("GUIObjectState"));
	if (gui && !_harmony->has_scales ()) {
		std::vector<std::shared_ptr<Region>> regions (regions_by_layer (song));
		std::stable_sort (regions.begin (), regions.end (), [] (std::shared_ptr<Region> const& a, std::shared_ptr<Region> const& b) {
			return a->position () < b->position ();
		});
		std::vector<ScaleChange> scales;
		int                      last_root = -1, last_scale = -1;
		for (auto const& r : regions) {
			std::string const id = std::string (X_("chord-key ")) + r->id ().to_s ();
			for (auto const& n : gui->children ()) {
				int root, scale;
				if (!n->has_property_with_value (X_("id"), id) || !n->get_property (X_("root"), root) || !n->get_property (X_("scale"), scale)
				    || !SongHarmony::valid_pad_scale (root, scale) || (root == last_root && scale == last_scale)) {
					continue;
				}
				ScaleChange c;
				c.tick = scales.empty () ? 0 : r->position ().beats ().to_ticks ();
				c.key  = std::make_shared<MusicalKey> (SongHarmony::key_of_pads (root, scale));
				scales.push_back (c);
				last_root  = root;
				last_scale = scale;
			}
		}
		_harmony->set_scales (scales);
	}

	/* notes need new files */
	size_t others = 0;
	if (_writable) {
		std::set<std::shared_ptr<Playlist>> done;
		done.insert (song);

		song->freeze ();
		for (auto const& r : regions_by_layer (song)) {
			if (r->chords ().empty () && has_notes (r)) {
				continue;
			}
			if (has_notes (r)) {
				r->set_chords ("");
			} else {
				keep_files (r);
				song->remove_region (r);
			}
		}
		song->thaw ();

		for (auto const& t : tracks) {
			std::shared_ptr<ChordPlayer> player = t->chord_player ();
			for (auto const& pl : _playlists->playlists_for_track (t)) {
				if (done.insert (pl).second) {
					chords_to_notes (*this, pl, player);
				}
			}
		}
	}

	for (auto const& t : tracks) {
		std::shared_ptr<ChordPlayer> player = t->chord_player ();
		if (t->playlist () == song) {
			if (player) {
				player->activate ();
			}
			continue; /* a second track with the same playlist plays the same chords */
		}
		++others;
		if (player) {
			t->remove_processor (player);
		}
	}

	_chord_tracks_converted = _writable;

	_chord_track_report = string_compose (_("The chords of the track \"%1\" are now the chords of the song: see the Chords row above the tracks. "
	                                        "The track plays them with a Chord Player."), first->name ());
	if (others && _writable) {
		_chord_track_report += std::string (" ") + _("The other chord tracks have their chords as MIDI notes now.");
	} else if (others) {
		_chord_track_report += std::string (" ") + _("This session is read-only: the other chord tracks stay silent.");
	}
	if (_writable) {
		_chord_track_report += std::string ("\n\n") + string_compose (_("When you save, the session as it was is kept as the snapshot \"%1%2\"."), _current_snapshot_name, _(" (with chord tracks)"));
	}
	info << _chord_track_report << endmsg;
}
