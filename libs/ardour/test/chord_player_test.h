#include <cppunit/extensions/HelperMacros.h>
#include "test_needing_session.h"

class ChordPlayerTest : public TestNeedingSession
{
	CPPUNIT_TEST_SUITE (ChordPlayerTest);
	CPPUNIT_TEST (playsAndEnds);
	CPPUNIT_TEST (endsOnCycleBoundary);
	CPPUNIT_TEST (chasesAndLoops);
	CPPUNIT_TEST (stopAndBypass);
	CPPUNIT_TEST (editWhileSounding);
	CPPUNIT_TEST (octaveAndChannel);
	CPPUNIT_TEST (twoPlayers);
	CPPUNIT_TEST (audition);
	CPPUNIT_TEST (onTracks);
	CPPUNIT_TEST (anywhere);
	CPPUNIT_TEST (addsMidi);
	CPPUNIT_TEST (holdWhileMoving);
	CPPUNIT_TEST (render);
	CPPUNIT_TEST_SUITE_END ();

public:
	void playsAndEnds ();
	void endsOnCycleBoundary ();
	void chasesAndLoops ();
	void stopAndBypass ();
	void editWhileSounding ();
	void octaveAndChannel ();
	void twoPlayers ();
	void audition ();
	void onTracks ();
	void anywhere ();
	void addsMidi ();
	void holdWhileMoving ();
	void render ();
};
