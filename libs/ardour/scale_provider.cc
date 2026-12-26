/*
 * Copyright (C) 2026 Paul Davis <paul@linuxaudiosystems.com>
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

#include "pbd/failed_constructor.h"

#include "ardour/scale.h"
#include "ardour/scale_provider.h"
#include "ardour/types_convert.h"

#include "pbd/i18n.h"

namespace ARDOUR {
	namespace Properties {
		PBD::PropertyDescriptor<bool> musical_mode; /* type is irrelevant */
		PBD::PropertyDescriptor<KeyEnforcementPolicy> key_enforcement;
	}
}

using namespace ARDOUR;

std::string ScaleProvider::xml_node_name = X_("ScaleProvider");

void
ScaleProvider::make_property_quarks ()
{
	Properties::musical_mode.property_id = g_quark_from_static_string (X_("musical-mode"));
	Properties::key_enforcement.property_id = g_quark_from_static_string (X_("key-enforcement"));
}

NoteConformer::NoteConformer ()
{
	for (int c = 0; c < 16; ++c) {
		for (int n = 0; n < 128; ++n) {
			_sounds_as[c][n] = n;
		}
	}
}

int
NoteConformer::conform (MusicalKey const * key, KeyEnforcementPolicy policy, uint8_t const * msg)
{
	const int note = msg[1] & 0x7f;
	int8_t&   as (_sounds_as[msg[0] & 0x0f][note]);

	if ((msg[0] & 0xf0) == 0x90 && msg[2] > 0) {
		as = (key && !key->in_key (note)) ? key->conform_midi_note (note, policy) : note;
	}
	return as;
}

ScaleProvider::ScaleProvider (ScaleProvider* parent)
	: _parent (parent)
	, _key (nullptr)
	, _key_enforcement_policy (KeyEnforcementPolicy (0))
{
	if (parent) {
		parent->PropertyChanged.connect_same_thread (parent_connection, [this] (PBD::PropertyChange const & pc) { parent_prop_change (pc); });
	}
}

ScaleProvider::~ScaleProvider ()
{
	delete _key;
}

void
ScaleProvider::parent_prop_change (PBD::PropertyChange const & pc)
{
	send_change (pc);
}

void
ScaleProvider::set_key (MusicalKey const * k)
{
	delete _key;
	_key = k;
	send_change (Properties::musical_mode);
}

MusicalKey const *
ScaleProvider::key () const
{
	if (_key) {
		return _key;
	}

	if (_parent) {
		return _parent->key();
	}

	return nullptr;
}

MusicalKey const *
ScaleProvider::key_at (Temporal::timepos_t const & pos) const
{
	return _key ? _key : (_parent ? _parent->key_at (pos) : nullptr);
}

MusicalKey const *
ScaleProvider::current_key () const
{
	return _key ? _key : (_parent ? _parent->current_key () : nullptr);
}

ScaleProvider const *
ScaleProvider::scale_provider_origin () const
{
	if (_key) {
		return this;
	}

	if (_parent) {
		return _parent->scale_provider_origin ();
	}

	return nullptr;
}

XMLNode&
ScaleProvider::get_state () const
{
	XMLNode* node = new XMLNode (xml_node_name);

	if (_key) {
		node->add_child_nocopy (_key->get_state ());
	}

	node->set_property (X_("key-enforcement"), _key_enforcement_policy);

	return *node;
}

int
ScaleProvider::set_state (const XMLNode& node, int /*version*/)
{
	/* older sessions have only a name here, which does not tell the notes of the key */
	XMLNode const * k = node.child (MusicalMode::xml_node_name);

	delete _key;
	_key = nullptr;
	if (k) {
		try {
			_key = new MusicalKey (*k);
		} catch (failed_constructor const&) {
			/* a damaged key is left out */
		}
	}

	node.get_property (X_("key-enforcement"), _key_enforcement_policy);

	return 0;
}

void
ScaleProvider::set_key_enforcement_policy (KeyEnforcementPolicy kep)
{
	_key_enforcement_policy = kep;
	send_change (Properties::key_enforcement);
}

KeyEnforcementPolicy
ScaleProvider::key_enforcement_policy () const
{
	return _key_enforcement_policy;
}
