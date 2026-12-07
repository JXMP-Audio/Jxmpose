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

/* Region > Edit > Line Up Vocals: the selected vocals follow the timing of the lead, which is the uppermost of the
 * selected tracks. What is heard on that track is the guide (so a lead picked from several takes works too).
 * The result is a new recording, the old region comes back with Undo.
 */

#include <algorithm>
#include <atomic>
#include <ctime>
#include <thread>

#include <glibmm/main.h>
#include <glibmm/timer.h>

#include "pbd/error.h"
#include "pbd/stateful_diff_command.h"

#include "ardour/analyser.h"
#include "ardour/audiofilesource.h"
#include "ardour/audioplaylist.h"
#include "ardour/audioregion.h"
#include "ardour/audiosource.h"
#include "ardour/automation_list.h"
#include "ardour/filter.h"
#include "ardour/region_factory.h"
#include "ardour/session.h"

#include "ardour_message.h"
#include "audio_region_view.h"
#include "editor.h"
#include "mouse_cursors.h"
#include "region_selection.h"
#include "time_axis_view.h"
#include "vocal_align.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;
using namespace Temporal;
using std::vector;

namespace {

const double max_shift = 0.4; ///< seconds a word may be off

/** one region that is replaced (or, see Job::heard, the new take) */
struct Piece {
	std::shared_ptr<AudioRegion> region;
	samplepos_t                  start; ///< counted from Job::origin, like all positions here
	samplecnt_t                  len;
	samplepos_t                  base;  ///< where `take` begins: up to max_shift before `start`
	vector<vector<float> >       take;
	/* result */
	vector<vector<float> >       out;
	samplepos_t                  first; ///< start of `out`
};

/** what is lined up as one: a region, several that follow each other without a gap (so that they still do
 *  afterwards), or all that is heard of a performance picked from several takes */
struct Job {
	std::shared_ptr<AudioPlaylist> playlist;
	samplepos_t                    origin; ///< timeline position of the first sample
	samplecnt_t                    total;
	bool                           heard;  ///< picked from takes: the result is a new take on top of the others
	vector<float>                  guide;
	vector<float>                  mono;
	vector<Piece>                  pieces;
	VocalAlign::Result             res;

	Job () : origin (0), total (0), heard (false) {}

	samplepos_t end () const { return origin + pieces.back ().start + pieces.back ().len; }

	void run (double sr, std::atomic<bool> const& cancel)
	{
		res = VocalAlign::align (guide, mono, sr, max_shift, &cancel);
		if (res.points.empty () || res.match < VocalAlign::least_match) {
			return;
		}
		for (auto& p : pieces) {
			const samplepos_t         n = p.take[0].size ();
			vector<VocalAlign::Point> local;
			for (auto const& q : res.points) {
				local.push_back (VocalAlign::Point (q.first - p.base, q.second - p.base));
			}
			VocalAlign::warp (p.take, sr, local, p.out, &cancel);
			if (cancel) {
				return;
			}
			/* the edges of the region move along with its first and last word */
			samplepos_t a = llrint (VocalAlign::to_out (local, p.start - p.base));
			samplepos_t b = llrint (VocalAlign::to_out (local, p.start - p.base + p.len));
			if (heard) {
				/* nothing of the takes below may show at the ends */
				a = std::min (a, p.start - p.base);
				b = std::max (b, p.start - p.base + p.len);
			}
			a = std::max ((samplepos_t) 0, std::min (n, a));
			b = std::max (a, std::min (n, b));
			for (auto& c : p.out) {
				c.erase (c.begin () + b, c.end ());
				c.erase (c.begin (), c.begin () + a);
			}
			p.first = p.base + a;
		}
	}
};

class AlignFilter : public ARDOUR::Filter
{
public:
	AlignFilter (Session& s, Job const& j, Piece const& p) : ARDOUR::Filter (s), _job (j), _piece (p) {}

	int run (std::shared_ptr<Region> region, Progress*)
	{
		const samplecnt_t len = _piece.out[0].size ();
		SourceList        nsrcs;
		int               ret = make_new_sources (region, nsrcs, "");

		for (size_t c = 0; ret == 0 && c < nsrcs.size (); ++c) {
			std::shared_ptr<AudioSource> as = std::dynamic_pointer_cast<AudioSource> (nsrcs[c]);
			for (samplepos_t pos = 0; pos < len; pos += 65536) {
				const samplecnt_t n = std::min ((samplecnt_t) 65536, len - pos);
				if (!as || as->write (&_piece.out[c][pos], n) != n) {
					error << _("Line Up Vocals: could not write the new audio") << endmsg;
					ret = -1;
					break;
				}
			}
		}
		if (ret == 0) {
			ret = _job.heard ? finish_plain (region, nsrcs, len) : finish (region, nsrcs, region->name ());
		}
		if (ret) {
			for (auto& s : nsrcs) {
				s->mark_for_remove ();
			}
			return ret;
		}

		if (_job.heard) {
			return 0;
		}

		std::shared_ptr<AudioRegion> nr = std::dynamic_pointer_cast<AudioRegion> (results.front ());
		nr->set_length (timecnt_t (len, nr->position ()));
		/* a recording of its own: Edit Notes must not look for the place in the old one */
		nr->set_ancestral_data (timepos_t (Temporal::AudioTime), timecnt_t (Temporal::AudioTime), 1.f, 1.f);

		/* the volume curve belongs to the words */
		std::shared_ptr<AutomationList> from = _piece.region->envelope ();
		std::shared_ptr<AutomationList> to   = nr->envelope ();
		to->freeze ();
		to->clear ();
		for (auto const& e : *from) {
			const double at = VocalAlign::to_out (_job.res.points, _piece.start + e->when.samples ()) - _piece.first;
			to->fast_simple_add (timepos_t (std::max ((samplepos_t) 0, std::min (len, (samplepos_t) llrint (at)))), e->value);
		}
		to->thaw ();
		return 0;
	}

private:
	/** like finish (), but gain, fades and effects of the parts are in the audio already: a region without any */
	int finish_plain (std::shared_ptr<Region> region, SourceList& nsrcs, samplecnt_t len)
	{
		time_t     now = time (0);
		struct tm* tm  = localtime (&now);
		for (auto& s : nsrcs) {
			std::shared_ptr<AudioFileSource> afs = std::dynamic_pointer_cast<AudioFileSource> (s);
			if (afs) {
				afs->done_with_peakfile_writes ();
				afs->update_header (_job.origin + _piece.first, *tm, now);
				afs->mark_immutable ();
			}
			Analyser::queue_source_for_analysis (s, false);
		}
		PropertyList plist;
		plist.add (Properties::start, timepos_t (Temporal::AudioTime));
		plist.add (Properties::length, timecnt_t (len, timepos_t (Temporal::AudioTime)));
		plist.add (Properties::name, RegionFactory::new_region_name (region->name ()));
		plist.add (Properties::whole_file, true);
		results.assign (1, RegionFactory::create (nsrcs, plist));
		return results.front () ? 0 : -1;
	}

	Job const&   _job;
	Piece const& _piece;
};

/** what is heard of the playlist, one channel */
void
read_heard (std::shared_ptr<AudioPlaylist> pl, samplepos_t from, samplecnt_t cnt, uint32_t channel, vector<float>& out)
{
	const samplecnt_t chunk = 65536;
	vector<float>     mix (chunk), gain (chunk);
	out.assign (cnt, 0.f);
	for (samplepos_t pos = 0; pos < cnt; pos += chunk) {
		const samplecnt_t n = std::min (chunk, cnt - pos);
		pl->read (&out[pos], &mix[0], &gain[0], timepos_t (from + pos), timecnt_t (n, timepos_t (from + pos)), channel);
	}
}

uint32_t
channels_of (std::shared_ptr<AudioRegion> r)
{
	return r->sources ().size ();
}

/** The regions that overlap or touch `r`, directly or through others, when parts of takes were picked there.
 *  `best` is the one with the most channels, a picked part if possible (the new take is named after it). */
bool
picked_performance (std::shared_ptr<AudioPlaylist> pl, std::shared_ptr<AudioRegion> r, samplepos_t& start, samplepos_t& end, std::shared_ptr<AudioRegion>& best)
{
	const std::shared_ptr<RegionList> all = pl->region_list (); /* a copy made for us */
	start = r->position_sample ();
	end   = start + r->length_samples ();
	best  = r;
	bool picked = r->comp ();
	for (bool more = true; more;) {
		more = false;
		for (auto const& o : *all) {
			const samplepos_t a = o->position_sample ();
			const samplepos_t b = a + o->length_samples ();
			if (a > end || b < start) {
				continue;
			}
			picked |= o->comp ();
			std::shared_ptr<AudioRegion> ao = std::dynamic_pointer_cast<AudioRegion> (o);
			if (ao && (channels_of (ao) > channels_of (best) || (channels_of (ao) == channels_of (best) && ao->comp () && !best->comp ()))) {
				best = ao;
			}
			if (a < start || b > end) {
				start = std::min (start, a);
				end   = std::max (end, b);
				more  = true;
			}
		}
	}
	return picked;
}

} // namespace

void
Editor::align_vocals ()
{
	if (!_session) {
		return;
	}

	RegionSelection rs = get_regions_from_selection_and_entered ();

	TimeAxisView* lead = 0;
	for (auto const& rv : rs) {
		TimeAxisView* tv = &rv->get_time_axis_view ();
		if (dynamic_cast<AudioRegionView*> (rv) && (!lead || tv->order () < lead->order ())) {
			lead = tv;
		}
	}

	const samplecnt_t              sr   = _session->sample_rate ();
	const samplecnt_t              pad  = (samplecnt_t) (max_shift * sr);
	const samplecnt_t              join = sr / 20;
	std::shared_ptr<AudioPlaylist> guide;
	vector<std::shared_ptr<AudioRegion> > todo;
	std::string                    locked;

	for (auto const& rv : rs) {
		if (&rv->get_time_axis_view () == lead && dynamic_cast<AudioRegionView*> (rv)) {
			guide = std::dynamic_pointer_cast<AudioPlaylist> (rv->region ()->playlist ());
		}
	}
	for (auto const& rv : rs) {
		std::shared_ptr<AudioRegion> ar = std::dynamic_pointer_cast<AudioRegion> (rv->region ());
		if (!ar || !ar->playlist () || &rv->get_time_axis_view () == lead || ar->playlist () == guide) {
			continue;
		}
		if (ar->locked () || ar->position_locked () || ar->video_locked ()) {
			locked += "\n" + ar->name ();
			continue;
		}
		todo.push_back (ar);
	}
	std::sort (todo.begin (), todo.end (), [] (std::shared_ptr<AudioRegion> const& a, std::shared_ptr<AudioRegion> const& b) {
		return a->position_sample () < b->position_sample ();
	});

	vector<Job> jobs;
	for (auto const& ar : todo) {
		std::shared_ptr<AudioPlaylist> pl = std::dynamic_pointer_cast<AudioPlaylist> (ar->playlist ());
		Piece p;
		p.first             = 0;
		samplepos_t start   = 0;
		samplepos_t end     = 0;
		const bool  heard   = picked_performance (pl, ar, start, end, p.region);
		bool        known   = false;
		if (!heard) {
			p.region = ar;
			start    = ar->position_sample ();
			end      = start + ar->length_samples ();
		}
		p.len = end - start;
		for (auto& j : jobs) {
			if (j.playlist != pl || j.heard != heard) {
				continue;
			}
			if (heard && start < j.end () && j.origin < end) {
				known = true; /* another part of the same performance */
				break;
			}
			if (!heard && std::llabs (start - j.end ()) <= join) {
				p.start = start - j.origin;
				j.pieces.push_back (p);
				known = true;
				break;
			}
		}
		if (!known) {
			Job j;
			j.playlist = pl;
			j.heard    = heard;
			p.start    = std::min (pad, start);
			j.origin   = start - p.start;
			j.pieces.push_back (p);
			jobs.push_back (j);
		}
	}

	if (!guide || jobs.empty ()) {
		std::string text = _("Select the lead vocal and the vocals that should be sung together with it, each on its own track.\n\nThe uppermost track is the lead: it stays as it is, the others follow its timing.");
		if (!locked.empty ()) {
			text = _("These are locked, unlock them first:\n") + locked;
		}
		ArdourMessageDialog msg (text);
		msg.set_title (_("Line Up Vocals"));
		msg.run ();
		return;
	}

	/* reading needs the tempo map of this thread and is quick, the rest is done in a worker */
	{
		CursorRAII    cr (*this, _cursors->wait);
		vector<float> buf;
		uint32_t      channels = 1;
		const std::shared_ptr<RegionList> in_guide = guide->region_list (); /* (a copy made for us) */
		for (auto const& r : *in_guide) {
			channels = std::max (channels, (uint32_t) r->sources ().size ());
		}
		for (auto& j : jobs) {
			j.total = j.end () - j.origin + pad;
			j.guide.assign (j.total, 0.f);
			j.mono.assign (j.total, 0.f);
			for (uint32_t c = 0; c < channels; ++c) {
				read_heard (guide, j.origin, j.total, c, buf);
				for (samplepos_t i = 0; i < j.total; ++i) {
					j.guide[i] += buf[i] / channels;
				}
			}
			for (auto& p : j.pieces) {
				p.base = std::max ((samplepos_t) 0, p.start - pad);
				const samplecnt_t lead_in = p.start - p.base;
				p.take.assign (channels_of (p.region), vector<float> (lead_in + p.len + pad, 0.f));
				for (size_t c = 0; c < p.take.size (); ++c) {
					if (j.heard) {
						read_heard (j.playlist, j.origin + p.start, p.len, c, buf);
						std::copy (buf.begin (), buf.end (), p.take[c].begin () + lead_in);
					} else {
						for (samplepos_t pos = 0; pos < p.len; pos += 65536) {
							p.region->read (&p.take[c][lead_in + pos], pos, std::min ((samplecnt_t) 65536, p.len - pos), c);
						}
					}
					for (samplepos_t i = 0; i < p.len; ++i) {
						j.mono[p.start + i] += p.take[c][lead_in + i] / p.take.size ();
					}
				}
			}
		}
	}

	std::atomic<bool> cancel (false);
	std::atomic<bool> done (false);
	std::thread       worker ([&] () {
		for (auto& j : jobs) {
			if (!cancel) {
				j.run (sr, cancel);
			}
		}
		done = true;
	});

	for (int i = 0; i < 25 && !done; ++i) {
		Glib::usleep (20000);
	}
	if (!done) {
		ArdourMessageDialog wait (_("Lining up the vocals..."), false, Gtk::MESSAGE_INFO, Gtk::BUTTONS_CANCEL, true);
		wait.set_title (_("Line Up Vocals"));
		sigc::connection t = Glib::signal_timeout ().connect ([&] () {
			if (done) {
				wait.response (Gtk::RESPONSE_OK);
			}
			return !done;
		}, 50);
		if (wait.run () != Gtk::RESPONSE_OK) {
			cancel = true;
		}
		t.disconnect ();
	}
	worker.join ();
	if (cancel) {
		return;
	}

	std::string other;
	bool        in_command = false;
	for (auto& j : jobs) {
		/* all new regions first: nothing is changed when one of them cannot be written */
		vector<std::shared_ptr<Region> > made;
		for (auto const& p : j.pieces) {
			if (p.out.empty () || p.out[0].empty ()) {
				other += "\n" + p.region->name ();
				continue;
			}
			AlignFilter f (*_session, j, p);
			if (f.run (p.region, 0) == 0) {
				made.push_back (f.results.front ());
			}
		}
		if (made.size () != j.pieces.size ()) {
			continue;
		}
		if (!in_command) {
			begin_reversible_command (_("line up vocals"));
			in_command = true;
		}
		std::shared_ptr<AudioPlaylist> pl = j.playlist;
		pl->clear_changes ();
		pl->clear_owned_changes ();
		pl->freeze ();
		for (size_t i = 0; i < made.size (); ++i) {
			Piece const&    p = j.pieces[i];
			const timepos_t at (j.origin + p.first);
			if (j.heard) {
				pl->comp_clear (timepos_t (j.origin + p.start), timepos_t (j.origin + p.start + p.len));
				pl->add_region (made[i], at);
			} else {
				pl->replace_region (p.region, made[i], at);
			}
		}
		pl->thaw ();
		vector<Command*> cmds;
		pl->rdiff (cmds);
		_session->add_commands (cmds);
		_session->add_command (new StatefulDiffCommand (pl));
	}
	if (in_command) {
		commit_reversible_command ();
	}

	std::string text;
	if (!other.empty ()) {
		text = _("These do not sing the same words as the lead at the same time, so they were left as they are:\n") + other;
	}
	if (!locked.empty ()) {
		text += (text.empty () ? "" : "\n\n") + std::string (_("These are locked and were left as they are:\n")) + locked;
	}
	if (!text.empty ()) {
		ArdourMessageDialog msg (text);
		msg.set_title (_("Line Up Vocals"));
		msg.run ();
	}
}
