enum MusicLoopRow { LOOP_POSITION, LOOP_START, LOOP_END, LOOP_PLAY, LOOP_TEST, LOOP_RESET, LOOP_CONFIRM, LOOP_ROWS };

static void MusicLoop_Open(void)
{
	struct MusicStreamInfo *stream = &s_musicFiles.stream;
	if (s_musicFiles.preview && !MusicPreview_StreamReady())
	{
		s_musicFiles.page = FILES_LOOP_WAIT;
		return;
	}
	if (!s_musicFiles.preview || !MusicPreview_LoopInfo(stream))
	{
		s_musicFiles.page = s_musicFiles.manage ? FILES_DETAIL : FILES_REVIEW;
		s_musicFiles.message = LNG_EXPANDED_JB_FAILED;
		return;
	}
	s_musicFiles.points = stream->loop;
	if (!s_musicFiles.points.end) { s_musicFiles.points.end = stream->frames; }
	s_musicFiles.loopRow = LOOP_POSITION;
	s_musicFiles.page = FILES_LOOP_EDITOR;
}

static void MusicLoop_Close(bool save)
{
	struct MusicEdit *edit = MusicFiles_Edit();
	struct MusicStreamInfo *stream = &s_musicFiles.stream;
	if (save)
	{
		edit->loop = s_musicFiles.points;
		if (!edit->loop.start && edit->loop.end == stream->frames) { edit->loop = (struct MusicLoopPoints){0}; }
	}
	if (edit->loop.start != stream->loop.start || edit->loop.end != stream->loop.end)
	{
		MusicPreview_LoopSeek(stream->position, edit->loop);
	}
	if (stream->paused) { MusicPreview_LoopPause(false); }
	s_musicFiles.page = s_musicFiles.manage ? FILES_DETAIL : FILES_REVIEW;
}

static void MusicLoop_Input(u32 buttons)
{
	struct MusicStreamInfo *stream = &s_musicFiles.stream;
	if (!MusicPreview_LoopInfo(stream) || FullScreenMenu_Back(buttons)) { MusicLoop_Close(false); return; }
	struct FullScreenMenu_Scroll scroll = {0};
	buttons |= FullScreenMenu_HeldRepeat((u32)sdata->AnyPlayerHold, FULLSCREEN_MENU_REPEAT_BUTTONS);
	if (buttons & (BTN_UP | BTN_DOWN))
	{
		int direction = buttons & BTN_UP ? -1 : 1;
		s_musicFiles.loopRow = (s16)FullScreenMenu_MoveRow(&scroll, s_musicFiles.loopRow, direction, LOOP_ROWS);
		FullScreenMenu_PlayMoveSound();
	}
	int row = s_musicFiles.loopRow;
	bool confirm = FullScreenMenu_Confirm(buttons);
	struct MusicLoopPoints *points = &s_musicFiles.points;
	if (confirm && row == LOOP_CONFIRM) { MusicLoop_Close(true); return; }
	if (confirm && row == LOOP_RESET)
	{
		*points = (struct MusicLoopPoints){0, stream->frames};
		MusicPreview_LoopSeek(stream->position, (struct MusicLoopPoints){0});
	}
	else if (confirm && row == LOOP_TEST)
	{
		uint64_t lead = 5u * stream->rate;
		MusicPreview_LoopSeek(points->end - points->start > lead ? points->end - lead : points->start, *points);
		MusicPreview_LoopPause(false);
	}
	else if ((buttons & BTN_SQUARE) || (confirm && (row == LOOP_PLAY || row == LOOP_POSITION)))
	{
		MusicPreview_LoopPause(!stream->paused);
	}
	else if (row <= LOOP_END)
	{
		int step = row == LOOP_POSITION ? stream->rate : SDL_max(1, (stream->rate + 50) / 100);
		if (buttons & (BTN_L1 | BTN_R1)) { step = stream->rate * 5; }
		if (buttons & (BTN_L2 | BTN_R2)) { step = 1; }
		int dir = buttons & (BTN_LEFT | BTN_L1 | BTN_L2) ? -1 : buttons & (BTN_RIGHT | BTN_R1 | BTN_R2) ? 1 : 0;
		if (!dir && !confirm) { return; }
		uint64_t value = row == LOOP_START ? points->start : row == LOOP_END ? points->end : stream->position;
		if (confirm) { value = stream->position; }
		else if (dir < 0) { value = value > (uint64_t)step ? value - step : 0; }
		else { value += step; }
		if (row == LOOP_START) { points->start = SDL_min(value, points->end - 1); }
		else if (row == LOOP_END) { points->end = SDL_clamp(value, points->start + 1, stream->frames); }
		else { stream->position = SDL_min(value, stream->frames - 1); }
		// Scrubbing must be able to reach the outro beyond the previous loop.
		if (row == LOOP_POSITION || stream->loop.end) { MusicPreview_LoopSeek(stream->position, (struct MusicLoopPoints){0}); }
	}
	if (buttons) { MusicPreview_LoopInfo(stream); }
}

static void MusicLoop_DrawBar(int y, u32 *ot)
{
	const struct MusicStreamInfo *stream = &s_musicFiles.stream;
	const int width = FULLSCREEN_MENU_VALUE_X - FULLSCREEN_MENU_LABEL_X;
	int start = (int)(s_musicFiles.points.start * width / stream->frames);
	int end = (int)(s_musicFiles.points.end * width / stream->frames);
	int cursor = (int)(stream->position * width / stream->frames);
	RECT bar = {FULLSCREEN_MENU_LABEL_X, y + 2, width, 5};
	RECT range = {bar.x + start, bar.y, SDL_max(1, end - start), bar.h};
	RECT mark = {bar.x + cursor, y, 2, 9};
	static const Color base = {.r = 65, .g = 65, .b = 65}, loop = {.r = 245, .g = 145, .b = 25},
	                   head = {.r = 255, .g = 255, .b = 255};
	struct PrimMem *mem = &sdata->gGT->backBuffer->primMem;
	CTR_Box_DrawSolidBox(&mark, &head, ot, mem);
	CTR_Box_DrawSolidBox(&range, &loop, ot, mem);
	CTR_Box_DrawSolidBox(&bar, &base, ot, mem);
}

static void MusicLoop_DrawRow(const void *context, int row, int y, bool selected, u32 *ot)
{
	(void)context;
	(void)selected;
	if (!row) { MusicLoop_DrawBar(y, ot); return; }
	row--;
	const struct MusicStreamInfo *stream = &s_musicFiles.stream;
	static const int labels[] = {LNG_EXPANDED_CONTENT_MUSIC_POSITION, LNG_EXPANDED_CONTENT_MUSIC_LOOP_START,
	    LNG_EXPANDED_CONTENT_MUSIC_LOOP_END, LNG_EXPANDED_CONTENT_MUSIC_PAUSE, LNG_EXPANDED_CONTENT_MUSIC_LOOP_TEST,
	    LNG_EXPANDED_JB_RESET, LNG_EXPANDED_CONFIRM};
	int label = row == LOOP_PLAY && stream->paused ? LNG_EXPANDED_CUPS_PLAY : labels[row];
	FullScreenMenu_DrawRowLabel(LANG_GetString(label), y, ot);
	if (row <= LOOP_END)
	{
		uint64_t frame = row == LOOP_START ? s_musicFiles.points.start : row == LOOP_END ? s_musicFiles.points.end : stream->position;
		uint64_t ms = frame * 1000 / stream->rate;
		char text[48];
		snprintf(text, sizeof(text), "%02llu:%02u.%03u", (unsigned long long)(ms / 60000),
		         (unsigned)(ms / 1000 % 60), (unsigned)(ms % 1000));
		FullScreenMenu_DrawValueText(text, y, ot);
	}
}

static void MusicLoop_Draw(struct GameTracker *g, u32 *ot)
{
	struct FullScreenMenu_Scroll scroll = {0};
	int row = s_musicFiles.loopRow;
	if (row <= LOOP_END)
	{
		uint64_t frame = row == LOOP_START ? s_musicFiles.points.start : row == LOOP_END ? s_musicFiles.points.end : s_musicFiles.stream.position;
		char hint[64];
		bool ticks = MusicFiles_Format() == MUSIC_CSEQ;
		snprintf(hint, sizeof(hint), "%s %llu    < > %s", ticks ? "TICK" : "PCM",
		         (unsigned long long)frame, row == LOOP_POSITION ? "1S" : "10 MS");
		FullScreenMenu_DrawPromptLines(ticks ? "L1/R1  5S    L2/R2  1 TICK" : "L1/R1  5S    L2/R2  1 PCM", hint, ot);
	}
	FullScreenMenu_DrawScreen(LANG_GetString(LNG_EXPANDED_CONTENT_MUSIC_LOOP), 0, &scroll, LOOP_ROWS + 1,
	                          row + 1, MusicLoop_DrawRow, NULL, g, ot);
}
