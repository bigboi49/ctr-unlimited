"""Exercise the Windows installer on tiny synthetic packs in a disposable directory."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import pack
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_LZMA, ZIP_DEFLATED

from make_packs import build_pack, COMPACT_TRACK, LARGE_LEVEL, TRACK_PAYLOAD


def run(installer, *args, ok=True):
    result = subprocess.run([str(installer), *map(str, args)], capture_output=True, timeout=30)
    if result.returncode != (0 if ok else 1):
        raise RuntimeError(f"Unexpected exit code {result.returncode}: {result.stderr!r}")


def fixture(directory, group, key, identity):
    track = group == "tracks"
    entry = dict(folder=key, id=identity, name="Test", credit="Tests")
    if track:
        files = {"track.ini": f"id = {identity}\ntitle = Test".encode(),
                 "track.lev": b"dummy level", "track.vrm": b"dummy texture"}
    else:
        files = {"character.ini": f"[character]\nid = {identity}\nname = Test\n".encode(),
                 "icon/pixels.bin": b"a", "icon/palette.bin": b"b",
                 "models/hi.ctr": b"c", "models/med.ctr": b"d"}
    return directory / build_pack(directory, (group, key, "Test"), [(entry, files)])["file"]


def malformed(source, destination, change):
    with ZipFile(source) as z:
        files = {n: z.read(n) for n in z.namelist()}
    path = next(n for n in files if n.startswith("packs/"))
    manifest = json.loads(files.pop(path))
    change(manifest, files)
    with ZipFile(destination, "w") as z:
        for name, data in files.items():
            z.writestr(name, data)
        z.writestr(path, json.dumps(manifest))


def compact_cases(root, program):
    """Verify exact recovery, layered downloads, immutable existing folders and malformed inputs."""
    entry = dict(folder="sample", id="qa:sample", name="Sample", credit="Tests")
    # Five poses may point at identical pages. Each still has its own model bytes.
    page = pack("<4I", 13, 512, 1, 2048) + b"\x11\x22\x33\xff"*512
    def model(n):
        return pack("<3I", 4, n, 0) + b"CTX1" + pack("<I", 1) + page
    files = {"character.ini": (b"[character]\nid = qa:sample\nname = Sample\nhi = models/hi.ctr\n"
                                b"med = models/med.ctr\nsound1 = audio/a.sfx\nsound2 = audio/b.sfx\n"),
             "models/hi.ctr":model(0), "models/med.ctr":model(0), "models/twin.ctr":model(1),
             "icon/pixels.bin":b"a", "icon/palette.bin":b"b", "audio/a.sfx":b"test", "audio/b.sfx":b"test"}
    tag = ("characters","sample","Test collection")
    summary = build_pack(root, tag, [(entry,files)])
    assert summary["format"] == "ctr-unlimited-pack-v2"
    zip_path = root / summary["file"]
    destination = root / "assets/characters/sample"
    run(program,"--install",root,zip_path)
    assert all((destination/n).read_bytes()==raw for n,raw in files.items())
    assert not (destination/"models/shared.ctb").exists()
    game = root / "current"
    (game/"assets").mkdir(parents=True)
    (game/"game").mkdir()
    (game/"assets/ctr-u.bin").write_bytes(b"test")
    (game/"game/crash_team_racing_expanded.exe").write_bytes(b"inert CTR Unlimited character packs v2 (CTX2)")
    run(program,"--install",game,zip_path)
    current = game / "assets/characters/sample"
    assert not (current/"models/med.ctr").exists() and not (current/"audio/b.sfx").exists()
    assert (current/"models/shared.ctb").stat().st_size==len(page)+8
    assert (current/"character.ini").read_bytes().count(b"audio/a.sfx")==2
    run(program,"--install",game,zip_path)
    bad = root/"invalid.zip"
    malformed(zip_path,bad,lambda p,f:p["entries"][0].update(legacySize=1))
    run(program,"--verify",bad,ok=False)
    malformed(zip_path,bad,lambda p,f:next(m for m in p["files"] if "originalBytes" in m).update(originalSha256="0"*64))
    run(program,"--verify",bad,ok=False)
    malformed(zip_path,bad,lambda p,f:next(m for m in p["files"] if "legacyIni" in m).update(legacyIni="bad"))
    run(program,"--verify",bad,ok=False)

    def tiered(plan,members,source=8,start=36,quality=2):
        # One smaller 256px page for this 512px bank.
        header = pack("<4s8I",b"CTQ1",36+16+1024,quality,1,source,start,16+1024,0,0)
        data = header + pack("<4I",12,256,1,1024) + b"\x11\x22\x33\xff"*256
        path = "assets/characters/sample/models/detail.ctq"
        plan["quality"] = quality
        plan["files"].append(dict(path=path,bytes=len(data),sha256=sha256(data).hexdigest()))
        members[path] = data
    layered = root/"layered.zip"
    malformed(zip_path,layered,tiered)
    run(program,"--verify",layered)
    run(program,"--install",root,layered)
    assert all((destination/n).read_bytes()==raw for n,raw in files.items())
    assert not (destination/"models/detail.ctq").exists()
    run(program,"--install",game,layered,ok=False)
    assert not (current/"models/detail.ctq").exists()
    for changes in ({"source":9}, {"start":37}, {"start":32}, {"quality":0}, {"quality":4}):
        malformed(zip_path,bad,lambda p,f:tiered(p,f,**changes))
        run(program,"--verify",bad,ok=False)


def course_cases(root, program):
    """Check compact transport, ordinary ZIP export and fail-closed decoding."""
    entry = dict(folder="large", id="example:large", name="Course", credit="Tests")
    key = ("tracks", "large", "Course")
    data = {"track.ini": b"id = example:large\n", "track.lev": bytes(range(256)) * (LARGE_LEVEL // 256),
            "track.rai": b"Practice", "track.ctv": b"Scenery", "track.vrm": b"Texture",
            "preview.jpg": b"Preview"}
    conventional = root / "v1"
    conventional.mkdir()
    group = build_pack(root, key, [(entry, data)])
    assert group["format"] == COMPACT_TRACK
    archive = root / group["file"]
    original = conventional / build_pack(conventional, key, [(entry, data)], legacy=True)["file"]
    run(program, "--verify", original)
    with ZipFile(archive) as z, ZipFile(original) as v1:
        assert len(z.infolist()) == len(v1.infolist()) == 7
        for name, payload in data.items():
            path = "assets/tracks/large/" + name
            assert z.getinfo(path).compress_type == (ZIP_LZMA if name in TRACK_PAYLOAD else ZIP_DEFLATED)
            assert v1.getinfo(path).compress_type == ZIP_DEFLATED
            assert v1.read(path) == z.read(path) == payload
        lev = z.getinfo("assets/tracks/large/track.lev")
        offset = lev.header_offset + 30 + len(lev.filename.encode()) + len(lev.extra)
    decoder = Path(__file__).resolve().parents[1] / "tools" / "track_stream.py"
    args = [part for k, v in data.items() for part in ("assets/tracks/large/" + k, str(len(v)))]
    decoded = subprocess.run([sys.executable, "-I", "-B", "-S", decoder, archive, *args],
                             capture_output=True, check=True, timeout=20)
    assert decoded.stdout == b"".join(data.values())
    bad = root / "damaged.zip"
    for pos in (offset+5, offset+lev.compress_size//2):
        broken = bytearray(archive.read_bytes())
        broken[pos:pos+4] = b"\xff"*4
        bad.write_bytes(broken)
        result = subprocess.run([sys.executable, "-I", "-B", "-S", decoder, bad, *args],
                                capture_output=True, timeout=20)
        assert result.returncode != 0
        run(program, "--install", root, bad, ok=False)
        assert not (root / "assets/tracks/large").exists()
    # Non-portable developer builds can run the .NET checks without a bundled
    # decoder. They should reject compact tracks, never fall back to PATH.
    bundled = (program.parent / "game/setup/runtime/_lzma.pyd").is_file()
    run(program, "--install", root, archive, ok=bundled)
    if not bundled:
        assert not (root / "assets/tracks/large").exists()
    run(program, "--install", root, original)
    if bundled:
        run(program, "--install", root, archive)
    for name, payload in data.items():
        assert (root / "assets/tracks/large" / name).read_bytes() == payload


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("installer", type=Path)
    program = parser.parse_args().installer.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="unlimited-packs-") as folder:
        root = Path(folder)
        assets = root / "assets"
        track = fixture(root, "tracks", "demo", "example:1")
        racer = fixture(root, "characters", "test", "example:1")
        run(program, "--verify", track, racer)
        run(program, "--install", root, track, ok=False)
        assert not assets.exists()
        assets.mkdir()
        (assets / "ctr-u.bin").write_bytes(b"fixture")
        bad = root / "bad.zip"

        def add(manifest, files, path):
            files[path] = b"test"
            manifest["files"].append(dict(path=path, bytes=4, sha256=sha256(b"test").hexdigest()))

        for path in ("assets/tracks/demo/../../profile.ini", "assets/tracks/demo/preview.exe",
                     "assets/tracks/demo/track.ini:other", "assets/tracks/DEMO/track.LEV",
                     "assets/tracks/demo/..\\profile.ini", "assets/characters/demo/character.ini",
                     "C:/profile.ini", "assets/tracks/demo/preview.jpg."):
            malformed(track, bad, lambda p, f: add(p, f, path))
            run(program, "--install", root, bad, ok=False)
        malformed(track, bad, lambda p, f: f.update({"assets/tracks/demo/track.vrm": b"xummy texture"}))
        run(program, "--install", root, bad, ok=False)
        malformed(track, bad, lambda p, f: p["entries"][0].update(id="example:2"))
        run(program, "--install", root, bad, ok=False)
        assert not (assets / "tracks/demo").exists()
        assert not (root / "profile.ini").exists()
        assert not (assets / "profile.ini").exists()
        run(program, "--install", root, track, racer)
        run(program, "--install", root, track, racer)
        assert (assets / "characters/test/icon/pixels.bin").read_bytes() == b"a"
        alternate = fixture(root, "tracks", "other", "example:1")
        run(program, "--install", root, alternate, ok=False)
        assert not (assets / "tracks/other").exists()
        modified = assets / "tracks/demo/track.lev"
        modified.write_bytes(b"player edit")
        run(program, "--install", root, racer, track, ok=False)
        assert modified.read_bytes() == b"player edit"
        compact_cases(root, program)
        course_cases(root, program)
        assert not list(assets.glob(".incoming-*"))
    print("Pack layout, checksums, conflicts and repeated installs passed.")


if __name__ == "__main__":
    main()
