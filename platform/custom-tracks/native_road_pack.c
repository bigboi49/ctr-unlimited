#include <platform/custom-tracks/native_road_pack.h>
#include <SDL3/SDL_iostream.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <platform/native_win32.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif
#include <platform/native_log.h>

// Only accept the data authored for this stable ID. The expected size and
// digest live in the executable, independent of anything in a downloaded ZIP.
static const struct { const char *identity; size_t bytes; const char *digest; } s_reviewedRoads[] = {
#include <platform/custom-tracks/road_signatures.inc>
};

static bool RoadPack_Verify(unsigned char *data, size_t bytes, const char *expected)
{
	unsigned char hash[32];
#ifdef _WIN32
	BCRYPT_ALG_HANDLE provider = NULL;
	BCRYPT_HASH_HANDLE state = NULL;
	bool ok = BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0 &&
	          BCryptCreateHash(provider, &state, NULL, 0, NULL, 0, 0) >= 0 &&
	          BCryptHashData(state, data, (ULONG)bytes, 0) >= 0 &&
	          BCryptFinishHash(state, hash, sizeof(hash), 0) >= 0;
	if (state) { BCryptDestroyHash(state); }
	if (provider) { BCryptCloseAlgorithmProvider(provider, 0); }
	if (!ok) { return false; }
#else
	unsigned int length = 0;
	if (!EVP_Digest(data, bytes, hash, &length, EVP_sha256(), NULL) || length != sizeof(hash)) { return false; }
#endif
	const char *digits = "0123456789abcdef";
	for (size_t i = 0; i < sizeof(hash); ++i)
	{
		if (digits[hash[i] >> 4] != expected[2*i] || digits[hash[i] & 15] != expected[2*i+1]) { return false; }
	}
	return true;
}

unsigned char *NativeRoadPack_Load(const char *identity, const char *level, size_t *size)
{
	*size = 0;
	if (!identity || !level) { return NULL; }
	const char *file = level;
	for (const char *p = level; *p; ++p)
	{
		if (*p == '/' || *p == '\\') { file = p + 1; }
	}
	if (file == level || SDL_strcasecmp(file, "track.lev") != 0) { return NULL; }
	char path[1024];
	size_t base = (size_t)(file - level);
	if (base > sizeof(path) - sizeof("track.rai")) { return NULL; }
	memcpy(path, level, base);
	memcpy(path + base, "track.rai", sizeof("track.rai"));
	for (size_t i = 0; i < SDL_arraysize(s_reviewedRoads); ++i)
	{
		if (strcmp(s_reviewedRoads[i].identity, identity) != 0) { continue; }
		size_t bytes = s_reviewedRoads[i].bytes;
		if (!bytes || bytes > 32 * 1024 * 1024) { return NULL; }
		SDL_IOStream *stream = SDL_IOFromFile(path, "rb");
		if (!stream) { return NULL; }
		unsigned char *data = SDL_GetIOSize(stream) == (Sint64)bytes ? malloc(bytes) : NULL;
		bool complete = data && SDL_ReadIO(stream, data, bytes) == bytes;
		SDL_CloseIO(stream);
		if (complete && RoadPack_Verify(data, bytes, s_reviewedRoads[i].digest))
		{
			*size = bytes;
			return data;
		}
		free(data);
		Platform_LogWarn("[Track AI] Ignored a changed or incomplete plan for %s.\n", identity);
		break;
	}
	return NULL;
}
