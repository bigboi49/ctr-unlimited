# Pack Garage

The Windows release ships a browser for local folders and Google Drive, **Browse Packs.exe**, and the quick installer, **Install Packs.exe**. See the [player guide](../../docs/PACKS.md) for installing a pack or sharing a selection and the [Drive hosting guide](../../docs/DRIVE_PACKS.md) for publishing a catalogue.

### Optional startup library

For a build that loads a catalogue on first use, set the CMake file path `CTR_PACK_GARAGE_DEFAULT_FILE` or pass `-DefaultLibraryFile` to the standalone build. Keep the file outside the repository. It should contain only the canonical `https://drive.google.com/file/d/FILE_ID/view` link to **pack-garage.zip**, with `?resourcekey=KEY` if required. Anyone with the executable can read and forward that link. Only bundle a library intended for that audience. Clear the CMake option to build without a link.

The last successfully saved choice takes precedence over the built-in library. Windows protects the local preference at `%LOCALAPPDATA%\CTR Funlimited\Pack Garage\drive.bin` for the current user. Choosing **Stop auto-load** or **Forget link** stores an opt-out, so the default stays off across updates. Launching with a local folder argument skips automatic refresh. The check build tests with disposable preferences and a simulated library.

## Building and checking the browser

The `ctr_pack_garage` CMake target builds the browser with the Windows .NET Framework tools. The installer and browser share validation, decoding and original-format export code. A standalone build is useful for checking the UI. Run these commands from the repository root in PowerShell, setting the paths to a disposable copy of the extracted game and a local library.

```powershell
$check = Join-Path 'D:\TestGame' 'ctr-garage-check.exe'
.\tools\pack-garage\build.ps1 -Check -Output $check
& $check 'D:\LocalPacks'
python -B tools/pack-garage/test_stage.py
node tools/pack-garage/test_drive.js
```

When testing compressed tracks, keep the check executable next to the portable release's `game` folder. Both pack tools use the included isolated decoder. They do not search PATH for local Python installations. `-Check` exercises the empty view, the supplied collection, mixed selections, minimum window size and both ZIP exports. It needs no disc and installs nothing. When given a staged folder with `pack-index.zip`, the same command also serves its contents from an in-memory Drive fixture. It checks link parsing, redirect policy and that only selected ZIPs are requested. The optional Node.js test uses simulated Apps Script services to check the owner script, including paging, missing files, permissions and refreshes.

## Local libraries

A full library uses the [packer](../../scripts/make_packs.py) output. Include the grouped ZIPs and their optional Low and Medium variants with `catalog.json`. For a single saved selection, the individual ZIPs are enough. The browser can assemble a temporary list from their manifests. Keep the exported filenames and the original ZIPs intact.

A catalogue entry with `ctr-unlimited-track-lzma-v1` contains one track. Store a conventional Deflate manifest, settings and preview so the browser can read them without decoding large track data. For the same reason, the staging tool copies the original track ZIP instead of recompressing it.

## Preparing an optional catalogue

The separate staging script writes files to a new local directory. It does not upload them. Open the staged folder itself in Pack Garage to check it locally. The optional maintainer feed accepts only reviewed libraries.

```powershell
python -B tools/pack-garage/stage_library.py local-packs --review-sheet review.csv
python -B tools/pack-garage/stage_library.py local-packs --private-preview --output preview
```

The review sheet starts with all entries on hold. Keep it private. A reviewed snapshot includes only approved rows with notes and matching source hashes and credits. Changes to any model-quality archive invalidate its previous review. Check that you have permission for all content before sharing it.
