#include <common.h>
#include <custom-characters/character_resources.h>
#include <platform/custom-characters/native_character_model.h>
#include <platform/native_external_file.h>
#include <platform/native_log.h>
#include <platform/graphics/native_character_detail.h>
#include <platform/native_model_textures.h>
#include <platform/custom-characters/native_character_preview.h>
#include <game/custom-characters/character_policy.h>
#include <limits.h>
#include <game/LOAD/LOAD_CharacterDetail.h>
#include "LOAD_CharacterAnimations.c"
#include "LOAD_CharacterLod.c"
#include "../LOAD_ModelFootprint.c"

// Largest model file read into host memory, for previews and candidates.
enum { LOAD_CHARACTER_MODEL_HOST_MAX_BYTES = 32 * 1024 * 1024 };

// Custom previews live in host memory, so browsing any number of characters cannot
// exhaust the menu's pack. Every viewport requests its current preview each frame,
// so with more entries than viewports the least recently used one is never shown.
enum { LOAD_CHARACTER_PREVIEW_CACHE_COUNT = 2 * len(((struct GameTracker *)0)->pushBuffer) };

// The installed tier is a ceiling, independent of the authored hi/med slot.
// Auto keeps the standard proximity rule for geometry. Texture swaps happen
// at load time only and never as the camera passes a racer.
static int LOAD_CharacterQuality(void)
{
	if (g_config.characterDetail == CHARACTER_DETAIL_LOW) { return NATIVE_CHARACTER_QUALITY_LOW; }
	if (g_config.characterDetail == CHARACTER_DETAIL_BALANCED ||
	    (g_config.characterDetail == CHARACTER_DETAIL_AUTO && g_config.performanceMode))
	{
		return NATIVE_CHARACTER_QUALITY_MEDIUM;
	}
	return NATIVE_CHARACTER_QUALITY_HIGH;
}

struct LOAD_CharacterPreview
{
	struct ModelHeader *reduced;
	int quality;
	unsigned char installedQuality;
	char identity[NATIVE_CHARACTER_TEXT_BYTES];
	void *buffer;
	struct NativeModelTextureLease *textures;
	struct NativeCharacterPreviewJob *pending;
	// NULL when the model could not be loaded: the retail base is shown instead.
	struct Model *model;
	u32 lastUse;
};

static struct LOAD_CharacterPreview s_characterPreviews[LOAD_CHARACTER_PREVIEW_CACHE_COUNT];
static u32 s_characterPreviewClock;

static void LOAD_ReleaseCharacterPreview(struct LOAD_CharacterPreview *preview)
{
	NativeCharacterPreview_Discard(preview->pending);
	NativeModelTextures_ReleasePreview(preview->textures);
	free(preview->reduced);
	free(preview->buffer);
	memset(preview, 0, sizeof(*preview));
}

void LOAD_ResetCharacterModelCache(void)
{
	memset(sdata->customDriverModels, 0, sizeof(sdata->customDriverModels));
	LOAD_ResetModelFootprints();
	for (size_t index = 0; index < len(s_characterPreviews); index++)
	{
		LOAD_ReleaseCharacterPreview(&s_characterPreviews[index]);
	}
	s_characterPreviewClock = 0;
}

// Reads a validated envelope into host memory. maxBytes bounds its arena payload;
// the optional host texture trailer has a separate file/cache budget.
static void *LOAD_ReadCustomCharacterFileOwned(const char *path, size_t maxBytes, size_t *size,
                                              struct NativeModelTextureLease **textures, unsigned char *installedQuality)
{
	if (textures != NULL) { *textures = NULL; }
	void *bytes = NativeCharacterModel_LoadQuality(path, LOAD_CHARACTER_MODEL_HOST_MAX_BYTES, size, LOAD_CharacterQuality(), installedQuality);
	if (bytes == NULL)
	{
		Platform_LogWarn("[Custom Characters] Cannot load %s; using the retail base\n", path);
		return NULL;
	}
	bool prepared = textures != NULL
	    ? NativeModelTextures_PreparePreview(bytes, *size, size, textures)
	    : NativeModelTextures_Prepare(bytes, *size, size);
	if (!prepared || !NativeCharacterModel_Validate(bytes, *size) || MEMPACK_ALIGN_SIZE(*size) > maxBytes)
	{
		Platform_LogWarn("[Custom Characters] Model or native textures exceed the budget: %s\n", path);
		if (textures != NULL) { NativeModelTextures_ReleasePreview(*textures); *textures = NULL; }
		free(bytes);
		return NULL;
	}
	if (textures != NULL)
	{
		/* The owned preview keeps the relocated model, never the uploaded pixels. */
		void *compact = realloc(bytes, *size);
		if (compact != NULL) { bytes = compact; }
	}
	return bytes;
}

static void *LOAD_ReadCustomCharacterFile(const char *path, size_t maxBytes, size_t *size)
{
	return LOAD_ReadCustomCharacterFileOwned(path, maxBytes, size, NULL, NULL);
}

// Resolves the model's internal offsets in place.
static void LOAD_RestoreSelectionTextures(const struct CustomCharacterSelection *selection)
{
	if (selection->identity[0] == '\0') { return; }
	for (int detail = 0; detail < NATIVE_CHARACTER_MODEL_DETAILS; detail++)
	{
		if (!selection->modelPaths[detail][0]) { continue; }
		size_t size;
		void *bytes = LOAD_ReadCustomCharacterFile(selection->modelPaths[detail], LOAD_CHARACTER_MODEL_HOST_MAX_BYTES, &size);
		free(bytes);
	}
}

void LOAD_RestoreCharacterTextures(void)
{
	for (size_t i = 0; i < len(sdata->customCharacters); i++) { LOAD_RestoreSelectionTextures(&sdata->customCharacters[i]); }
	for (size_t i = 0; i < len(sdata->customCharactersBackup); i++) { LOAD_RestoreSelectionTextures(&sdata->customCharactersBackup[i]); }
	for (size_t i = 0; i < len(sdata->customPodium); i++) { LOAD_RestoreSelectionTextures(&sdata->customPodium[i]); }
}

// Resolves the model's internal offsets in place.
static struct Model *LOAD_RelocateCustomCharacterModel(char *buffer)
{
	char *payload = buffer + sizeof(u32);
	struct DramPointerMap *map = (struct DramPointerMap *)(payload + *(u32 *)buffer);
	LOAD_RunPtrMap(payload, (int *)DRAM_GETOFFSETS(map), map->numBytes / sizeof(u32));
	return (struct Model *)payload;
}

// Copies a validated model file into the current pack, leaving reservedBytes free.
static char *LOAD_ReadCustomCharacterBuffer(const char *path, int reservedBytes, const char *label, unsigned char *installedQuality)
{
	int freeBytes = MEMPACK_GetFreeBytes();
	size_t available = reservedBytes < 0 || freeBytes < reservedBytes ? 0 : (size_t)(freeBytes - reservedBytes);
	size_t size;
	void *temporary = LOAD_ReadCustomCharacterFileOwned(path, available, &size, NULL, installedQuality);
	if (temporary == NULL) { return NULL; }
	char *buffer = MEMPACK_AllocMem((int)size, (char *)label);
	memcpy(buffer, temporary, size);
	free(temporary);
	return buffer;
}

static struct Model *LOAD_ReadCustomCharacterModel(const char *path, int reservedBytes, unsigned char *installedQuality)
{
	char *buffer = LOAD_ReadCustomCharacterBuffer(path, reservedBytes, "custom player model", installedQuality);
	return buffer != NULL ? LOAD_RelocateCustomCharacterModel(buffer) : NULL;
}

// Replaces a racer model's animations with its straight pose, so cutscene scripts cannot play them.
static void LOAD_FreezeCharacterModel(struct Model *model)
{
	for (int i = 0; i < model->numHeaders; i++)
	{
		struct ModelHeader *header = &model->headers[i];
		if (CharacterAnim_Get(header, NATIVE_CHARACTER_ANIMATION_TURN) == NULL) { continue; }
		const u32 *deltas;
		header->ptrFrameData = CharacterAnim_RestFrame(header, &deltas);
		header->unk3 = (u32)(uintptr_t)deltas;
		header->numAnimations = 0;
		header->ptrAnimations = NULL;
	}
}

// Host copy of the base's retail racer model for a detail, read synchronously from the
// bigfile; NULL when it cannot be read. *model points into the returned buffer.
static void *LOAD_ReadRetailCharacterModel(int baseID, int detail, struct Model **model)
{
	static const int files[NATIVE_CHARACTER_RACER_DETAILS] = {BI_RACERMODELHI, BI_RACERMODELMED, BI_RACERMODELLOW};
	struct BigHeader *bigfile = sdata->ptrBigfile1;
	int index = detail >= 0 && detail < NATIVE_CHARACTER_RACER_DETAILS ? files[detail] + baseID : -1;
	int bytes = bigfile != NULL && index >= 0 ? LOAD_GetBigfileEntryBytes(bigfile, index) : -1;
	char *buffer = bytes > 0 ? malloc((size_t)bytes) : NULL;
	u32 size = 0;
	if (buffer == NULL || LOAD_ReadFile_ex(bigfile, LT_GETADDR, index, buffer, &size, NULL) == NULL ||
	    !NativeCharacterModel_Validate(buffer, size))
	{
		free(buffer);
		return NULL;
	}
	*model = LOAD_RelocateCustomCharacterModel(buffer);
	return buffer;
}

// Rebuilds a loaded model's animations as chosen. Memory comes from the current pack
// beyond reservedBytes, or from the host when host is set; the host block is returned
// for its owner to free. A model that cannot be rebuilt keeps its own animations.
static void *LOAD_AnimateCharacterModel(struct Model *model, int baseID, int detail, const unsigned char *choices,
                                        bool host, int reservedBytes)
{
	if (model == NULL || choices == NULL) { return NULL; }
	struct Model *retail = NULL;
	void *retailFile = LOAD_CharacterAnimationsUseFallback(choices) ? LOAD_ReadRetailCharacterModel(baseID, detail, &retail) : NULL;
	int bytes = LOAD_CharacterAnimationBytes(model, retail, choices);
	void *destination = NULL;
	if (bytes > 0)
	{
		if (host) { destination = malloc((size_t)bytes); }
		else if (reservedBytes >= 0 && MEMPACK_GetFreeBytes() - reservedBytes >= MEMPACK_ALIGN_SIZE(bytes))
		{
			destination = MEMPACK_AllocMem(bytes, "custom player animations");
		}
		if (destination == NULL || !LOAD_BuildCharacterAnimations(model, retail, choices, destination))
		{
			Platform_LogWarn("[Custom Characters] Cannot build the animations of %.16s; keeping its own\n", model->name);
		}
	}
	free(retailFile);
	return host ? destination : NULL;
}

void *LOAD_ReadCustomPodiumModel(const char *path, int modelID, bool racer, int reservedBytes)
{
	unsigned char installedQuality = 0;
	char *buffer = path != NULL ? LOAD_ReadCustomCharacterBuffer(path, reservedBytes, "custom podium model", &installedQuality) : NULL;
	if (buffer == NULL) { return NULL; }
	struct Model *model = LOAD_RelocateCustomCharacterModel(buffer);
	model->id = (s16)modelID;
	if (racer) { LOAD_FreezeCharacterModel(model); }
	if ((installedQuality == NATIVE_CHARACTER_QUALITY_LOW || g_config.characterDetail==CHARACTER_DETAIL_LOW) && reservedBytes>=0)
	{
		struct ModelHeader *reduced=CharacterLod_Build(model, reservedBytes);
		if (reduced) { model->headers=reduced; }
	}
	return buffer;
}

enum CharacterModelContext
{
	CHARACTER_MODEL_DRIVER,
	CHARACTER_MODEL_PREVIEW,
};

struct CharacterModelRequest
{
	int baseID;
	const char *identity;
	const char *modelPath;
	const unsigned char *animations;
	int detail;
	enum CharacterModelContext context;
};

extern unsigned char oxideModel[];

static struct Model *LOAD_GetOxidePreview(void)
{
	static bool initialized;
	struct Model *model = (struct Model *)&oxideModel[sizeof(u32)];
	if (!initialized)
	{
		u32 mapOffset;
		u32 pointerBytes;
		memcpy(&mapOffset, oxideModel, sizeof(mapOffset));
		u8 *map = (u8 *)model + mapOffset;
		memcpy(&pointerBytes, map, sizeof(pointerBytes));
		LOAD_RunPtrMap((char *)model, (int *)(map + sizeof(pointerBytes)), pointerBytes / sizeof(u32));
		initialized = true;
	}
	return model;
}

static struct Model *LOAD_FindCharacterModel(struct Model **models, const char *name)
{
	if (models != NULL)
	{
		for (; *models != NULL; models++)
		{
			if (strncmp((*models)->name, name, sizeof((*models)->name)) == 0) { return *models; }
		}
	}
	return NULL;
}

struct Model *LOAD_GetRetailCharacterModel(const char *name)
{
	for (size_t i = 0; i < len(data.driverModelExtras); i++)
	{
		struct Model *model = data.driverModelExtras[i].model;
		if (model != NULL && strncmp(model->name, name, sizeof(model->name)) == 0) { return model; }
	}
	struct Model *model = LOAD_FindCharacterModel((struct Model **)sdata->PLYROBJECTLIST, name);
	return model != NULL ? model : LOAD_GetExtraCharacterModelByName((char *)name);
}

static struct Model *LOAD_GetRetailPreviewModel(int baseID)
{
	const char *name = GAME_CHARACTER_METADATA[baseID].name_Debug;
	struct Level *level = sdata->gGT->level1;
	struct Model *model = LOAD_FindCharacterModel(level != NULL ? level->ptrModelsPtrArray : NULL, name);
	return model == NULL && baseID == NITROS_OXIDE ? LOAD_GetOxidePreview() : model;
}

static const char *LOAD_GetCustomModelPath(const struct CharacterModelRequest *request)
{
	if (request->identity == NULL || request->identity[0] == '\0') { return NULL; }
	if (request->context == CHARACTER_MODEL_DRIVER)
	{
		return request->modelPath != NULL && request->modelPath[0] != '\0' ? request->modelPath : NULL;
	}
	return NativeCharacterLibrary_ModelPath(NativeCharacterLibrary_Find(request->identity), NATIVE_CHARACTER_MODEL_HI);
}

// The request's own model from its cache, loading it once when load is set; NULL
// when it has none or it could not be loaded.
static struct Model *LOAD_ResolveCustomCharacterModel(const struct CharacterModelRequest *request, bool load, int reservedBytes)
{
	const char *path = LOAD_GetCustomModelPath(request);
	if (path == NULL) { return NULL; }
	struct CustomCharacterModelCache *caches = sdata->customDriverModels;
	int count = (int)len(sdata->customDriverModels);
	struct CustomCharacterModelCache *cached = NULL;
	for (int index = 0; index < count; index++)
	{
		if (caches[index].detail == request->detail && strcmp(caches[index].identity, request->identity) == 0)
		{
			cached = &caches[index];
			break;
		}
		if (cached == NULL && caches[index].identity[0] == '\0') { cached = &caches[index]; }
	}
	if (cached != NULL && load && !cached->attempted)
	{
		memcpy(cached->identity, request->identity, strlen(request->identity) + 1);
		cached->attempted = true;
		cached->detail = request->detail;
		cached->model = LOAD_ReadCustomCharacterModel(path, reservedBytes, &cached->installedQuality);
		LOAD_AnimateCharacterModel(cached->model, request->baseID, request->detail, request->animations, false, reservedBytes);
	}
	return cached != NULL && strcmp(cached->identity, request->identity) == 0 ? cached->model : NULL;
}

static struct Model *LOAD_ResolveCharacterModel(const struct CharacterModelRequest *request, bool load, int reservedBytes)
{
	if (request->baseID < 0 || request->baseID >= GAME_CHARACTER_COUNT) { return NULL; }
	struct Model *model = LOAD_ResolveCustomCharacterModel(request, load, reservedBytes);
	return model != NULL ? model : LOAD_GetRetailCharacterModel(GAME_CHARACTER_METADATA[request->baseID].name_Debug);
}

static struct CharacterModelRequest LOAD_SelectionModelRequest(const struct CustomCharacterSelection *selection, int detail)
{
	return (struct CharacterModelRequest){
		.baseID = selection->baseID, .context = CHARACTER_MODEL_DRIVER, .identity = selection->identity,
		.modelPath = selection->modelPaths[detail], .animations = selection->animations, .detail = detail,
	};
}

static struct CharacterModelRequest LOAD_DriverModelRequest(int driverID, int baseID)
{
	bool menu = (sdata->gGT->gameMode1 & MAIN_MENU) != 0;
	bool custom = !menu && CustomCharacter_IsSelected(driverID) && baseID == sdata->customCharacters[driverID].baseID;
	int detail = LOAD_CharacterModelDetail(driverID, sdata->levelLOD);
	if (custom) { return LOAD_SelectionModelRequest(&sdata->customCharacters[driverID], detail); }
	return (struct CharacterModelRequest){.baseID = baseID, .context = CHARACTER_MODEL_DRIVER, .detail = detail};
}

struct Model *LOAD_GetDriverModel(int driverID, int baseID)
{
	struct CharacterModelRequest request = LOAD_DriverModelRequest(driverID, baseID);
	// Spawning only resolves prepared assets; it never allocates from the race pools' bookmark.
	return LOAD_ResolveCharacterModel(&request, false, 0);
}

// One read attempt per cached identity; a failure is remembered as a NULL model.
static void LOAD_FinishCharacterPreview(struct LOAD_CharacterPreview *preview)
{
	preview->model=LOAD_RelocateCustomCharacterModel(preview->buffer);
	if (preview->installedQuality != NATIVE_CHARACTER_QUALITY_LOW && preview->quality != NATIVE_CHARACTER_QUALITY_LOW) { return; }
	preview->reduced=CharacterLod_Build(preview->model,-1);
	if (preview->reduced) { preview->model->headers=preview->reduced; }
}

static struct LOAD_CharacterPreview *LOAD_LoadCharacterPreview(const struct CharacterModelRequest *request, const char *path)
{
	struct LOAD_CharacterPreview *slot = &s_characterPreviews[0];
	for (size_t index = 1; index < len(s_characterPreviews) && slot->identity[0] != '\0'; index++)
	{
		struct LOAD_CharacterPreview *candidate = &s_characterPreviews[index];
		if (candidate->identity[0] == '\0' || candidate->lastUse < slot->lastUse) { slot = candidate; }
	}
	LOAD_ReleaseCharacterPreview(slot);
	slot->quality = LOAD_CharacterQuality();
	snprintf(slot->identity, sizeof(slot->identity), "%s", request->identity);
	size_t size;
	// On a cache miss load a private copy without stalling input. Fall
	// back to the original synchronous reader if no worker is available.
	slot->pending = NativeCharacterPreview_Begin(path, LOAD_CHARACTER_MODEL_HOST_MAX_BYTES, slot->quality);
	if (slot->pending != NULL) { return slot; }
	// Previews hold the rest pose, which rebuilt animations leave unchanged.
	slot->buffer = LOAD_ReadCustomCharacterFileOwned(path, LOAD_CHARACTER_MODEL_HOST_MAX_BYTES, &size, &slot->textures, &slot->installedQuality);
	if (slot->buffer != NULL) { LOAD_FinishCharacterPreview(slot); }
	return slot;
}

static struct Model *LOAD_GetCustomPreviewModel(const struct CharacterModelRequest *request, bool *loading)
{
	const char *path = LOAD_GetCustomModelPath(request);
	if (path == NULL) { return NULL; }
	struct LOAD_CharacterPreview *preview = NULL;
	for (size_t index = 0; index < len(s_characterPreviews) && preview == NULL; index++)
	{
		if (s_characterPreviews[index].quality == LOAD_CharacterQuality() &&
		    strcmp(s_characterPreviews[index].identity, request->identity) == 0) { preview = &s_characterPreviews[index]; }
	}
	if (preview == NULL) { preview = LOAD_LoadCharacterPreview(request, path); }
	preview->lastUse = ++s_characterPreviewClock;
	if (preview->pending != NULL)
	{
		if (!NativeCharacterPreview_Poll(&preview->pending, &preview->buffer, &preview->installedQuality, &preview->textures))
		{
			*loading = true;
			return NULL;
		}
		if (preview->buffer != NULL) { LOAD_FinishCharacterPreview(preview); }
		else { Platform_LogWarn("[Custom Characters] Cannot load preview %s; using the retail base\n", path); }
	}
	return preview->model;
}

struct Model *LOAD_GetCharacterPreviewModel(int driverID, int baseID, const char *identity)
{
	if (driverID < 0 || driverID >= (int)len(sdata->gGT->pushBuffer))
	{
		return NULL;
	}
	if (baseID < 0 || baseID >= GAME_CHARACTER_COUNT) { return NULL; }
	const struct CharacterModelRequest request = {
		.baseID = baseID, .identity = identity, .context = CHARACTER_MODEL_PREVIEW,
	};
	bool loading = false;
	struct Model *model = LOAD_GetCustomPreviewModel(&request, &loading);
	if (loading) { return NULL; }
	return model != NULL ? model : LOAD_GetRetailPreviewModel(baseID);
}

// One candidate at a time for content management. It lives in host memory, not
// in the menu's MEMPACK, so browsing any number of candidates cannot exhaust it.
static struct
{
	char path[NATIVE_CHARACTER_PATH_BYTES];
	int baseID;
	unsigned char animations[NATIVE_CHARACTER_ANIMATIONS];
	bool animated;
	int quality;
	struct ModelHeader *reduced;
	void *buffer;
	void *animationBuffer;
	struct NativeModelTextureLease *textures;
	struct Model *model;
} s_characterModelCandidate;


void LOAD_ReleaseCharacterModelCandidate(void)
{
	NativeModelTextures_ReleasePreview(s_characterModelCandidate.textures);
	free(s_characterModelCandidate.buffer);
	free(s_characterModelCandidate.animationBuffer);
	free(s_characterModelCandidate.reduced);
	memset(&s_characterModelCandidate, 0, sizeof(s_characterModelCandidate));
}

// The candidate is reloaded when its file, base or animation choices change.
static bool LOAD_CharacterModelCandidateMatches(int baseID, const char *modelPath, const unsigned char *animations)
{
	bool animated = animations != NULL;
	return s_characterModelCandidate.quality == LOAD_CharacterQuality() &&
	       strcmp(s_characterModelCandidate.path, modelPath) == 0 && s_characterModelCandidate.animated == animated &&
	       (!animated || (s_characterModelCandidate.baseID == baseID &&
	                      memcmp(s_characterModelCandidate.animations, animations, sizeof(s_characterModelCandidate.animations)) == 0));
}

struct Model *LOAD_GetCharacterModelCandidate(int baseID, const char *modelPath, const unsigned char *animations)
{
	if (baseID < 0 || baseID >= GAME_CHARACTER_COUNT) { return NULL; }
	if (modelPath == NULL || modelPath[0] == '\0') { return LOAD_GetRetailPreviewModel(baseID); }
	if (!LOAD_CharacterModelCandidateMatches(baseID, modelPath, animations))
	{
		LOAD_ReleaseCharacterModelCandidate();
		snprintf(s_characterModelCandidate.path, sizeof(s_characterModelCandidate.path), "%s", modelPath);
		s_characterModelCandidate.baseID = baseID;
		s_characterModelCandidate.animated = animations != NULL;
		s_characterModelCandidate.quality = LOAD_CharacterQuality();
		unsigned char installedQuality = 0;
		if (animations != NULL) { memcpy(s_characterModelCandidate.animations, animations, sizeof(s_characterModelCandidate.animations)); }
		size_t size;
		s_characterModelCandidate.buffer = LOAD_ReadCustomCharacterFileOwned(modelPath, LOAD_CHARACTER_MODEL_HOST_MAX_BYTES, &size,
		    &s_characterModelCandidate.textures, &installedQuality);
		if (s_characterModelCandidate.buffer != NULL)
		{
			s_characterModelCandidate.model = LOAD_RelocateCustomCharacterModel(s_characterModelCandidate.buffer);
			s_characterModelCandidate.animationBuffer = LOAD_AnimateCharacterModel(s_characterModelCandidate.model, baseID,
			    NATIVE_CHARACTER_MODEL_HI, animations, true, 0);
			if (installedQuality == NATIVE_CHARACTER_QUALITY_LOW || s_characterModelCandidate.quality == NATIVE_CHARACTER_QUALITY_LOW)
			{
				s_characterModelCandidate.reduced = CharacterLod_Build(s_characterModelCandidate.model,-1);
				if (s_characterModelCandidate.reduced) { s_characterModelCandidate.model->headers = s_characterModelCandidate.reduced; }
			}
		}
	}
	return s_characterModelCandidate.model != NULL ? s_characterModelCandidate.model : LOAD_GetRetailPreviewModel(baseID);
}

static int LOAD_CharacterModelMemoryReserve(struct BigHeader *bigfile)
{
	if ((sdata->gGT->gameMode1 & ADVENTURE_ARENA) == 0)
	{
		return MainInit_GetPlayerModelMemoryReserve(sdata->gGT);
	}
	// Hub pools already exist. Models stay in the main pack, outside the two
	// reusable hub packs, leaving enough scratch for any hub's pointer table.
	if (bigfile == NULL) { return MEMPACK_GetFreeBytes(); }
	int patchBytes = 0;
	for (int hub = 0; hub < LOAD_ADV_HUB_COUNT; hub++)
	{
		int bytes = LOAD_GetBigfileEntryBytes(bigfile, LOAD_GetBigfileIndex(GEM_STONE_VALLEY + hub, LOAD_LEVEL_LOD_1P, LVI_PTR));
		if (bytes < 0) { return MEMPACK_GetFreeBytes(); }
		if (bytes > patchBytes) { patchBytes = bytes; }
	}
	if (patchBytes > INT_MAX - LOAD_ADV_ARENA_FIRST_PACK_BYTES - LOAD_ADV_ARENA_SECOND_PACK_BYTES)
	{
		return MEMPACK_GetFreeBytes();
	}
	return LOAD_ADV_ARENA_FIRST_PACK_BYTES + LOAD_ADV_ARENA_SECOND_PACK_BYTES + patchBytes;
}

void LOAD_PrepareCustomCharacterModel(const struct CustomCharacterSelection *selection, int detail, struct BigHeader *bigfile)
{
	const struct CharacterModelRequest request = LOAD_SelectionModelRequest(selection, detail);
	LOAD_ResolveCustomCharacterModel(&request, true, LOAD_CharacterModelMemoryReserve(bigfile));
}

struct Model *LOAD_GetCustomCharacterModel(const struct CustomCharacterSelection *selection, int detail)
{
	const struct CharacterModelRequest request = LOAD_SelectionModelRequest(selection, detail);
	return LOAD_ResolveCustomCharacterModel(&request, false, 0);
}

void LOAD_FinalizeCharacterModels(struct BigHeader *bigfile)
{
	struct GameTracker *gGT = sdata->gGT;
	if ((gGT->gameMode1 & MAIN_MENU) == 0) { LOAD_FinalizeCharacterIcons(); }
	int reservedBytes = LOAD_CharacterModelMemoryReserve(bigfile);
	for (int driverID = 0; driverID < (int)len(sdata->customCharacters); driverID++)
	{
		struct CharacterModelRequest request = LOAD_DriverModelRequest(driverID, data.characterIDs[driverID]);
		LOAD_ResolveCharacterModel(&request, true, reservedBytes);
	}
	// The whole field and its animations take priority over optional geometry.
	if ((gGT->gameMode1 & MAIN_MENU) || reservedBytes<0) { return; }
	for (int i=0; i<(int)len(sdata->customDriverModels); i++)
	{
		struct CustomCharacterModelCache *cache=&sdata->customDriverModels[i];
		int mode = NativeCharacterDetail_Capped(g_config.characterDetail, cache->installedQuality);
		if (!cache->model || cache->reduced || mode == CHARACTER_DETAIL_FULL) { continue; }
		cache->reduced=CharacterLod_Build(cache->model,reservedBytes);
		if (cache->reduced && getenv("CTR_CHARACTER_DETAIL_LOG"))
		{
			const u32 *list=(const u32 *)(uintptr_t)cache->reduced->ptrCommandList+1;
			int n=0;
			while (list[n]!=0xffffffffu) { n++; }
			Platform_LogWarn("[Character detail] %s  %d triangles\n",cache->identity,n/3);
		}
	}
}
