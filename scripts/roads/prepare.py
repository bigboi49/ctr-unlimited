"""Build the learned racing routes from an owner's local NTSC-U copy.

The public source contains the course recipes and driver decisions. Collision
vertices, ghost recordings and generated navigation stay in the build directory.
Only the named LEV records are read. Audio and texture data are never unpacked.
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BLOCK = 2048
US_ARCHIVE_ENTRIES = 608
US_REQUIRED = "Choose the original US Crash Team Racing BIN (NTSC-U, SCUS-94426)."


class WrongEdition(ValueError):
    """This disc cannot supply the game's fixed NTSC-U resource indices."""


class Archive:
    def __init__(self, file):
        self.file = file
        self.stride = BLOCK
        self.offset = 0
        self.start = 0
        self.length = file.seek(0, 2)
        # Standard MODE2/2352 BIN, cooked data track or extracted BIGFILE.
        for stride, offset in ((2352, 24), (2048, 0)):
            self.stride, self.offset = stride, offset
            volume = self.read(16, BLOCK)
            if volume[:7] != b'\x01CD001\x01':
                continue
            sector, size = self.find_archive(volume)
            if not 0 < size <= 1024 * 1024 * 1024:
                raise ValueError("Invalid BIGFILE size")
            self.start, self.length = sector, size
            break
        else:
            self.stride, self.offset = BLOCK, 0
        self.records = self.read(0, 3 * BLOCK)
        reserved, self.count = struct.unpack_from("<II", self.records)
        if self.start and self.count != US_ARCHIVE_ENTRIES:
            raise WrongEdition("The game archive has an incompatible file layout. " + US_REQUIRED)
        if reserved != 0 or not 144 <= self.count <= len(self.records) // 8 - 1:
            raise ValueError("Expected an NTSC-U game image or its extracted BIGFILE.BIG")

    def read(self, sector, size):
        if size <= 0 or size > 16 * 1024 * 1024 or sector < 0 or sector * BLOCK + size > self.length:
            raise ValueError("Game data is incomplete or a sector is outside the archive")
        self.file.seek((self.start + sector) * self.stride)
        count = (size + BLOCK - 1) // BLOCK
        data = self.file.read(count * self.stride)
        if self.stride != BLOCK:
            data = b"".join(data[p:p+BLOCK] for p in range(self.offset, len(data), self.stride))
        if len(data) < size:
            raise ValueError("Truncated game data")
        return data[:size]

    def find_archive(self, volume):
        sector = struct.unpack_from("<I", volume, 158)[0]
        size = struct.unpack_from("<I", volume, 166)[0]
        records = self.read(sector, size)
        archive = None
        files = set()
        i = 0
        while i < size:
            length = records[i]
            if not length:
                i += BLOCK - i % BLOCK
                continue
            if length < 34 or i + length > size or 33 + records[i + 32] > length:
                raise ValueError("Invalid disc directory")
            if not records[i+25] & 2:
                name = records[i+33:i+33+records[i+32]].rstrip().split(b";")[0].upper()
                files.add(name)
                if name == b"BIGFILE.BIG":
                    archive = struct.unpack_from("<I", records, i+2)[0], struct.unpack_from("<I", records, i+10)[0]
            i += length
        # The European disc shares all 36 checked race files. Its later menu
        # and model indices differ, so course checks alone cannot identify it.
        if b"SCES_021.05" in files:
            raise WrongEdition("This is the European edition of CTR (SCES-02105). " + US_REQUIRED)
        if b"SCUS_944.26" not in files:
            raise WrongEdition("This disc does not contain the US game. " + US_REQUIRED)
        if archive is None or not archive[0]:
            raise ValueError("BIGFILE.BIG was not found in the supplied image")
        return archive

    def entry(self, index):
        if index < 0 or index >= self.count:
            raise ValueError("Missing track record")
        return self.read(*struct.unpack_from("<II", self.records, 8 + index * 8))


def extract(source, destination):
    layout = json.loads((HERE / "road-networks/disc-layout.json").read_text(encoding="utf8"))
    with source.open("rb") as handle:
        archive = Archive(handle)
        for row in layout:
            for mode, offset in (("1P", 0), ("relic", 6)):
                payload = archive.entry(row["race_entry"] + offset)
                if sha256(payload).hexdigest() != row["sha256"][mode]:
                    raise ValueError(f"{row['track']} {mode} does not match the original NTSC-U data. "
                                     "Use an unmodified local copy.")
                if destination is not None:
                    directory = destination / row["track"] / mode
                    directory.mkdir(parents=True, exist_ok=True)
                    (directory / "data.lev").write_bytes(payload)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_data", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="private-", dir=args.output) as work:
        source = Path(work)
        extract(args.game_data, source)
        if not args.verify_only:
            subprocess.run([sys.executable, "-B", HERE / "build_road_catalog.py", source, args.output],
                           check=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as error:
        sys.exit(f"Course preparation failed. {error}")
