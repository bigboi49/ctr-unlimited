# Pack Garage

The Windows release ships an offline browser, **Browse Packs.exe**, and the quick installer, **Install Packs.exe**. See the [player guide](../../docs/PACKS.md) for installing a pack or sharing a selection. The executable contains no roster, catalogue, access credentials or add-on download endpoint in its default build.

## Building and checking the browser

The `ctr_pack_garage` CMake target builds the browser with the Windows .NET Framework tools. The installer and browser share validation, decoding and original-format export code. A standalone build is useful for checking the UI. Run these commands from the repository root in PowerShell, setting the paths to a disposable copy of the extracted game and a local library.

```powershell
$check = Join-Path 'D:\TestGame' 'ctr-garage-check.exe'
.\tools\pack-garage\build.ps1 -Check -Output $check
& $check 'D:\LocalPacks'
python -B tools/pack-garage/test_stage.py
```

When testing compressed tracks, keep the check executable next to the portable release's `game` folder. Both pack tools use the included isolated decoder. They do not search PATH for local Python installations. `-Check` exercises the empty view, the supplied collection, mixed selections, minimum window size and both ZIP exports. It needs no disc and installs nothing.

## Local libraries

A full library uses the [packer](../../scripts/make_packs.py) output. Include the grouped ZIPs and their optional Low and Medium variants with `catalog.json`. For a single saved selection, the individual ZIPs are enough. The browser can assemble a temporary list from their manifests. Keep the exported filenames and the original ZIPs intact.

A catalogue entry with `ctr-unlimited-track-lzma-v1` contains one track. Store a conventional Deflate manifest, settings and preview so the browser can read them without decoding large track data. For the same reason, the staging tool copies the original track ZIP instead of recompressing it.

## Preparing an optional catalogue

The separate staging script writes files to a new local directory. It does not upload them. The default game build never contacts a pack server. There is an optional experimental hosted build for maintainers who configure a reviewed library.

```powershell
python -B tools/pack-garage/stage_library.py local-packs --review-sheet review.csv
python -B tools/pack-garage/stage_library.py local-packs --private-preview --output preview
```

The review sheet starts with all entries on hold. Keep it private. A reviewed snapshot includes only approved rows with notes and matching source hashes and credits. Changes to any model-quality archive invalidate its previous review. Check that you have permission for all content before sharing it.
