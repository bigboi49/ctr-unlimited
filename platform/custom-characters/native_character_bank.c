/* Included by the native character model reader after its bounded model walk.
 * A plain CTX2 model names the shared bank by offset. A tiered install adds
 * smaller pages in detail.ctq. Only the selected pixels are read and uploaded. */
enum
{
	CHARACTER_BANK_HEADER = 8,
	CHARACTER_BANK_REF = 12,
	CHARACTER_BANK_PAGE = 16,
	CHARACTER_BANK_MAX_PAGES = 256,
	CHARACTER_BANK_MAX_BYTES = 128 * 1024 * 1024,
	CHARACTER_BANK_MAX_DIMENSION = 2048,
	CHARACTER_DETAIL_HEADER = 16,
	CHARACTER_DETAIL_RECORD = 20,
	CHARACTER_DETAIL_MAX_RECORDS = 2048
};

struct CharacterModelPage
{
	uint32_t key, start, length, selected;
	bool alternate;
};

static SDL_IOStream *CharacterModel_OpenSibling(const char *path, const char *name)
{
	const char *slash = strrchr(path, '/');
	const char *backslash = strrchr(path, '\\');
	if (backslash != NULL && (slash == NULL || backslash > slash)) { slash = backslash; }
	size_t prefix = slash == NULL ? 0 : (size_t)(slash - path) + 1;
	size_t bytes = strlen(name) + 1;
	if (prefix > SIZE_MAX - bytes) { return NULL; }
	char *sibling = malloc(prefix + bytes);
	if (sibling == NULL) { return NULL; }
	memcpy(sibling, path, prefix);
	memcpy(sibling + prefix, name, bytes);
	SDL_IOStream *bank = SDL_IOFromFile(sibling, "rb");
	free(sibling);
	return bank;
}

static bool CharacterModel_SelectPages(SDL_IOStream *detail, struct CharacterModelPage *pages,
                                       uint32_t count, int requested, unsigned char *installedQuality)
{
	if (detail == NULL) { return true; } /* Ordinary CTX2. */
	unsigned char header[CHARACTER_DETAIL_HEADER];
	Sint64 length = SDL_GetIOSize(detail);
	if (length < CHARACTER_DETAIL_HEADER || length > CHARACTER_BANK_MAX_BYTES ||
	    SDL_ReadIO(detail, header, sizeof(header)) != sizeof(header) || memcmp(header, "CTQ1", 4) ||
	    NativeDramValidate_Read32(header + 4) != (uint32_t)length)
	{
		return false;
	}
	uint32_t ceiling = NativeDramValidate_Read32(header + 8);
	uint32_t entries = NativeDramValidate_Read32(header + 12);
	if (ceiling < NATIVE_CHARACTER_QUALITY_LOW || ceiling > NATIVE_CHARACTER_QUALITY_HIGH ||
	    entries > CHARACTER_DETAIL_MAX_RECORDS) { return false; }
	size_t bytes = entries * CHARACTER_DETAIL_RECORD;
	if (bytes + sizeof(header) > (size_t)length) { return false; }
	if (installedQuality) { *installedQuality = (unsigned char)ceiling; }
	if (requested >= (int)ceiling || !entries) { return true; }

	unsigned char *table = malloc(bytes);
	if (!table) { return false; }
	bool valid = SDL_ReadIO(detail, table, bytes) == bytes;
	for (uint32_t i = 0; valid && i < count; i++)
	{
		/* Sorted by offset in shared.ctb, so distinct poses never alias. Zero offsets share the top page. */
		uint32_t lo = 0, hi = entries;
		while (lo < hi)
		{
			uint32_t mid = lo + (hi - lo) / 2;
			uint32_t key = NativeDramValidate_Read32(table + mid * CHARACTER_DETAIL_RECORD);
			if (key < pages[i].start) { lo = mid + 1; }
			else { hi = mid; }
		}
		if (lo == entries) { continue; }
		const unsigned char *row = table + lo * CHARACTER_DETAIL_RECORD;
		if (NativeDramValidate_Read32(row) != pages[i].start) { continue; }
		const unsigned char *ref = row + (requested == NATIVE_CHARACTER_QUALITY_LOW ? 4 : 12);
		uint32_t offset = NativeDramValidate_Read32(ref), size = NativeDramValidate_Read32(ref + 4);
		if (!offset && !size) { continue; }
		valid = offset >= sizeof(header) + bytes && offset <= (uint32_t)length &&
		        size > CHARACTER_BANK_PAGE && size < pages[i].length && size <= (uint32_t)length - offset;
		pages[i].alternate = true;
		pages[i].start = offset;
		pages[i].length = size;
	}
	free(table);
	return valid;
}

static bool CharacterModel_ReadPages(SDL_IOStream *bank, SDL_IOStream *detail, struct CharacterModelPage *pages,
                                     uint32_t count, unsigned char *out)
{
	unsigned char header[CHARACTER_BANK_HEADER];
	Sint64 length = SDL_GetIOSize(bank);
	if (length < CHARACTER_BANK_HEADER || length > CHARACTER_BANK_MAX_BYTES ||
	    SDL_ReadIO(bank, header, sizeof(header)) != sizeof(header) || memcmp(header, "CTB1", 4) != 0 ||
	    NativeDramValidate_Read32(header + 4) != (uint32_t)length)
	{
		return false;
	}
	uint32_t cursor = CHARACTER_BANK_HEADER;
	for (uint32_t i = 0; i < count; i++)
	{
		struct CharacterModelPage *page = pages + i;
		SDL_IOStream *source = page->alternate ? detail : bank;
		if (!page->alternate && (page->start < CHARACTER_BANK_HEADER || page->start > (uint32_t)length ||
		    page->length > (uint32_t)length - page->start)) { return false; }
		if (!source || ((page->alternate || page->start != cursor) &&
		    SDL_SeekIO(source, page->start, SDL_IO_SEEK_SET) != page->start) ||
		    SDL_ReadIO(source, out, page->length) != page->length) { return false; }

		uint32_t width = NativeDramValidate_Read32(out + 4), height = NativeDramValidate_Read32(out + 8);
		uint32_t pixels = NativeDramValidate_Read32(out + 12);
		page->selected = NativeDramValidate_Read32(out);
		if (!page->selected || (page->selected & ~NATIVE_MODEL_TEXTURE_KEY_MASK) ||
		    (!page->alternate && page->selected != page->key) ||
		    width == 0 || width > CHARACTER_BANK_MAX_DIMENSION || height == 0 || height > CHARACTER_BANK_MAX_DIMENSION ||
		    pixels != width * height * 4 || pixels != page->length - CHARACTER_BANK_PAGE)
		{
			return false;
		}
		if (!page->alternate) { cursor = page->start + page->length; }
		out += page->length;
	}
	return true;
}

/* The importer uses content-addressed native textures. Update only the two
 * key fields in each layout. Blend flags, UVs, positions and clips stay put.
 * Validate again after this walk before exposing the model to the renderer. */
static bool CharacterModel_RemapPages(unsigned char *buffer, size_t size,
                                      const struct CharacterModelPage *pages, uint32_t count)
{
	bool changed = false;
	for (uint32_t i = 0; i < count; i++) { changed |= pages[i].alternate; }
	if (!changed) { return true; }
	unsigned char *payload = buffer + CHARACTER_MODEL_FILE_PREFIX_BYTES;
	struct CharacterModelData model = {.payload = payload, .size = NativeDramValidate_Read32(buffer)};
	uint32_t header = NativeDramValidate_Read32(payload + CHARACTER_MODEL_HEADERS_OFFSET);
	if (CharacterModel_Half(&model, CHARACTER_MODEL_COUNT_OFFSET) != 1 ||
	    !(model.payload[header + 23] & (NATIVE_MODEL_TEXTURE_INDEX16 >> 8))) { return false; }
	struct CharacterModelCommands used = {0};
	uint32_t list = NativeDramValidate_Read32(payload + header + CHARACTER_MODEL_COMMANDS_OFFSET);
	uint32_t table = NativeDramValidate_Read32(payload + header + CHARACTER_MODEL_TEXTURES_OFFSET);
	if (!CharacterModel_ScanCommands(&model, list, &used, true) ||
	    !CharacterModel_Fits(table, (uint64_t)used.textures * 4, model.size)) { return false; }
	/* Multiple command indices can reference one layout. Never remap it twice. */
	size_t bits = (model.size + 31u) / 32u;
	unsigned char *touched = calloc(bits, 1);
	if (!touched) { return false; }
	bool valid = true;
	for (uint32_t i = 0; i < used.textures; i++)
	{
		uint32_t layout = NativeDramValidate_Read32(payload + table + 4 * i);
		if (!layout) { continue; }
		if ((layout & 3) || !CharacterModel_Fits(layout, CHARACTER_MODEL_TEXTURE_LAYOUT_BYTES, model.size))
		{
			valid = false;
			break;
		}
		unsigned bit = 1u << ((layout >> 2) & 7);
		if (touched[layout >> 5] & bit) { continue; }
		touched[layout >> 5] |= (unsigned char)bit;
		uint32_t raw = CharacterModel_Half(&model, layout + 2) | ((uint32_t)CharacterModel_Half(&model, layout + 6) << 16);
		if (!(raw & 0x80000000u)) { continue; }
		uint32_t key = raw & NATIVE_MODEL_TEXTURE_KEY_MASK;
		for (uint32_t j = 0; j < count; j++)
		{
			if (pages[j].key != key) { continue; }
			uint32_t next = (raw & ~NATIVE_MODEL_TEXTURE_KEY_MASK) | pages[j].selected;
			payload[layout+2] = (unsigned char)next;
			payload[layout+3] = (unsigned char)(next >> 8);
			payload[layout+6] = (unsigned char)(next >> 16);
			payload[layout+7] = (unsigned char)(next >> 24);
			break;
		}
	}
	free(touched);
	return valid && NativeCharacterModel_Validate(buffer, size);
}

static bool CharacterModel_ExpandBank(const char *path, unsigned char **data, size_t *size, size_t limit,
                                      int requested, unsigned char *installedQuality)
{
	const unsigned char *bytes = *data;
	size_t map = CHARACTER_MODEL_FILE_PREFIX_BYTES + (size_t)NativeDramValidate_Read32(bytes);
	size_t start = map + CHARACTER_MODEL_WORD_BYTES + NativeDramValidate_Read32(bytes + map);
	if (start > *size) { return false; }
	size_t tail = *size - start;
	if (tail < 4 || memcmp(bytes + start, "CTX2", 4)) { return true; }
	if (tail < CHARACTER_BANK_HEADER) { return false; }
	uint32_t count = NativeDramValidate_Read32(bytes + start + 4);
	if (!count || count > CHARACTER_BANK_MAX_PAGES || tail != CHARACTER_BANK_HEADER + count * CHARACTER_BANK_REF)
	{
		return false;
	}
	struct CharacterModelPage pages[CHARACTER_BANK_MAX_PAGES];
	for (uint32_t i = 0; i < count; i++)
	{
		const unsigned char *ref = bytes + start + CHARACTER_BANK_HEADER + i * CHARACTER_BANK_REF;
		pages[i] = (struct CharacterModelPage){.key = NativeDramValidate_Read32(ref), .start = NativeDramValidate_Read32(ref + 4),
		                                      .length = NativeDramValidate_Read32(ref + 8)};
		if (!pages[i].key || (pages[i].key & ~NATIVE_MODEL_TEXTURE_KEY_MASK) || pages[i].length <= CHARACTER_BANK_PAGE)
		{
			return false;
		}
	}
	SDL_IOStream *bank = CharacterModel_OpenSibling(path, "shared.ctb");
	if (!bank) { return false; }
	SDL_IOStream *detail = (installedQuality || requested < NATIVE_CHARACTER_QUALITY_HIGH) ?
	                       CharacterModel_OpenSibling(path, "detail.ctq") : NULL;
	Sint64 bankSize = SDL_GetIOSize(bank);
	bool valid = bankSize >= CHARACTER_BANK_HEADER && bankSize <= CHARACTER_BANK_MAX_BYTES;
	for (uint32_t i = 0; valid && i < count; i++)
	{
		valid = pages[i].start >= CHARACTER_BANK_HEADER && pages[i].start <= (uint32_t)bankSize &&
		        pages[i].length <= (uint32_t)bankSize - pages[i].start;
	}
	valid = valid && CharacterModel_SelectPages(detail, pages, count, requested, installedQuality);
	size_t total = start + CHARACTER_BANK_HEADER;
	for (uint32_t i = 0; valid && i < count; i++)
	{
		if (pages[i].length > limit - total) { valid = false; }
		else { total += pages[i].length; }
	}
	unsigned char *expanded = valid ? realloc(*data, total) : NULL;
	valid = false;
	if (expanded)
	{
		*data = expanded;
		memcpy(expanded + start, "CTX1", 4);
		valid = CharacterModel_ReadPages(bank, detail, pages, count, expanded + start + CHARACTER_BANK_HEADER) &&
		        CharacterModel_RemapPages(expanded, total, pages, count);
		if (valid) { *size = total; }
	}
	if (detail) { SDL_CloseIO(detail); }
	SDL_CloseIO(bank);
	return valid;
}

void *NativeCharacterModel_LoadQuality(const char *path, size_t limit, size_t *size, int quality, unsigned char *installedQuality)
{
	if (size == NULL) { return NULL; }
	*size = 0;
	if (installedQuality) { *installedQuality = 0; }
	if (quality < NATIVE_CHARACTER_QUALITY_LOW || quality > NATIVE_CHARACTER_QUALITY_HIGH) { return NULL; }
	struct NativeExternalFile *file = NativeExternalFile_Open(path);
	if (file == NULL) { return NULL; }
	size_t raw = NativeExternalFile_Size(file);
	size_t capacity = NativeExternalFile_SectorBytes(file);
	unsigned char *bytes = raw <= limit ? malloc(capacity) : NULL;
	bool valid = bytes != NULL && NativeCharacterModel_Read(file, bytes, capacity);
	NativeExternalFile_Close(file);
	if (!valid || !CharacterModel_ExpandBank(path, &bytes, &raw, limit, quality, installedQuality))
	{
		free(bytes);
		return NULL;
	}
	*size = raw;
	return bytes;
}

void *NativeCharacterModel_Load(const char *path, size_t limit, size_t *size)
{
	return NativeCharacterModel_LoadQuality(path, limit, size, NATIVE_CHARACTER_QUALITY_HIGH, NULL);
}
