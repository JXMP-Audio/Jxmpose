#include <cppunit/extensions/HelperMacros.h>
#include "test_needing_session.h"

class SongHarmonyTest : public TestNeedingSession
{
	CPPUNIT_TEST_SUITE (SongHarmonyTest);
	CPPUNIT_TEST (chordsAreCleaned);
	CPPUNIT_TEST (keyByPlace);
	CPPUNIT_TEST (stateRoundTrip);
	CPPUNIT_TEST (damagedKeys);
	CPPUNIT_TEST (nearestNote);
	CPPUNIT_TEST (sectionDelete);
	CPPUNIT_TEST (sectionInsert);
	CPPUNIT_TEST (sectionCopy);
	CPPUNIT_TEST (sectionMove);
	CPPUNIT_TEST (scalesFollowSections);
	CPPUNIT_TEST (undo);
	CPPUNIT_TEST (placeChords);
	CPPUNIT_TEST (sectionOfTheSession);
	CPPUNIT_TEST (padScales);
	CPPUNIT_TEST (tracksFollowTheSong);
	CPPUNIT_TEST (notesEndAsTheyBegan);
	CPPUNIT_TEST_SUITE_END ();

public:
	void chordsAreCleaned ();
	void keyByPlace ();
	void stateRoundTrip ();
	void damagedKeys ();
	void nearestNote ();
	void sectionDelete ();
	void sectionInsert ();
	void sectionCopy ();
	void sectionMove ();
	void scalesFollowSections ();
	void undo ();
	void placeChords ();
	void sectionOfTheSession ();
	void padScales ();
	void tracksFollowTheSong ();
	void notesEndAsTheyBegan ();
};
