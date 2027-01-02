"""Make optional, data-only Funlimited add-ons from a local assets directory.

No game image, settings, editor output, imported music or conversion metadata
is copied. This does not grant permission to distribute someone else's work.
"""
import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
from pathlib import Path
import re
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED, ZIP_LZMA

from pack_catalog import catalog
import compact_racers

FORM = "ctr-unlimited-pack-v1"
COMPACT_TRACK = "ctr-unlimited-track-lzma-v1"
LARGE_LEVEL = 8 * 1024**2
TRACK_PAYLOAD = frozenset(("track.lev", "track.vrm", "track.ctv", "track.rai"))
CHARACTER = re.compile(r"models/(?:shared\.ctb|detail\.ctq)|character\.ini|icon/(?:pixels|palette)\.bin|"
                       r"models/(?:hi|med|low|podium_(?:win|lose)(?:_2)?|twin)\.ctr|"
                       r"audio/[A-Za-z0-9_-]+\.(?:xa|sfx)")
TRACK = re.compile(r"track\.(?:ini|lev|vrm|ctv)|preview\.jpg")
REQUIRED = {
    "characters": {"character.ini", "icon/pixels.bin", "icon/palette.bin", "models/hi.ctr", "models/med.ctr"},
    "tracks": {"track.ini", "track.lev", "track.vrm"},
}
NAMES = {"Tekken 3": "Tekken", "Toy Story Racer": "Toy Story", "Final Fantasy X-2": "Final Fantasy X"}
SAFE = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,89}")
PRIVATE = re.compile(r"(?i)(?:\b[a-z]:[\\/]|(?:/home/|/users/|\\\\[^\\]+\\)|"
                     r"[a-z0-9_.+-]+@[a-z0-9.-]+\.[a-z]{2,}\b|(?:github_pat_|gh[pousr]_|sk-)\S{24,})")


def slug(title):
    value = re.sub(r"[^a-z0-9]+", "-", title.lower().replace("'", "")).strip("-")
    if not SAFE.fullmatch(value):
        raise ValueError("Unsupported pack name")
    return value


def fields(text):
    return {k.lower(): v.strip() for k, v in
            re.findall(r"(?m)^[ \t]*([A-Za-z_0-9]+)[ \t]*=[ \t]*([^\r\n]*)", text)}


def collect(assets, kind):
    name, pattern = ("character.ini", CHARACTER) if kind == "characters" else ("track.ini", TRACK)
    for ini in sorted((assets / kind).glob("*/" + name)):
        directory = ini.parent
        if (directory / ".ctr-disabled").exists():
            continue
        data = ini.read_bytes()
        try:
            text = data.decode("utf-8-sig")
        except UnicodeDecodeError:
            text = data.decode("cp1252")
        meta = fields(text)
        if meta.get("active", "on").lower() in ("off", "false", "0"):
            continue
        if not SAFE.fullmatch(directory.name) or not re.fullmatch(r"[\w:.-]{1,96}", meta["id"], re.ASCII):
            raise ValueError(f"Invalid folder or identity in {ini}")
        if PRIVATE.search(text):
            raise ValueError(f"Review private metadata in {ini}")
        if kind == "characters":
            group = meta.get("universe") or meta.get("team") or directory.name
            group = NAMES.get(group, group)
            label = meta["name"]
        else:
            group = directory.name
            label = meta["title"]
            # Keep the owner's retail music available without any supplied soundtrack.
            text = re.sub(r"(?im)^([ \t]*music[ \t]*=[ \t]*)custom[ \t]*(?=\r?$)", r"\g<1>retail:3", text)
        members = {}
        for path in sorted(directory.rglob("*")):
            relative = path.relative_to(directory).as_posix()
            if not pattern.fullmatch(relative):
                continue
            if not path.is_file() or path.is_symlink() or path.resolve() != path.absolute():
                raise ValueError(f"Only ordinary data files are allowed in {directory.name}")
            members[relative] = path if path != ini else text.encode("utf8")
        missing = REQUIRED[kind] - members.keys()
        if kind == "characters" and compact_racers.MED in missing and meta.get("med") == compact_racers.HI:
            missing.remove(compact_racers.MED)
        if missing:
            raise ValueError(f"Missing {sorted(missing)} in {directory.name}")
        if kind == "characters":
            for value in meta.values():
                if value.startswith(("audio/", "icon/", "models/")) and value not in members:
                    raise ValueError(f"Unresolved resource in {directory.name}: {value}")
        entry = dict(folder=directory.name, id=meta["id"], name=label, credit=meta.get("author", ""))
        yield (kind, slug(group), group if kind == "characters" else label), entry, members


def write_entry(archive, destination, data, level=4, *, lzma=False):
    # Fixed ZIP metadata. Do not export usernames, local paths, times or permissions.
    info = ZipInfo(destination)
    info.create_system = 0
    info.external_attr = 0x20
    archive.writestr(info, data, compress_type=ZIP_LZMA if lzma else ZIP_DEFLATED, compresslevel=None if lzma else level)
    return dict(path=destination, bytes=len(data), sha256=sha256(data).hexdigest())


def digest(path):
    h = sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def build_pack(target, key, items, legacy=False):
    kind, group, title = key
    pack = f"{kind}-{group}"
    manifest = dict(format=FORM, pack=pack, kind=kind, title=title, entries=[], files=[])
    if kind == "tracks" and not legacy and len(items) == 1:
        level = items[0][1]["track.lev"]
        if (len(level) if isinstance(level, bytes) else level.stat().st_size) >= LARGE_LEVEL:
            manifest["format"] = COMPACT_TRACK
    if kind == "characters" and not legacy:
        levels = {compact_racers.installed_level(members) for _,members in items}
        if len(levels) != 1:
            raise ValueError("An exported ZIP must have a single detail ceiling")
        if level := levels.pop():
            manifest["quality"] = level
    with tempfile.TemporaryDirectory(prefix=".building-", dir=target) as scratch:
        path = Path(scratch) / (pack + ".zip")
        with ZipFile(path, "w") as archive:
            for entry, members in items:
                metadata = {}
                if kind == "characters":
                    members, metadata, old_size = compact_racers.encode(members, legacy)
                    if metadata:
                        manifest["format"] = compact_racers.FORMAT
                        entry = dict(entry, legacySize=old_size)
                manifest["entries"].append(entry)
                for relative, source in members.items():
                    dest = f"assets/{kind}/{entry['folder']}/{relative}"
                    data = source if isinstance(source, bytes) else source.read_bytes()
                    if not data or len(data) > 512 * 1024**2:
                        raise ValueError(f"Empty or oversized member {dest}")
                    # Keep the manifest, preview and settings readable by a normal ZIP reader.
                    method14 = manifest["format"] == COMPACT_TRACK and relative in TRACK_PAYLOAD
                    member = write_entry(archive, dest, data, 6 if kind == "characters" else 4, lzma=method14)
                    member.update(metadata.get(relative, {}))
                    manifest["files"].append(member)
            write_entry(archive, f"packs/{pack}.json", json.dumps(manifest, sort_keys=True).encode("ascii"))
        result = dict(file=path.name, title=title, kind=kind, size=path.stat().st_size,
                      installed=sum(r["bytes"] for r in manifest["files"]), entries=manifest["entries"],
                      count=len(items), sha256=digest(path))
        if manifest["format"] != FORM:
            result["format"] = manifest["format"]
        if "quality" in manifest:
            result["quality"] = manifest["quality"]
        path.replace(target / path.name)
    print(f"{pack}  {len(items)} entries  {result['size']/2**20:.1f} MiB", flush=True)
    return result


def attach_routes(groups, routes, pins, parser):
    """Use only the local author's verified ctr_pack_roads output."""
    lines = []
    assigned = set()
    for (kind, group, title), items in sorted(groups.items()):
        if kind != "tracks":
            continue
        for entry, members in items:
            identity = entry["id"]
            path = routes / (identity.replace(":", "_") + ".rai")
            if not path.is_file():
                continue
            if path in assigned or path.is_symlink() or path.resolve() != path.absolute():
                parser.error(f"Duplicate or linked route for {identity}")
            assigned.add(path)
            data = path.read_bytes()
            if len(data) > 32 * 1024**2 or data[:8] != bytes.fromhex("0400000052414931"):
                parser.error(f"Invalid route for {identity}")
            members["track.rai"] = data
            lines.append(f'    {{"{identity}", {len(data)}, "{sha256(data).hexdigest()}"}},')
    if pins:
        if not lines:
            parser.error("No matching plans to register")
        prefix = "/* SHA-256 of reviewed offline AI plans. No course data. */\n"
        pins.write_text(prefix + "\n".join(sorted(lines)) + "\n", encoding="ascii", newline="\n")
    print(f"{len(lines)} track plans attached")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--only", action="append", help="Build only this pack ID (repeatable)")
    parser.add_argument("--legacy", action="store_true", help="Write conventional v1 racers and tracks for older installers")
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=2)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--routes", type=Path, help="Trusted offline ctr_pack_roads output folder")
    parser.add_argument("--write-pins", type=Path, help="Author only. Regenerate reviewed route checksums in a C include.")
    args = parser.parse_args()
    assets = args.assets.resolve(strict=True)
    target = args.output.resolve()
    if target.is_relative_to(assets):
        parser.error("Keep exported ZIPs outside the game assets.")
    groups, ids = defaultdict(list), set()
    for kind in REQUIRED:
        for key, entry, members in collect(assets, kind):
            name = (kind, entry["id"].lower())
            if name in ids:
                parser.error(f"Duplicate identity {entry['id']}")
            ids.add(name)
            groups[key].append((entry, members))
    # Re-exporting a game can include several tiers within the same universe.
    # Keep those as distinct archives without silently upgrading any assets.
    if not args.legacy:
        for key, items in list(groups.items()):
            kind, group, title = key
            if kind != "characters":
                continue
            by_level = defaultdict(list)
            for entry, members in items:
                by_level[compact_racers.installed_level(members)].append((entry, members))
            if len(by_level) < 2:
                continue
            del groups[key]
            for level, selected_items in by_level.items():
                label = ("standard", "low", "medium", "high")[level]
                next_key = kind, slug(group+"-"+label), title
                if next_key in groups:
                    parser.error("Conflicting group names when separating installed model levels")
                groups[next_key] = selected_items
    names = {f"{k}-{g}": (k, g, title) for k, g, title in groups}
    if len(names) != len(groups) or not names:
        parser.error("No supported content or duplicate pack names")
    if args.only and set(args.only) - names.keys():
        parser.error("Unknown pack. Use --list to see the installed groups.")
    selected = sorted(set(args.only or names.keys()))
    if args.list:
        for name in selected:
            print(name, len(groups[names[name]]))
        return
    if args.write_pins and (not args.routes or args.only):
        parser.error("--write-pins requires --routes and a complete catalogue")
    if args.routes:
        attach_routes(groups, args.routes.resolve(strict=True), args.write_pins, parser)
    target.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(lambda name: build_pack(target, names[name], groups[names[name]], args.legacy), selected))
    if args.only and (target / "catalog.json").exists():
        old = json.loads((target / "catalog.json").read_text(encoding="utf8"))
        updated = {entry["file"] for entry in results}
        results += [entry for entry in old if entry["file"] not in updated
                    and re.fullmatch(r"(?:characters|tracks)-[a-z0-9-]+[.]zip", entry["file"])
                    and (target / entry["file"]).is_file()]
        results.sort(key=lambda entry: entry["file"])
    (target / "catalog.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf8")
    (target / "SHA256SUMS").write_text("".join(f"{i['sha256']}  {i['file']}\n"
                                                     for top in results for i in [top]+top.get("levels", [])), encoding="ascii")
    catalog(target)


if __name__ == "__main__":
    main()
