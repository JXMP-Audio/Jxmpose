#include <cppunit/extensions/HelperMacros.h>
#include "test_needing_session.h"

class ChordTrackConversionTest : public TestNeedingSession
{
	CPPUNIT_TEST_SUITE (ChordTrackConversionTest);
	CPPUNIT_TEST (oneTrack);
	CPPUNIT_TEST (layersAndMutedRegions);
	CPPUNIT_TEST (severalTracks);
	CPPUNIT_TEST (sharedPlaylist);
	CPPUNIT_TEST (readOnly);
	CPPUNIT_TEST_SUITE_END ();

public:
	void tearDown ();
	void oneTrack ();
	void layersAndMutedRegions ();
	void severalTracks ();
	void sharedPlaylist ();
	void readOnly ();

private:
	std::string _dir;
	void        reopen_as_old_session ();
};
