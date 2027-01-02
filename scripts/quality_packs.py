"""Author self-contained Low, Medium and High downloads from lossless local packs.

The checkout and intermediate library stay untouched. Each download contains
one copy of the models, voices and portraits. A smaller texture is stored only
when a lower choice really needs different pixels.
"""
import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from hashlib import sha256
import json
from pathlib import Path
import shutil
from struct import pack, unpack_from, iter_unpack, pack_into
import subprocess
import tempfile
from zipfile import ZipFile

import compact_racers as compact
from make_packs import digest, write_entry
from pack_catalog import catalog

DETAIL = compact.DETAIL
TIERS = ("low", "medium", "high")
MASK = 0x7f9fffff
MAX_PAGES = 2048


def require(ok, why):
    if not ok:
        raise ValueError(why)


def word(buf, pos):
    return unpack_from("<I", buf, pos)[0]


def bank_pages(bank):
    require(bank[:8] == pack("<4sI", b"CTB1", len(bank)), "Invalid source bank")
    start = 8
    while start < len(bank):
        key, page = compact.texture(memoryview(bank), start)
        yield start, key, bytes(page)
        start += len(page)


def read_page(stream, width, height, limit):
    header = stream.read(16)
    require(len(header) == 16, "The page helper stopped early")
    k, w, h, n = unpack_from("<IIII", header)
    while max(width, height) > limit:
        width, height = (width+1)//2, (height+1)//2
    require(k and k == (k & MASK) and w == width and h == height and n == w*h*4, "Invalid reduced page")
    data = stream.read(n)
    require(len(data) == n, "Truncated reduced page")
    return header+data


def levels(source, sampler):
    w, h = unpack_from("<II", source, 4)
    if max(w, h) <= 256:
        return source, source, source
    sampler.stdin.write(source)
    sampler.stdin.flush()
    medium = read_page(sampler.stdout, w, h, 512) if max(w, h) > 512 else source
    low = read_page(sampler.stdout, w, h, 256)
    return low, medium, source


def record_pages(bank, sampler, fingerprints):
    rows = []
    for start, key, page in bank_pages(bank):
        versions = levels(page, sampler)
        require(key == key & MASK, "Invalid original texture key")
        for p in versions:
            k = word(p, 0)
            fingerprints.setdefault(k, set()).add((sha256(p).digest(), p == page))
        rows.append((start, versions))
    require(0 < len(rows) <= MAX_PAGES, "Too many pages in one character")
    return rows


def stores(rows, top):
    """Return the best installed CTB1, optional smaller pixels and the new reference table."""
    bank = bytearray(8)
    offsets, extra, refs = {}, {}, {}
    for old_start, versions in rows:
        page = versions[top]
        key = word(page, 0)
        # The renderer's short key can repeat between a driver's different
        # poses. Preserve the full records and use their actual bank positions.
        key_id = tuple(p for p in versions[:top+1])
        if key_id not in offsets:
            offsets[key_id] = len(bank)
            bank.extend(page)
        pos = offsets[key_id]
        refs[old_start] = (word(versions[2], 0), key, pos, len(page))
        smaller = tuple(versions[i] if i < top and versions[i] != page else None for i in (0, 1))
        if any(smaller):
            require(extra.setdefault(pos, smaller) == smaller, "Inconsistent detail levels")
    pack_into("<4sI", bank, 0, b"CTB1", len(bank))
    # A header alone caps a Low installation's mesh detail. Offsets of zero
    # reuse the ordinary bank, including tiny accessory and colour textures.
    detail = bytearray(16 + 20*len(extra))
    written = {}
    for i, (key, pair) in enumerate(sorted(extra.items())):
        values = [key]
        for page in pair:
            if page is None:
                values.extend((0, 0))
            else:
                k = page
                if k not in written:
                    written[k] = len(detail)
                    detail.extend(page)
                values.extend((written[k], len(page)))
        pack_into("<5I", detail, 16+20*i, *values)
    require(len(detail) <= compact.MAX_BANK, "Oversized lower texture levels")
    pack_into("<4sIII", detail, 0, b"CTQ1", len(detail), top+1, len(extra))
    return bytes(bank), bytes(detail), refs


def rekey(model, mapping):
    """Replace content keys only in validated native texture layouts."""
    if not mapping:
        return
    payload = word(model, 0)
    header = word(model, 24) + 4
    require(unpack_from("<H", model, 22)[0] == 1 and header >= 28 and header+64 <= payload+4 and
            unpack_from("<H", model, header+22)[0] & 0x8000, "Unsupported texture layout")
    command = word(model, header+32)+8
    table = word(model, header+40)+4
    require(8 <= command <= payload and 4 <= table <= payload, "Invalid command or texture location")
    count = 0
    for (c,) in iter_unpack("<I", memoryview(model)[command:payload+4]):
        if c == 0xffffffff:
            break
        count = max(count, c & 65535)
    else:
        raise ValueError("Unterminated command list")
    require(table+4*count <= payload+4, "Invalid texture table size")
    changed = set()
    for (relative,) in iter_unpack("<I", memoryview(model)[table:table+4*count]):
        start = relative+4
        if not relative or start in changed:
            continue
        require(start+12 <= payload+4, "Invalid texture layout")
        clut, tpage = unpack_from("<H2xH", model, start+2)
        key = (clut | (tpage << 16)) & MASK
        if tpage & 0x8000 and key in mapping:
            new = mapping[key]
            pack_into("<H", model, start+2, new & 0xffff)
            pack_into("<H", model, start+6, (tpage & 0x8060) | (new >> 16))
            changed.add(start)


def variant_model(data, refs):
    start = compact.trailer(data)
    require(data[start:start+4] == b"CTX2" and start+8+12*word(data, start+4) == len(data), "Invalid CTX2 model")
    out = bytearray(data)
    changes = {}
    for at in range(start+8, len(data), 12):
        key, old_offset, _ = unpack_from("<III", data, at)
        original, target, offset, size = refs[old_offset]
        require(key == original, "Incorrect page reference")
        if key != target:
            changes[key] = target
        pack_into("<III", out, at, target, offset, size)
    rekey(out, changes)
    return bytes(out)


def actor(source, row, files, sampler, fingerprints):
    prefix = "assets/characters/" + row["folder"] + "/"
    parts = {f["path"][len(prefix):]:f for f in files}
    require(compact.BANK in parts and DETAIL not in parts, "Start with a lossless compact character pack")
    data = {}
    for name, info in parts.items():
        raw = source.read(info["path"])
        require(len(raw) == info["bytes"] and sha256(raw).hexdigest() == info["sha256"], "Source file mismatch")
        data[name] = raw
    rows = record_pages(data[compact.BANK], sampler, fingerprints)
    for top in range(3):
        bank, detail, refs = stores(rows, top)
        if top == 2:
            require(bank == data[compact.BANK], "Original bank changed")
        updated = {**data, compact.BANK:bank, DETAIL:detail}
        details = {}
        old_size = row["legacySize"]
        for name, info in parts.items():
            if "legacyIni" in info:
                details[name] = dict(legacyIni=info["legacyIni"])
            if "originalBytes" not in info:
                continue
            model = variant_model(data[name], refs)
            clean = compact.restore_model(model, bank)
            checksum = sha256(clean).hexdigest()
            if top == 2:
                require(model == data[name] and checksum == info["originalSha256"], "High model changed")
            count = 2 if name == compact.HI and compact.MED not in parts else 1
            old_size += (len(clean) - info["originalBytes"]) * count
            updated[name] = model
            details[name] = dict(originalSha256=checksum, originalBytes=len(clean))
        yield dict(row, legacySize=old_size), updated, details

def build_group(library, target, group, helper):
    src = library / group["file"]
    require(digest(src) == group["sha256"], "Inconsistent source ZIP")
    if group["kind"] == "tracks" or group.get("format") != compact.FORMAT:
        shutil.copyfile(src, target / src.name)
        return group, {}
    fingerprints = {}
    keys = [src.stem+"-low", src.stem+"-medium", src.stem]
    require(all(len(k.removeprefix("characters-")) <= 90 for k in keys), "Character group name too long")
    outputs = [dict(pack=key, format=compact.FORMAT, title=group["title"], kind="characters",
                    quality=i+1, entries=[], files=[]) for i, key in enumerate(keys)]
    with tempfile.TemporaryDirectory(dir=target, prefix=".level-") as temp:
        paths = [Path(temp)/(key+".zip") for key in keys]
        with ExitStack() as stack:
            source = stack.enter_context(ZipFile(src))
            manifest = json.loads(source.read("packs/"+src.stem+".json"))
            require(manifest["pack"] == src.stem and manifest["entries"] == group["entries"] and
                    manifest["format"] == compact.FORMAT, "Unexpected source catalogue")
            files = defaultdict(list)
            for item in manifest["files"]:
                files[item["path"].split("/")[2]].append(item)
            archives = [stack.enter_context(ZipFile(p, "x")) for p in paths]
            with subprocess.Popen([str(helper)], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as sampler:
                for row in group["entries"]:
                    prefix = "assets/characters/"+row["folder"]+"/"
                    variants = actor(source, row, files[row["folder"]], sampler, fingerprints)
                    for i, (entry, members, details) in enumerate(variants):
                        outputs[i]["entries"].append(entry)
                        for name, raw in members.items():
                            m = write_entry(archives[i], prefix+name, raw)
                            m.update(details.get(name, {}))
                            outputs[i]["files"].append(m)
                sampler.stdin.close()
                require(sampler.wait() == 0, "Page helper failed")
            for i, meta in enumerate(outputs):
                write_entry(archives[i], "packs/"+keys[i]+".json", json.dumps(meta, sort_keys=True).encode("ascii"))
        choices = []
        for path, meta in zip(paths, outputs):
            item = dict(file=path.name, title=meta["title"], kind="characters", format=compact.FORMAT,
                        quality=meta["quality"], size=path.stat().st_size, installed=sum(f["bytes"] for f in meta["files"]),
                        entries=meta["entries"], count=len(meta["entries"]), sha256=digest(path))
            choices.append(item)
            path.replace(target/path.name)
    full = choices[2]
    full["levels"] = choices[:2]
    print(full["title"], " ".join(f"{x['size']/1048576:.1f}" for x in choices), "MiB", flush=True)
    return full, fingerprints


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--sampler", type=Path, required=True, help="The local ctr_pack_pages executable")
    parser.add_argument("--only", action="append")
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=2)
    args = parser.parse_args()
    root, target, sampler = args.library.resolve(strict=True), args.output.resolve(), args.sampler.resolve(strict=True)
    require(root != target and not target.is_relative_to(root), "Choose a separate output library")
    groups = json.loads((root/"catalog.json").read_text(encoding="utf8"))
    if args.only:
        groups = [g for g in groups if Path(g["file"]).stem in args.only]
        require(len(groups) == len(set(args.only)), "Unknown group")
    require(groups and not any(g.get("levels") or g.get("quality") for g in groups), "Provide a lossless source library")
    names = set()
    for group in groups:
        name = group["file"]
        require(name == Path(name).name and name.endswith(".zip"), "Invalid pack filename")
        for suffix in (("", "-medium", "-low") if group["kind"] == "characters" else ("",)):
            key = name[:-4].lower()+suffix
            require(key not in names, "Overlapping pack filenames")
            names.add(key)
    target.mkdir(parents=True, exist_ok=True)
    result, registry = [], {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for item, keys in pool.map(lambda g: build_group(root,target,g,sampler),groups):
            for key, values in keys.items():
                registry.setdefault(key, set()).update(values)
            result.append(item)
    for key, values in registry.items():
        if len({h for h, original in values}) > 1:
            require(all(original for h, original in values), f"Conflicting reduced texture key {key}")
            print("Kept original pages with shared renderer ID", key, "in separate bank slots.")
    (target/"catalog.json").write_text(json.dumps(result, indent=2)+"\n", encoding="utf8")
    sums = "".join(f"{g['sha256']}  {g['file']}\n" for top in result for g in [top]+top.get("levels", []))
    (target/"SHA256SUMS").write_text(sums, encoding="ascii")
    catalog(target)


if __name__ == "__main__":
    main()
