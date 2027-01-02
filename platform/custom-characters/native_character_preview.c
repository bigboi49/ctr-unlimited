// Included after native_model_textures.c. Only the immutable model parser
// and texture hash run in the worker. GL, leases and relocation stay on the
// game thread. Never retain pointers into the refreshable roster.
#include <platform/custom-characters/native_character_preview.h>
#include <platform/custom-characters/native_character_model.h>
#include <SDL3/SDL.h>

struct NativeCharacterPreviewJob
{
    SDL_Thread *thread;
    SDL_AtomicInt ready;
    unsigned char *bytes;
    size_t limit, size;
    int quality;
    unsigned char installedQuality;
    uint64_t hashes[256];
    char *path;
};

static bool CharacterPreview_Read(struct NativeCharacterPreviewJob *job)
{
    job->bytes = NativeCharacterModel_LoadQuality(job->path, job->limit, &job->size, job->quality, &job->installedQuality);
    if (!job->bytes) { return false; }
    const unsigned char *bytes = job->bytes;
    const size_t map = ModelTexture_Word(bytes);
    if (map > job->size - 8) { return false; }
    const size_t mapBytes = ModelTexture_Word(bytes + map + 4);
    if (mapBytes > job->size - map - 8) { return false; }
    size_t offset = map + mapBytes + 8;
    if (job->size-offset < 8 || memcmp(bytes+offset,"CTX1",4)) { return true; }
    const uint32_t count = ModelTexture_Word(bytes+offset+4);
    if (count > 256) { return false; }
    offset += 8;
    for (uint32_t i=0; i<count; ++i)
    {
        if (job->size-offset < 16) { return false; }
        const size_t n = ModelTexture_Word(bytes+offset+12);
        if (n > job->size-offset-16) { return false; }
        job->hashes[i] = ModelTexture_Hash(bytes+offset+4, 12+n);
        offset += 16+n;
    }
    return true;
}

static int SDLCALL CharacterPreview_Worker(void *userdata)
{
    struct NativeCharacterPreviewJob *job = userdata;
    const bool valid = CharacterPreview_Read(job);
    if (!valid) { free(job->bytes); job->bytes = NULL; }
    SDL_SetAtomicInt(&job->ready,1);
    return 0;
}

void NativeCharacterPreview_Discard(struct NativeCharacterPreviewJob *job)
{
    if (!job) { return; }
    if (job->thread) { SDL_WaitThread(job->thread,NULL); }
    free(job->path);
    free(job->bytes);
    free(job);
}

struct NativeCharacterPreviewJob *NativeCharacterPreview_Begin(const char *path, size_t limit, int quality)
{
    struct NativeCharacterPreviewJob *job = calloc(1,sizeof(*job));
    if (!job) { return NULL; }
    job->quality = quality;
    job->limit = limit;
    job->path = malloc(strlen(path)+1);
    if (job->path)
    {
        memcpy(job->path,path,strlen(path)+1);
        job->thread = SDL_CreateThread(CharacterPreview_Worker,"character-preview",job);
    }
    if (!job->thread) { NativeCharacterPreview_Discard(job); return NULL; }
    return job;
}

bool NativeCharacterPreview_Poll(struct NativeCharacterPreviewJob **pending, void **buffer, unsigned char *installedQuality,
                                 struct NativeModelTextureLease **lease)
{
    struct NativeCharacterPreviewJob *job = *pending;
    if (!SDL_GetAtomicInt(&job->ready)) { return false; }
    SDL_WaitThread(job->thread,NULL);
    job->thread = NULL;
    size_t arena = 0;
    if (job->bytes && ModelTextures_Prepare(job->bytes,job->size,&arena,lease,false,job->hashes))
    {
        // Recheck the exact region that survives removal of the texture trailer.
        if (NativeCharacterModel_Validate(job->bytes,arena))
        {
            void *compact = realloc(job->bytes,arena);
            *installedQuality = job->installedQuality;
            *buffer = compact ? compact : job->bytes;
            job->bytes = NULL;
        }
        else
        {
            NativeModelTextures_ReleasePreview(*lease);
            *lease = NULL;
        }
    }
    NativeCharacterPreview_Discard(job);
    *pending = NULL;
    return true;
}
