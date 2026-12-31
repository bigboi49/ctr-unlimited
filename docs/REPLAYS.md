# Replays

Use this for bug reports in internal builds.

## Quick State

- `F5`: save `debug/states/quick.ctrstates`
- `F8`: load `debug/states/quick.ctrstates`

Loading a quick state rewinds the game but leaves the memory card on disk alone.
Quick states and replay checkpoints contain executable-specific pointers.
Use the same executable for recording and playback. File format 2 checks
the executable fingerprint before loading the payload, even when skipping
the replay version check. Recreate older quick states and recordings.
Memory card saves are unaffected.

Checkpoint files store 64-bit record offsets. Each record can omit its
longest run of zero-filled 4 KiB pages. The loader restores those bytes
before applying the checkpoint.
If the card has changed since the quick save, autosave refuses to replace it.
Restart the game and load the newer save to continue from it.

## Record

```sh
build/crash_team_racing_expanded --record
```

Windows: use `build\crash_team_racing_expanded.exe` instead.

Normal saves live in `memcards/slot0`.

When recording starts, the CTR save files from `memcards/slot0` and `slot1` are copied to `memcard.seed`. The game records with a writable copy named `memcard.recording`, so saves and ghosts made while recording stay in the report.

To choose when recording starts:

```sh
build/crash_team_racing_expanded --record --toggle
```

- Press `F9` to start.
- Press `F10` to stop.

For more detailed reports:

```sh
build/crash_team_racing_expanded --record --detailed
```

You can combine both:

```sh
build/crash_team_racing_expanded --record --toggle --detailed
```

## Play Back

Use the command written in that folder's `metadata.txt`.

It looks like:

```sh
build/crash_team_racing_expanded --replay "debug/reports/20260605/ctr-123456/input.ctrreplay"
```

Playback creates a fresh writable `memcard.playback` from `memcard.seed` every run and does not touch your real saves.

If a developer asks you to bypass header identity checks:

```sh
build/crash_team_racing_expanded --replay "debug/reports/20260605/ctr-123456/input.ctrreplay" --replay-bypass-header
```
