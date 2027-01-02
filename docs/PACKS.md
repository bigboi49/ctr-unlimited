# Installing racers and tracks

You need a working copy of Funlimited and your own game data first. Each pack is an optional ZIP. A character pack may contain a whole group. A track pack contains one course, with an optional learned AI route.

## Windows

1. Set up your own US BIN with **Play CTR Funlimited.exe** from the [Windows download](https://github.com/bigboi49/ctr-funlimited/releases/latest). Close the game.
2. Start **Browse Packs.exe** and choose a [Google Drive library](#google-drive) or a [local folder](#local-folder).
3. Pick racers by game or choose tracks individually. Check **My picks** and the download size, then select **Install picks**. If asked, choose **Play CTR Funlimited.exe** in your installed game folder. Older **Play CTR Unlimited.exe** launchers also work.
4. Start the game again. Look for your new racers on character select and courses on track select.

### Google Drive

Pack Garage loads the current catalogue from a saved link or the library included with your build. Choose **Google Drive…** or press **Ctrl+L** to refresh, switch libraries or paste a link. **Browse** remembers a new link for your Windows account only after the catalogue opens. Uncheck **Remember link and refresh at startup** to browse once.

The regular Drive link to **pack-garage.zip** follows updates automatically. A generated link ending in `#garage=…` checks a specific version. Select **Follow updates** before opening that link to verify the first version and then save the file link. A plain folder link lacks the catalogue ID.

**Stop auto-load** or **Forget link** turns off automatic Drive requests and leaves installed packs alone. **Use default library** restores a bundled catalogue where available. If Drive is unavailable, retry later or open a local ZIP folder. Starting the browser with a folder argument opens that folder offline.

You can browse without a Google account. The first download contains only previews and the file list. Selecting **Install picks** skips existing installations. **Download ZIPs** saves all selected archives for later use. Medium includes Low. High includes both. Only one ZIP is fetched per racer.

A link works for anyone who has it. Open libraries only from people you trust. Google can limit downloads or require a browser check. A warning page is never installed. If interrupted, completed packs stay in place. Use **Hide installed** to retry. [Prepare your own library](DRIVE_PACKS.md).

### Local folder

Keep trusted pack ZIPs together. If a file-sharing service bundles them into a single ZIP, extract the outer download once. Leave individual `characters-*.zip` and `tracks-*.zip` packs closed. Choose **Open pack folder…** or drag their folder into Pack Garage.

For a quick full-pack install, open **Install Packs.exe** and select one or more ZIPs, or drop the ZIPs onto its window. Keep the `game` folder with the three programs. No additional Python or compression tool is required in the portable release.

### Sharing a selection

Select the desired content in Pack Garage and click **Save pack ZIPs**. A new folder contains just those choices at the selected detail level. Share only add-ons you have permission to distribute. Send only the saved ZIPs, separately from the public game link. Never send your game folder, BIN, saves or settings. A recipient can browse the folder without your catalogue or a login. Game downloads contain no add-on packs or Google account credentials.

### Optional disk compression

**Compress tracks on disk** starts unchecked. With it selected, Pack Garage installs each new course normally, then uses Windows LZX on its level, texture, scenery and route files. The drive needs space for the full install first. Windows reads the data transparently. No quality levels change. This option needs a local NTFS drive and a Windows version that supports `compact /EXE:LZX`.

To change this later, close the game and use **Track storage**. Select already installed courses first to affect only those courses. With no installed courses selected, the confirmation covers all installed add-on tracks. Choose **Compress** to save space or **Restore** to decompress. Pack Garage checks the contents before and after the change. It leaves the disc image, downloaded ZIPs, racers, settings and saves alone. A failed compression step leaves completed installations in place.

The installer finds the same `assets` folder as the game. It checks file names, required data, sizes and checksums before moving a pack into place. Existing matching folders are kept. A different copy or duplicate identity blocks that pack. Other selected ZIPs can still install.

**Only use trusted packs.** Integrity checks detect damaged files. They do not identify a pack's creator or guarantee the safety of arbitrary game data. Funlimited packs never need to run a program included in a ZIP.

## Choosing model quality

When a library offers several levels, choose the maximum under **Your picks → Model quality** in Pack Garage. Medium is selected when you open the browser. The choice applies to all selected racers, including individual picks and complete groups. Pick a different level for another batch if you want to mix them. Each download is a single ZIP with its lower choices included.

| Download | Included textures | Highest level in the game |
| --- | --- | --- |
| Low | Low, up to 256 px | Low |
| Medium | Low and Medium, up to 512 px | Balanced |
| High | Both smaller levels and the originals | Full |

**Character Detail** controls which installed level is used. Full on a Medium download uses Balanced. Low on a High download uses Low. Auto chooses the best installed textures, up to Medium in Performance Mode. Texture choice is made when the model loads. At a distance the game can simplify geometry independently for each camera. It only simplifies models that can retain their shape. Audio, animations and portraits are shared across the levels.

Existing racer folders and graphics preferences stay in place. To change the installed maximum, follow the replacement steps below. A track has one version regardless of model quality.

### Older installations

The updated installer accepts the original ZIPs. Large tracks use lossless ZIP-LZMA for transport. Their installed files match the original track bytes. If a recipient uses an older installer or a source build without the bundled decoder, use **Save ZIPs for 0.1.1 or older** in the current Windows Pack Garage to create ordinary Deflate ZIPs for both tracks and racers. Pack Garage can also install a compact pack directly into an older game. It restores the ordinary files at the chosen maximum. Older versions can still adjust geometry. Switching among the included texture levels requires an updated game and a regular layered pack.

## Manual installation

Open the ZIP and inspect its `assets` folder. For a compact course use an extractor with ZIP method 14 support or export an older ZIP in Pack Garage. Copy the individual racer folders from `assets/characters` into the same location under your game. Copy tracks into `assets/tracks`. The `packs` folder is just the installer manifest. Keep the original folder names. Check the depth if something is missing.

```text
assets/
  ctr-u.bin
  characters/
    example-racer/
      character.ini
      icon/
      models/
        shared.ctb     (required with shared textures)
        detail.ctq     (keep with layered packs)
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

### Compact track ZIPs

A single course with a level file of at least 8 MiB uses `ctr-unlimited-track-lzma-v1`. Its `.lev`, `.vrm`, `.ctv` and `.rai` members use ZIP method 14. The manifest, settings and preview stay Deflate-compressed so browsing does not decode the level. Use `--legacy` for original-format exports. The installed track files and AI plans are identical in both formats.

### Compact and layered racer packs

The default builder can share identical model files, audio clips and texture pages within each racer. Regular compact packages preserve the original bytes. Use `--legacy` for a single-level v1 package. Files from an installed pack retain their downloaded maximum when re-exported. Keep a full-resolution authoring copy for rebuilding all choices.

To create three download levels from a fresh compact library, build the offline resampling helper and choose a separate output folder. For example, from an existing Windows CMake build run the following commands.

```powershell
cmake --build build-portable --config Release --target ctr_pack_pages
python -B scripts/quality_packs.py local-packs quality-packs --sampler build-portable/Release/ctr_pack_pages.exe
```

The plain group ZIP holds High. The other two archives have `-low` and `-medium` suffixes. Keep them together with `catalog.json` and `SHA256SUMS`. Use the catalogue to choose a single archive per group. The quality step copies track archives unchanged. Review the [format notes](CUSTOM_CHARACTERS_IMPLEMENTATION.md#compact-character-downloads) before writing another pack tool.

## Xdelta patches

Patches are separate from packs. The upstream [folder and patch importer](features/CUSTOM_CONTENT.md) is still available. To enable automatic setup of the external patch tools on Windows, configure with `cmake --preset windows-msvc-x86 -DCTR_TRACK_IMPORT_TOOLS=ON` and build. That option downloads third-party tools when missing. Ordinary ZIP installation does not require it.
