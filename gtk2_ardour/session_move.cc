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

#include <algorithm>
#include <cerrno>
#include <memory>
#include <stdexcept>
#include <vector>

#include <gio/gio.h>
#include <glib/gstdio.h>

#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>

#include "pbd/compose.h"
#include "pbd/error.h"
#include "pbd/xml++.h"

#include "ardour/directory_names.h"
#include "ardour/filename_extensions.h"
#include "ardour/utils.h"

#include "session_move.h"

#include "pbd/i18n.h"

using namespace ARDOUR;
using namespace PBD;
using std::string;

namespace {

struct Entry {
	string    path; ///< below the session folder
	GFileType type;
	goffset   size;
};

struct Cancelled {};

/** a GFile that cleans up after itself */
struct File {
	File (string const& path) : f (g_file_new_for_path (path.c_str ())) {}
	~File () { g_object_unref (f); }
	File (File const&) = delete;
	File& operator= (File const&) = delete;
	GFile* f;
};

string
take_message (GError* err)
{
	string s = err ? err->message : _("unknown reason");
	g_clear_error (&err);
	return s;
}

/** everything in a folder, folders before what is in them, links are not followed */
void
list (string const& root, string const& below, std::vector<Entry>& out)
{
	Glib::Dir dir (Glib::build_filename (root, below));
	for (auto const& n : dir) {
		Entry e;
		e.path = below.empty () ? string (n) : Glib::build_filename (below, n);

		File       file (Glib::build_filename (root, e.path));
		GError*    err = 0;
		GFileInfo* i   = g_file_query_info (file.f, "standard::type,standard::size", G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, 0, &err);
		if (!i) {
			throw std::runtime_error (take_message (err));
		}
		e.type = g_file_info_get_file_type (i);
		e.size = e.type == G_FILE_TYPE_REGULAR ? g_file_info_get_size (i) : 0;
		g_object_unref (i);

		out.push_back (e);
		if (e.type == G_FILE_TYPE_DIRECTORY) {
			list (root, e.path, out);
		}
	}
}

struct CopyProgress {
	InterThreadInfo* itt;
	GCancellable*    cancel;
	goffset          done;
	goffset          total;
};

void
copy_progress (goffset now, goffset, gpointer arg)
{
	CopyProgress* p = static_cast<CopyProgress*> (arg);
	if (p->total > 0) {
		p->itt->progress = std::min (1.0, (p->done + now) / (double)p->total);
	}
	if (p->itt->cancel) {
		g_cancellable_cancel (p->cancel);
	}
}

void
copy_tree (string const& from, string const& to, InterThreadInfo& itt)
{
	std::vector<Entry> entries;
	list (from, "", entries);

	CopyProgress p = { &itt, g_cancellable_new (), 0, 0 };
	std::shared_ptr<GCancellable> guard (p.cancel, g_object_unref);

	for (auto const& e : entries) {
		p.total += e.size;
	}

	if (g_mkdir_with_parents (to.c_str (), 0755)) {
		throw std::runtime_error (string_compose (_("cannot create the folder \"%1\" (%2)"), to, g_strerror (errno)));
	}

	for (auto const& e : entries) {
		string const dst = Glib::build_filename (to, e.path);

		if (itt.cancel) {
			throw Cancelled ();
		}

		if (e.type == G_FILE_TYPE_DIRECTORY) {
			if (g_mkdir (dst.c_str (), 0755)) {
				throw std::runtime_error (string_compose (_("cannot create the folder \"%1\" (%2)"), dst, g_strerror (errno)));
			}
			continue;
		}

		if (e.type != G_FILE_TYPE_REGULAR && e.type != G_FILE_TYPE_SYMBOLIC_LINK) {
			continue;
		}

		File    a (Glib::build_filename (from, e.path));
		File    b (dst);
		GError* err = 0;

		/* the times matter, a peak file must not be older than its sound */
		bool ok = g_file_copy (a.f, b.f, GFileCopyFlags (G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA), p.cancel, copy_progress, &p, &err);

		if (!ok && e.type == G_FILE_TYPE_SYMBOLIC_LINK && !itt.cancel) {
			/* USB sticks often have no links: copy what it points to. A dead link is no loss. */
			g_clear_error (&err);
			ok = !Glib::file_test (Glib::build_filename (from, e.path), Glib::FILE_TEST_IS_REGULAR)
			     || g_file_copy (a.f, b.f, G_FILE_COPY_ALL_METADATA, p.cancel, 0, 0, &err);
		}

		if (!ok) {
			string const msg = take_message (err);
			if (itt.cancel) {
				throw Cancelled ();
			}
			throw std::runtime_error (string_compose (_("cannot copy \"%1\" (%2)"), e.path, msg));
		}

		if (e.type == G_FILE_TYPE_REGULAR) {
			GStatBuf sb;
			if (g_stat (dst.c_str (), &sb) || (goffset)sb.st_size != e.size) {
				throw std::runtime_error (string_compose (_("the copy of \"%1\" is not complete"), e.path));
			}
		}

		p.done += e.size;
	}
}

/** delete our own unfinished copy; links are deleted, not followed */
void
remove_tree (string const& dir)
{
	try {
		std::vector<Entry> entries;
		list (dir, "", entries);
		for (auto i = entries.rbegin (); i != entries.rend (); ++i) {
			File f (Glib::build_filename (dir, i->path));
			g_file_delete (f.f, 0, 0);
		}
	} catch (...) {
	}
	g_rmdir (dir.c_str ());
}

/** Changes paths that point into the old folder */
struct Remap {
	string old_root, new_root;
	string old_media, new_media; ///< the folder named like the session, in interchange

	static bool replace (string& s, string const& a, string const& b)
	{
		bool changed = false;
		for (size_t p = 0; (p = s.find (a, p)) != string::npos;) {
			size_t const e = p + a.size ();
			/* whole paths only, alone or in a search path */
			if ((p == 0 || s[p - 1] == G_SEARCHPATH_SEPARATOR) && (e == s.size () || s[e] == G_SEARCHPATH_SEPARATOR || G_IS_DIR_SEPARATOR (s[e]))) {
				s.replace (p, a.size (), b);
				p += b.size ();
				changed = true;
			} else {
				p = e;
			}
		}
		return changed;
	}

	bool operator() (string& s) const
	{
		bool const m = replace (s, old_media, new_media);
		return replace (s, old_root, new_root) || m;
	}

	bool operator() (XMLNode& n) const
	{
		bool changed = false;
		for (auto const& p : n.properties ()) {
			string v = p->value ();
			if ((*this) (v)) {
				p->set_value (v);
				changed = true;
			}
		}
		for (auto const& c : n.children ()) {
			changed |= (*this) (*c);
		}
		return changed;
	}
};

void
rename_if_there (string const& a, string const& b)
{
	if (a != b && Glib::file_test (a, Glib::FILE_TEST_EXISTS) && g_rename (a.c_str (), b.c_str ())) {
		throw std::runtime_error (string_compose (_("cannot rename \"%1\" (%2)"), a, g_strerror (errno)));
	}
}

/** \param dir where the files are now */
void
adapt (string const& dir, SessionMove& m, Remap const& remap)
{
	std::vector<Entry> entries;
	list (dir, "", entries);

	for (auto const& e : entries) {
		string const path = Glib::build_filename (dir, e.path);

#ifndef PLATFORM_WINDOWS
		/* plugins keep links to the sounds they use */
		if (e.type == G_FILE_TYPE_SYMBOLIC_LINK) {
			char*  l      = g_file_read_link (path.c_str (), 0);
			string target = l ? l : "";
			g_free (l);
			if (remap (target)) {
				string const tmp = path + temp_suffix;
				File         f (tmp);
				GError*      err = 0;
				if (!g_file_make_symbolic_link (f.f, target.c_str (), 0, &err)) {
					throw std::runtime_error (take_message (err));
				}
				if (g_rename (tmp.c_str (), path.c_str ())) {
					throw std::runtime_error (g_strerror (errno));
				}
			}
			continue;
		}
#endif

		/* the session and its snapshots */
		if (e.type == G_FILE_TYPE_REGULAR && Glib::path_get_basename (e.path) == e.path && g_str_has_suffix (e.path.c_str (), statefile_suffix)) {
			XMLTree tree;
			if (!tree.read (path) || !tree.root ()) {
				warning << string_compose (_("Save As: cannot read \"%1\""), path) << endmsg;
				continue;
			}
			bool   changed = remap (*tree.root ());
			string name;
			if (tree.root ()->get_property ("name", name) && name == m.old_name && name != m.new_name) {
				tree.root ()->set_property ("name", m.new_name);
				changed = true;
			}
			if (changed) {
				string const tmp = path + temp_suffix;
				if (!tree.write (tmp) || g_rename (tmp.c_str (), path.c_str ())) {
					g_remove (tmp.c_str ());
					throw std::runtime_error (string_compose (_("cannot write \"%1\""), path));
				}
			}
		}
	}
}

} // namespace

void
SessionMove::run ()
{
	string const legal_old = legalize_for_path (old_name);
	string const legal_new = legalize_for_path (new_name);
	string const part      = to + ".part";
	bool         copying   = false;

	ok       = false;
	original = true;
	error.clear ();

	try {
		string const state_old = legal_old + statefile_suffix;
		string const state_new = legal_new + statefile_suffix;

		if (Glib::file_test (to, Glib::FILE_TEST_EXISTS)) {
			throw std::runtime_error (string_compose (_("\"%1\" already exists"), to));
		}
		if (state_old != state_new && Glib::file_test (Glib::build_filename (from, state_new), Glib::FILE_TEST_EXISTS)) {
			throw std::runtime_error (string_compose (_("the session has a snapshot that is called \"%1\""), new_name));
		}

		/* works on the same disk only, then it takes no time */
		if (!copy && g_rename (from.c_str (), to.c_str ()) == 0) {
			original = false;
		} else {
			if (Glib::file_test (part, Glib::FILE_TEST_EXISTS)) {
				throw std::runtime_error (string_compose (_("\"%1\" already exists"), part));
			}
			copying = true;
			copy_tree (from, part, itt);
		}

		string const dir = copying ? part : to;

		string const media_old = Glib::path_get_basename (from);
		string const media_new = Glib::path_get_basename (to);

		Remap remap;
		remap.old_root  = from;
		remap.new_root  = to;
		remap.old_media = Glib::build_filename (from, interchange_dir_name, media_old);
		remap.new_media = Glib::build_filename (to, interchange_dir_name, media_new);

		try {
			string const interchange = Glib::build_filename (dir, interchange_dir_name);

			if (!Glib::file_test (Glib::build_filename (interchange, media_old), Glib::FILE_TEST_IS_DIR)) {
				/* it was renamed by hand before, that name stays */
				remap.new_media = Glib::build_filename (to, interchange_dir_name, media_old);
			} else {
				rename_if_there (Glib::build_filename (interchange, media_old), Glib::build_filename (interchange, media_new));
			}

			adapt (dir, *this, remap);

			rename_if_there (Glib::build_filename (dir, legal_old + history_suffix), Glib::build_filename (dir, legal_new + history_suffix));
			rename_if_there (Glib::build_filename (dir, state_old), Glib::build_filename (dir, state_new));

			if (snapshot == old_name) {
				snapshot = new_name;
			}
			g_remove (Glib::build_filename (dir, ".unnamed").c_str ());
		} catch (std::exception const& e) {
			if (copying) {
				throw;
			}
			/* everything is in the new place already, so go on there */
			error = e.what ();
		}

		if (copying && g_rename (part.c_str (), to.c_str ())) {
			throw std::runtime_error (g_strerror (errno));
		}

		ok = true;

	} catch (Cancelled const&) {
	} catch (std::exception const& e) {
		error = e.what ();
	} catch (Glib::Exception const& e) {
		error = e.what ();
	}

	if (!ok && copying) {
		remove_tree (part);
	}

	itt.done = true;
}

bool
SessionMove::trash (string const& dir)
{
	File    f (dir);
	GError* err = 0;
	if (g_file_trash (f.f, 0, &err)) {
		return true;
	}
	warning << string_compose (_("Save As: cannot put \"%1\" into the trash (%2)"), dir, take_message (err)) << endmsg;
	return false;
}
