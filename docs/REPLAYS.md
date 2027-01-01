# Replays

Use this for bug reports in internal builds.

## Automated race and recovery validation

Add `--validate-race <output-prefix>` to a `--test-race` launch to save
the race summary in `<output-prefix>.result.json`.
The process exits after every AI finishes the configured race, or after a failed
recovery or a 20-minute game-time timeout. Check the `passed` field in the summary.

Direct checks skip the raw event CSV by default. The retail, traffic and practice
runners request temporary data for stall detection, maps or training. They keep
the summaries and remove the event stream after saving the reports. Incomplete
runs can retain their trace for diagnosis. The traffic viewer reads saved
`race.map.json` data, so it can reopen a race after cleanup.

For an investigation that needs the original event stream, set
`CTR_KEEP_RACE_CSV=1` for that run. Also set `CTR_AI_TRACE=1` to include
per-tick control samples in a direct or retail check. Use a fresh output
prefix and unset these variables afterwards. This policy only covers the
raw race log. Performance measurements, practice results, input fixtures
and recorded replays are separate.

Use `--validate-split` with `--test-race --validate-race` for a repeatable
two-player Arcade race. For example

```text
--test-race --race-character crash --race-track 3 --race-racers 16 --race-difficulty easy --validate-split --traffic-field-seed 13 --validate-race debug/duo --perf-dir debug/duo-perf
```

The first two karts have local cameras, HUDs and automatic inputs. They
occupy the human slots without generated opponent profiles. Both must
finish along with the other karts. Normal races still end under their
usual rules. Keep presentation enabled to measure actual frame intervals.
Add `--capture-hud` to save four frames from the start, or add
`--validate-fast --validate-no-present --practice-fast` to check race
completion only with a seeded field. Use a fresh output prefix and an
isolated game directory. This probe measures rendering and game logic.
It does not measure controller latency or represent a particular player's
driving skill.

If `<output-prefix>.cases.csv` exists, each row specifies
`navigation_frame,fall_x,fall_y,fall_z` in native world coordinates. The runner
places the human kart on that navigation frame, waits for stable ground contact,
then moves it into the specified open space. Normal gravity and mask rescue take
over. Each case requires stable ground contact after rescue, a nearby checkpoint,
forward orientation and an unchanged lap count. This deliberately moves the
human kart; use it only in a disposable test race. Without a cases file, it
observes AI completion without moving the player.

All opponents keep their normal gameplay logic. Validation is disabled on
ordinary launches and cannot be combined with the podium preview. The
parent output directory must already exist.

## Quick State

- `F5`: save `debug/states/quick.ctrstates`
- `F8`: load `debug/states/quick.ctrstates`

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
