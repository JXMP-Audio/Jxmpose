#include <sstream>

#include <glib/gstdio.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>

#include "pbd/file_utils.h"

#include "ardour/audioengine.h"
#include "ardour/chord_player.h"
#include "ardour/midi_model.h"
#include "ardour/midi_region.h"
#include "ardour/midi_source.h"
#include "ardour/midi_track.h"
#include "ardour/playlist.h"
#include "ardour/region_factory.h"
#include "ardour/session.h"
#include "ardour/session_directory.h"
#include "ardour/song_harmony.h"

#include "chord_track_conversion_test.h"
#include "test_util.h"

CPPUNIT_TEST_SUITE_REGISTRATION (ChordTrackConversionTest);

using namespace ARDOUR;
using namespace ChordTheory;
using namespace Temporal;

static const int64_t Q = Beats::PPQN;

static Event
ev (int64_t start, int64_t len, int root)
{
	Event e;
	e.start  = start;
	e.length = len;
	e.chord  = Chord { root, 0, 0, -1, 0, 0 };
	return e;
}

/* in quarter notes */
static std::string
show (SongHarmony const& h)
{
	std::ostringstream os;
	for (auto const& e : h.chords ()) {
		os << (os.tellp () > 0 ? " " : "") << e.start / (double) Q << "+" << e.length / (double) Q << ":" << e.chord.root;
	}
	return os.str ();
}

static std::shared_ptr<MidiTrack>
chord_track (Session& s, std::string const& name)
{
	ChanCount const            midi (DataType::MIDI, 1);
	std::shared_ptr<MidiTrack> t = s.new_midi_track (midi, midi, false, std::shared_ptr<PluginInfo> (), 0, std::shared_ptr<RouteGroup> (), 1, name, PresentationInfo::max_order, Normal, true).front ();
	t->add_chord_player ();
	return t;
}

static std::shared_ptr<Region>
chord_region (Session& s, std::shared_ptr<MidiTrack> t, int64_t pos, int64_t len, std::vector<Event> const& chords)
{
	SourceList sl;
	sl.push_back (s.create_midi_source_for_session ("chords"));
	PBD::PropertyList pl;
	pl.add (Properties::start, timepos_t (Beats ()));
	pl.add (Properties::length, timecnt_t (Beats::ticks (len)));
	pl.add (Properties::name, std::string ("chords"));
	std::shared_ptr<Region> r = RegionFactory::create (sl, pl);
	r->set_chords (events_to_string (chords));
	t->playlist ()->add_region (r, timepos_t (Beats::ticks (pos)));
	return r;
}

static std::shared_ptr<MidiTrack>
track (Session& s, std::string const& name)
{
	return std::dynamic_pointer_cast<MidiTrack> (s.route_by_name (name));
}

static size_t
n_notes (std::shared_ptr<MidiTrack> t)
{
	size_t                      n  = 0;
	std::shared_ptr<RegionList> rl = t->playlist ()->region_list ();
	for (auto const& r : *rl) {
		std::shared_ptr<MidiSource> ms = std::dynamic_pointer_cast<MidiRegion> (r)->midi_source ();
		if (!ms->model ()) {
			MidiSource::WriterLock lock (ms->mutex ());
			ms->load_model (lock);
		}
		n += ms->model ()->notes ().size ();
		CPPUNIT_ASSERT (r->chords ().empty ());
	}
	return n;
}

static void
replace_all (std::string& s, std::string const& a, std::string const& b)
{
	for (size_t i = s.find (a); i != std::string::npos; i = s.find (a, i + b.size ())) {
		s.replace (i, a.size (), b);
	}
}

/* what the release before wrote: another type of processor and no chords of the song */
void
ChordTrackConversionTest::reopen_as_old_session ()
{
	_dir = _session->session_directory ().root_path ();
	_session->save_state ("");
	delete _session;
	_session = 0;
	stop_and_destroy_backend ();

	std::string const file = Glib::build_filename (_dir, "test_session.ardour");
	std::string       xml  = Glib::file_get_contents (file);
	replace_all (xml, "\"chordplayer\"", "\"chordgenerator\"");
	const size_t a = xml.find ("<SongHarmony"), b = xml.find ("</SongHarmony>");
	CPPUNIT_ASSERT (a != std::string::npos && b != std::string::npos);
	xml.erase (a, b + strlen ("</SongHarmony>") - a);
	CPPUNIT_ASSERT (g_file_set_contents (file.c_str (), xml.c_str (), xml.size (), NULL));

	create_and_start_dummy_backend ();
	_session = load_session (_dir, "test_session");
	CPPUNIT_ASSERT (_session);
}

void
ChordTrackConversionTest::tearDown ()
{
	if (!_dir.empty ()) {
		g_chmod (_dir.c_str (), 0755);
	}
	TestNeedingSession::tearDown ();
}

void
ChordTrackConversionTest::oneTrack ()
{
	std::shared_ptr<MidiTrack> t = chord_track (*_session, "Chords");
	t->chord_player ()->set_channel (3);
	std::shared_ptr<Region> r = chord_region (*_session, t, 4 * Q, 8 * Q, { ev (0, 4 * Q, 0), ev (4 * Q, 40 * Q, 9) }); /* cut off by the region */
	XMLNode*                gui = new XMLNode ("GUIObjectState");
	XMLNode*                o   = gui->add_child ("Object");
	o->set_property ("id", std::string ("chord-key ") + r->id ().to_s ());
	o->set_property ("root", 9);
	o->set_property ("scale", 5); /* A minor */
	_session->add_extra_xml (*gui);
	r.reset ();
	t.reset ();
	reopen_as_old_session ();

	CPPUNIT_ASSERT_EQUAL (std::string ("4+4:0 8+4:9"), show (_session->harmony ()));
	CPPUNIT_ASSERT_EQUAL (9.f, _session->harmony ().key_at (0)->root ());
	CPPUNIT_ASSERT_EQUAL (std::string ("Minor"), _session->harmony ().key_at (0)->mode_name ());

	t = track (*_session, "Chords");
	CPPUNIT_ASSERT (t && t->chord_player () && t->chord_player ()->active ());
	CPPUNIT_ASSERT_EQUAL (3, (int) t->chord_player ()->channel ());
	CPPUNIT_ASSERT (t->playlist ()->region_list ()->empty ());
	CPPUNIT_ASSERT (!_session->chord_track_report ().empty ());

	/* the old file stays until the session is saved, and then as a copy */
	std::string const copy = Glib::build_filename (_dir, "test_session (with chord tracks).ardour");
	CPPUNIT_ASSERT (!Glib::file_test (copy, Glib::FILE_TEST_EXISTS));
	t.reset ();
	CPPUNIT_ASSERT_EQUAL (0, _session->save_state (""));
	CPPUNIT_ASSERT (Glib::file_get_contents (copy).find ("chordgenerator") != std::string::npos);
	CPPUNIT_ASSERT_EQUAL (0, _session->save_state ("")); /* only once */
	CPPUNIT_ASSERT (Glib::file_get_contents (copy).find ("chordgenerator") != std::string::npos);

	delete _session;
	stop_and_destroy_backend ();
	create_and_start_dummy_backend ();
	_session = load_session (_dir, "test_session");
	CPPUNIT_ASSERT (_session->chord_track_report ().empty ());
	CPPUNIT_ASSERT_EQUAL (std::string ("4+4:0 8+4:9"), show (_session->harmony ()));
	CPPUNIT_ASSERT (track (*_session, "Chords")->chord_player ());
}

void
ChordTrackConversionTest::layersAndMutedRegions ()
{
	std::shared_ptr<MidiTrack> t = chord_track (*_session, "Chords");
	chord_region (*_session, t, 0, 8 * Q, { ev (0, 8 * Q, 0) });
	chord_region (*_session, t, 2 * Q, 2 * Q, { ev (0, 2 * Q, 5) }); /* on top, in the middle */
	chord_region (*_session, t, 6 * Q, 2 * Q, { ev (0, 2 * Q, 7) })->set_muted (true);
	t.reset ();
	reopen_as_old_session ();
	CPPUNIT_ASSERT_EQUAL (std::string ("0+2:0 2+2:5 4+4:0"), show (_session->harmony ()));
}

void
ChordTrackConversionTest::severalTracks ()
{
	std::shared_ptr<MidiTrack> a = chord_track (*_session, "A"), b = chord_track (*_session, "B"), c = chord_track (*_session, "C");
	chord_region (*_session, a, 0, 4 * Q, { ev (0, 4 * Q, 2) });
	chord_region (*_session, b, 0, 4 * Q, { ev (0, 4 * Q, 0) });
	chord_region (*_session, c, 4 * Q, 4 * Q, { ev (0, 2 * Q, 5), ev (2 * Q, 2 * Q, 7) });
	a->mute_control ()->set_value (1.0, PBD::Controllable::NoGroup);
	for (int i = 0; i < 200 && !a->muted (); ++i) {
		g_usleep (10000); /* the process thread does it */
	}
	CPPUNIT_ASSERT (a->muted ());
	a.reset ();
	b.reset ();
	c.reset ();
	reopen_as_old_session ();

	CPPUNIT_ASSERT_EQUAL (std::string ("0+4:0"), show (_session->harmony ())); /* B: A is muted */
	CPPUNIT_ASSERT (track (*_session, "B")->chord_player ());
	CPPUNIT_ASSERT (!track (*_session, "A")->chord_player ());
	CPPUNIT_ASSERT (!track (*_session, "C")->chord_player ());
	CPPUNIT_ASSERT (track (*_session, "A")->muted ());
	CPPUNIT_ASSERT_EQUAL ((size_t) 3, n_notes (track (*_session, "A")));
	CPPUNIT_ASSERT_EQUAL ((size_t) 6, n_notes (track (*_session, "C")));
	CPPUNIT_ASSERT_EQUAL (4 * Q, track (*_session, "C")->playlist ()->region_list ()->front ()->position ().beats ().to_ticks ());
}

void
ChordTrackConversionTest::sharedPlaylist ()
{
	std::shared_ptr<MidiTrack> a = chord_track (*_session, "A"), b = chord_track (*_session, "B");
	chord_region (*_session, a, 0, 4 * Q, { ev (0, 4 * Q, 2) });
	b->use_playlist (DataType::MIDI, a->playlist ());
	a.reset ();
	b.reset ();
	reopen_as_old_session ();

	CPPUNIT_ASSERT_EQUAL (std::string ("0+4:2"), show (_session->harmony ()));
	CPPUNIT_ASSERT (track (*_session, "A")->chord_player ());
	CPPUNIT_ASSERT (track (*_session, "B")->chord_player ());
	CPPUNIT_ASSERT (track (*_session, "A")->playlist ()->region_list ()->empty ());
}

void
ChordTrackConversionTest::readOnly ()
{
	std::shared_ptr<MidiTrack> a = chord_track (*_session, "A"), b = chord_track (*_session, "B");
	chord_region (*_session, a, 0, 4 * Q, { ev (0, 4 * Q, 2) });
	chord_region (*_session, b, 0, 4 * Q, { ev (0, 4 * Q, 5) });
	a.reset ();
	b.reset ();
	_dir = _session->session_directory ().root_path ();
	reopen_as_old_session (); /* writable: just to get the old file */
	std::string const file = Glib::build_filename (_dir, "test_session.ardour");
	std::string const xml  = Glib::file_get_contents (file);
	delete _session;
	stop_and_destroy_backend ();

	std::string const        midi = SessionDirectory (_dir).midi_path ();
	std::vector<std::string> before, after;
	PBD::get_paths (before, midi, true, true);
	g_chmod (file.c_str (), 0444);
	g_chmod (_dir.c_str (), 0555);
	create_and_start_dummy_backend ();
	_session = load_session (_dir, "test_session");
	if (!_session->writable ()) { /* root may write anywhere */
		CPPUNIT_ASSERT_EQUAL (std::string ("0+4:2"), show (_session->harmony ()));
		CPPUNIT_ASSERT (track (*_session, "A")->chord_player ());
		PBD::get_paths (after, midi, true, true);
		CPPUNIT_ASSERT_EQUAL (before.size (), after.size ());
	} else {
		std::cerr << "session is writable in spite of its mode\n";
	}
	CPPUNIT_ASSERT (xml == Glib::file_get_contents (file));
}
