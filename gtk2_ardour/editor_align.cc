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
#include <thread>

#include <glibmm/main.h>
#include <glibmm/timer.h>

#include "pbd/error.h"
#include "pbd/stateful_diff_command.h"

#include "ardour/audioplaylist.h"
#include "ardour/audioregion.h"
#include "ardour/audiosource.h"
#include "ardour/automation_list.h"
#include "ardour/filter.h"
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

struct Job {
	std::shared_ptr<AudioRegion> region;
	samplepos_t                  position; ///< of the region
	samplepos_t                  origin;   ///< timeline position of the first sample of guide and take
	samplecnt_t                  before;   ///< samples in front of the region
	samplecnt_t                  len;      ///< of the region
	vector<float>                guide;
	vector<vector<float> >       take;
	/* result */
	VocalAlign::Result           res;
	vector<vector<float> >       out;      ///< from `first` on
	samplepos_t                  first;    ///< position of the new region, counted from `origin`

	void run (double sr, std::atomic<bool> const& cancel)
	{
		vector<float> mono (take[0].size (), 0.f);
		for (auto const& c : take) {
			for (size_t i = 0; i < c.size (); ++i) {
				mono[i] += c[i] / take.size ();
			}
		}
		res = VocalAlign::align (guide, mono, sr, max_shift, &cancel);
		if (cancel || res.points.empty () || res.match < VocalAlign::least_match) {
			return;
		}
		VocalAlign::warp (take, sr, res.points, out, &cancel);
		if (cancel) {
			return;
		}
		/* the edges of the region move along with its first and last word */
		const samplepos_t end = mono.size ();
		first                 = std::max ((samplepos_t) 0, std::min (end, (samplepos_t) llrint (VocalAlign::to_out (res.points, before))));
		const samplepos_t last = std::max (first, std::min (end, (samplepos_t) llrint (VocalAlign::to_out (res.points, before + len))));
		for (auto& c : out) {
			c.erase (c.begin () + last, c.end ());
			c.erase (c.begin (), c.begin () + first);
		}
	}
};

class AlignFilter : public ARDOUR::Filter
{
public:
	AlignFilter (Session& s, Job const& j) : ARDOUR::Filter (s), _job (j) {}

	int run (std::shared_ptr<Region> region, Progress*)
	{
		const samplecnt_t len = _job.out[0].size ();
		SourceList        nsrcs;
		int               ret = make_new_sources (region, nsrcs, "");

		for (size_t c = 0; ret == 0 && c < nsrcs.size (); ++c) {
			std::shared_ptr<AudioSource> as = std::dynamic_pointer_cast<AudioSource> (nsrcs[c]);
			for (samplepos_t pos = 0; pos < len; pos += 65536) {
				const samplecnt_t n = std::min ((samplecnt_t) 65536, len - pos);
				if (!as || as->write (&_job.out[c][pos], n) != n) {
					error << _("Line Up Vocals: could not write the new audio") << endmsg;
					ret = -1;
					break;
				}
			}
		}
		if (ret == 0) {
			ret = finish (region, nsrcs, region->name ());
		}
		if (ret) {
			for (auto& s : nsrcs) {
				s->mark_for_remove ();
			}
			return ret;
		}

		std::shared_ptr<AudioRegion> nr = std::dynamic_pointer_cast<AudioRegion> (results.front ());
		nr->set_length (timecnt_t (len, nr->position ()));

		/* the volume curve belongs to the words */
		std::shared_ptr<AutomationList> from = _job.region->envelope ();
		std::shared_ptr<AutomationList> to   = nr->envelope ();
		to->freeze ();
		to->clear ();
		for (auto const& e : *from) {
			const double at = VocalAlign::to_out (_job.res.points, _job.before + e->when.samples ()) - _job.first;
			to->fast_simple_add (timepos_t (std::max ((samplepos_t) 0, std::min (len, (samplepos_t) llrint (at)))), e->value);
		}
		to->thaw ();
		return 0;
	}

private:
	Job const& _job;
};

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

	const samplecnt_t            sr  = _session->sample_rate ();
	const samplecnt_t            pad = (samplecnt_t) (max_shift * sr);
	std::shared_ptr<AudioPlaylist> guide;
	vector<Job>                  jobs;

	for (auto const& rv : rs) {
		if (&rv->get_time_axis_view () == lead) {
			guide = std::dynamic_pointer_cast<AudioPlaylist> (rv->region ()->playlist ());
		}
	}
	for (auto const& rv : rs) {
		std::shared_ptr<AudioRegion> ar = std::dynamic_pointer_cast<AudioRegion> (rv->region ());
		if (!ar || !ar->playlist () || &rv->get_time_axis_view () == lead || ar->playlist () == guide || ar->locked () || ar->position_locked ()) {
			continue;
		}
		Job j;
		j.region   = ar;
		j.position = ar->position_sample ();
		j.before   = std::min (pad, j.position);
		j.origin   = j.position - j.before;
		j.len      = ar->length_samples ();
		j.first    = 0;
		jobs.push_back (j);
	}

	if (!guide || jobs.empty ()) {
		ArdourMessageDialog msg (_("Select the lead vocal and the vocals that should be sung together with it, each on its own track.\n\nThe uppermost track is the lead: it stays as it is, the others follow its timing."));
		msg.set_title (_("Line Up Vocals"));
		msg.run ();
		return;
	}

	/* reading needs the tempo map of this thread and is quick, the rest is done in a worker */
	{
		CursorRAII    cr (*this, _cursors->wait);
		const samplecnt_t chunk = 65536;
		vector<float> buf (chunk), mix (chunk), gain (chunk);
		uint32_t      channels = 1;
		const std::shared_ptr<RegionList> in_guide = guide->region_list (); /* (a copy made for us) */
		for (auto const& r : *in_guide) {
			channels = std::max (channels, (uint32_t) r->sources ().size ());
		}
		for (auto& j : jobs) {
			const samplecnt_t total = j.before + j.len + pad;
			j.guide.assign (total, 0.f);
			for (uint32_t c = 0; c < channels; ++c) {
				for (samplepos_t pos = 0; pos < total; pos += chunk) {
					const samplecnt_t n = std::min (chunk, total - pos);
					std::fill (buf.begin (), buf.end (), 0.f);
					guide->read (&buf[0], &mix[0], &gain[0], timepos_t (j.origin + pos), timecnt_t (n, timepos_t (j.origin + pos)), c);
					for (samplecnt_t i = 0; i < n; ++i) {
						j.guide[pos + i] += buf[i] / channels;
					}
				}
			}
			j.take.assign (j.region->n_channels (), vector<float> (total, 0.f));
			for (size_t c = 0; c < j.take.size (); ++c) {
				for (samplepos_t pos = 0; pos < j.len; pos += chunk) {
					j.region->read (&j.take[c][j.before + pos], pos, std::min (chunk, j.len - pos), c);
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
		std::shared_ptr<Playlist> pl = j.region->playlist ();
		if (!pl) {
			continue;
		}
		if (j.out.empty () || j.out[0].empty ()) {
			other += "\n" + j.region->name ();
			continue;
		}
		AlignFilter f (*_session, j);
		if (f.run (j.region, 0)) {
			continue;
		}
		if (!in_command) {
			begin_reversible_command (_("line up vocals"));
			in_command = true;
		}
		pl->clear_changes ();
		pl->clear_owned_changes ();
		pl->freeze ();
		pl->replace_region (j.region, f.results.front (), timepos_t (j.origin + j.first));
		pl->thaw ();
		vector<Command*> cmds;
		pl->rdiff (cmds);
		_session->add_commands (cmds);
		_session->add_command (new StatefulDiffCommand (pl));
	}
	if (in_command) {
		commit_reversible_command ();
	}

	if (!other.empty ()) {
		ArdourMessageDialog msg (_("These do not sing the same words as the lead at the same time, so they were left as they are:\n") + other);
		msg.set_title (_("Line Up Vocals"));
		msg.run ();
	}
}
