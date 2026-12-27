#include <platform/music/native_music_catalog.h>
#include <platform/music/music_playback.h>

struct MusicEntry *MusicCatalog_Song(const struct MusicCatalog *catalog, uint64_t id)
{
	for (size_t i = 0; i < catalog->count; i++)
	{
		if (catalog->songs[i].id == id) { return &catalog->songs[i]; }
	}
	return NULL;
}

struct MusicBank *MusicCatalog_Bank(const struct MusicCatalog *catalog, uint64_t id)
{
	for (size_t i = 0; i < catalog->bankCount; i++)
	{
		if (catalog->banks[i].id == id) { return &catalog->banks[i]; }
	}
	return NULL;
}

const struct MusicEntry *MusicCatalog_Resolve(const struct MusicCatalog *catalog, const struct MusicSelection *item)
{
	if (!catalog || !item || (item->count && !item->corrections)) { return NULL; }
	const struct MusicEntry *song = MusicCatalog_Song(catalog, item->song);
	if (!song || (!item->bank && !item->count)) { return song; }
	if (song->format != MUSIC_CSEQ) { return NULL; }
	if (item->bank == MUSIC_BANK_RANDOM) { return !item->count && catalog->bankCount ? song : NULL; }
	if (item->bank && !MusicCatalog_Bank(catalog, item->bank)) { return NULL; }
	return song;
}
