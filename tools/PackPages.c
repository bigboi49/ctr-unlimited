/* Offline helper for scripts/quality_packs.py. Little-endian input is one
 * CTX1 page at a time. It never opens a file or touches a working install. */
#include <platform/native_model_textures.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

enum { MAX_SIDE = 2048, HEADER = 16, CHANNELS = 4 };

static uint32_t PageKey(const unsigned char *bytes, size_t size)
{
	/* Low 32 bits of the same FNV-1a fingerprint as ModelTexture_Hash. */
	uint32_t hash = UINT32_C(0x84222325);
	for (size_t i = 0; i < size; i++) { hash = (hash ^ bytes[i]) * UINT32_C(0x1b3); }
	return hash & NATIVE_MODEL_TEXTURE_KEY_MASK;
}

/* Preserve the 256-unit UV space, the aspect ratio and transparent edges.
 * Weight colour by coverage so empty texels cannot bleed into silhouettes.
 * Always sample the source, never a previously reduced level. */
static bool WriteLevel(const unsigned char *source, unsigned width, unsigned height, unsigned cap)
{
	unsigned step = 1;
	while (width > cap * step || height > cap * step) { step *= 2; }
	unsigned w = (width + step - 1) / step, h = (height + step - 1) / step;
	size_t n = w * h * CHANNELS;
	unsigned char *page = malloc(HEADER + n);
	if (page == NULL) { return false; }
	uint32_t header[4] = {0, w, h, (uint32_t)n};
	memcpy(page, header, HEADER);
	for (unsigned y = 0; y < h; y++)
	{
		for (unsigned x = 0; x < w; x++)
		{
			unsigned sums[4] = {0}, samples = 0;
			for (unsigned j = y * step; j < (y+1)*step && j < height; j++)
			{
				for (unsigned i = x * step; i < (x+1)*step && i < width; i++)
				{
					const unsigned char *pixel = source + CHANNELS * (j * width + i);
					for (int c = 0; c < 3; c++) { sums[c] += (unsigned)pixel[c] * pixel[3]; }
					sums[3] += pixel[3];
					++samples;
				}
			}
			unsigned char *pixel = page + HEADER + CHANNELS * (y * w + x);
			for (int c = 0; c < 3; c++) { pixel[c] = sums[3] ? (unsigned char)((sums[c] + sums[3]/2) / sums[3]) : 0; }
			pixel[3] = (unsigned char)((sums[3] + samples/2) / samples);
		}
	}
	uint32_t key = PageKey(page + 4, 12 + n);
	memcpy(page, &key, 4);
	bool ok = key && fwrite(page, 1, HEADER + n, stdout) == HEADER + n;
	free(page);
	return ok;
}

int main(void)
{
#ifdef _WIN32
	if (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1) { return 2; }
#endif
	uint32_t header[4];
	for (;;)
	{
		size_t got = fread(header, 1, HEADER, stdin);
		if (!got && feof(stdin)) { return 0; }
		if (got != HEADER) { return 2; }
		unsigned width = header[1], height = header[2], bytes = header[3];
		if (!width || width > MAX_SIDE || !height || height > MAX_SIDE || bytes != CHANNELS*width*height) { return 2; }
		unsigned char *source = malloc(bytes);
		if (source == NULL) { return 2; }
		bool ok = fread(source, 1, bytes, stdin) == bytes;
		if (ok && (width > 512 || height > 512)) { ok = WriteLevel(source, width, height, 512); }
		if (ok && (width > 256 || height > 256)) { ok = WriteLevel(source, width, height, 256); }
		free(source);
		if (!ok || fflush(stdout) != 0) { return 2; }
	}
}
