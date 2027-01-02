# Crash Team Racing Funlimited

Race up to 16 karts, build a career in League, or share a kart in Twin Turbo. **CTR Funlimited** is a PC source fork of [Crash Team Racing Expanded v3.6.1](https://github.com/thecodingbob/ctr-expanded/tree/v3.6.1), which builds on [CTR Native](https://github.com/CTR-tools/ctr-native).

**[Download CTR Funlimited for Windows](https://github.com/bigboi49/ctr-funlimited/releases/latest)** · [Install packs](docs/PACKS.md) · [Controls](docs/features/CONTROLS.md)

## Play on Windows

1. Under **Assets** on the release page, get the ZIP with **Windows** in its name. Extract the entire ZIP to a writable folder.
2. Open **Play CTR Funlimited.exe**. Select your own **US Crash Team Racing BIN** (NTSC-U, **SCUS-94426**). Setup copies it and prepares the AI for all 18 original race tracks offline. Later launches reuse the saved routes.
3. Choose **Expanded** on the first preset screen. Pick a [profile or Guest](docs/features/PLAYER_PROFILES.md) and try **Arcade**.

Expanded starts with all 16 CTR racers unlocked, including Nitros Oxide. Single-player and two-player races target 60 FPS with the original driving physics. Auto Accelerate starts off for each player. You can change these [settings](docs/CONFIGURATION.md) in Options. An update keeps your saved choices.

Use an unmodified raw MODE2/2352 data track. If you have a BIN and a CUE, pick the BIN. You can also put it in `assets\ctr-u.bin` yourself. The Windows download includes the launcher, **Browse Packs.exe** (Pack Garage) and **Install Packs.exe**. It needs no development tools. The original roster and tracks work without add-ons. Game data, music and third-party packs are separate.

**Upgrading from CTR Unlimited?** Close the game. Back up your game folder. Copy the **contents** of the extracted `CTR Funlimited` folder into your existing install and replace matching program files. Keep your `assets`, profiles, settings and saves. Use **Play CTR Funlimited.exe** from now on. There is no need to redownload packs.

**Black screen on first launch in 0.1.0?** The European disc (SCES-02105) shares the original race courses but has a different menu and model layout. Close the game and extract the latest Windows ZIP over your game folder. Open **Play CTR Funlimited.exe**. If it detects an incompatible installed disc, choose **Yes** to keep a backup and select your US BIN. Choosing **No** leaves the disc in place. Your saves and packs stay in the folder.

## Build and play on Windows

Use Visual Studio 2022 or Build Tools with **Desktop development with C++**, the x86 compiler, a Windows SDK and CMake. Install Git and Python 3.10 or newer. The regular build uses only Python's standard library. A recent CMake (3.25 or newer) is recommended for the presets.

1. Open **Developer PowerShell for VS 2022** and clone the `unlimited` branch. This branch keeps the fork’s earlier name.

   ```powershell
   git clone --branch unlimited https://github.com/bigboi49/ctr-funlimited.git
   Set-Location ctr-funlimited
   New-Item -ItemType Directory -Force assets
   ```

2. Put your own raw NTSC-U data track in `assets\ctr-u.bin`. Use a single-track MODE2/2352 BIN with the data starting at byte zero. Renaming a 2048-byte ISO will leave audio and video data missing.
3. Build from the project root. The first build prepares the original tracks' AI routes from your local game data.

   ```powershell
   cmake --preset windows-msvc-x86
   cmake --build --preset windows-msvc-x86-release --parallel 2
   .\build-msvc-x86\Release\crash_team_racing_expanded.exe
   ```

4. Choose **Expanded** on first launch. Pick a local [profile or Guest](docs/features/PLAYER_PROFILES.md). Try **Arcade** for a quick race. The executable retains its Expanded filename for compatibility. Keep the accompanying `resources` folder with it.

The game looks for `assets` beside the executable, then one and two folders above it. Use a single game-data folder to keep your add-ons, settings and saves together. A source build finds the project-root `assets` folder automatically.

## Add racers and tracks

Close the game and open **Browse Packs.exe**. On Windows, the packaged browser refreshes the [Google Drive catalogue](docs/PACKS.md#google-drive) automatically. Press **Ctrl+L** to change libraries, stop auto-loading or restore the default library. You can also open a folder of local ZIPs offline. Pick individual racers, whole rosters or tracks, choose a model quality where available and select **Install picks**. Only selected packs download.

For a quick install, drop one or more ZIPs onto **Install Packs.exe**. Both tools preserve existing folders. You can also use **Track storage** in Pack Garage to compress installed course data on a Windows NTFS drive. This is optional and reversible.

See [Installing and making packs](docs/PACKS.md) for manual installation, updating content and including learned AI routes with a track. Packs are optional. The game itself starts offline.

## What to try

| Mode or feature | How it works |
| --- | --- |
| [Twin Turbo](docs/features/TWIN_TURBO.md) | One player drives while the other aims, repairs and leans. Race either seat solo with an AI partner or play together in split-screen. |
| [League](docs/features/LEAGUE.md) | Keep your driver for a season. Ratings, rivals and individual AI skills develop across a shared schedule. The top 16 qualify for the Finals. |
| [Arcade and Cups](docs/AI_ROAD_NETWORK.md) | Opponents use driving inputs, anticipate corners and choose routes. Five difficulty levels shape their abilities. Each Cup retains its field's individual skills. |
| [Spectate](docs/features/SPECTATING.txt) | Watch one racer, the leaders or the closest pack. |
| [Race items](docs/features/RACE_ITEMS.md) | Try Smoke Screen, Triple Turbo and Wumpa Drip. Choose which items can appear. |
| [Controls](docs/features/CONTROLS.md) and [settings](docs/CONFIGURATION.md) | Configure local controllers, automatic acceleration, the curved drift gauge and rendering options. |

## Building and testing

To run the Windows test suite after building, use `ctest --test-dir build-msvc-x86 -C Release --output-on-failure`. See [AI route generation](docs/AI_ROAD_NETWORK.md) for custom tracks and builds without disc data. [Packaging a Windows release](docs/WINDOWS_RELEASE.md) explains how to produce and check the portable download. [Replay and race checks](docs/REPLAYS.md) describes the in-game diagnostics. [Memory layout](docs/MEMORY_MODEL.md) explains the 32-bit target.

Folder import and ZIP installation work without external patch tools. The optional Windows Xdelta import tools require a separate configuration step. See the [pack guide](docs/PACKS.md) before enabling them.

## Source and attribution

Funlimited changes dated 1–2 January 2027 include the AI, League, Twin Turbo, pack tools, profiles, rendering and interface work. These changes were developed with AI assistance. The original Expanded history and attributions remain available. See [LICENSE](LICENSE) for GPL terms and [third-party notices](THIRD_PARTY_NOTICES.md) for components with their own terms. The source license does not provide rights to distribute game assets.

## Credits

- [Crash Team Racing Expanded](https://github.com/thecodingbob/ctr-expanded) by thecodingbob and contributors
- [CTR Native](https://github.com/CTR-tools/ctr-native) by CTR-tools and contributors
- [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) — the decompilation project this is built on
- [PsyCross](https://github.com/OpenDriver2/PsyCross) — original PS1 compatibility code from which parts of CTR Native's owned platform layer and PsyQ facade headers are derived
- [SDL3](https://github.com/libsdl-org/SDL) — cross-platform multimedia
- [ctr-native-ap](https://github.com/dowlle/ctr-native-ap) by dowlle — render-scale, scaling-filter, and texture-filtering options, inspiration for Ultra Hard difficulty; reference for custom-track support and source of the adapted SCA custom-music loader
- [CTR-tools](https://github.com/CTR-tools/CTR-tools/tree/r14) by DCxDemo and contributors — `bigtool` and the NTSC-U resource filename map used by local xdelta track import (r14, GPL v2)
- [xdelta3](https://github.com/jmacd/xdelta/tree/v3.2.2) by Jonathan MacDonald and contributors — applying local track patches to temporary ROM copies (3.2.2, Apache 2.0)
- [Crash Team Racing: Turbocharged](https://github.com/CameronRedmore/Crash-Team-Racing-Turbocharged) by CameronRedmore — the `pgxp` sub-pixel vertex precision option, ported from their implementation and adapted to this fork's renderer and primitive-memory layout
- [OxideFix](https://github.com/CTR-tools/CTR-ModSDK/tree/main/mods/Modules/OxideFix) from CTR-ModSDK — Nitros Oxide character-select implementation and menu model
- Crash Team Racing is a trademark of Sony Computer Entertainment / Naughty Dog

Third-party license notices and details about the separate import tools are in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
