# Configuration

Open **Options** from the main menu or any race/battle/Adventure pause menu.
Both entry points use the same screen. During a pause, unavailable settings
remain visible and selectable, with their current values in gray; confirm and
Left/Right do not change them.

Edit settings that are read-only during a race from the main menu.

`Triangle` or `Start` goes back one screen. Leaving Options returns to the
calling menu and its selected row. The game stays paused until you resume from
the pause menu.

Configuration changes apply at runtime and are saved when leaving Options.
They are persisted in `config.ini` in the asset base directory.
## League

Choose **League** to race or spectate with persistent opponents and local player ratings. After each rated round, **Other Races** shows how the rest of the AI field performed. See the [League guide](features/LEAGUE.md) for standings, racer cards and how opponents develop.

## Player profiles

Choose a local player or Guest on startup. **Profiles** in the main menu opens career stats, character usage and track records. See [Player profiles](features/PLAYER_PROFILES.md) for controls and backups.

## Configuration profiles

The first launch highlights **Expanded**. This preset unlocks all 16 CTR racers including Nitros Oxide, enables 60 FPS racing with perspective correction, and adds the extra game modes. **Vanilla** restores original character progression and presentation. Neither preset changes your per-player Auto Accelerate preference.

You can change it later under **Options > Active Profile** in the main menu. With existing settings, you can
keep them and use the profile for missing values only, or apply its preset.
Applying a preset changes only the options it lists. The dash marks the active
profile, even if individual settings have since changed.

On startup, built-in defaults are overlaid by the preset and then explicit `config.ini` values, before applying
dependencies. The tables below list built-in defaults, which may differ from a
profile's values. Saving Options writes all settings to `config.ini`.

Cancelling the initial choice selects Expanded.

## Controls and audio

Open **Options > System > Controls** to change bindings, deadzones, player assignments,
vibration and per-player Auto Accelerate. The game saves these settings in `controls.ini`
in the asset base. Auto Accelerate starts off and yields to braking and reversing.
You can time your own boosts at the start and after a rescue. See
[docs/features/CONTROLS.md](features/CONTROLS.md).

In **Options > Game > General**, **Nitro Kart Gauge** is on by default in Expanded.
The curved gauge beside your kart shows charge at the start, during a rescue
and while powersliding. A short line follows the fill and extends at the
fixed divider. The fill turns light orange when a boost is available, then
red near full charge. Each successful powerslide boost flashes its number.
The arc clears once the slide has no charges left. The small centred bar
shows remaining turbo reserves and pulses on a boost.
Turn off **Nitro Kart Gauge** for the classic meter, or turn off **Show Reserves
Meter** to hide only the reserve readout.

The **Audio** section contains the original effects/music/voice volume sliders
and mono/stereo setting. Left/Right adjusts volumes; confirm switches mono/stereo.
Previews stop when leaving Audio. In the main menu, Music uses the menu's existing
music as feedback. Audio settings use the game's normal memory-card save system.

## Language

Choose text and voice languages independently under **Options > System > Language**.
See the [language player guide](features/LANGUAGE.md) for setup and custom translations.

## General

| Key                                   | Values                                                       | Default   | Description                                                                                                                                                                                                           |
|---------------------------------------|--------------------------------------------------------------|-----------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `skip_intro`                          | `true` / `false`                                             | `false`   | Skip boot intros and go straight into main menu                                                                                                                                                                       |
| `remember_camera`                     | `true` / `false`                                             | `false`   | Remember each player's L2 camera choice between races and game sessions, in `camera.ini`. |
| `loading_screen`                      | `Vanilla` / `No text` / `Fade`                               | `Vanilla` | Choose the checkered flag with or without loading text, or a fade to black for loading transitions. |
| `skip_podium_ceremonies`              | `true` / `false`                                             | `false`   | Skip post-event podium ceremonies                                                                                                                                                                                     |
| `mask_mode`                           | `Normal` / `Random` / `Inverted` / `All Uka` / `All Aku`     | `Normal`  | Mask assignment mode                                                                                                                                                                                                  |
| `nitro_kart_gauge`                   | `true` / `false`                                             | `true`    | Show starting, recovery and drift charge beside the kart and centre the reserve bar in each viewport. |
| `show_reserves_meter`                | `true` / `false`                                             | `true`    | Show the reserves bar with the Nitro Kart gauge or the reserve strip on the classic one-player HUD. |
| `allow_oxide_station_multiplayer`     | `true` / `false`                                             | `false`   | Allow selecting Oxide Station in multiplayer                                                                                                                                                                          |
| `allow_race_tracks_in_battle`         | `true` / `false`                                             | `false`   | Add race tracks to the Battle mode track selector                                                                                                                                                                     |
| `extended_multiplayer`                | `true` / `false`                                             | `false`   | Allow 3P/4P Arcade races and use the configured field in multiplayer. Otherwise 2P is capped at 6 karts. |
| `race_kart_count`                      | `2`–`16`                                                     | `8`       | Request a total field size including humans in ordinary Arcade and Adventure races and cups. The eligible bot roster and the starting grid can reduce the field; human players are never removed.  |
| `bot_selection_mode`                  | `Vanilla` / `R. unlocked` / `R. all`                         | `Vanilla` | Choose the normal Arcade and Adventure bot roster; boss races and the Purple Gem Cup remain fixed                                                                                                                     |
| `auto_end_race_when_others_finish`    | `true` / `false`                                             | `false`   | End the race once every other racer has arrived                                                                                                                                                                       |
| `extra_difficulty_levels`             | `true` / `false`                                             | `false`   | Offer Super Hard and Ultra Hard in Arcade and Adventure setup                                                                                                                                                         |
| `engine_selection`                    | `true` / `false`                                             | `false`   | Choose an engine class independently of the character with L1/R1 during character selection. Available classes are Balanced, Acceleration, Speed, Turn and Maxed Out; Adventure profiles save each player's selection. |
| `custom_cups`                         | `true` / `false`                                             | `false`   | When enabled, choose **Custom** in Arcade Cup selection to create, edit, play, or delete cups. Cups are saved in the `custom-cups/` folder next to `config.ini`.           |
| `expanded_arcade`                     | `true` / `false`                                             | `false`   | Offer standalone Relic Race, CTR Challenge and Crystal Challenge events in Arcade. |
| `chaos_mode`                          | `true` / `false`                                             | `false`   | Offer the **Regular / Chaos** choice and [Chaos rules setup](features/CHAOS.md) when creating an Adventure or starting Arcade, VS and Battle. Existing Adventure saves retain their own rules. |

**Known limitation:** when race tracks are enabled in Battle mode, the turbo/invisibility
weapon icons and battle points/lives icons will be missing on those tracks.

## Adventure

| Key                         | Values                               | Default       | Description                                                                                       |
|-----------------------------|--------------------------------------|---------------|---------------------------------------------------------------------------------------------------|
| `boss_cutscenes`            | `Unskippable` / `Skippable` / `Skip` | `Unskippable` | Control boss introduction and key-award cutscenes                                                 |
| `skip_hints`                | `true` / `false`                     | `false`       | Skip mask hints in adventure mode                                                                 |
| `expanded_options`          | `true` / `false`                     | `false`       | Offer [difficulty selection](features/ADVENTURE_DIFFICULTY.md), extended character selection and [2P co-op](features/2P_ADVENTURE.md) when creating an Adventure. |
| `save_anywhere`             | `true` / `false`                     | `false`       | Allows to save/load anywhere in the adventure mode hubs by pressing select or the equivalent key  |
| `unlock_all_gates`          | `true` / `false`                     | `false`       | Opens all adventure wood gates bypassing the key requirements                                     |
| `unlock_all_portals`        | `true` / `false`                     | `false`       | Unlock all warp pads and boss garages                                                             |

## Unlocks

| Key                      | Values           | Default | Description                                     |
|--------------------------|------------------|---------|-------------------------------------------------|
| `unlock_all_characters`  | `true` / `false` | `false` | Unlock all standard characters. On in Expanded. |
| `unlock_nitros_oxide`    | `true` / `false` | `false` | Add Nitros Oxide to character select. On in Expanded. |
| `unlock_cup_difficulties` | `true` / `false` | `false` | Unlock all available cup difficulties without changing save progress |
| `unlock_turbo_track`      | `true` / `false` | `false` | Unlock Turbo Track without changing save progress |
| `unlock_all_battle_arenas` | `true` / `false` | `false` | Unlock all battle arenas without changing save progress |

## Vehicle

| Key                         | Values               | Default | Description                                                                                                              |
|-----------------------------|----------------------|---------|--------------------------------------------------------------------------------------------------------------------------|
| `speed_stat_multiplier`     | `10`–`200` (percent) | `100`  | Kart top-speed multiplier                                                                                                |
| `gravity_stat_multiplier`   | `10`–`300` (percent) | `100`  | Kart gravity multiplier. The lower the value, the more you'll spend in the air when jumping or dropping.                 |
| `turn_stat_multiplier`      | `10`–`400` (percent) | `100`  | Kart turn-rate multiplier. Higher values makes turning easier.                                                           |
| `jump_stat_multiplier`      | `10`–`300` (percent) | `100`  | Kart jump-height multiplier                                                                                              |
| `turbo_reserves_multiplier` | `0`–`400`  (percent) | `100`  | Reserve accumulation multiplier. The higher the value, the more reserve your kart will get when executing a turbo drift. |

## Weapons

| Key                                | Values                                                   | Default  | Description                           |
|------------------------------------|----------------------------------------------------------|----------|---------------------------------------|
| `missile_speed_multiplier`         | `20`–`500` (percent)                                     | `100`    | Missile speed multiplier              |
| `bomb_speed_multiplier`            | `20`–`300` (percent)                                     | `100`    | Bomb speed multiplier                 |
| `warpball_speed_multiplier`        | `20`–`300` (percent)                                     | `100`    | Warpball speed multiplier             |
| `bomb_explosion_radius_multiplier` | `50`–`600` (percent)                                     | `100`    | Bomb explosion radius multiplier      |
| `tnt_explosion_radius_multiplier`  | `50`–`600` (percent)                                     | `100`    | TNT/Nitro explosion radius multiplier |
| `mask_protects_from_damage`        | `true` / `false`                                         | `true`   | Mask makes driver immune to damage    |
| `mask_damages_others`              | `true` / `false`                                         | `true`   | Mask damages other drivers on contact |
| `mask_persists_after_oob`          | `true` / `false`                                         | `false`  | Mask stays active after falling OOB   |
| `mask_duration_multiplier`         | `20`–`250` (percent)                                     | `100`    | Mask weapon duration multiplier       |
| `mask_extra_speed_multiplier`      | `0`–`300` (percent)                                      | `100`    | Mask extra speed multiplier           |
| `clock_duration_multiplier`        | `20`–`250` (percent)                                     | `100`    | Clock slowdown duration multiplier    |
| `allow_weapons_during_clock`       | `true` / `false`                                         | `false`  | Allow weapon usage while clocked       |

## Race items

Open **Options → Modifiers → Race Items** from the main menu or during a paused race. These switches apply to the next ordinary box rolls for everyone. To test one item in any place, leave only that item on. See the [race item guide](features/RACE_ITEMS.md).

| Keys in `[RaceItems]` | Values | Default |
|---|---|---|
| `turbo`, `triple_turbo`, `bomb`, `triple_bombs`, `missile`, `triple_missiles` | `true` / `false` | `true` |
| `tnt`, `beaker`, `shield`, `mask`, `clock`, `warp_orb`, `smoke_screen`, `wumpa_drip` | `true` / `false` | `true` |

## Graphics

| Key                        | Values                                 | Default  | Description                                                                                            |
|----------------------------|----------------------------------------|----------|--------------------------------------------------------------------------------------------------------|
| `increase_draw_distance`   | `true` / `false`                       | `false`  | Extends viewing, model LOD, and texture detail distances to 4x the original distances                  |
| `live_pause_background`    | `true` / `false`                       | `false`  | Renders the paused 3D scene instead of the original static pause image |
| `disable_split_screen_lod` | `true` / `false`                       | `false`  | Use full-detail tracks, models, and effects in split-screen                                            |
| `fullscreen`               | `true` / `false`                       | `true`   | Borderless fullscreen on startup                                                                       |
| `vsync`                    | `true` / `false`                       | `false`  | Synchronize presentation to the display refresh; applies immediately, gameplay timing stays unchanged   |
| `race_60fps` | `true` / `false` | `false` | [60 FPS racing](features/smooth-custom-races.md) keeps original game timing. On in Expanded. |
| `aspect_ratio`             | `4:3`, `16:9`, `16:10`, `21:9`         | `4:3`    | Display aspect ratio                                                                                   |
| `dithering`                | `true` / `false`                       | `true`   | Enable color dithering                                                                                 |
| `render_scale`             | `Original`, `2X`, `3X`, `4X`, `Native` | `Native` | Internal render resolution; Native follows the presentation viewport                                   |
| `smooth_scaling`           | `true` / `false`                       | `true`   | Use linear filtering when presenting scaled output                                                     |
| `fxaa`                     | `true` / `false`                       | `false`  | Antialias the edges of the presented frame with FXAA                                                   |
| `texture_filtering`        | `true` / `false`                       | `false`  | Enable bilinear filtering for PSX textures                                                             |
| `anisotropic_filtering`    | `true` / `false`                       | `false`  | Enable up to 16x anisotropic filtering for PSX textures                                                |
| `pgxp`                     | `Off`, `Geometry`, `Perspective`       | `Off`    | Sub-pixel vertex precision; `Geometry` removes PS1 polygon wobble, `Perspective` also un-warps textures |

## Developer Hacks

The options in this section are normally hidden, and they can be enabled via an in-game cheat code.
Hold `L1` and `R1` and then press `↓` `→` `X` `↓` to do so.
These are meant to speed up testing during development.

`developer_hacks_enabled` is an umbrella switch. While it is `false` the section is hidden *and* every
other option in it is restored to its default value, so a hidden option cannot silently alter gameplay.
Setting the other options to `true` in `config.ini` therefore has no effect until this key is also `true`.

| Key                       | Values             | Default | Description                                                                                                                                                                      |
|---------------------------|--------------------|---------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `developer_hacks_enabled` | `true` / `false`   | `false` | Controls the visibility of the section and gates every other option in it. Once enabled, set it back to false to hide the menu and reset the rest of the section to its defaults |
| `omni_controller`         | `true` / `false`   | `false` | Mirrors player 1's device input to every controller slot, for testing 4 controllers as a single player                                                                           |
| `one_lap_races`           | `true` / `false`   | `false` | Forces every race to a single lap. Extends the 1-lap cheat code, which only covers Arcade and Versus, to all races with no exception                                             |
| `tow_player_2`            | `true` / `false`   | `false` | Holds the Adventure co-op partner kart right behind the lead racer. `select` toggles the tow in-race                                                                             |
| `quick_race`              | `true` / `false`   | `false` | `R3` in the main menu skips the menus and starts a 1P arcade race in Crash Cove as Crash, on the easiest difficulty and the default lap count.                                   |
| `chaos_quick_race`        | `true` / `false`   | `false` | `Start` on a Chaos effect during save creation launches a 1P Adventure race as Crash in Crash Cove with only that effect, 5s duration and a 10s interval trigger. |
| `skip_start_countdown`    | `true` / `false`   | `false` | Skips the traffic light countdown and the start-line fly-in, so every race goes the instant the level appears. Applies to restarts too.                                          |
| `end_race_with_l3`        | `true` / `false`   | `false` | `L3` in-race ends the race on the placings the field is standing on, so the podium and results can be checked without running the whole route.                                   |
