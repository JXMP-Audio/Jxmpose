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

#ifdef WAF_BUILD
#include "gtk2ardour-config.h"
#endif

#include <glib/gstdio.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>

#include "pbd/compose.h"
#include "pbd/error.h"
#include "pbd/file_utils.h"

#include "ardour/audiofilesource.h"
#include "ardour/audioregion.h"
#include "ardour/automation_control.h"
#include "ardour/lv2_plugin.h"
#include "ardour/plugin_insert.h"
#include "ardour/plugin_manager.h"
#include "ardour/route.h"
#include "ardour/session.h"
#include "ardour/utils.h"

#include "sampler.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;
using std::string;

static const char* const sampler_uri = "urn:jxmp:jx-smp";

PluginInfoPtr
Sampler::plugin_info ()
{
	for (auto const& i : PluginManager::instance ().lv2_plugin_info ()) {
		if (i->unique_id == sampler_uri) {
			return i;
		}
	}
	return PluginInfoPtr ();
}

bool
Sampler::is_sampler (std::shared_ptr<Plugin> p)
{
	return p && p->unique_id () == sampler_uri;
}

std::shared_ptr<PluginInsert>
Sampler::of_route (std::shared_ptr<Route> r)
{
	std::shared_ptr<PluginInsert> pi = r ? std::dynamic_pointer_cast<PluginInsert> (r->the_instrument ()) : std::shared_ptr<PluginInsert> ();
	if (pi && is_sampler (pi->plugin ())) {
		return pi;
	}
	return std::shared_ptr<PluginInsert> ();
}

bool
Sampler::load (std::shared_ptr<PluginInsert> pi, string const& path)
{
	SoundFileInfo info;
	string        err;
	if (!AudioFileSource::get_soundfile_info (path, info, err)) {
		error << string_compose (_("Sampler: cannot read \"%1\" (%2)"), path, err) << endmsg;
		return false;
	}
	std::shared_ptr<Plugin> p = pi->plugin ();
	for (auto const& d : p->get_supported_properties ()) {
		if (d.second.datatype == Variant::PATH) {
			p->set_property (d.first, Variant (Variant::PATH, path));
			/* the part that was chosen in the old sound means nothing in the new one */
			std::shared_ptr<LV2Plugin> lv2 = std::dynamic_pointer_cast<LV2Plugin> (p);
			for (const char* sym : { "start", "end", "loop_start" }) {
				const uint32_t idx = lv2 ? lv2->port_index (sym) : (uint32_t)-1;
				std::shared_ptr<AutomationControl> ac;
				if (idx != (uint32_t)-1) {
					ac = pi->automation_control (Evoral::Parameter (PluginAutomation, 0, idx));
				}
				if (ac) {
					ac->set_value (ac->normal (), PBD::Controllable::NoGroup);
				}
			}
			return true;
		}
	}
	return false;
}

bool
Sampler::load (std::shared_ptr<PluginInsert> pi, std::shared_ptr<AudioRegion> r)
{
	string const dir = Glib::build_filename (r->session ().path (), X_("samples"));
	if (g_mkdir_with_parents (dir.c_str (), 0755)) {
		error << string_compose (_("Sampler: cannot create the folder \"%1\""), dir) << endmsg;
		return false;
	}
	string const base = legalize_for_path (r->name ());
	string       path = Glib::build_filename (dir, base + ".flac");
	for (int n = 2; Glib::file_test (path, Glib::FILE_TEST_EXISTS); ++n) {
		path = Glib::build_filename (dir, string_compose ("%1-%2.flac", base, n));
	}
	if (!r->do_export (path)) {
		error << string_compose (_("Sampler: cannot write \"%1\""), path) << endmsg;
		return false;
	}
	return load (pi, path);
}
