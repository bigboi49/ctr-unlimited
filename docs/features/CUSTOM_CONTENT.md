# Custom Content

Use **Custom Content** to import and manage tracks, characters, adventures and
[music](#music). These guides cover tracks and characters in detail.

- [Custom Tracks](CUSTOM_TRACKS.md): folder import, track review, supported modes,
  manual installation, records and troubleshooting.
- [Custom Characters](CUSTOM_CHARACTERS.md): character review, `character.ini`
  packages, the eight active characters, models, animations and voices.

## The Custom Content menu

Open **Options > Custom Content**:

- **Import** adds content from a local **Folder**, holding one track or one
  character, from an **Xdelta patch**, which can hold both, or from an
  **Adventure TOML**, a [shared Adventure](CUSTOM_ADVENTURES.md#share).
- **Import > Music File** and **Manage > Music** let you [add and manage songs](#music).
- **Manage > Tracks** and **Manage > Characters** list the installed content,
  where you can turn it on or off, edit it or delete it.
- **Refresh** rescans the track and character libraries. Use it, or restart the
  game, after adding or changing content folders by hand.

## Music

Choose **Import > Music File** and select SCA, raw XA, WAV, MP3 or Ogg Vorbis
files. In **Review Import**, use Left/Right to preview songs, choose which to
include and edit **Name** and **Author**. **Confirm Import** copies them to
`assets/music/`, skipping duplicates and leaving existing files untouched.

In **Review Import** or **Manage > Music**, adjust **Gain** with Left/Right
to hear changes live (−12 to +12 dB). Square resets the adjustment to 0 dB.
Saving applies it to every assignment of that song.

For WAV, MP3, Ogg Vorbis, XA and SCA, open **Loop** in either screen. **Default**
repeats the whole song. A custom loop starts at **Loop Start** and repeats
only the selected range up to **Loop End**, including in the jukebox. Import recognizes forward WAV
`smpl` loops and Ogg `LOOPSTART` with `LOOPEND` or `LOOPLENGTH`.

Pause with Square. Use Left/Right to seek by one second on **Position**
or adjust either marker by 10 ms. Confirm on a marker to capture the
current position. L1/R1 move five seconds and L2/R2 move one PCM frame or one SCA sequence tick.
**Test Loop** starts up to five seconds before the jump. Confirm the
range, then save or finish importing. Reset restores the full song.

Use **Manage > Music** to preview, rename or delete songs. **Delete Song**
warns if the song or soundfont is in use. Deleting it also removes its
`<filename>.music.ini` metadata but keeps [assignments](OPTIONS.md#music-assignments).

## Import from an Xdelta patch

Choose **Import > Xdelta patch** and select a local `.xdelta` file.

### Requirements

- The xdelta3 decoder in `assets/tools/`. Windows and Linux packages include it,
  and source builds on Windows and x86-64 Linux install it automatically.
- Enough free disk space for temporary copies of the disc and the extracted files.

The import runs locally and can be cancelled with Triangle or Start.

### What is imported

The importer looks for changed race tracks first, then for changed characters. If
the track search fails, the characters are still searched and the review
reports the error. Recognition is best effort and is not guaranteed to work with every patch. 
What each search finds is described in
[importing tracks](CUSTOM_TRACKS.md#from-an-xdelta-patch) and
[importing characters](CUSTOM_CHARACTERS.md#from-an-xdelta-patch).

A patch that replaces the Adventure's tracks can also give a
[custom Adventure](CUSTOM_ADVENTURES.md#from-an-xdelta-patch).

### Review and confirm

Nothing is installed until you confirm. **Review Import** lists what was found, with
how many candidates are selected out of the total:

- **Tracks**, **Characters** and **Adventures** open their own review, where you
  include or exclude every candidate and edit it. Going back keeps your choices, and
  you can reopen a review as often as you like. A row with nothing to review is grey.
- **Author** replaces the author of every track, character and Adventure in the
  import, selected or not. You can still change single authors afterwards. Left
  empty, it changes nothing.
- **Confirm import** installs everything selected in all reviews. At least one
  track, character or Adventure must be included.
- **Cancel import** discards the whole pending import. Going back from this list
  only selects this row.

Tracks and characters you already have installed start out excluded.

Existing content and identities are never overwritten. If installing fails, the
content added by this import is removed where possible.

## Troubleshooting patch import

- **Patch import fails:** check the disc revision and format, the patch tools, the
  .NET installation on Windows and the free disk space.
- **Nothing is found, or only part of the patch:** the patch may change assets the
  importer does not recognize, such as code, arenas or composite model packs, or
  load its content through its own code instead of the retail slots. Tracks and characters added
  as extra disc entries are found as well.
  The game says so when a patch adds entries but nothing could be imported.
- **An item cannot be installed:** content with the same identity is already
  installed, or the same character is selected twice. Delete it from **Manage** first.
