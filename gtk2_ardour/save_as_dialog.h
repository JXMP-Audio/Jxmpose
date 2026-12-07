#pragma once

#include <string>

#include <ytkmm/checkbutton.h>
#include <ytkmm/entry.h>
#include <ytkmm/filechooserbutton.h>
#include <ytkmm/label.h>

#include "ardour_dialog.h"

/** Asks for a new place and name of the session */
class SaveAsDialog : public ArdourDialog
{
public:
	SaveAsDialog (std::string const& session_folder, std::string const& name);

	std::string new_name () const;
	std::string new_folder () const; ///< of the session, not its parent
	bool        copy () const;

private:
	Gtk::Entry             _name;
	Gtk::FileChooserButton _parent;
	Gtk::CheckButton       _copy;
	Gtk::Label             _info;
	Gtk::Button*           _ok;
	std::string            _old_folder;

	void changed ();
};
