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

static bool Juke_PreviewTrack(const char *id, bool review)
{
	s_jukeTrackName[0] = 0;
	if (!id) { return false; }
	struct JukePending *p = review ? Juke_Pending(id) : NULL;
	struct MusicRule rule = p ? Juke_Rule(&p->draft) :
	    MusicAssignments_Get((struct MusicTarget){.boss = -1, .track = id});
	if (!rule.count) { return false; }
	struct MusicCatalog catalog = {0};
	bool ok = false;
	if (NativeMusicLibrary_Load(&catalog, NativeTrackLibrary_Current()))
	{
		for (size_t i = 0; i < rule.count && !ok; i++)
		{
			struct MusicPlayback *play = MusicPlayback_Prepare(&catalog, &rule.items[i]);
			ok = play && MusicPreview_Play(play);
			if (!ok) { MusicPlayback_Free(play); }
			else
			{
				for (size_t j = 0; j < catalog.count; j++)
				{
					if (catalog.songs[j].id == rule.items[i].song)
					{
						Juke_Name(s_jukeTrackName, catalog.songs[j].sources->name);
						break;
					}
				}
			}
		}
	}
	MusicCatalog_Clear(&catalog);
	return ok;
}
