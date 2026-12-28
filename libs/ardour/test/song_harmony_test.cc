#include <memory>
#include <sstream>

#include "pbd/memento_command.h"

#include "ardour/midi_track.h"
#include "ardour/scale_provider.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "song_harmony_test.h"

CPPUNIT_TEST_SUITE_REGISTRATION (SongHarmonyTest);

using namespace ARDOUR;
using namespace ChordTheory;

static Event
ev (int64_t start, int64_t len, int root)
{
	Event e;
	e.start  = start;
	e.length = len;
	e.chord  = Chord { root, 0, 0, -1, 0, 0 };
	return e;
}

/* "start+length:root ..." */
static std::string
show (SongHarmony const& h)
{
	std::ostringstream os;
	for (auto const& e : h.chords ()) {
		os << (os.tellp () > 0 ? " " : "") << e.start << "+" << e.length << ":" << e.chord.root;
	}
	return os.str ();
}

static std::string
show_scales (SongHarmony const& h)
{
	std::ostringstream os;
	for (auto const& s : h.scales ()) {
		os << (os.tellp () > 0 ? " " : "") << s.tick << ":" << (int) s.key->root ();
	}
	return os.str ();
}

#define SAME(want, got) CPPUNIT_ASSERT_EQUAL (std::string (want), got)

void
SongHarmonyTest::chordsAreCleaned ()
{
	SongHarmony h;
	h.set_chords ({ ev (100, 100, 5), ev (0, 150, 0), ev (300, 0, 1), ev (100, 50, 7), ev (-20, 10, 2) });
	SAME ("0+100:0 100+50:7", show (h));
}

void
SongHarmonyTest::keyByPlace ()
{
	SongHarmony h;
	CPPUNIT_ASSERT (h.key_at (0)->in_key (60));
	CPPUNIT_ASSERT (!h.key_at (0)->in_key (61));
	CPPUNIT_ASSERT (!h.has_scales ());

	h.set_scale_at (100, MusicalKey (2, "Major")); /* D major */
	CPPUNIT_ASSERT_EQUAL (0.f, h.key_at (99)->root ());
	CPPUNIT_ASSERT_EQUAL (2.f, h.key_at (100)->root ());
	CPPUNIT_ASSERT_EQUAL (2.f, h.key_at (100000)->root ());
	CPPUNIT_ASSERT (h.key_at (100)->in_key (61));

	h.set_scale_at (100, MusicalKey (9, "Minor")); /* replaces */
	SAME ("100:9", show_scales (h));
}

void
SongHarmonyTest::stateRoundTrip ()
{
	SongHarmony a, b;
	a.set_chords ({ ev (0, 100, 0), ev (100, 50, 9) });
	a.set_scales ({ ScaleChange { 0, std::make_shared<MusicalKey> (4, "Harmonic Minor") }, ScaleChange { 960, std::make_shared<MusicalKey> (7, "Dorian") } });
	std::unique_ptr<XMLNode> n (&a.get_state ());
	CPPUNIT_ASSERT_EQUAL (0, b.set_state (*n, 0));
	SAME (show (a), show (b));
	SAME (show_scales (a), show_scales (b));
	for (int p = 0; p < 128; ++p) {
		CPPUNIT_ASSERT_EQUAL (a.key_at (0)->in_key (p), b.key_at (0)->in_key (p));
		CPPUNIT_ASSERT_EQUAL (a.key_at (960)->in_key (p), b.key_at (960)->in_key (p));
	}
}

void
SongHarmonyTest::damagedKeys ()
{
	/* load a D major with one property changed; "-" if it is left out */
	auto load = [] (char const* property, std::string const& value) {
		SongHarmony a, b;
		a.set_scale_at (0, MusicalKey (2, "Major"));
		std::unique_ptr<XMLNode> n (&a.get_state ());
		n->child ("Scale")->child (MusicalMode::xml_node_name)->set_property (property, value);
		CPPUNIT_ASSERT_EQUAL (0, b.set_state (*n, 0));

		/* tracks have keys too */
		XMLNode       t (ScaleProvider::xml_node_name);
		ScaleProvider p (nullptr);
		t.add_child_copy (*n->child ("Scale")->child (MusicalMode::xml_node_name));
		CPPUNIT_ASSERT_EQUAL (0, p.set_state (t, 0));
		CPPUNIT_ASSERT_EQUAL (b.has_scales (), p.key () != nullptr);

		return b.has_scales () ? show_scales (b) : std::string ("-");
	};

	SAME ("0:2", load ("root", "2"));
	SAME ("0:2", load ("root", "62")); /* a note number */
	SAME ("0:11", load ("root", "-1"));
	SAME ("-", load ("root", "nan"));
	SAME ("-", load ("root", "inf"));
	SAME ("-", load ("root", "1e30"));

	SAME ("0:2", load ("elements", "0,2,4,5,7,9,11"));
	SAME ("-", load ("elements", "200"));
	SAME ("-", load ("elements", "0,-5"));
	SAME ("-", load ("elements", "0,12"));
	SAME ("-", load ("elements", "0,7,4"));

	SAME ("-", load ("type", "RatioSteps")); /* it has no MIDI notes */
	SAME ("-", load ("type", "Nonsense"));

	/* a type without a scale of its own: its elements are checked, too */
	auto absolute = [] (std::string const& elements) {
		MusicalKey k (0, MusicalMode (TwelveTone, "Hz", AbsolutePitch, std::vector<float> { 440 }));
		std::unique_ptr<XMLNode> n (&k.get_state ());
		n->set_property ("elements", elements);
		try {
			MusicalKey loaded (*n);
			return true;
		} catch (failed_constructor const&) {
			return false;
		}
	};
	CPPUNIT_ASSERT (absolute ("440,880"));
	CPPUNIT_ASSERT (!absolute ("-5000"));
}

void
SongHarmonyTest::nearestNote ()
{
	MusicalKey const c (0, "Major");
	CPPUNIT_ASSERT_EQUAL (62, c.conform_midi_note (61, ForceNearest));
	CPPUNIT_ASSERT_EQUAL (127, c.conform_midi_note (126, ForceNearest)); /* next to the last one */

	MusicalKey const wide (0, MusicalMode (TwelveTone, "Wide", MidiNote, std::vector<float> { 10, 100 }));
	CPPUNIT_ASSERT_EQUAL (10, wide.conform_midi_note (20, ForceNearest));
	CPPUNIT_ASSERT_EQUAL (100, wide.conform_midi_note (90, ForceNearest));
}

void
SongHarmonyTest::sectionDelete ()
{
	SongHarmony h;
	h.set_chords ({ ev (0, 100, 0), ev (100, 100, 5), ev (200, 100, 7) });
	CPPUNIT_ASSERT (h.section_edit (50, 150, 0, DeleteSection));
	SAME ("0+50:0 50+50:5 100+100:7", show (h));

	/* out of the middle of one chord: it gets shorter */
	h.set_chords ({ ev (0, 400, 0) });
	h.section_edit (100, 200, 0, DeleteSection);
	SAME ("0+300:0", show (h));
}

void
SongHarmonyTest::sectionInsert ()
{
	SongHarmony h;
	h.set_chords ({ ev (0, 100, 0), ev (100, 100, 5) });
	h.section_edit (0, 40, 150, InsertSection);
	SAME ("0+100:0 100+50:5 190+50:5", show (h));
}

void
SongHarmonyTest::sectionCopy ()
{
	SongHarmony h;
	h.set_chords ({ ev (0, 100, 0), ev (100, 100, 5) });
	h.section_edit (0, 100, 100, CopyPasteSection);
	SAME ("0+100:0 100+100:0 200+100:5", show (h)); /* two chords, not one long one */

	h.set_chords ({ ev (0, 100, 0), ev (100, 100, 5) });
	h.section_edit (50, 150, 200, CopyPasteSection);
	SAME ("0+100:0 100+100:5 200+50:0 250+50:5", show (h));
}

void
SongHarmonyTest::sectionMove ()
{
	SongHarmony h;
	h.set_chords ({ ev (0, 100, 0), ev (100, 100, 5), ev (200, 100, 7) });
	h.section_edit (0, 100, 200, CutPasteSection); /* to the end */
	SAME ("0+100:5 100+100:7 200+100:0", show (h));
	h.section_edit (200, 300, 0, CutPasteSection); /* and back */
	SAME ("0+100:0 100+100:5 200+100:7", show (h));
}

void
SongHarmonyTest::scalesFollowSections ()
{
	SongHarmony h;
	auto k = [] (int r) { return std::make_shared<MusicalKey> (r, "Major"); };

	h.set_scales ({ ScaleChange { 0, k (0) }, ScaleChange { 100, k (2) }, ScaleChange { 200, k (4) } });
	h.section_edit (100, 200, 300, CopyPasteSection);
	/* D is pasted into the E part, E goes on after it */
	SAME ("0:0 100:2 200:4 300:2 400:4", show_scales (h));

	h.set_scales ({ ScaleChange { 100, k (2) } });
	h.section_edit (0, 50, 200, CopyPasteSection); /* no scale set there: C major */
	SAME ("100:2 200:0 250:2", show_scales (h));

	h.set_scales ({ ScaleChange { 0, k (0) }, ScaleChange { 100, k (2) } });
	h.section_edit (50, 150, 0, DeleteSection); /* the change itself is cut: D holds from there */
	SAME ("0:0 50:2", show_scales (h));

	CPPUNIT_ASSERT (h.insert_time (20, 10));
	SAME ("0:0 60:2", show_scales (h));
	CPPUNIT_ASSERT (h.remove_time (20, 10));
	SAME ("0:0 50:2", show_scales (h));

	/* at the very start: the first scale holds in the new bars, too */
	h.set_scales ({ ScaleChange { 0, k (4) }, ScaleChange { 50, k (2) } });
	CPPUNIT_ASSERT (h.insert_time (0, 10));
	SAME ("0:4 60:2", show_scales (h));
}

void
SongHarmonyTest::undo ()
{
	SongHarmony& h (_session->harmony ());
	XMLNode&     before (h.get_state ());
	h.set_chords ({ ev (0, 100, 0) });
	h.set_scale_at (0, MusicalKey (2, "Major"));
	XMLNode& after (h.get_state ());

	_session->begin_reversible_command ("chords");
	_session->add_command (new MementoCommand<SongHarmony> (h, &before, &after));
	_session->commit_reversible_command ();

	_session->undo (1);
	SAME ("", show (h));
	CPPUNIT_ASSERT (!h.has_scales ());
	_session->redo (1);
	SAME ("0+100:0", show (h));
	SAME ("0:2", show_scales (h));
}

void
SongHarmonyTest::padScales ()
{
	for (int i = 0; i < n_scales; ++i) {
		if (!SongHarmony::valid_pad_scale (3, i)) {
			continue;
		}
		MusicalKey const k (SongHarmony::key_of_pads (3, i));
		int              root, scale;
		CPPUNIT_ASSERT (SongHarmony::pads_of_key (k, root, scale));
		CPPUNIT_ASSERT_EQUAL (3, root);
		CPPUNIT_ASSERT_EQUAL (i, scale);
		for (int n = 0; n < 7; ++n) {
			CPPUNIT_ASSERT (k.in_key (63 + scales[i].st[n]));
		}
	}
	SAME ("Major", SongHarmony::key_of_pads (0, 0).mode_name ());
	SAME ("Minor", SongHarmony::key_of_pads (0, 5).mode_name ());
	SAME ("Harmonic Minor", SongHarmony::key_of_pads (0, 8).mode_name ());

	int root, scale;
	CPPUNIT_ASSERT (!SongHarmony::pads_of_key (MusicalKey (0, "Pentatonic Major"), root, scale));
}

void
SongHarmonyTest::tracksFollowTheSong ()
{
	using Temporal::Beats;
	using Temporal::timepos_t;

	ChanCount const            midi (DataType::MIDI, 1);
	std::shared_ptr<MidiTrack> t = _session->new_midi_track (midi, midi, false, std::shared_ptr<PluginInfo> (), 0, std::shared_ptr<RouteGroup> (), 1, "T", PresentationInfo::max_order, Normal, true).front ();

	int changes = 0;
	PBD::ScopedConnection con;
	t->ScaleProvider::PropertyChanged.connect_same_thread (con, [&changes] (PBD::PropertyChange const& pc) { changes += pc.contains (Properties::musical_mode); });

	_session->harmony ().set_scales ({ ScaleChange { 0, std::make_shared<MusicalKey> (0, "Major") }, ScaleChange { 4 * Beats::PPQN, std::make_shared<MusicalKey> (2, "Major") } });
	CPPUNIT_ASSERT (changes > 0);
	CPPUNIT_ASSERT (!t->own_scale ());
	CPPUNIT_ASSERT_EQUAL (0.f, t->key ()->root ());
	CPPUNIT_ASSERT_EQUAL (0.f, t->key_at (timepos_t (Beats (3, 0)))->root ());
	CPPUNIT_ASSERT_EQUAL (2.f, t->key_at (timepos_t (Beats (4, 0)))->root ());

	t->set_key (new MusicalKey (7, "Dorian"));
	CPPUNIT_ASSERT_EQUAL (7.f, t->key_at (timepos_t (Beats (4, 0)))->root ());
	CPPUNIT_ASSERT_EQUAL (7.f, t->current_key ()->root ());

	/* a scale of its own is saved with the track */
	std::unique_ptr<XMLNode> n (&t->get_state ());
	t->set_key (nullptr);
	CPPUNIT_ASSERT (!t->own_scale ());
	t->set_state (*n, PBD::Stateful::current_state_version);
	CPPUNIT_ASSERT (t->own_scale ());
	CPPUNIT_ASSERT_EQUAL (7.f, t->key ()->root ());
	SAME ("Dorian", t->key ()->mode_name ());

	_session->set_key (new MusicalKey (9, "Minor"));
	CPPUNIT_ASSERT_EQUAL (9.f, _session->key ()->root ());
	CPPUNIT_ASSERT_EQUAL (2.f, _session->key_at (timepos_t (Beats (4, 0)))->root ());
}

void
SongHarmonyTest::notesEndAsTheyBegan ()
{
	MusicalKey const c (0, "Major"), d (2, "Major");
	NoteConformer    nc;
	uint8_t const    on[3] = { 0x90, 61, 100 }, off[3] = { 0x80, 61, 0 }, off2[3] = { 0x90, 61, 0 };

	const int n = nc.conform (&c, ForceHigher, on); /* C# is not in C major */
	CPPUNIT_ASSERT_EQUAL (62, n);
	CPPUNIT_ASSERT_EQUAL (62, nc.conform (&d, ForceHigher, off)); /* it is in D major */
	CPPUNIT_ASSERT_EQUAL (62, nc.conform (&d, ForceHigher, off2));
	CPPUNIT_ASSERT_EQUAL (61, nc.conform (&d, ForceHigher, on));
	CPPUNIT_ASSERT_EQUAL (61, nc.conform (&c, ForceHigher, off));
	CPPUNIT_ASSERT_EQUAL (-1, nc.conform (&c, NoInsert, on));
	CPPUNIT_ASSERT_EQUAL (-1, nc.conform (&d, NoInsert, off)); /* no note off without a note */
	CPPUNIT_ASSERT_EQUAL (61, nc.conform (nullptr, KeyEnforcementPolicy (0), on));
}

void
SongHarmonyTest::placeChords ()
{
	SongHarmony h;
	h.set_chords (SongHarmony::place ({ ev (0, 100, 0), ev (100, 100, 5), ev (200, 100, 7) }, { ev (50, 100, 2) }));
	SAME ("0+50:0 50+100:2 200+100:7", show (h)); /* 0 ends there, 5 started under it */
}

void
SongHarmonyTest::sectionOfTheSession ()
{
	using Temporal::Beats;
	using Temporal::timepos_t;
	const int64_t Q = Beats::PPQN;

	SongHarmony& h (_session->harmony ());
	h.set_chords ({ ev (0, 4 * Q, 0), ev (4 * Q, 4 * Q, 5), ev (8 * Q, 4 * Q, 7) });
	std::string const before = show (h);
	_session->cut_copy_section (timepos_t (Beats (0, 0)), timepos_t (Beats (4, 0)), timepos_t (Beats (8, 0)), CopyPasteSection);
	CPPUNIT_ASSERT_EQUAL ((size_t) 4, h.chords ().size ());
	CPPUNIT_ASSERT_EQUAL (0, h.chords ()[2].chord.root);
	CPPUNIT_ASSERT_EQUAL (8 * Q, h.chords ()[2].start);
	CPPUNIT_ASSERT_EQUAL (12 * Q, h.chords ()[3].start);
	_session->undo (1); /* one step */
	SAME (before, show (h));

	_session->edit_harmony ("nothing", [] (SongHarmony&) {});
	_session->edit_harmony ("clear", [] (SongHarmony& s) { s.set_chords ({}); });
	SAME ("", show (h));
	_session->undo (1);
	SAME (before, show (h));
}
