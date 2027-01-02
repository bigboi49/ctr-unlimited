"""Lossless, self-contained character packs. See docs/PACKS.md for CTX2 / CTB1."""
from hashlib import sha256
import re
from struct import pack, pack_into, unpack_from

FORMAT = "ctr-unlimited-pack-v2"
BANK = "models/shared.ctb"
DETAIL = "models/detail.ctq"
HI, MED = "models/hi.ctr", "models/med.ctr"
MAX_TEXTURES = 256
MAX_BANK = 128 * 1024**2
MAX_MODEL = 32 * 1024**2
# Only rewrite complete reference values, preserving indentation and line endings.
REFERENCE = re.compile(rb"(?m)^([ \t]*[A-Za-z0-9_]+[ \t]*=[ \t]*)"
                       rb"(models/[a-zA-Z0-9_]+\.ctr|audio/[a-zA-Z0-9_-]+\.(?:xa|sfx))([ \t]*\r?)$")


def trailer(data):
    if len(data) < 8:
        return len(data)
    offset = 4 + unpack_from("<I", data)[0]
    if offset > len(data) - 4:
        return len(data)
    return offset + 4 + unpack_from("<I", data, offset)[0]


def texture(view, start):
    if start < 8 or start + 16 > len(view):
        raise ValueError("Truncated character texture")
    key, w, h, length = unpack_from("<IIII", view, start)
    end = start + 16 + length
    if not (0 < key <= 0x7fffffff and 0 < w <= 2048 and 0 < h <= 2048 and
            w * h * 4 == length and end <= len(view)):
        raise ValueError("Invalid character texture")
    return key, view[start:end]


def restore_model(data, bank):
    """Recreate the exact CTX1 file, including record order and the original envelope."""
    offset = trailer(data)
    if data[offset:offset+4] != b"CTX2":
        return data
    if (not bank or len(bank) < 8 or len(bank) > MAX_BANK or
            bank[:8] != pack("<4sI", b"CTB1", len(bank)) or offset+8 > len(data)):
        raise ValueError("Missing or invalid character texture bank")
    count = unpack_from("<I", data, offset+4)[0]
    if not 0 < count <= MAX_TEXTURES or offset+8+12*count != len(data):
        raise ValueError("Invalid CTX2 page list")
    parts = [data[:offset], pack("<4sI", b"CTX1", count)]
    size = offset+8
    view = memoryview(bank)
    for index in range(count):
        key, start, length = unpack_from("<III", data, offset+8+12*index)
        found, page = texture(view, start)
        size += length
        if len(page) != length or key != found or size > MAX_MODEL:
            raise ValueError("Invalid CTX2 page reference")
        parts.append(page)
    return b"".join(parts)


def split_model(data, bank, pages):
    offset = trailer(data)
    if data[offset:offset+4] != b"CTX1":
        return data
    if offset+8 > len(data) or len(data) > MAX_MODEL:
        raise ValueError("Invalid CTX1 length")
    count = unpack_from("<I", data, offset+4)[0]
    if count > MAX_TEXTURES:
        raise ValueError("Excessive texture count")
    if not count:
        return data
    pos = offset + 8
    chunks = [data[:offset], pack("<4sI", b"CTX2", count)]
    view = memoryview(data)
    for _ in range(count):
        key, page = texture(view, pos)
        fingerprint = sha256(page).digest()
        if fingerprint not in pages:
            if len(bank)+len(page) > MAX_BANK:
                raise ValueError("Texture bank exceeds 128 MiB")
            pages[fingerprint] = len(bank)
            bank.extend(page)
        start = pages[fingerprint]
        if memoryview(bank)[start:start+len(page)] != page:
            raise ValueError("Mismatched shared texture")
        chunks.append(pack("<III", key, start, len(page)))
        pos += len(page)
    if pos != len(data):
        raise ValueError("Unexpected CTX1 suffix")
    return b"".join(chunks)


def aliases(files):
    """Only share matching bytes within a single driver and a single audio codec."""
    ini = files["character.ini"]
    referenced = {m[2].decode("ascii") for m in REFERENCE.finditer(ini)}
    same = {}
    aliased = re.search(rb"(?m)^[ \t]*med[ \t]*=[ \t]*models/hi\.ctr[ \t]*\r?$", ini)
    if (MED in referenced or aliased) and MED in files and files[MED] == files[HI]:
        same[MED] = HI
    sounds = {}
    for path in sorted(referenced):
        if not path.startswith("audio/") or path not in files:
            continue
        key = (path.rsplit(".", 1)[-1], sha256(files[path]).digest())
        if key not in sounds:
            sounds[key] = path
        elif files[sounds[key]] == files[path]:
            same[path] = sounds[key]
    if not same:
        return {}
    def replace(match):
        name = match[2].decode("ascii")
        return match[1] + same.get(name, name).encode("ascii") + match[3]
    files["character.ini"] = REFERENCE.sub(replace, ini)
    for path in same:
        del files[path]
    return same


def complete(files):
    """Accept an already compact installed folder as input for a subsequent export."""
    bank = files.pop(BANK, None)
    for path in list(files):
        if path.endswith(".ctr"):
            files[path] = restore_model(files[path], bank)
    if MED not in files:
        ini = files["character.ini"]
        if not re.search(rb"(?m)^[ \t]*med[ \t]*=[ \t]*models/hi\.ctr[ \t]*\r?$", ini):
            raise ValueError("Missing medium model without a high-model reference")
        files[MED] = files[HI]
    return files


def installed_level(members):
    """Identify a previously installed layered character without loading its pixels."""
    if DETAIL not in members:
        return 0
    item = members[DETAIL]
    if isinstance(item, bytes):
        header, length = item[:16], len(item)
    else:
        with item.open("rb") as f:
            header = f.read(16)
        length = item.stat().st_size
    if BANK not in members or len(header) != 16 or length > MAX_BANK:
        raise ValueError("Missing bank or truncated detail file")
    magic, expected, level, count = unpack_from("<4sIII", header)
    if magic != b"CTQ1" or expected != length or level not in (1, 2, 3) or count > 2048 or 16+20*count > length:
        raise ValueError("Invalid detail file")
    return level


def encode(members, legacy=False):
    """Return the physical files and reversible metadata for the ZIP manifest."""
    files = {}
    for path, item in members.items():
        if not isinstance(item, bytes) and item.stat().st_size > 512 * 1024**2:
            raise ValueError("Oversized character input")
        files[path] = item if isinstance(item, bytes) else item.read_bytes()
    layered = installed_level(files)
    # Do not regenerate a bank that has additional pages keyed by its offsets.
    # Preserve the original CTX2 layout when re-exporting an installed racer.
    full = complete({k:v for k,v in files.items() if k != DETAIL})
    total = sum(map(len, full.values()))
    if legacy:
        return full, {}, total
    if layered:
        metadata = {k: dict(originalBytes=len(full[k]), originalSha256=sha256(full[k]).hexdigest())
                    for k, raw in files.items() if k.endswith(".ctr") and raw[trailer(raw):][:4] == b"CTX2"}
        if not metadata:
            raise ValueError("Unused texture bank")
        return files, metadata, total
    compact = dict(full)
    metadata = {}
    duplicates = aliases(compact)
    if duplicates:
        # Used by the installer when expanding for an older game. The live INI
        # has only real, relative paths and also works after a manual install.
        metadata["character.ini"] = {"legacyIni": full["character.ini"].decode("utf8")}
    bank = bytearray(b"CTB1\0\0\0\0")
    pages = {}
    models = {}
    for name in sorted(p for p in compact if p.endswith(".ctr")):
        model = split_model(compact[name], bank, pages)
        if model is not compact[name]:
            models[name] = model
    # Unmodified legacy files need no sidecar. Avoid introducing one for a
    # model with no repeated pages just to change its representation.
    if sum(len(compact[k])-len(v) for k,v in models.items()) > len(bank):
        pack_into("<I", bank, 4, len(bank))
        compact[BANK] = bytes(bank)
        for name, model in models.items():
            if restore_model(model, compact[BANK]) != full[name]:
                raise ValueError("Model did not round-trip: " + name)
            metadata[name] = {"originalBytes": len(full[name]), "originalSha256": sha256(full[name]).hexdigest()}
            compact[name] = model
    return compact, metadata, total
