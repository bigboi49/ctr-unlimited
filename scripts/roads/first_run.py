"""Prepare a portable installation using only the player's local raw BIN."""
from concurrent.futures import ProcessPoolExecutor, as_completed
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import struct
import sys
import tempfile

from build_road_catalog import validate_routes
from build_road_network import apply_sequences, apply_techniques, compile_network
from prepare import WrongEdition, extract
from road_cache import serialize

HERE = Path(__file__).resolve().parent
TRACKS = HERE / 'road-networks'
SIGNATURES = HERE / 'original_road_signatures.inc'
if not SIGNATURES.is_file():
    SIGNATURES = HERE.parents[1] / 'include/platform/custom-tracks' / SIGNATURES.name
RAW_SECTOR = 2352


def status(percent, message):
    print(f'{percent}|{message}', flush=True)


def recipe(name):
    return json.loads((TRACKS / name).read_text(encoding='utf-8'))


def reviewed():
    records = re.findall(r'\{(\d+), (\d+), "([a-f0-9]{64})"\}', SIGNATURES.read_text(encoding='ascii'))
    result = {int(i): (int(size), digest) for i, size, digest in records}
    if set(result) != set(range(18)) or len(records) != len(result):
        raise ValueError('Missing or damaged AI reference list. Extract the complete release ZIP again.')
    return result


def raw_disc(image):
    with image.open('rb') as stream:
        stream.seek(16 * RAW_SECTOR)
        header = stream.read(RAW_SECTOR)
        length = stream.seek(0, os.SEEK_END)
    if (len(header) != RAW_SECTOR or header[:12] != b'\x00' + b'\xff' * 10 + b'\x00'
            or header[15] != 2 or header[24:31] != b'\x01CD001\x01'):
        raise ValueError('Choose a raw NTSC-U CTR BIN (MODE2/2352). An ISO, CUE or ZIP will not work.')
    sectors = struct.unpack_from('<I', header, 24 + 80)[0]
    if length % RAW_SECTOR or not 16 < sectors <= length // RAW_SECTOR:
        raise ValueError('This data track is incomplete. Choose the full original NTSC-U BIN.')


def valid(path, reference):
    size, digest = reference
    return path.is_file() and path.stat().st_size == size and sha256(path.read_bytes()).hexdigest() == digest


def prepare_one(row, work, reference):
    settings = recipe(row['settings'])
    network = compile_network(work / row['track'] / '1P/data.lev', settings, recipe('pace.json'))
    validate_routes(network)
    apply_techniques(network, recipe('techniques.json'))
    apply_sequences(network, recipe('sequences.json'))
    output = work / f"{settings['level']:02}.rai"
    output.write_bytes(serialize(network))
    if not valid(output, reference):
        raise ValueError(f"AI check failed for {settings['symbol']}. Extract a fresh copy of the complete ZIP.")
    return output


def prepare(root, source):
    target = root / 'assets/ctr-u.bin'
    current = target.exists()
    if current and source is not None and not target.samefile(source):
        raise ValueError('A BIN is already installed. Move assets\\ctr-u.bin out of this folder before choosing another.')
    source = target if current else source
    if not source or not source.is_file():
        raise ValueError('Choose your own NTSC-U Crash Team Racing BIN.')
    raw_disc(source)
    cache = root / '.cache/roads'
    signatures = reviewed()
    missing = {i for i, ref in signatures.items() if not valid(cache / f'{i:02}.rai', ref)}
    if current and not missing:
        extract(target, None)
        return
    cache.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=cache, prefix='setup-') as tmp:
        work = Path(tmp)
        status(2, 'Checking the original race courses')
        extract(source, work if missing else None)
        if not current:
            status(6, 'Copying your BIN into the game folder')
            copy = work / 'ctr-u.bin'
            shutil.copyfile(source, copy)
            raw_disc(copy)
            extract(copy, None)
            target.parent.mkdir(parents=True, exist_ok=True)
            # Windows rename fails if a different setup already installed a BIN.
            copy.rename(target)
        if not missing:
            return
        rows = {recipe(row['settings'])['level']: row for row in recipe('catalog.json')}
        if set(rows) != set(signatures):
            raise ValueError('Incomplete course recipes. Extract the complete release ZIP again.')
        # Start the largest jobs first. Bound concurrent work on smaller PCs.
        workers = min(len(missing), max(1, (os.cpu_count() or 2) - 1), 4)
        status(10, 'Preparing the AI for the original tracks')
        with ProcessPoolExecutor(max_workers=workers) as pool:
            jobs = [pool.submit(prepare_one, rows[i], work, signatures[i])
                    for i in sorted(missing, key=lambda n: -signatures[n][0])]
            for done, job in enumerate(as_completed(jobs), 1):
                output = job.result()
                # A failed or interrupted setup can never expose partial data.
                output.replace(cache / output.name)
                ready = len(rows) - len(jobs) + done
                status(10 + 90 * done // len(jobs), f'Preparing race AI   {ready} of {len(rows)} tracks ready')


if __name__ == '__main__':
    try:
        prepare(Path(sys.argv[1]).resolve(), Path(sys.argv[2]) if len(sys.argv) > 2 else None)
    except WrongEdition as exc:
        status(-2, str(exc))
        sys.exit(1)
    except (ValueError, OSError, struct.error, KeyError, RuntimeError) as exc:
        status(-1, str(exc))
        sys.exit(1)
