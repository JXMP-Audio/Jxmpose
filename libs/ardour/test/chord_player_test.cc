#include <set>

#include "ardour/amp.h"
#include "ardour/audio_track.h"
#include "ardour/buffer_set.h"
#include "ardour/chord_player.h"
#include "ardour/midi_buffer.h"
#include "ardour/midi_model.h"
#include "ardour/midi_region.h"
#include "ardour/midi_source.h"
#include "ardour/midi_track.h"
#include "ardour/session.h"
#include "ardour/song_harmony.h"

#include "chord_player_test.h"

CPPUNIT_TEST_SUITE_REGISTRATION (ChordPlayerTest);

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

static samplepos_t
at (int64_t ticks)
{
	return timepos_t (Beats::ticks (ticks)).samples ();
}

/** runs a player and follows its notes */
struct Runner {
	Runner (Session& s) : player (s)
	{
		player.activate ();
		bufs.ensure_buffers (DataType::MIDI, 1, 8192);
		bufs.set_count (ChanCount (DataType::MIDI, 1));
	}

	void cycle (samplepos_t start, pframes_t n, double speed = 1.0)
	{
		bufs.get_midi (0).clear ();
		player.run (bufs, start, start + n, speed, n, true);
		for (auto const& e : bufs.get_midi (0)) {
			const int note = e.buffer ()[1];
			channel        = e.buffer ()[0] & 0xf;
			if (e.is_note_on ()) {
				CPPUNIT_ASSERT (on.insert (note).second); /* never twice */
				++ons;
			} else if (e.is_note_off ()) {
				CPPUNIT_ASSERT (on.erase (note) == 1);
			}
		}
	}

	void play (samplepos_t from, samplepos_t to, pframes_t n = 1024)
	{
		for (; from < to; from += n) {
			cycle (from, n);
		}
	}

	ChordPlayer   player;
	BufferSet     bufs;
	std::set<int> on;
	int           ons     = 0;
	int           channel = -1;
};

static std::set<int>
notes (int root)
{
	std::vector<int> p (chord_pitches (Chord { root, 0, 0, -1, 0, 0 }));
	return std::set<int> (p.begin (), p.end ());
}

void
ChordPlayerTest::playsAndEnds ()
{
	_session->harmony ().set_chords ({ ev (Q, Q, 0), ev (2 * Q, Q, 5) });
	Runner r (*_session);
	r.play (0, at (Q) - 2048);
	CPPUNIT_ASSERT (r.on.empty ());
	r.play (at (Q) - 2048, at (Q) + 4096);
	CPPUNIT_ASSERT (r.on == notes (0));
	Runner q (*_session);
	q.play (0, at (2 * Q) + 4096);
	CPPUNIT_ASSERT (q.on == notes (5));
	q.play (at (2 * Q) + 4096 + 1024, at (4 * Q));
	CPPUNIT_ASSERT (q.on.empty ());
}

void
ChordPlayerTest::endsOnCycleBoundary ()
{
	_session->harmony ().set_chords ({ ev (0, Q, 0) });
	const samplepos_t end = at (Q);
	Runner            r (*_session);
	r.cycle (0, 1024);
	CPPUNIT_ASSERT (r.on == notes (0));
	r.cycle (1024, end - 1024); /* the cycle ends right where the chord ends */
	r.cycle (end, 1024);
	CPPUNIT_ASSERT (r.on.empty ());
}

void
ChordPlayerTest::chasesAndLoops ()
{
	_session->harmony ().set_chords ({ ev (0, 4 * Q, 0), ev (4 * Q, 4 * Q, 5) });
	Runner r (*_session);
	r.cycle (at (Q), 1024); /* into the middle */
	CPPUNIT_ASSERT (r.on == notes (0));
	r.play (at (Q) + 1024, at (5 * Q));
	CPPUNIT_ASSERT (r.on == notes (5));
	r.cycle (at (Q), 1024); /* back */
	CPPUNIT_ASSERT (r.on == notes (0));
}

void
ChordPlayerTest::stopAndBypass ()
{
	_session->harmony ().set_chords ({ ev (0, 8 * Q, 0) });
	Runner r (*_session);
	r.play (0, 4096);
	CPPUNIT_ASSERT (r.on == notes (0));
	r.cycle (4096, 1024, 0); /* stop */
	CPPUNIT_ASSERT (r.on.empty ());
	r.play (4096, 8192);
	CPPUNIT_ASSERT (r.on == notes (0));
	r.player.deactivate ();
	r.cycle (8192, 1024);
	CPPUNIT_ASSERT (r.on.empty ());
	r.player.activate ();
	r.cycle (9216, 1024);
	CPPUNIT_ASSERT (r.on == notes (0));
}

void
ChordPlayerTest::editWhileSounding ()
{
	_session->harmony ().set_chords ({ ev (0, 8 * Q, 0) });
	Runner r (*_session);
	r.play (0, 4096);
	_session->harmony ().set_chords ({ ev (0, 8 * Q, 7) });
	r.cycle (4096, 1024);
	CPPUNIT_ASSERT (r.on == notes (7));
	_session->harmony ().set_chords ({});
	r.cycle (5120, 1024);
	CPPUNIT_ASSERT (r.on.empty ());
}

void
ChordPlayerTest::octaveAndChannel ()
{
	_session->harmony ().set_chords ({ ev (0, 8 * Q, 0) });
	Runner r (*_session);
	r.player.set_octave (-1);
	r.player.set_channel (4);
	r.player.set_velocity (0); /* 1 is the least, 0 would be a note off */
	r.cycle (0, 1024);
	std::set<int> want;
	for (int n : notes (0)) {
		want.insert (n - 12);
	}
	CPPUNIT_ASSERT (r.on == want);
	CPPUNIT_ASSERT_EQUAL (4, r.channel);
	CPPUNIT_ASSERT_EQUAL (1, (int) r.player.velocity ());
	r.player.set_channel (5); /* the notes end on the channel they started on */
	r.cycle (1024, 1024);
	CPPUNIT_ASSERT (r.on == want);
	r.player.set_octave (9);
	CPPUNIT_ASSERT_EQUAL (3, r.player.octave ());

	std::unique_ptr<XMLNode> n (&r.player.get_state ());
	ChordPlayer              c (*_session);
	c.set_state (*n, 0);
	CPPUNIT_ASSERT_EQUAL (3, c.octave ());
	CPPUNIT_ASSERT_EQUAL (5, (int) c.channel ());
}

void
ChordPlayerTest::twoPlayers ()
{
	_session->harmony ().set_chords ({ ev (0, 8 * Q, 0) });
	Runner a (*_session), b (*_session);
	b.player.set_octave (1);
	a.cycle (0, 1024);
	b.cycle (0, 1024);
	CPPUNIT_ASSERT (a.on == notes (0));
	CPPUNIT_ASSERT (b.on != a.on);
	CPPUNIT_ASSERT_EQUAL (a.on.size (), b.on.size ());
}

void
ChordPlayerTest::audition ()
{
	Runner r (*_session);
	r.player.audition ({ 60, 64 });
	r.cycle (0, 1024, 0); /* also while stopped */
	CPPUNIT_ASSERT (r.on == std::set<int> ({ 60, 64 }));
	r.cycle (0, 1024, 0);
	CPPUNIT_ASSERT_EQUAL (2, r.ons);
	r.player.audition ({ 60 });
	r.cycle (0, 1024, 0);
	CPPUNIT_ASSERT (r.on == std::set<int> ({ 60 }));
	r.player.end_audition ();
	r.cycle (0, 1024, 0);
	CPPUNIT_ASSERT (r.on.empty ());
	r.player.audition ({ 60 });
	r.cycle (0, 1024, 0);
	r.player.deactivate ();
	r.cycle (0, 1024, 0);
	CPPUNIT_ASSERT (r.on.empty ());
}

void
ChordPlayerTest::onTracks ()
{
	ChanCount const            midi (DataType::MIDI, 1);
	std::shared_ptr<MidiTrack> t = _session->new_midi_track (midi, midi, false, std::shared_ptr<PluginInfo> (), 0, std::shared_ptr<RouteGroup> (), 1, "Pad", PresentationInfo::max_order, Normal, true).front ();
	CPPUNIT_ASSERT (!t->chord_player ());
	CPPUNIT_ASSERT_EQUAL (0, t->add_chord_player ());
	std::shared_ptr<ChordPlayer> cp = t->chord_player ();
	CPPUNIT_ASSERT (cp && cp->active ());
	CPPUNIT_ASSERT_EQUAL (0, t->add_chord_player ()); /* still one */
	CPPUNIT_ASSERT (cp == t->chord_player ());
	cp->set_velocity (77);

	std::unique_ptr<XMLNode> n (&t->get_state ());
	CPPUNIT_ASSERT_EQUAL (0, t->remove_processor (cp));
	CPPUNIT_ASSERT (!t->chord_player ());
	t->set_state (*n, PBD::Stateful::current_state_version);
	CPPUNIT_ASSERT (t->chord_player ());
	CPPUNIT_ASSERT_EQUAL (77, (int) t->chord_player ()->velocity ());
	CPPUNIT_ASSERT (!t->was_chord_track ());
}

/** at any place, several of them, also on an audio track; and saved that way */
void
ChordPlayerTest::anywhere ()
{
	ChanCount const            midi (DataType::MIDI, 1);
	std::shared_ptr<Route>     m = _session->new_midi_track (midi, midi, false, std::shared_ptr<PluginInfo> (), 0, std::shared_ptr<RouteGroup> (), 1, "Pad", PresentationInfo::max_order, Normal, true).front ();
	std::shared_ptr<Route>     a = _session->new_audio_track (2, 2, std::shared_ptr<RouteGroup> (), 1, "Audio", PresentationInfo::max_order, Normal, true).front ();

	for (auto const& r : { m, a }) {
		std::shared_ptr<ChordPlayer> pre (new ChordPlayer (*_session));
		std::shared_ptr<ChordPlayer> post (new ChordPlayer (*_session));
		pre->set_octave (1);
		post->set_octave (-1);
		CPPUNIT_ASSERT_EQUAL (0, r->add_processor_by_index (pre, 0));
		CPPUNIT_ASSERT_EQUAL (0, r->add_processor_by_index (post, -1));

		auto check = [&] () {
			std::vector<std::shared_ptr<ChordPlayer>> const all (r->chord_players ());
			CPPUNIT_ASSERT_EQUAL ((size_t) 2, all.size ());
			CPPUNIT_ASSERT_EQUAL (1, all[0]->octave ());
			CPPUNIT_ASSERT_EQUAL (-1, all[1]->octave ());
			CPPUNIT_ASSERT_EQUAL ((uint32_t) 1, all[0]->output_streams ().n_midi ());
			CPPUNIT_ASSERT_EQUAL ((uint32_t) (r == a ? 2 : 0), all[1]->output_streams ().n_audio ());
			/* one on each side of the fader */
			std::vector<Processor*> order;
			r->foreach_processor ([&] (std::weak_ptr<Processor> w) { order.push_back (w.lock ().get ()); });
			auto pos = [&] (Processor* p) { return std::find (order.begin (), order.end (), p) - order.begin (); };
			CPPUNIT_ASSERT (pos (all[0].get ()) < pos (r->amp ().get ()));
			CPPUNIT_ASSERT (pos (all[1].get ()) > pos (r->amp ().get ()));
		};
		check ();

		/* the first that is not bypassed */
		CPPUNIT_ASSERT (r->chord_player () == pre);
		pre->deactivate ();
		CPPUNIT_ASSERT (r->chord_player () == post);
		pre->activate ();

		std::unique_ptr<XMLNode> n (&r->get_state ());
		CPPUNIT_ASSERT_EQUAL (0, r->remove_processor (pre));
		CPPUNIT_ASSERT_EQUAL (0, r->remove_processor (post));
		CPPUNIT_ASSERT (r->chord_players ().empty ());
		r->set_state (*n, PBD::Stateful::current_state_version);
		check ();

		/* swapped by a drag */
		std::vector<std::shared_ptr<ChordPlayer>> const all (r->chord_players ());
		Route::ProcessorList                            order;
		r->foreach_processor ([&] (std::weak_ptr<Processor> w) {
			std::shared_ptr<Processor> p (w.lock ());
			if (p->display_to_user ()) {
				order.push_back (p == all[0] ? all[1] : p == all[1] ? all[0] : p);
			}
		});
		CPPUNIT_ASSERT_EQUAL (0, r->reorder_processors (order));
		for (int i = 0; i < 100 && r->chord_players ()[0] != all[1]; ++i) {
			g_usleep (10000); /* done by the process thread */
		}
		CPPUNIT_ASSERT (r->chord_players ()[0] == all[1]);
		CPPUNIT_ASSERT (r->chord_players ()[1] == all[0]);
	}
}

/** where there is only audio */
void
ChordPlayerTest::addsMidi ()
{
	_session->harmony ().set_chords ({ ev (0, 4 * Q, 0) });
	Runner    r (*_session);
	ChanCount out;
	CPPUNIT_ASSERT (r.player.can_support_io_configuration (ChanCount (DataType::AUDIO, 2), out));
	CPPUNIT_ASSERT (out == ChanCount::max (ChanCount (DataType::AUDIO, 2), ChanCount (DataType::MIDI, 1)));
	CPPUNIT_ASSERT (r.player.can_support_io_configuration (ChanCount (DataType::MIDI, 2), out));
	CPPUNIT_ASSERT (out == ChanCount (DataType::MIDI, 2));

	r.bufs.ensure_buffers (DataType::AUDIO, 2, 8192);
	for (int i = 0; i < 3; ++i) {
		/* notes left in the buffer by others are not heard again */
		uint8_t d[3] = { 0x90, 1, 1 };
		r.bufs.set_count (ChanCount (DataType::MIDI, 1));
		r.bufs.get_midi (0).insert_event (Evoral::Event<samplepos_t> (Evoral::MIDI_EVENT, 0, 3, d));
		r.bufs.set_count (ChanCount (DataType::AUDIO, 2));
		r.player.run (r.bufs, i * 1024, (i + 1) * 1024, 1.0, 1024, true);
		CPPUNIT_ASSERT_EQUAL ((uint32_t) 1, r.bufs.count ().n_midi ());
		CPPUNIT_ASSERT_EQUAL ((uint32_t) 2, r.bufs.count ().n_audio ());
		std::set<int> on;
		for (auto const& e : r.bufs.get_midi (0)) {
			CPPUNIT_ASSERT (e.is_note_on ());
			on.insert (e.buffer ()[1]);
		}
		CPPUNIT_ASSERT (on == (i ? std::set<int> () : notes (0)));
	}
}

void
ChordPlayerTest::holdWhileMoving ()
{
	_session->harmony ().set_chords ({ ev (0, 4 * Q, 0) });
	Runner r (*_session);
	r.cycle (0, 1024);
	CPPUNIT_ASSERT (r.on == notes (0));
	r.player.hold (); /* nobody runs it here: gives up waiting */
	r.cycle (1024, 1024);
	CPPUNIT_ASSERT (r.on.empty ());
	r.cycle (2048, 1024);
	CPPUNIT_ASSERT (r.on.empty ());
	r.player.release ();
	r.cycle (3072, 1024);
	CPPUNIT_ASSERT (r.on == notes (0)); /* goes on in the chord */
}

void
ChordPlayerTest::render ()
{
	std::shared_ptr<MidiRegion> r = std::dynamic_pointer_cast<MidiRegion> (ChordPlayer::render (*_session, { ev (0, Q, 0), ev (Q, Q, 5) }, 2 * Q, "Chords", 2, 90, 0));
	CPPUNIT_ASSERT (r);
	CPPUNIT_ASSERT_EQUAL (2 * Q, r->length ().beats ().to_ticks ());
	CPPUNIT_ASSERT_EQUAL (notes (0).size () + notes (5).size (), r->midi_source ()->model ()->notes ().size ());
	CPPUNIT_ASSERT (!ChordPlayer::render (*_session, {}, Q, "none", 0, 90, 0));
}
