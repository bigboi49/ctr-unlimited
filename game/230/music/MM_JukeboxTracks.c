static bool Juke_StartInstall(void)
{
	for (struct JukePending *p = s_pendingRules; p; p = p->next)
	{
		p->included = NativeContentImport_ReviewIncluded(p->identity);
	}
	return NativeContentImport_ReviewCommitStart();
}

static bool Juke_ReviewSave(void)
{
	bool ok = true;
	for (struct JukePending *p = s_pendingRules; p; p = p->next)
	{
		if (!p->included || !NativeTrackRegistry_Find(NativeTrackLibrary_Current(), p->identity, NULL)) { continue; }
		struct MusicRule rule = Juke_Rule(&p->draft);
		if (!MusicAssignments_Save((struct MusicTarget){.boss = -1, .track = p->identity}, &rule)) { ok = false; }
	}
	return ok;
}

static int CustomTracks_MusicChoice(const struct NativeTrackMetadata *track, int *custom)
{
	int retail = NativeTrackLibrary_Music(track);
	*custom = retail < 0 && track->musicPath != NULL;
	if (!*custom) { return retail >= 0 ? retail : CRASH_COVE; }
	return 0;
}

static void Juke_PreviewLocal(const struct NativeTrackMetadata *track)
{
	int custom;
	int choice = CustomTracks_MusicChoice(track, &custom);
	MusicPreview_Request(custom ? -1 : choice, custom ? track : NULL);
}

static bool Juke_PreviewRule(const struct MusicCatalog *catalog, struct MusicRule rule, char *name)
{
	for (size_t i = 0; i < rule.count; i++)
	{
		struct MusicPlayback *play = MusicPlayback_Prepare(catalog, &rule.items[i]);
		if (!play) { continue; }
		if (!MusicPreview_Play(play)) { MusicPlayback_Free(play); return false; }
		if (name)
		{
			for (size_t j = 0; j < catalog->count; j++)
			{
				if (catalog->songs[j].id == rule.items[i].song)
				{
					Juke_Name(name, catalog->songs[j].sources->name);
					break;
				}
			}
		}
		return true;
	}
	return false;
}

static bool Juke_PreviewTrack(const char *id, bool review)
{
	s_jukeTrackName[0] = 0;
	if (!id) { return false; }
	struct JukePending *p = review ? Juke_Pending(id) : NULL;
	struct MusicRule rule = p ? Juke_Rule(&p->draft) :
	    MusicAssignments_Get((struct MusicTarget){.boss = -1, .track = id});
	if (!rule.count) { return false; }
	struct MusicCatalog catalog = {0};
	bool ok = NativeMusicLibrary_Load(&catalog, NativeTrackLibrary_Current()) &&
	          Juke_PreviewRule(&catalog, rule, s_jukeTrackName);
	MusicCatalog_Clear(&catalog);
	return ok;
}
