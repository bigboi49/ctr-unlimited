/* Included by native_audio.c: owned PCM buffers share its mixer and checkpoints. */
static u32 NativeAudio_TrackVoiceU32(const u8 *p)
{
	u32 value;
	memcpy(&value, p, sizeof(value));
	return SDL_Swap32LE(value);
}

static void NativeAudio_FreeTrackVoiceBank(struct NativeAudioTrackVoiceBank *bank)
{
	if (bank != NULL)
	{
		SDL_free(bank->data);
		SDL_free(bank);
	}
}

static struct NativeAudioTrackVoiceBank *NativeAudio_LoadTrackVoiceBank(const char *path)
{
	enum { MAX_BYTES = 16 * 1024 * 1024, HEADER_BYTES = 32 };
	SDL_IOStream *io = SDL_IOFromFile(path, "rb");
	if (io == NULL) { return NULL; }
	Sint64 size = SDL_GetIOSize(io);
	if (size < HEADER_BYTES || size > MAX_BYTES) { SDL_CloseIO(io); return NULL; }
	struct NativeAudioTrackVoiceBank *bank = SDL_calloc(1, sizeof(*bank));
	if (bank == NULL) { SDL_CloseIO(io); return NULL; }
	bank->data = SDL_malloc((size_t)size);
	bool ok = bank->data != NULL && SDL_ReadIO(io, bank->data, (size_t)size) == (size_t)size;
	SDL_CloseIO(io);
	if (!ok) { NativeAudio_FreeTrackVoiceBank(bank); return NULL; }
	const u8 *raw = bank->data;
	bank->count = NativeAudio_TrackVoiceU32(raw + 8);
	bank->radius = NativeAudio_TrackVoiceU32(raw + 12);
	bank->intervalMs = NativeAudio_TrackVoiceU32(raw + 16);
	bank->staged = memcmp(raw, "CTRV0003", 8) == 0;
	bank->spatial = bank->staged || memcmp(raw, "CTRV0002", 8) == 0;
	const u32 stride = bank->staged ? 32 : (bank->spatial ? 28 : 8);
	const u32 capacity = bank->staged ? NATIVE_TRACK_STAGE_SOURCES : 8;
	ok = (bank->spatial || memcmp(raw, "CTRV0001", 8) == 0) && bank->count <= capacity &&
	     HEADER_BYTES + bank->count * stride <= (u32)size;
	if (bank->count != 0)
	{
		ok = ok && bank->radius >= 625 && bank->radius <= 9375 &&
		     bank->intervalMs >= 10000 && bank->intervalMs <= 120000;
	}
	for (int axis = 0; axis < 3; axis++)
	{
		bank->position[axis] = (s32)NativeAudio_TrackVoiceU32(raw + 20 + axis * 4);
		ok = ok && bank->position[axis] >= -1000000 && bank->position[axis] <= 1000000;
	}
	for (u32 i = 0; ok && i < bank->count; i++)
	{
		const u8 *record = raw + HEADER_BYTES + i * stride;
		bank->frames[i] = NativeAudio_TrackVoiceU32(record);
		bank->offsets[i] = NativeAudio_TrackVoiceU32(record+4);
		if (bank->spatial)
		{
			const u32 radius = NativeAudio_TrackVoiceU32(record+8);
			const u32 interval = NativeAudio_TrackVoiceU32(record+12);
			if (radius < 625 || radius > 9375 || interval < 10000 || interval > 120000) { ok = false; break; }
			bank->sources[i].radius = radius;
			bank->sources[i].interval = interval;
			const u32 range = bank->staged ? NativeAudio_TrackVoiceU32(record+28) : 0x00030001u;
			bank->sources[i].first = range & 65535u;
			bank->sources[i].last = (range >> 16) & 0xffu;
			bank->sources[i].event = (u8)(range >> 25);
			if (bank->sources[i].event > TRACK_IMPACT_ICE_WALL ||
			    (bank->sources[i].event && (range & 0x01000000u))) { ok = false; break; }
			bank->hasImpacts |= bank->sources[i].event != 0;
			bank->sources[i].dialogue = (range & 0x01000000u) != 0;
			if (!bank->sources[i].first || bank->sources[i].first > bank->sources[i].last ||
			    bank->sources[i].last > 3) { ok = false; break; }
			for (int axis=0; axis<3; axis++)
			{
				bank->sources[i].position[axis] = (s32)NativeAudio_TrackVoiceU32(record+16+axis*4);
			}
		}
		ok = bank->frames[i] > 0 && bank->frames[i] <= NATIVE_AUDIO_SAMPLE_RATE * 20 &&
		     bank->offsets[i] >= HEADER_BYTES + bank->count * stride && bank->offsets[i] % 4 == 0 &&
		     bank->offsets[i] <= (u32)size && bank->frames[i] <= ((u32)size - bank->offsets[i]) / 4;
	}
	if (!ok) { NativeAudio_FreeTrackVoiceBank(bank); return NULL; }
	return bank;
}

void NativeAudio_ClearTrackVoice(void)
{
	NativeAudio_LockOutput();
	NativeAudio_FreeTrackVoiceBank(s_audio.trackVoiceBank);
	s_audio.trackVoiceBank = NULL;
	memset(&s_audio.trackVoice, 0, sizeof(s_audio.trackVoice));
	NativeAudio_UnlockOutput();
}

int NativeAudio_PrepareTrackVoice(const char *path)
{
	NativeAudio_ClearTrackVoice();
	if (path == NULL || strlen(path) >= sizeof(s_audio.trackVoice.path)) { return 0; }
	struct NativeAudioTrackVoiceBank *bank = NativeAudio_LoadTrackVoiceBank(path);
	if (bank == NULL) { return 0; }
	NativeAudio_LockOutput();
	s_audio.trackVoiceBank = bank;
	memcpy(s_audio.trackVoice.path, path, strlen(path) + 1);
	s_audio.trackVoice.nextMs = bank->spatial ? 0 : 8000;
	NativeAudio_UnlockOutput();
	return 1;
}

static int NativeAudio_EmitterGain(const s32 *pos, s64 radius, int x, int y, int z)
{
	s64 dx = (s64)x - pos[0], dy = (s64)y - pos[1], dz = (s64)z - pos[2];
	/* Reject before squaring to keep arbitrary host coordinates bounded. */
	if (dx < -radius || dx > radius || dy < -radius || dy > radius || dz < -radius || dz > radius) { return 0; }
	s64 square = dx * dx + dy * dy + dz * dz, maximum = radius * radius;
	if (square >= maximum) { return 0; }
	return square <= maximum / 4 ? 255 : (int)((maximum - square) * 255 / (maximum - maximum / 4));
}

int NativeAudio_TrackVoiceGain(int x, int y, int z)
{
	unsigned source;
	return NativeAudio_TrackEmitterGain(x,y,z,&source);
}

int NativeAudio_TrackEmitterGain(int x, int y, int z, unsigned *source)
{
	return NativeAudio_StageEmitterGain(x,y,z,1,source);
}

int NativeAudio_StageEmitterGain(int x, int y, int z, unsigned stage, unsigned *source)
{
	*source = 0;
	const struct NativeAudioTrackVoiceBank *bank = s_audio.trackVoiceBank;
	if (!bank || !bank->count) { return 0; }
	if (!bank->spatial) { return NativeAudio_EmitterGain(bank->position, bank->radius, x, y, z); }

	// The shared mix follows the closest audible prop across all listeners.
	int best = 0;
	for (u32 i=0; i<bank->count; i++)
	{
		if (bank->sources[i].event) { continue; }
		if (stage < bank->sources[i].first || stage > bank->sources[i].last) { continue; }
		int strength = NativeAudio_EmitterGain(bank->sources[i].position,bank->sources[i].radius,x,y,z);
		// For dialogue, wait until the line is audible,
		// then play it once, even if the kart has already left the scene.
		if (bank->sources[i].dialogue)
		{
			if (strength < 164 || (s_audio.trackVoice.sequence & (1u << i))) { continue; }
			// A full-volume ambient source must not mask a pending scene line.
			*source = i;
			return 255;
		}
		if (strength > best) { best = strength; *source = i; }
	}
	return best;
}

void NativeAudio_PlayTrackImpact(unsigned event, int gain, int effectsVolume)
{
	if (!event || gain <= 0 || effectsVolume <= 0) { return; }
	bool first = false;
	NativeAudio_LockOutput();
	struct NativeAudioTrackVoiceBank *bank = s_audio.trackVoiceBank;
	if (bank && bank->hasImpacts)
	{
		for (u32 i=0; i<bank->count; ++i)
		{
			if (bank->sources[i].event != event) { continue; }
			const int level = SDL_clamp(gain,0,255) * SDL_clamp(effectsVolume,0,255) / 255;
			// Avoid a machine-gun retrigger as a pack breaks adjacent halves.
			if (bank->impact[i].gain && bank->impact[i].frame < NATIVE_AUDIO_SAMPLE_RATE / 5)
			{
				if (level > bank->impact[i].gain) { bank->impact[i].gain = level; }
				break;
			}
			bank->impact[i].frame = 0;
			bank->impact[i].gain = level;
			first = !bank->impact[i].logged;
			bank->impact[i].logged = true;
			break;
		}
	}
	NativeAudio_UnlockOutput();
	if (first)
	{
		Platform_Log("[TRACK FX] Impact cue %u started at gain %d\n",event,gain);
	}
}

void NativeAudio_StopTrackVoice(void)
{
	NativeAudio_LockOutput();
	s_audio.trackVoice.playing = false;
	s_audio.trackVoice.frame = 0;
	struct NativeAudioTrackVoiceBank *bank = s_audio.trackVoiceBank;
	if (bank && bank->hasImpacts) { memset(bank->impact,0,sizeof(bank->impact)); }
	NativeAudio_UnlockOutput();
}

void NativeAudio_TickTrackVoice(int elapsedMs, int gain, int voiceVolume)
{
	NativeAudio_TickTrackEmitter(elapsedMs,gain,voiceVolume,0);
}

void NativeAudio_TickTrackEmitter(int elapsedMs, int gain, int voiceVolume, unsigned choice)
{
	NativeAudio_TickStageEmitter(elapsedMs,gain,voiceVolume,voiceVolume,choice);
}

static bool NativeAudio_StageAmbience(const struct NativeAudioTrackVoiceBank *bank, unsigned choice)
{
	return bank && bank->staged && choice < bank->count && !bank->sources[choice].dialogue;
}

void NativeAudio_TickStageEmitter(int elapsedMs, int gain, int voiceVolume, int effectsVolume, unsigned choice)
{
	NativeAudio_LockOutput();
	struct NativeAudioTrackVoiceState *voice = &s_audio.trackVoice;
	const struct NativeAudioTrackVoiceBank *bank = s_audio.trackVoiceBank;
	const bool spatial = bank && bank->spatial;
	if (bank && bank->staged && voice->playing &&
	    bank->sources[voice->clip].dialogue)
	{
		voice->volume = SDL_clamp(voiceVolume, 0, 255);
		NativeAudio_UnlockOutput();
		return;
	}
	if (spatial)
	{
		if (choice >= bank->count || bank->sources[choice].event) { gain = 0; }
		if (!gain || choice != voice->clip) { voice->playing = false; voice->frame = 0; }
	}
	voice->gain = SDL_clamp(gain, 0, 255);
	voice->volume = SDL_clamp(NativeAudio_StageAmbience(bank,choice) ? effectsVolume : voiceVolume, 0, 255);
	bool start = bank != NULL && bank->count != 0 && elapsedMs >= 0 &&
	             ((u32)elapsedMs >= voice->nextMs || (spatial && choice != voice->clip)) && voice->gain > 0 && voice->volume > 0 &&
	             !voice->playing && !s_audio.xa.active && !s_audio.pauseXA;
	if (start)
	{
		voice->clip = spatial ? choice : voice->sequence++ % bank->count;
		if (bank->staged && bank->sources[choice].dialogue)
		{
			voice->sequence |= 1u << choice;
		}
		voice->frame = 0;
		voice->playing = true;
		voice->nextMs = (u32)elapsedMs + (spatial ? bank->sources[choice].interval : bank->intervalMs);
	}
	NativeAudio_UnlockOutput();
	if (start)
	{
		Platform_Log("[TRACK VOICE] Clip %u started at %d ms (gain %d)\n", voice->clip, elapsedMs, gain);
		fflush(stdout);
	}
}

static int NativeAudio_RestoreTrackVoiceBank(const struct NativeAudioTrackVoiceState *state,
                                           struct NativeAudioTrackVoiceBank **result)
{
	*result = NULL;
	if (memchr(state->path, '\0', sizeof(state->path)) == NULL || state->gain < 0 || state->gain > 255 ||
	    state->volume < 0 || state->volume > 255) { return 0; }
	if (state->path[0] == '\0') { return !state->playing && state->frame == 0; }
	struct NativeAudioTrackVoiceBank *bank = NativeAudio_LoadTrackVoiceBank(state->path);
	if (bank == NULL) { return 0; }
	if ((bank->count == 0 && (state->playing || state->frame != 0)) ||
	    (bank->count != 0 && (state->clip >= bank->count || state->frame >= bank->frames[state->clip])))
	{
		NativeAudio_FreeTrackVoiceBank(bank);
		return 0;
	}
	*result = bank;
	return 1;
}
