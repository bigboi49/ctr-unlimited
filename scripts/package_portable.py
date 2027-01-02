"""Make the Windows player ZIP from an explicit list, never from an installation."""
import argparse
from hashlib import sha256
from io import BytesIO
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / 'scripts/roads'
SCRIPTS = (
    'build_corner_guide', 'build_fast_line', 'build_racing_guide', 'build_road_catalog',
    'build_road_network', 'first_run', 'learn_sequences', 'prepare', 'racing_ghost',
    'road_arcs', 'road_cache', 'road_descent', 'road_route_choices',
)
# https://www.python.org/downloads/release/python-31411/ (Windows embeddable, 32-bit)
RUNTIME_SHA = 'f1543601436a99754e06c366269424551fe78fd204a17d08b159ff6e64ac0128'
RUNTIME_FILES = (
    'python.exe', 'python314.dll', 'python3.dll', 'python314.zip', 'vcruntime140.dll',
    'libtommath.dll', 'LICENSE.txt', '_multiprocessing.pyd', '_queue.pyd', '_socket.pyd',
    '_overlapped.pyd', 'select.pyd', 'unicodedata.pyd', '_decimal.pyd', '_bz2.pyd',
    '_lzma.pyd', '_zstd.pyd',
)
GAME = 'crash_team_racing_expanded.exe'
FOLDER = 'CTR Funlimited/'
SETUP = 'game/setup/'


def git(*args):
    return subprocess.check_output(['git', '-C', ROOT, *args], encoding='utf8').strip()


def identify(build, preview):
    version = subprocess.check_output([build / GAME, '--version'], text=True)
    if 'CTR Funlimited portable (local route cache)' not in version.splitlines():
        raise ValueError('Configure with -DCTR_PORTABLE_RELEASE=ON. Never distribute a local-data build.')
    match = re.search(r'Expanded (\d+\.\d+\.\d+)-funlimited \(([0-9a-f]+)(-dirty)?\)', version)
    if not match or match[2] != git('rev-parse', '--short=12', 'HEAD'):
        raise ValueError('Reconfigure the Windows portable build for the current source revision and version.')
    if not preview and (match[3] or git('status', '--porcelain', '--untracked-files=no')):
        raise ValueError('Make a clean release build from committed sources. Use --preview for a local check.')
    return match[1], git('rev-parse', 'HEAD')


def checked_binary(path):
    data = path.read_bytes()
    lowered = data.lower()
    for folder in (ROOT, path.parent, Path.home()):
        for value in (str(folder), folder.as_posix()):
            if any(value.encode(codec).lower() in lowered for codec in ('utf8', 'utf-16le')):
                raise ValueError(f'Build path in {path.name}. Check the compiler prefix map.')
    return data


def resources():
    for preset in ('expanded.ini', 'vanilla.ini'):
        yield 'resources/presets/' + preset
    for name in git('ls-files', 'resources/text').splitlines():
        if re.fullmatch(r'resources/text/[a-zA-Z_-]+/(expanded|retail|language)\.toml', name):
            yield name


def content(build, runtime, version, revision):
    yield 'game/' + GAME, checked_binary(build / GAME)
    for exe in ('Install Packs.exe', 'Browse Packs.exe', 'Play CTR Funlimited.exe'):
        yield exe, checked_binary(build / exe)
    yield 'assets/', b''
    welcome = (ROOT / 'packaging/README-unlimited.txt').read_text(encoding='utf8')
    welcome = welcome.replace('{{VERSION}}', version).replace('{{REVISION}}', revision)
    yield 'START HERE.txt', welcome.replace('\n', '\r\n').encode('utf8')
    for source in ('LICENSE', 'THIRD_PARTY_NOTICES.md'):
        yield 'game/' + source, (ROOT / source).read_bytes()
    yield 'game/LICENSE-tomlc17.txt', (ROOT / 'externals/tomlc17/LICENSE').read_bytes()
    for path in resources():
        yield 'game/' + path, (ROOT / path).read_bytes()
    for script in SCRIPTS:
        yield SETUP + script + '.py', (TOOLS / (script + '.py')).read_bytes()
    yield SETUP + 'original_road_signatures.inc', (
        ROOT / 'include/platform/custom-tracks/original_road_signatures.inc').read_bytes()
    if (TOOLS / 'terrain-speeds.json').exists():
        raise ValueError('Remove local terrain overrides before packaging.')
    sys.path.insert(0, str(TOOLS))
    from build_road_network import terrain_speeds
    yield SETUP + 'terrain-speeds.json', json.dumps(terrain_speeds()).encode('ascii')
    recipes = TOOLS / 'road-networks'
    catalog = json.loads((recipes / 'catalog.json').read_text(encoding='utf8'))
    names = [row['settings'] for row in catalog]
    if len(set(names)) != 18 or not all(re.fullmatch(r'[a-z0-9-]+\.json', n) for n in names):
        raise ValueError('Unexpected original course recipe list')
    for name in ['catalog.json', 'disc-layout.json', 'pace.json', 'sequences.json', 'techniques.json'] + names:
        yield SETUP + 'road-networks/' + name, (recipes / name).read_bytes()
    # Bundle the isolated interpreter and only the modules used for first launch.
    # Neither the launcher nor the game downloads dependencies on a player's PC.
    raw = runtime.read_bytes()
    if sha256(raw).hexdigest() != RUNTIME_SHA:
        raise ValueError('Expected the unmodified CPython 3.14.11 embeddable Win32 ZIP from python.org')
    with zipfile.ZipFile(BytesIO(raw)) as package:
        for name in RUNTIME_FILES:
            yield SETUP + 'runtime/' + name, package.read(name)
    yield SETUP + 'runtime/python314._pth', b'python314.zip\r\n.\r\n..\r\n'


def make_package(build, runtime, dist, preview):
    version, revision = identify(build, preview)
    label = '-local-preview' if preview else ''
    output = dist / f'CTR-Funlimited-{version}-Windows{label}.zip'
    dist.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dist) as stage:
        temporary = Path(stage) / output.name
        seen = set()
        with zipfile.ZipFile(temporary, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
            for name, data in content(build, runtime, version, revision):
                if name.lower() in seen:
                    raise ValueError('Duplicate file in portable package')
                seen.add(name.lower())
                bundle.writestr(FOLDER + name, data)
        with zipfile.ZipFile(temporary) as bundle:
            if bundle.testzip() is not None or FOLDER + 'game/resources/text/en/expanded.toml' not in bundle.namelist():
                raise ValueError('Broken release ZIP')
        digest = sha256(temporary.read_bytes()).hexdigest()
        checksum = temporary.with_name(output.name + '.sha256')
        checksum.write_bytes(f'{digest}  {output.name}\n'.encode('ascii'))
        os.replace(temporary, output)
        os.replace(checksum, dist / checksum.name)
    print(output)
    print(f'{digest}  {output.name}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True, help='Official python-3.14.11-embed-win32.zip')
    parser.add_argument('--build', type=Path, default=ROOT / 'build-portable/Release')
    parser.add_argument('--dist', type=Path, default=ROOT / 'dist')
    parser.add_argument('--preview', action='store_true', help='Allow an uncommitted build for local QA only')
    args = parser.parse_args()
    make_package(args.build.resolve(), args.runtime, args.dist, args.preview)
