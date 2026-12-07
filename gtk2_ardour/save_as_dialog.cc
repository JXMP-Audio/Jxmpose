/*
 * Copyright (C) 2015-2016 Paul Davis <paul@linuxaudiosystems.com>
 * Copyright (C) 2015-2019 Robin Gareus <robin@gareus.org>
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

#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>

#include <ytkmm/stock.h>
#include <ytkmm/table.h>

#include "pbd/compose.h"
#include "pbd/file_utils.h"

#include "ardour/session.h"
#include "ardour/utils.h"

#include "gtkmm2ext/utils.h"

#include "save_as_dialog.h"

#include "pbd/i18n.h"

using namespace std;
using namespace Gtk;
using namespace ARDOUR;

SaveAsDialog::SaveAsDialog (string const& session_folder, string const& name)
	: ArdourDialog (_("Save As"), true)
	, _copy (_("Keep the original too (make a copy)"))
	, _ok (0)
	, _old_folder (session_folder)
{
	set_border_width (12);
	get_vbox ()->set_spacing (10);

	Table* t = manage (new Table (2, 2));
	t->set_spacings (8);
	t->attach (*manage (new Label (_("Name"), ALIGN_START)), 0, 1, 0, 1, FILL, FILL);
	t->attach (_name, 1, 2, 0, 1);
	t->attach (*manage (new Label (_("Folder"), ALIGN_START)), 0, 1, 1, 2, FILL, FILL);
	t->attach (_parent, 1, 2, 1, 2);
	get_vbox ()->pack_start (*t, false, false);
	get_vbox ()->pack_start (_copy, false, false);

	_info.set_alignment (0, 0);
	_info.set_line_wrap ();
	_info.set_size_request (460, 50);
	get_vbox ()->pack_start (_info, false, false);

	Gtkmm2ext::add_volume_shortcuts (_parent);
	_parent.set_action (FILE_CHOOSER_ACTION_SELECT_FOLDER);
	_parent.set_title (_("Folder for the session"));
	_parent.set_current_folder (Glib::path_get_dirname (_old_folder));

	_name.set_text (name);
	_name.set_activates_default ();

	add_button (Stock::CANCEL, RESPONSE_CANCEL);
	_ok = add_button (_("Move"), RESPONSE_OK);
	set_default_response (RESPONSE_OK);

	_name.signal_changed ().connect (sigc::mem_fun (*this, &SaveAsDialog::changed));
	_parent.signal_selection_changed ().connect (sigc::mem_fun (*this, &SaveAsDialog::changed));
	_copy.signal_toggled ().connect (sigc::mem_fun (*this, &SaveAsDialog::changed));

	get_vbox ()->show_all ();
	changed ();
}

string
SaveAsDialog::new_name () const
{
	return _name.get_text ();
}

string
SaveAsDialog::new_folder () const
{
	string parent = _parent.get_filename ();
	if (parent.empty ()) {
		/* nothing chosen yet */
		parent = Glib::path_get_dirname (_old_folder);
	}
	return Glib::build_filename (parent, legalize_for_path (new_name ()));
}

bool
SaveAsDialog::copy () const
{
	return _copy.get_active ();
}

void
SaveAsDialog::changed ()
{
	string const to      = new_folder ();
	string const illegal = new_name ().empty () ? string () : Session::session_name_is_legal (new_name ());
	string       info;
	bool         ok = false;

	_ok->set_label (copy () ? _("Save Copy") : _("Move"));

	if (new_name ().empty ()) {
		info = _("The session needs a name.");
	} else if (!illegal.empty ()) {
		info = string_compose (_("The name may not contain '%1'."), illegal);
	} else if (to == _old_folder) {
		info = string_compose (_("The session is here now: %1\nChoose another folder or name."), to);
	} else if (Glib::file_test (to, Glib::FILE_TEST_EXISTS)) {
		info = string_compose (_("There already is something called %1"), to);
	} else if ((to + G_DIR_SEPARATOR).compare (0, _old_folder.size () + 1, _old_folder + G_DIR_SEPARATOR) == 0) {
		info = _("The session cannot be put into its own folder.");
	} else if (!PBD::exists_and_writable (Glib::path_get_dirname (to))) {
		info = _("You may not write to that folder.");
	} else {
		ok   = true;
		info = string_compose (copy () ? _("The copy is opened from %1\nThe original stays where it is.") : _("The whole session moves to %1"), to);
	}

	_info.set_text (info);
	set_response_sensitive (RESPONSE_OK, ok);
}
