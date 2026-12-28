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
#include <limits>

#include "pbd/failed_constructor.h"

#include "ardour/song_harmony.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;

const char* SongHarmony::xml_node_name = X_("SongHarmony");

static const int64_t forever = std::numeric_limits<int64_t>::max ();

static bool
same_key (MusicalKey const& a, MusicalKey const& b)
{
	return a.root () == b.root () && a.type () == b.type () && a.elements () == b.elements () && a.mode_name () == b.mode_name ();
}

static bool
same_chord (ChordTheory::Event const& a, ChordTheory::Event const& b)
{
	return a.start == b.start && a.length == b.length
	       && ChordTheory::events_to_string ({ a }) == ChordTheory::events_to_string ({ b });
}

SongHarmony::SongHarmony ()
	: _chords (new Chords)
	, _scales (new Scales)
	, _default_key (new MusicalKey (60, _("Major")))
{
}

SongHarmony::~SongHarmony ()
{
}

/* ---- chords ---- */

std::vector<ChordTheory::Event>
SongHarmony::chords () const
{
	return *_chords.reader ();
}

void
SongHarmony::set_chords (std::vector<ChordTheory::Event> in)
{
	std::stable_sort (in.begin (), in.end (), [] (ChordTheory::Event const& a, ChordTheory::Event const& b) { return a.start < b.start; });

	Chords out;
	for (auto e : in) {
		if (e.start < 0) {
			e.length += e.start;
			e.start = 0;
		}
		if (e.length <= 0) {
			continue;
		}
		if (!out.empty ()) {
			ChordTheory::Event& last (out.back ());
			if (last.start == e.start) {
				last = e;
				continue;
			}
			last.length = std::min (last.length, e.start - last.start);
		}
		out.push_back (e);
	}

	{
		std::shared_ptr<Chords const> now (_chords.reader ());
		if (now->size () == out.size () && std::equal (now->begin (), now->end (), out.begin (), same_chord)) {
			return;
		}
	}

	std::shared_ptr<Chords> c (_chords.write_copy ());
	c->swap (out);
	_chords.update (c);
	ChordsChanged (); /* EMIT SIGNAL */
}

std::vector<ChordTheory::Event>
SongHarmony::place (std::vector<ChordTheory::Event> const& others, std::vector<ChordTheory::Event> const& placed)
{
	std::vector<ChordTheory::Event> out;
	for (auto o : others) {
		bool covered = false;
		for (auto const& p : placed) {
			if (o.start >= p.start && o.start < p.start + p.length) {
				covered = true;
			} else if (o.start < p.start && o.start + o.length > p.start) {
				o.length = p.start - o.start;
			}
		}
		if (!covered) {
			out.push_back (o);
		}
	}
	out.insert (out.end (), placed.begin (), placed.end ());
	return out;
}

/* ---- scales ---- */

std::shared_ptr<MusicalKey const>
SongHarmony::keep_key (std::shared_ptr<MusicalKey const> k)
{
	PBD::Mutex::Lock lm (_keys_lock);
	for (auto const& i : _keys) {
		if (same_key (*i, *k)) {
			return i;
		}
	}
	_keys.push_back (k);
	return k;
}

std::vector<ScaleChange>
SongHarmony::scales () const
{
	return *_scales.reader ();
}

bool
SongHarmony::has_scales () const
{
	return !_scales.reader ()->empty ();
}

void
SongHarmony::set_scales (std::vector<ScaleChange> in)
{
	std::stable_sort (in.begin (), in.end (), [] (ScaleChange const& a, ScaleChange const& b) { return a.tick < b.tick; });

	Scales out;
	for (auto s : in) {
		if (!s.key) {
			continue;
		}
		s.tick = std::max<int64_t> (0, s.tick);
		s.key  = keep_key (s.key);
		if (!out.empty () && out.back ().tick == s.tick) {
			out.back () = s;
		} else {
			out.push_back (s);
		}
	}

	{
		std::shared_ptr<Scales const> now (_scales.reader ());
		if (now->size () == out.size ()
		    && std::equal (now->begin (), now->end (), out.begin (), [] (ScaleChange const& a, ScaleChange const& b) { return a.tick == b.tick && a.key == b.key; })) {
			return;
		}
	}

	std::shared_ptr<Scales> s (_scales.write_copy ());
	s->swap (out);
	_scales.update (s);
	ScalesChanged (); /* EMIT SIGNAL */
}

void
SongHarmony::set_scale_at (int64_t tick, MusicalKey const& key)
{
	Scales s (scales ());
	s.push_back (ScaleChange { tick, std::make_shared<MusicalKey> (key) });
	set_scales (s);
}

MusicalKey const*
SongHarmony::key_at (int64_t tick) const
{
	std::shared_ptr<Scales const> s (_scales.reader ());
	Scales::const_iterator        i = std::upper_bound (s->begin (), s->end (), tick, [] (int64_t t, ScaleChange const& c) { return t < c.tick; });
	return i == s->begin () ? _default_key.get () : std::prev (i)->key.get ();
}

/* ---- moving time ---- */

/** put the song together from parts of itself */
bool
SongHarmony::compose (std::vector<Piece> const& pieces)
{
	const Chords chords (this->chords ());
	const Scales scales (this->scales ());

	Chords  c;
	Scales  s;
	int64_t at          = 0;
	int     last_source = -1;
	int64_t last_end    = 0;

	auto add_scale = [&s] (int64_t tick, std::shared_ptr<MusicalKey const> const& key) {
		if (s.empty () || !same_key (*s.back ().key, *key)) {
			s.push_back (ScaleChange { tick, key });
		}
	};

	for (auto const& p : pieces) {
		if (p.from < 0) {
			if (at == 0 && !scales.empty () && scales.front ().tick == 0) {
				/* time inserted at the start: the scale of the song holds there, too */
				add_scale (0, scales.front ().key);
			}
			at += p.to;
			continue;
		}
		if (p.to <= p.from) {
			continue;
		}

		for (size_t i = 0; i < chords.size (); ++i) {
			ChordTheory::Event e   = chords[i];
			const int64_t      beg = std::max (e.start, p.from);
			const int64_t      end = std::min (e.start + e.length, p.to);
			if (end <= beg) {
				continue;
			}
			e.start  = at + (beg - p.from);
			e.length = end - beg;
			if (last_source == (int) i && beg >= last_end && !c.empty () && c.back ().start + c.back ().length == e.start) {
				c.back ().length += e.length; /* time was taken out of the middle of a chord */
			} else {
				c.push_back (e);
			}
			last_source = (int) i;
			last_end    = end;
		}

		/* the scale at the start of the part, then its changes */
		if (!scales.empty ()) {
			Scales::const_iterator i = std::upper_bound (scales.begin (), scales.end (), p.from, [] (int64_t t, ScaleChange const& x) { return t < x.tick; });
			if (i != scales.begin ()) {
				add_scale (at, std::prev (i)->key);
			} else if (!s.empty ()) {
				add_scale (at, _default_key);
			}
			for (; i != scales.end () && i->tick < p.to; ++i) {
				add_scale (at + (i->tick - p.from), i->key);
			}
		}

		if (p.to == forever) {
			break;
		}
		at += p.to - p.from;
	}

	bool        changed = false;
	ScopedConnectionList con;
	ChordsChanged.connect_same_thread (con, [&changed] () { changed = true; });
	ScalesChanged.connect_same_thread (con, [&changed] () { changed = true; });
	set_chords (c);
	set_scales (s);
	return changed;
}

bool
SongHarmony::insert_time (int64_t pos, int64_t len)
{
	if (len <= 0) {
		return false;
	}
	return compose ({ Piece { 0, pos }, Piece { -1, len }, Piece { pos, forever } });
}

bool
SongHarmony::remove_time (int64_t pos, int64_t len)
{
	if (len <= 0) {
		return false;
	}
	return compose ({ Piece { 0, pos }, Piece { pos + len, forever } });
}

bool
SongHarmony::section_edit (int64_t start, int64_t end, int64_t to, SectionOperation op)
{
	if (end <= start) {
		return false;
	}
	switch (op) {
	case InsertSection:
		return insert_time (to, end - start);
	case DeleteSection:
		return remove_time (start, end - start);
	case CopyPasteSection:
		return compose ({ Piece { 0, to }, Piece { start, end }, Piece { to, forever } });
	case CutPasteSection:
		if (to <= start) {
			return compose ({ Piece { 0, to }, Piece { start, end }, Piece { to, start }, Piece { end, forever } });
		}
		/* `to` counts without the cut range */
		return compose ({ Piece { 0, start }, Piece { end, to + (end - start) }, Piece { start, end }, Piece { to + (end - start), forever } });
	}
	return false;
}

/* ---- the scales of the chord pads ---- */

bool
SongHarmony::valid_pad_scale (int root, int scale)
{
	return root >= 0 && root < 12 && scale >= 0 && scale < ChordTheory::n_scales && ChordTheory::scales[scale].name[0];
}

MusicalKey
SongHarmony::key_of_pads (int root, int scale)
{
	ChordTheory::Scale const& s (ChordTheory::scales[scale]);
	std::vector<float> const  elements (s.st, s.st + 7);

	/* "Major (Ionian)" is known as "Major" */
	std::string name (s.name);
	name = _(name.substr (0, name.find (" (")).c_str ());

	auto fits = [&elements] (MusicalMode const& m) { return m.type () == PitchClass && m.elements () == elements; };

	auto i = MusicalMode::modes_by_name.find (name);
	if (i != MusicalMode::modes_by_name.end () && fits (i->second)) {
		return MusicalKey (root, i->second);
	}
	for (auto const& m : MusicalMode::modes_by_name) {
		if (fits (m.second)) {
			return MusicalKey (root, m.second);
		}
	}
	return MusicalKey (root, MusicalMode (TwelveTone, name, PitchClass, std::vector<float> (s.st + 1, s.st + 7))); /* it adds the root */
}

bool
SongHarmony::pads_of_key (MusicalKey const& key, int& root, int& scale)
{
	if (key.type () != PitchClass || key.elements ().size () != 7) {
		return false;
	}
	for (int i = 0; i < ChordTheory::n_scales; ++i) {
		if (valid_pad_scale (0, i) && std::equal (key.elements ().begin (), key.elements ().end (), ChordTheory::scales[i].st)) {
			root  = ((int) key.root ()) % 12;
			scale = i;
			return true;
		}
	}
	return false;
}

/* ---- state ---- */

XMLNode&
SongHarmony::get_state () const
{
	XMLNode* node = new XMLNode (xml_node_name);
	node->add_child (X_("Chords"))->set_property (X_("events"), ChordTheory::events_to_string (chords ()));
	for (auto const& s : scales ()) {
		XMLNode* c = node->add_child (X_("Scale"));
		c->set_property (X_("tick"), s.tick);
		c->add_child_nocopy (s.key->get_state ());
	}
	return *node;
}

int
SongHarmony::set_state (XMLNode const& node, int)
{
	if (node.name () != xml_node_name) {
		return -1;
	}

	Chords c;
	Scales s;
	for (auto const& n : node.children ()) {
		if (n->name () == X_("Chords")) {
			std::string str;
			if (n->get_property (X_("events"), str)) {
				c = ChordTheory::events_from_string (str);
			}
		} else if (n->name () == X_("Scale")) {
			ScaleChange   sc;
			XMLNode const* k = n->child (MusicalMode::xml_node_name);
			if (!k || !n->get_property (X_("tick"), sc.tick)) {
				continue;
			}
			try {
				sc.key = std::make_shared<MusicalKey> (*k);
				s.push_back (sc);
			} catch (failed_constructor const&) {
				/* a damaged entry is left out */
			}
		}
	}
	set_chords (c);
	set_scales (s);
	return 0;
}
