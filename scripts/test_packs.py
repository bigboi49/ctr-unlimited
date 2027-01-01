"""Exercise the Windows installer on tiny synthetic packs in a disposable directory."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

from make_packs import build_pack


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
        assert not list(assets.glob(".incoming-*"))
    print("Pack layout, checksums, conflicts and repeated installs passed.")


if __name__ == "__main__":
    main()
