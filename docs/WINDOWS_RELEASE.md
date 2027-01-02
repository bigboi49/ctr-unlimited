# Packaging a Windows release

Players only need the [Windows download](https://github.com/bigboi49/ctr-funlimited/releases/latest) and their original NTSC-U BIN. These steps are for maintainers using Developer PowerShell, Visual Studio 2022 Build Tools, Git and Python 3.10 or newer. Use a recent MSVC toolset with the deterministic source path map.

## Build without local game files

Start in a clean checkout of the revision you intend to publish. Use a new output folder. Replace the version number for each release.

```powershell
cmake -S . -B build-portable -G "Visual Studio 17 2022" -A Win32 -DCTR_PORTABLE_RELEASE=ON "-DCRASH_TEAM_RACING_EXPANDED_VERSION=0.1.4-funlimited"
cmake --build build-portable --config Release --parallel 2
ctest --test-dir build-portable -C Release --output-on-failure
```

Portable configuration skips local disc discovery and rejects explicit game or custom track inputs. The executable loads just the current course's verified route. A separate developer build that compiles local levels is for private testing only.

## Make and check the download

Download the [CPython 3.14.11 Windows embeddable package, 32-bit](https://www.python.org/downloads/release/python-31411/) into the build folder. Keep it zipped. The packager checks the published SHA-256, includes the runtime license and configures an isolated import path. Both pack tools use this same runtime for compressed courses. The packager selects individual files from the clean build.

To include an [automatic Drive library](../tools/pack-garage/README.md#optional-startup-library), pass `"-DCTR_PACK_GARAGE_DEFAULT_FILE:FILEPATH=$libraryFile"` when configuring CMake. Use an absolute path outside the repository. Only the browser contains the shareable file link. Anyone with the executable can retrieve it. Leave the option empty to build a browser that starts offline on first use.

```powershell
python -B scripts/package_portable.py --runtime build-portable/python-3.14.11-embed-win32.zip
python -B scripts/test_portable.py dist/CTR-Funlimited-0.1.4-Windows.zip
```

The second command checks a trusted local build in temporary storage, including missing input, the disc ID, the resource layout and protection of existing data. The course files alone cannot identify a US disc. The test with a real BIN also checks that a previously verified course cache cannot bypass the edition check. Local preview builds can use the packaging switch `--preview` while editing. Publish only the clean build.

## Compare local AI routes

Whenever the planner or its inputs change, use a second build directory with your own disc. The C exporter writes local reference data. The first-run process uses the same route recipes and emits RAI1 directly, without a compiler. The final test compares all 18 against the C exporter, checks that a second launch leaves them untouched and verifies repair of a single damaged file.

```powershell
$disc = (Resolve-Path assets/ctr-u.bin).Path
cmake -S . -B build-reference -G "Visual Studio 17 2022" -A Win32 "-DCTR_GAME_DATA=$disc"
cmake --build build-reference --config Release --target ctr_pack_roads
New-Item -ItemType Directory -Force build-reference/verified
.\build-reference\Release\ctr_pack_roads.exe --original build-reference/verified
python -B scripts/test_portable.py dist/CTR-Funlimited-0.1.4-Windows.zip --bin "$disc" --reference build-reference/verified
```

The signatures in `include/platform/custom-tracks/original_road_signatures.inc` record a level number, byte length and SHA-256 in level order. Update them from an independently verified C export when the route data changes. Keep the generated data local. A mismatched signature stops setup before an incompatible plan can be installed.

As a final check, extract the Windows ZIP to a fresh writable folder. Use **Play CTR Funlimited.exe** and choose a BIN. Check an original race, then close the game. Run `python -B scripts/test_packs.py "PATH/TO/Install Packs.exe"` against the extracted installer to exercise its bundled decoder. Open **Browse Packs.exe** and verify its configured startup behaviour, then check a local ZIP folder. The [browser checks](../tools/pack-garage/README.md) exercise Drive downloads offline. Install a trusted test pack. Check a custom race. The [AI guide](AI_ROAD_NETWORK.md) explains how to confirm activation. Release only the Windows ZIP and its checksum, alongside the matching public source revision. Never upload a game folder after first launch.
