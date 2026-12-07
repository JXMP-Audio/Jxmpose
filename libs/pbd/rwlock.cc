/*
 * Copyright (C) 2026 Robin Gareus <robin@gareus.org>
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

#include "pbd/rwlock.h"

using namespace PBD;

namespace {

/** The locks this thread has as a reader. No allocation, no destructor: it is
 * used in realtime threads. */
struct Held {
	void const*  lock;
	unsigned int count;
};

int const           max_held = 64;
thread_local Held   held[max_held];
thread_local int    n_held = 0;

Held*
find_held (void const* lock)
{
	for (int i = n_held - 1; i >= 0; --i) {
		if (held[i].lock == lock) {
			return &held[i];
		}
	}
	return 0;
}

void
add_held (void const* lock)
{
	/* (with more than that, a lock only cannot be taken again) */
	if (n_held < max_held) {
		held[n_held].lock  = lock;
		held[n_held].count = 1;
		++n_held;
	}
}

} // namespace

void
RWLock::shared_recursive_mutex::lock_shared ()
{
	if (Held* h = find_held (this)) {
		++h->count;
		return;
	}
	std::shared_mutex::lock_shared ();
	add_held (this);
}

bool
RWLock::shared_recursive_mutex::try_lock_shared ()
{
	if (Held* h = find_held (this)) {
		++h->count;
		return true;
	}
	if (!std::shared_mutex::try_lock_shared ()) {
		return false;
	}
	add_held (this);
	return true;
}

void
RWLock::shared_recursive_mutex::unlock_shared ()
{
	if (Held* h = find_held (this)) {
		if (--h->count > 0) {
			return;
		}
		*h = held[--n_held];
	}
	std::shared_mutex::unlock_shared ();
}

RWLock::RWLock ()
{
}

RWLock::~RWLock ()
{
}

RWLock::ReaderLock::ReaderLock (RWLock& rwlock, RWLock::LockFlags m)
	: _rwlock (rwlock)
	, _locked (false)
{
	switch (m) {
		case Lock:
			acquire ();
			break;
		case TryLock:
			try_acquire ();
			break;
		case NotLock:
			break;
	}
}

RWLock::ReaderLock::~ReaderLock ()
{
	if (_locked) {
		_rwlock.reader_unlock ();
	}
}

RWLock::WriterLock::WriterLock (RWLock& rwlock, RWLock::LockFlags m)
	: _rwlock (rwlock)
	, _locked (false)
{
	switch (m) {
		case Lock:
			acquire ();
			break;
		case TryLock:
			try_acquire ();
			break;
		case NotLock:
			break;
	}
}

RWLock::WriterLock::~WriterLock ()
{
	if (_locked) {
		_rwlock.writer_unlock ();
	}
}
