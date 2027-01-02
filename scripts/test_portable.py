"""Test a trusted local Windows release in a disposable installation."""
import argparse
import filecmp
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import tempfile
from zipfile import ZipFile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def setup(root, *args, expect_error=False):
    result = subprocess.run([root / 'Play CTR Funlimited.exe', '--prepare-only', *args],
                            capture_output=True, cwd=root, timeout=600)
    require(result.returncode == int(expect_error),
            f"Unexpected setup result {result.returncode}, {result.stderr!r}")
    if expect_error:
        require(result.stderr.strip(), "Setup must explain why a disc was rejected")
    return result.stderr


def sample_disc(serial, entries):
    """Synthetic directory only. Put the serial after the archive, like the retail disc."""
    sector_count = 21
    sectors = [bytearray(2352) for _ in range(sector_count)]
    for raw in sectors:
        raw[:12] = b'\x00' + b'\xff' * 10 + b'\x00'
        raw[15] = 2
    pvd = memoryview(sectors[16])[24:]
    pvd[:7] = b'\x01CD001\x01'
    struct.pack_into('<I', pvd, 80, sector_count)
    pvd[156] = 34
    struct.pack_into('<I', pvd, 158, 17)
    struct.pack_into('<I', pvd, 166, 2048)
    pvd[181], pvd[188] = 2, 1
    directory = sectors[17]
    cursor = 24
    for name in (b'BIGFILE.BIG;1', serial):
        length = 33 + len(name)
        directory[cursor] = length
        struct.pack_into('<I', directory, cursor + 2, 18)
        struct.pack_into('<I', directory, cursor + 10, 6144)
        directory[cursor + 32] = len(name)
        directory[cursor + 33:cursor + length] = name
        cursor += length
    struct.pack_into('<I', sectors[18], 28, entries)
    return b''.join(sectors)


def check_edition(root):
    source = root / 'renamed US disc.bin'
    target = root / 'assets/ctr-u.bin'
    cases = [(b'SCES_021.05;1', 608, b'SCES-02105'),
             (b'SCUS_944.26;1', 723, b'layout'),
             (b'OTHER.EXE;1', 608, b'SCUS-94426')]
    for serial, entries, expected in cases:
        raw = sample_disc(serial, entries)
        source.write_bytes(raw)
        message = setup(root, source, expect_error=True)
        require(expected in message and b'SCUS-94426' in message, f'Wrong edition guidance: {message!r}')
        require(not target.exists() and source.read_bytes() == raw, 'Incompatible image was copied or changed')
    target.write_bytes(sample_disc(b'SCES_021.05;1', 723))
    original = target.read_bytes()
    require(b'SCES-02105' in setup(root, expect_error=True), 'Previously installed European disc missed')
    require(target.read_bytes() == original, 'Silent setup changed an existing disc')
    target.unlink()
    print('Wrong edition, misleading serial and previously installed disc checks passed.', flush=True)


def check(root, image, reference):
    disc = root / 'assets/ctr-u.bin'
    cached = root / '.cache/roads'
    require((root / 'Install Packs.exe').is_file(), 'No installer')
    require((root / 'Browse Packs.exe').is_file(), 'No Pack Garage')
    require((root / 'game/setup/runtime/_lzma.pyd').is_file(), 'No track decoder')
    require(not (root / 'catalog.json').exists() and not list(root.glob('*.zip')), 'Unexpected add-on library')
    require(not any(disc.parent.iterdir()) and not cached.exists(), 'Unexpected bundled game data')
    setup(root, expect_error=True)
    check_edition(root)
    wrong = root / 'wrong data.bin'
    wrong.write_bytes(bytes(2352 * 18))
    setup(root, wrong, expect_error=True)
    require(not disc.exists(), "Setup accepted invalid game data")
    disc.write_bytes(b'keep existing disc')
    setup(root, wrong, expect_error=True)
    require(disc.read_bytes() == b'keep existing disc', 'Existing disc was overwritten')
    disc.unlink()
    print('Missing, invalid and conflicting game images rejected.', flush=True)
    if image is None:
        return
    setup(root, image)
    require(filecmp.cmp(disc, image, shallow=False), 'The disc copy changed')
    plans = [cached / f'{n:02}.rai' for n in range(18)]
    require(all(p.is_file() for p in plans), "Missing original route")
    if reference:
        for plan in plans:
            require(plan.read_bytes() == (reference / plan.name).read_bytes(),
                    f'{plan.name} differs from the C exporter')
    times = [p.stat().st_mtime_ns for p in plans]
    # Change only the boot ID of our disposable copy. All course bytes and
    # cached routes still match, reproducing the blind spot in the old setup.
    with disc.open('r+b') as stream:
        root_sector = 16 * 2352 + 24 + 158
        stream.seek(root_sector)
        directory = struct.unpack('<I', stream.read(4))[0] * 2352 + 24
        stream.seek(directory)
        index = stream.read(2048).upper().find(b'SCUS_944.26')
        require(index >= 0, 'US executable missing from root directory')
        stream.seek(directory + index)
        serial = stream.read(11)
        stream.seek(directory + index)
        stream.write(b'SCES_021.05')
    require(b'SCES-02105' in setup(root, expect_error=True), 'Warm startup trusted the cached courses')
    with disc.open('r+b') as stream:
        stream.seek(directory + index)
        stream.write(serial)
    require(filecmp.cmp(disc, image, shallow=False), 'Test did not restore the disc copy')
    setup(root)
    require(times == [p.stat().st_mtime_ns for p in plans], 'A second run rebuilt existing routes')
    expected = plans[3].read_bytes()
    plans[3].write_bytes(expected[:-1] + bytes([expected[-1] ^ 1]))
    setup(root)
    require(plans[3].read_bytes() == expected, 'Fresh setup did not repair one damaged route')
    require(all(p.stat().st_mtime_ns == times[i] for i, p in enumerate(plans) if i != 3),
            'Repair touched unaffected routes')
    print('BIN copy, all 18 routes, warm startup and selective repair passed.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('zip', type=Path)
    parser.add_argument('--bin', type=Path, help="Optional owner's NTSC-U image, copied into temporary storage")
    parser.add_argument('--reference', type=Path, help='Directory made by ctr_pack_roads --original')
    args = parser.parse_args()
    if args.reference and not args.bin:
        parser.error('--reference requires --bin')
    expected = args.zip.with_suffix('.zip.sha256').read_text(encoding='ascii').split()[0]
    require(sha256(args.zip.read_bytes()).hexdigest() == expected, 'Download checksum mismatch')
    # Only run this on your own trusted release builds.
    with tempfile.TemporaryDirectory(prefix='CTR portable ') as directory:
        with ZipFile(args.zip) as bundle:
            for name in bundle.namelist():
                require(name.startswith('CTR Funlimited/') and '..' not in name and '\\' not in name,
                        f'Unexpected archive entry {name}')
                require(Path(name).suffix.lower() not in ('.bin', '.iso', '.big', '.lev', '.rai', '.ctr', '.sav'),
                        f'Unexpected game content {name}')
            bundle.extractall(directory)
        root = Path(directory) / 'CTR Funlimited'
        check(root, args.bin.resolve(strict=True) if args.bin else None, args.reference)


if __name__ == '__main__':
    main()
