"""Test a trusted local Windows release in a disposable installation."""
import argparse
import filecmp
from hashlib import sha256
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def setup(root, *args, expect_error=False):
    result = subprocess.run([root / 'Play CTR Unlimited.exe', '--prepare-only', *args],
                            capture_output=True, cwd=root, timeout=600)
    require(result.returncode == int(expect_error),
            f"Unexpected setup result {result.returncode}, {result.stderr!r}")
    if expect_error:
        require(result.stderr.strip(), "Setup must explain why a disc was rejected")


def check(root, image, reference):
    disc = root / 'assets/ctr-u.bin'
    cached = root / '.cache/roads'
    require((root / 'Install Packs.exe').is_file(), 'No installer')
    require(not any(disc.parent.iterdir()) and not cached.exists(), 'Unexpected bundled game data')
    setup(root, expect_error=True)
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
                require(name.startswith('CTR Unlimited/') and '..' not in name and '\\' not in name,
                        f'Unexpected archive entry {name}')
                require(Path(name).suffix.lower() not in ('.bin', '.iso', '.big', '.lev', '.rai', '.ctr', '.sav'),
                        f'Unexpected game content {name}')
            bundle.extractall(directory)
        root = Path(directory) / 'CTR Unlimited'
        check(root, args.bin.resolve(strict=True) if args.bin else None, args.reference)


if __name__ == '__main__':
    main()
