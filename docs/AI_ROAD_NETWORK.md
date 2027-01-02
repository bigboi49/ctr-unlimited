# Driving AI and track packs

Funlimited uses a shared driving controller. It sends steering, throttle, brake, hop and slide inputs through normal kart physics. A route tells a racer what is coming up. The controller still decides how to react to traffic, weapons and the kart's actual momentum.

## What ships where

| Source | What the game uses |
| --- | --- |
| Original circuits in the Windows download | **Play CTR Funlimited.exe** reads 18 original courses from the owner's BIN and prepares verified routes in `.cache/roads`. It repairs missing or damaged files on the next launch. |
| Original circuits in a developer build | CMake combines local course data with the same recipes under `scripts/roads/road-networks` and writes generated tables under the build folder. |
| Reviewed track pack | A small `track.rai` beside `track.lev` carries that course's learned network. A compatible game loads it when the course is used, including when the pack arrived after the game was built. |
| Developer track | A source build can compile reviewed routes from installed track folders. An explicitly compiled plan takes precedence over a pack. |
| Other course or incompatible data | The same driver falls back to the track's normal navigation. The extra learned line and shortcut choices require a matching network. |

Game data, recordings and generated course tables stay outside the source repository. An empty source checkout can compile and run the code-only tests without game files. To compile the original routes into a private developer build, put `ctr-u.bin` in `assets` before configuring. If you add it later, rerun configuration and rebuild. You can also set `-DCTR_GAME_DATA=<absolute file path>`. This build option does not relocate the game's runtime assets. See [Windows packaging](WINDOWS_RELEASE.md) for the separate portable build and comparison procedure.

## What a driver decides

The planner links drivable areas through their shared edges. It tracks alternative gates, landing areas, off-road surfaces and recovery options. A prepared corner sequence can suggest an entry line, hop timing or a reserve target for the driver's engine class. A driver that gets knocked sideways can rejoin, take a safer route or abandon a slide. It does not need to replay recorded inputs.

Difficulty changes execution, reactions and risk. Easy avoids discretionary powerslides and optional shortcut jumps. Higher levels attempt longer chains, manage reserves and assess more demanding routes. Required gaps still need a working takeoff on every difficulty. Item judgement and defensive reactions can vary independently of steering. Arcade draws individual profiles, Cups retain a field across rounds, and [League](features/LEAGUE.md) retains and develops opponents across the season.

## Loading checks

The track identity stays stable when new courses change menu order. The loader checks the ID, file length and SHA-256 against the game's own list of reviewed plans. It reconstructs pointer-free records and checks the loaded mesh, checkpoint count and drivable corners. If the track changes, the controller can decline the plan and use normal navigation. A checksum in a downloaded ZIP alone cannot register an AI file.

The game holds one file-backed network at a time and reuses the decoded plan during a race. An original route must match its level number as well as its signature. A custom pack cannot supply an original course's route. The Windows version uses the system digest provider. On other native builds, install OpenSSL development files for the target architecture to enable verified AI packs.

A game log line containing `[Track AI] Activated packed route` confirms that the plan passed the in-game checks. For automated runs, check `road_network`, `passed` and the individual finish flags in the [race result](REPLAYS.md). A finish alone does not prove that a learned network loaded.

## Preparing a reviewed course

Use a stable identity in `track.ini` and a matching recipe under `scripts/roads/road-networks/custom`. Route reviews include legal branch joins, required jumps, collision coverage and useful reserve strategies. Recheck the plan when the road mesh changes. The Windows authoring commands below assume the game data and reviewed tracks are already installed in the source tree.

```powershell
cmake --preset windows-msvc-x86 -DCTR_INDEX_INSTALLED_TRACKS=ON
cmake --build build-msvc-x86 --config Release --target ctr_pack_roads
New-Item -ItemType Directory -Force build-msvc-x86\pack-routes
.\build-msvc-x86\Release\ctr_pack_roads.exe build-msvc-x86\pack-routes
```

For a different source folder use `-DCTR_CUSTOM_TRACKS=<absolute tracks directory>`. The exporter uses locally generated tables and checks a write/read/write round trip. Only use headers that you generated yourself. Keep the binary files out of Git.

Pack authors can pass `--routes build-msvc-x86/pack-routes` to [the pack builder](PACKS.md). A new or revised route requires a reviewed entry in `include/platform/custom-tracks/road_signatures.inc`. For a **complete** collection of trusted routes, append `--write-pins build-msvc-x86/review.inc` and review the difference before updating the shipped list. A player installing a matching pack never needs to do this.

For an end-user build, restore `-DCTR_INDEX_INSTALLED_TRACKS=OFF -DCTR_CUSTOM_TRACKS=` and rebuild. Test the ZIP against that clean executable. That catches accidental dependence on a developer's compiled custom tables.
