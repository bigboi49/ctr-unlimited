# Installing racers and tracks

You need a working copy of Unlimited and your own game data first. Each pack is an optional ZIP. A character pack may contain a whole group. A track pack contains one course, with an optional learned AI route.

## Windows

1. Close the game. Leave the ZIPs compressed.
2. Open **Install Packs.exe** beside **Play CTR Unlimited.exe** in the [Windows download](https://github.com/bigboi49/ctr-unlimited/releases/latest). Choose one or more ZIPs or drop them onto the installer. In a source build, the installer is beside the game executable.
3. Check the installation summary. Start the game again. Look for the new group on character select or the new course on track select.

The installer finds the same `assets` folder as the game. It checks file names, required data, sizes and checksums before moving a pack into place. Existing matching folders are kept. A different copy or duplicate identity blocks that pack. Other selected ZIPs can still install.

**Only use trusted packs.** Integrity checks detect damaged files. They do not identify a pack's creator or guarantee the safety of arbitrary game data. Unlimited packs never need to run a program included in a ZIP.

## Manual installation

Open the ZIP and inspect its `assets` folder. Copy the individual racer folders from `assets/characters` into the same location under your game. Copy tracks into `assets/tracks`. The `packs` folder is just the installer manifest. Keep the original folder names. Check the depth if something is missing.

```text
assets/
  ctr-u.bin
  characters/
    example-racer/
      character.ini
      icon/
      models/
      audio/
  tracks/
    example-course/
      track.ini
      track.lev
      track.vrm
      track.rai     (optional AI plan)
      track.ctv     (optional effects)
      preview.jpg   (optional)
```

Do not place a ZIP directly under `assets` or create an extra `assets/assets` level. A supported AI plan loads on the next race without recompilation. See [driving AI](AI_ROAD_NETWORK.md) for fallback behaviour and authoring.

## Updating or disabling content

Use **Options → Custom Content** to manage [characters](features/CUSTOM_CHARACTERS.md) and [tracks](features/CUSTOM_TRACKS.md). To replace a pack, close the game and move just its old folders to a backup outside `assets`. Then install the new ZIP. Keep the same racer and course identities for existing profiles. Avoid removing racers or tracks during a running League season.

## Making packs

Prepare folders following the [character](CUSTOM_CHARACTERS_IMPLEMENTATION.md) or [track](CUSTOM_TRACK_LIBRARY.md) reference. Use your own content or content you have permission to distribute. The packer reads a local directory. It never publishes anything.

```powershell
python -B scripts/make_packs.py assets local-packs --list
python -B scripts/make_packs.py assets local-packs
```

Pass `--only PACK-ID` for a specific group or `--routes PATH` for plans exported with this [AI workflow](AI_ROAD_NETWORK.md). The output includes per-pack manifests, `catalog.json`, `SHA256SUMS` and an offline catalogue. Verify downloads against a trusted copy of the checksum list.

The builder groups active characters by universe or team. It keeps the supported models, animations, portraits and reaction files. It skips disabled content, disc files, settings, saves and editor metadata. Imported track music is omitted. A track that requested custom music falls back to the player's original game soundtrack. Review the resulting assets and credits before distributing anything. The packer has no way to check whether the uploader owns the rights.

For unattended checks, `"Install Packs.exe" --verify example.zip` checks a pack without writing anything. `"Install Packs.exe" --install GAME_ROOT example.zip` installs to a specified game root. The process returns a nonzero exit code on failure.

## Xdelta patches

Patches are separate from packs. The upstream [folder and patch importer](features/CUSTOM_CONTENT.md) is still available. To enable automatic setup of the external patch tools on Windows, configure with `cmake --preset windows-msvc-x86 -DCTR_TRACK_IMPORT_TOOLS=ON` and build. That option downloads third-party tools when missing. Ordinary ZIP installation does not require it.
