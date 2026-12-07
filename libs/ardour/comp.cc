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

/* Comping: one good performance out of several takes.
 *
 * The takes are ordinary regions on top of each other and are never cut. The
 * parts that were picked are copies of them (Region::comp ()), which
 * Playlist::relayer () keeps together on one layer above all takes. Where
 * nothing is picked, the topmost take is heard, as always.
 */

#include <algorithm>
#include <set>
#include <vector>

#include "ardour/audioplaylist.h"
#include "ardour/audioregion.h"
#include "ardour/region_factory.h"
#include "ardour/session.h"

using namespace ARDOUR;
using namespace PBD;
using namespace Temporal;

namespace {

/** A part of the comp. Two parts can have the same region (it was divided) */
struct Part {
	Part (std::shared_ptr<Region> r, samplepos_t s, samplepos_t e, bool p = false)
		: region (r), start (s), end (e), picked (p) {}

	std::shared_ptr<Region> region;
	samplepos_t             start;
	samplepos_t             end;
	bool                    picked; ///< region is the take, not yet a copy of it
};

typedef std::vector<Part> Parts;

bool
earlier (Part const& a, Part const& b)
{
	return a.start < b.start;
}

/** Free start .. end, what was there is cut or divided */
void
free_range (Parts& parts, samplepos_t start, samplepos_t end)
{
	Parts left;
	for (auto const& p : parts) {
		if (p.end <= start || p.start >= end) {
			left.push_back (p);
			continue;
		}
		if (p.start < start) {
			left.push_back (Part (p.region, p.start, start, p.picked));
		}
		if (p.end > end) {
			left.push_back (Part (p.region, end, p.end, p.picked));
		}
	}
	parts.swap (left);
}

float
gain_of (std::shared_ptr<Region> r)
{
	std::shared_ptr<AudioRegion> ar = std::dynamic_pointer_cast<AudioRegion> (r);
	return ar ? ar->scale_amplitude () : 1.f;
}

} // namespace

/** @return true if both play the same recording at the same place */
bool
AudioPlaylist::same_take (std::shared_ptr<const Region> a, std::shared_ptr<const Region> b)
{
	return a->sources ().size () == b->sources ().size ()
	       && a->source (0) == b->source (0)
	       && a->position_sample () - a->start_sample () == b->position_sample () - b->start_sample ();
}

/** @return true if @p r is a take and there is another one to choose from */
bool
AudioPlaylist::is_comp_take (std::shared_ptr<const Region> r) const
{
	if (r->comp ()) {
		return false;
	}

	RegionReadLock rlock (this);
	for (auto const& o : regions) {
		if (o != r && !o->comp () && o->position_sample () < r->position_sample () + r->length_samples ()
		    && r->position_sample () < o->position_sample () + o->length_samples ()) {
			return true;
		}
	}
	return false;
}

/** @return true if @p r is heard at @p pos, itself or as the picked part */
bool
AudioPlaylist::take_is_heard_at (std::shared_ptr<Region> r, timepos_t const& pos)
{
	if (!r->comp ()) {
		std::shared_ptr<Region> part;
		samplepos_t const       s = pos.samples ();
		{
			RegionReadLock rlock (this);
			/* sorted by position; the later part is heard where two meet */
			for (auto const& o : regions) {
				if (o->comp () && !o->muted () && o->position_sample () <= s && s < o->position_sample () + o->length_samples ()) {
					part = o;
				}
			}
		}
		if (part) {
			return same_take (part, r);
		}
	}
	return region_is_audible_at (r, pos);
}

void
AudioPlaylist::comp_pick (std::shared_ptr<Region> take, timepos_t const& start, timepos_t const& end)
{
	samplepos_t const first = take->position_sample ();
	samplepos_t const last  = first + take->length_samples ();

	comp_modify (take, std::max (first, start.samples ()), std::min (last, end.samples ()));
}

bool
AudioPlaylist::comp_clear (timepos_t const& start, timepos_t const& end)
{
	bool any = false;
	{
		RegionReadLock rlock (this);
		for (auto const& r : regions) {
			any |= r->comp () && r->position () < end && start < r->end_position ();
		}
	}
	if (!any) {
		return false;
	}
	comp_modify (std::shared_ptr<Region> (), start.samples (), end.samples ());
	return true;
}

void
AudioPlaylist::comp_modify (std::shared_ptr<Region> take, samplepos_t start, samplepos_t end)
{
	/* Where two parts meet, the later one fades in on top of the earlier
	 * one, which goes on below it until the fade is done. So only these two
	 * are heard, not the take at the bottom. (AudioRegion::body_range ()
	 * leaves out the fade-out, which has at least 64 samples.)
	 *
	 * The fades are linear: a take can go on as itself (a part of it next to
	 * where it is heard anyway), an equal power fade would be a bump there. */
	samplecnt_t const fade  = std::max<samplecnt_t> (64, _session.nominal_sample_rate () / 100);
	samplecnt_t const below = fade + 128;
	samplecnt_t const least = 2 * below; ///< the shortest part

	RegionWriteLock rlock (this);

	/* the parts as they are heard */
	Parts parts;
	for (auto const& r : regions) {
		if (r->comp ()) {
			samplepos_t const s = r->position_sample ();
			samplepos_t const e = s + r->length_samples ();
			free_range (parts, s, e);
			parts.push_back (Part (r, s, e));
		}
	}

	if (!take && parts.empty ()) {
		return;
	}

	/* what an earlier part has below a later one is no part of its own */
	parts.erase (std::remove_if (parts.begin (), parts.end (), [&] (Part const& p) {
		return p.start != p.region->position_sample () && p.end - p.start < least;
	}), parts.end ());

	if (take) {
		/* leave no slivers next to the new part */
		samplepos_t const first = take->position_sample ();
		samplepos_t const last  = first + take->length_samples ();
		samplepos_t       s     = start;
		samplepos_t       e     = end;
		for (auto const& p : parts) {
			for (samplepos_t edge : { p.start, p.end }) {
				if (edge >= first && std::abs (edge - start) < least) {
					s = edge;
				}
				if (edge <= last && std::abs (edge - end) < least) {
					e = edge;
				}
			}
		}
		start = s;
		end   = e;
		if (end - start < least) {
			return;
		}
	} else if (end <= start) {
		return;
	}

	free_range (parts, start, end);
	if (take) {
		parts.push_back (Part (take, start, end, true));
	}
	std::sort (parts.begin (), parts.end (), earlier);

	/* more of the same take next to it: one longer part */
	for (size_t i = 0; i + 1 < parts.size ();) {
		Part& a = parts[i];
		Part& b = parts[i + 1];
		if (a.end == b.start && (a.picked || b.picked) && same_take (a.region, b.region) && gain_of (a.region) == gain_of (b.region)) {
			if (a.picked) {
				a.region = b.region;
				a.picked = b.picked;
			}
			a.end = b.end;
			parts.erase (parts.begin () + i + 1);
			/* the merged part can go on to the right, too */
			if (i + 1 < parts.size () && parts[i + 1].start == a.end && parts[i + 1].region == a.region) {
				a.end = parts[i + 1].end;
				parts.erase (parts.begin () + i + 1);
			}
		} else {
			++i;
		}
	}

	/* new regions first: they are made from regions that are trimmed below */
	std::set<std::shared_ptr<Region>> used;
	std::set<std::shared_ptr<Region>> made;
	for (auto& p : parts) {
		if (!p.picked && used.insert (p.region).second) {
			continue;
		}

		std::shared_ptr<Region> from = p.region;
		timecnt_t const         offset (timecnt_t::from_samples (p.start - from->position_sample ()));
		std::string             name;
		RegionFactory::region_name (name, from->name (), false);

		PropertyList plist (from->derive_properties ());
		plist.add (Properties::start, from->start () + offset);
		plist.add (Properties::length, timecnt_t (p.end - p.start, timepos_t (p.start)));
		plist.add (Properties::name, name);
		plist.add (Properties::automatic, true);
		plist.add (Properties::right_of_split, false);
		plist.add (Properties::comp, true);

		p.region = RegionFactory::create (from, offset, plist, true, &rlock.thawlist);
		p.picked = false;
		add_region_internal (p.region, timepos_t (p.start), rlock.thawlist);
		used.insert (p.region);
		made.insert (p.region);
	}

	RegionList const copy (regions.rlist ());
	for (auto const& r : copy) {
		if (r->comp () && used.find (r) == used.end ()) {
			remove_region_internal (r, rlock.thawlist);
		}
	}

	for (size_t i = 0; i < parts.size (); ++i) {
		Part const&                  p      = parts[i];
		bool const                   joined = i + 1 < parts.size () && parts[i + 1].start == p.end;
		std::shared_ptr<AudioRegion> ar     = std::dynamic_pointer_cast<AudioRegion> (p.region);
		samplepos_t const            s      = ar->position_sample ();
		samplepos_t const            e      = s + ar->length_samples ();
		samplepos_t const            to     = p.end + (joined ? below : 0);
		bool const                   is_new = made.find (p.region) != made.end ();

		if (!is_new && s == p.start && e == to) {
			continue; /* as it was, with the fades the user may have set */
		}

		rlock.thawlist.add (ar);
		ar->trim_to (timepos_t (p.start), timecnt_t (to - p.start, timepos_t (p.start)));

		if (is_new || s != p.start) {
			ar->set_fade_in_active (true);
			ar->set_fade_in (FadeLinear, fade);
		}
		if (is_new || e != to) {
			ar->set_fade_out_active (true);
			ar->set_fade_out (FadeLinear, joined ? 64 : fade);
		}
	}

	relayer ();
}
