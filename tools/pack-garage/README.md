# Pack Garage

The Windows release ships a browser for local folders and Google Drive, **Browse Packs.exe**, and the quick installer, **Install Packs.exe**. See the [player guide](../../docs/PACKS.md) for installing a pack or sharing a selection. The executable has no preconfigured library, roster, user credentials or API key. Drive access starts only after the user submits a link. See the [Drive hosting guide](../../docs/DRIVE_PACKS.md).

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
