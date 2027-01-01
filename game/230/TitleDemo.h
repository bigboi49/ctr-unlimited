#ifndef CTR_TITLE_DEMO_H
#define CTR_TITLE_DEMO_H

#include <platform/custom-tracks/native_track_library.h>

static inline int MM_Title_DemoLevel(unsigned demo, const struct MainMenu_LevelRow *tracks,
                                     const struct NativeTrackRegistry *customTracks)
{
	enum { TITLE_DEMO_KINDS = 2 };
	if (customTracks != NULL)
	{
		const unsigned turn = demo / TITLE_DEMO_KINDS;
		const bool customTurn = demo % TITLE_DEMO_KINDS == 0;
		// On original turns we only need to know whether the rotation is mixed.
		const int custom = NativeTrackLibrary_PickOffered(customTracks, NATIVE_TRACK_DETECTED_ARCADE, customTurn ? turn : 0);
		if (custom >= 0)
		{
			return customTurn ? custom : tracks[turn & TITLE_DEMO_INDEX_MASK].levID;
		}
	}
	return tracks[demo & TITLE_DEMO_INDEX_MASK].levID;
}

#endif
