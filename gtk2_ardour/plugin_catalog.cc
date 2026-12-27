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
#include <map>

#include "pbd/compose.h"

#include "ardour/amp.h"
#include "ardour/chord_player.h"
#include "ardour/plugin_insert.h"
#include "ardour/plugin_manager.h"
#include "ardour/rc_configuration.h"
#include "ardour/route.h"
#include "ardour/session.h"
#include "ardour/utils.h"

#include "plugin_catalog.h"
#include "search_words.h"
#include "ui_config.h"

#include "pbd/i18n.h"

using namespace ARDOUR;

namespace {

/** all plugins that may be offered */
std::vector<PluginInfoPtr>
usable ()
{
	PluginManager&             mgr (PluginManager::instance ());
	std::vector<PluginInfoPtr> rv;

	auto collect = [&] (PluginInfoList const& src) {
		for (auto const& p : src) {
			PluginManager::PluginStatusType const st = mgr.get_status (p);
			if (st == PluginManager::Hidden || st == PluginManager::Concealed || p->is_internal ()) {
				continue;
			}
			rv.push_back (p);
		}
	};

#ifdef VST3_SUPPORT
	collect (mgr.vst3_plugin_info ());
#endif
#ifdef WINDOWS_VST_SUPPORT
	collect (mgr.windows_vst_plugin_info ());
#endif
#ifdef LXVST_SUPPORT
	collect (mgr.lxvst_plugin_info ());
#endif
#ifdef MACVST_SUPPORT
	collect (mgr.mac_vst_plugin_info ());
#endif
#ifdef AUDIOUNIT_SUPPORT
	collect (mgr.au_plugin_info ());
#endif
	collect (mgr.lv2_plugin_info ());
	collect (mgr.ladspa_plugin_info ());
	collect (mgr.lua_plugin_info ());

	return rv;
}

bool
of_kind (PluginInfoPtr const& p, PluginCatalog::Kind k)
{
	return k == PluginCatalog::Everything || p->is_instrument () == (k == PluginCatalog::Instruments);
}

bool
by_name (PluginInfoPtr const& a, PluginInfoPtr const& b)
{
	int const c = cmp_nocase_utf8 (a->name, b->name);
	return c == 0 ? a->type < b->type : c < 0;
}

int64_t
last_used (PluginInfoPtr const& p)
{
	int64_t  lru       = 0;
	uint64_t use_count = 0;
	return PluginManager::instance ().stats (p, lru, use_count) ? lru : 0;
}

size_t
max_recent ()
{
	return std::max (1, UIConfiguration::instance ().get_max_plugin_recent ());
}

} // namespace

sigc::signal<void> PluginCatalog::Release;

bool
PluginCatalog::is_builtin (PluginInfoPtr const& p)
{
	/* the makers of libs/plugins; their VST3 plugins are installed separately */
	return p->type == LV2 && (p->creator == "Ardour Community" || p->creator == "JXMP Audio");
}

std::string
PluginCatalog::maker (PluginInfoPtr const& p)
{
	if (is_builtin (p) && p->creator == "Ardour Community") {
		return X_("ACE");
	}
	if (p->creator.empty () || p->creator == "Unknown") {
		return _("Unknown maker");
	}
	return p->creator;
}

std::string
PluginCatalog::display_name (PluginInfoPtr const& p)
{
	std::string suffix;

	if (p->multichannel_name_ambiguity) {
		uint32_t const n_outs = p->max_configurable_outputs ();
		if (n_outs > 2) {
			suffix = string_compose (p->reconfigurable_io () ? _(u8"\u2264 %1 outs") : _("%1 outs"), n_outs);
		} else if (n_outs == 2) {
			suffix = _("stereo");
		}
	}
	if (p->plugintype_name_ambiguity) {
		suffix += (suffix.empty () ? "" : ", ") + PluginManager::plugin_type_name (p->type);
	}
	return suffix.empty () ? p->name : p->name + " (" + suffix + ")";
}

std::string
PluginCatalog::kind_name (Kind k)
{
	switch (k) {
		case Effects:
			return _("Effects");
		case Instruments:
			return _("Instruments");
		case Everything:
			break;
	}
	return _("All");
}

std::string
PluginCatalog::group_name (Filter const& f)
{
	switch (f.group) {
		case BuiltIn:
			return _("Built-in");
		case Favorites:
			return _("Favorites");
		case Recent:
			return _("Recent");
		case Maker:
			return f.maker;
		case AllPlugins:
			break;
	}
	return _("All plugins");
}

std::vector<PluginInfoPtr>
PluginCatalog::list (Filter const& f)
{
	std::vector<PluginInfoPtr> rv;
	bool const                 searching = f.search.find_first_not_of (" \t") != std::string::npos;

	for (auto const& p : usable ()) {
		if (!of_kind (p, f.kind)) {
			continue;
		}
		bool show = true;
		if (searching) {
			show = search_words_match (p->name + " " + maker (p) + " " + p->creator + " " + p->category + " " + PluginManager::instance ().get_tags_as_string (p), f.search);
		} else {
			switch (f.group) {
				case BuiltIn:
					show = is_builtin (p);
					break;
				case Favorites:
					show = is_favorite (p);
					break;
				case Recent:
					show = last_used (p) > 0;
					break;
				case Maker:
					show = maker (p) == f.maker;
					break;
				case AllPlugins:
					break;
			}
		}
		if (show) {
			rv.push_back (p);
		}
	}

	if (!searching && f.group == Recent) {
		std::stable_sort (rv.begin (), rv.end (), [] (PluginInfoPtr const& a, PluginInfoPtr const& b) { return last_used (a) > last_used (b); });
		rv.resize (std::min (rv.size (), max_recent ()));
	} else {
		std::sort (rv.begin (), rv.end (), by_name);
	}
	return rv;
}

std::vector<PluginCatalog::GroupCount>
PluginCatalog::groups (Kind k)
{
	size_t builtin = 0, favorites = 0, recent = 0, all = 0;

	auto const less = [] (std::string const& a, std::string const& b) {
		int const c = cmp_nocase_utf8 (a, b);
		return c == 0 ? a < b : c < 0;
	};
	std::map<std::string, size_t, bool (*) (std::string const&, std::string const&)> by_maker (less);

	for (auto const& p : usable ()) {
		if (!of_kind (p, k)) {
			continue;
		}
		++all;
		builtin += is_builtin (p) ? 1 : 0;
		favorites += is_favorite (p) ? 1 : 0;
		recent += last_used (p) > 0 ? 1 : 0;
		++by_maker[maker (p)];
	}

	std::vector<GroupCount> rv;
	rv.push_back (GroupCount (Filter (k, BuiltIn), builtin));
	rv.push_back (GroupCount (Filter (k, Favorites), favorites));
	rv.push_back (GroupCount (Filter (k, Recent), std::min (recent, max_recent ())));
	rv.push_back (GroupCount (Filter (k, AllPlugins), all));
	for (auto const& m : by_maker) {
		Filter f (k, Maker);
		f.maker = m.first;
		rv.push_back (GroupCount (f, m.second));
	}
	return rv;
}

PluginInfoPtr
PluginCatalog::find (PluginType t, std::string const& unique_id)
{
	for (auto const& p : usable ()) {
		if (p->type == t && p->unique_id == unique_id) {
			return p;
		}
	}
	return PluginInfoPtr ();
}

PluginInfoPtr
PluginCatalog::default_instrument ()
{
	PluginInfoPtr rv;
	for (auto const& p : list (Filter (Instruments, AllPlugins))) {
		if (p->unique_id == "http://gareus.org/oss/lv2/gmsynth") {
			return p;
		}
		if (!rv || p->unique_id == "https://community.ardour.org/node/7596") {
			rv = p;
		}
	}
	return rv;
}

bool
PluginCatalog::is_favorite (PluginInfoPtr const& p)
{
	return PluginManager::instance ().get_status (p) == PluginManager::Favorite;
}

void
PluginCatalog::set_favorite (PluginInfoPtr const& p, bool yn)
{
	PluginManager& mgr (PluginManager::instance ());
	mgr.set_status (p->type, p->unique_id, yn ? PluginManager::Favorite : PluginManager::Normal);
	mgr.save_statuses ();
}

/** @return the index of the first place of an instrument: 0, or behind the chord players that play it */
static int
instrument_index (std::shared_ptr<Route> r)
{
	std::shared_ptr<Processor> const instrument = r->the_instrument ();
	int                              index      = 0;
	int                              rv         = 0;
	std::shared_ptr<Processor>       p;
	/* the index counts what the user sees, see Route::before_processor_for_index () */
	for (uint32_t i = 0; (p = r->nth_processor (i)) && p != instrument && p != r->amp (); ++i) {
		if (p->display_to_user ()) {
			++index;
			if (std::dynamic_pointer_cast<ChordPlayer> (p)) {
				rv = index;
			}
		}
	}
	return rv;
}

int
PluginCatalog::add_to_selected (Session& s, PluginInfoPtr const& pip)
{
	int                              n      = -1;
	std::shared_ptr<RouteList const> routes = s.get_routes ();

	for (auto const& rt : *routes) {
		if (!rt->is_selected () || rt->is_monitor () || rt->is_auditioner () || rt->is_surround_master ()) {
			continue;
		}
		n           = std::max (n, 0);
		PluginPtr p = pip->load (s);
		if (!p) {
			continue;
		}
		Route::ProcessorStreams    err;
		std::shared_ptr<Processor> processor (new PluginInsert (s, *rt, p));
		int                        rv;
		if (pip->is_instrument ()) {
			rv = rt->add_processor_by_index (processor, instrument_index (rt), &err, Config->get_new_plugins_active ());
		} else {
			rv = rt->add_processor (processor, PreFader, &err, Config->get_new_plugins_active ());
		}
		if (rv == 0) {
			++n;
		}
	}
	return n;
}
