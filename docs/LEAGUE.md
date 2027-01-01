# League implementation and next steps

[Player guide](features/LEAGUE.md) · [Player storage](RACER_PROFILES.md) · [Road AI](AI_ROAD_NETWORK.md)

## Global season and League HQ

A season belongs to the installation. A local profile is a single entrant. Never simulate an absent human. Guest has no season row. Ordinary Arcade, the trial field and Quick Race remain outside League. Single Race and Cup are available in Arcade. Earlier rated exhibitions may account for career rounds beyond the number of season events.

- `game/league/LeagueSeason.h` and `.c` own the calendar, scoring, tie breaks, divisions, seed groups, locked cut and champion. `Season_Create` draws 16 qualifying tracks and four Finals tracks from a pool supplied by `game/230/MM_LeagueSeason.c`. Track identities survive registry reorder. Choose an available substitute for a missing current event only on request. Newly installed tracks enter the next draw. Changing the number of stages or legs requires a save migration.
- `MM_League.c` opens HQ and caches the table when the selection changes. `MM_TrackSelect.c` reuses the track carousel's preview and map with the course locked. The scheduled flag persists through player selection and classification. The results screen enters `LEAGUE_RECAP` on confirmation and returns through `MM_MenuFlow.c`. Next Race opens the World Map directly. The lineup is persistent across launches.
- `LeagueSession_Open` registers active AI families and seeds the initial draw by rating. `LeagueSession_Group` draws from all divisions during qualification. After the cut, local players must share grid eligibility and the first player anchors a placement group. Prediction and actual selection must apply the same restrictions. Exclude every reserved family even when spectating, in placement races and in Finals. Installed families arriving late receive a back seed on their first scored start. Do not infer a berth from a character's base ID or the local player's kart.
- `League_Score` verifies the current key and separates the live and simulated fields before scoring. `League_PackSeason` orders the off-screen AI by seed, with a separate first heat when the player enters a placement race. `otherFinal` records that heat size for `League_HeatAt` until the next classification, including across rollover. No script runs between events. `Season_CompleteRound` reads all classifications once and saves through the existing profile owner. Never award points in the menu.
- The visible `League_Rating` reads `SeasonRating.rating` for a season entrant. `League_Exchange` applies the same simultaneous, zero-sum K=56 calculation twice to each scheduled field. The career pass uses persistent profile and AI ratings. The seasonal pass starts at 1,500 and supplies the change for results, map, news and history. Starts, wins and development update once. `Season_Seed` uses career strength to separate tied opening ratings for the mixed draws. No rating modifies a driving input or engine.
- Sort qualifying races by seasonal rating, wins and prior seed. Rebuild the draw seeds at rounds 4, 8, 12 and 16. Freeze seeds 1–16 at round 16. Only those entrants score points during rounds 17–20. Compare them by Finals points, Finals wins and locked seed. Placement heats keep racing by rating for positions 17 onward. Award the title once, even in a background race.
- `Season_Create` gives returning entrants half their previous deviation from 1,500, rounding a half up. Fresh entrants start at 1,500. Career ratings, skills, rivalries and the Hall of Fame survive rollover. A candidate season holds the new ratings until the lineup and calendar commit together.

### Rank reviews and season awards

`Season_CompleteRound` snapshots the opening seeds before the last race of each stage changes the draw. `Season_CupSeed` returns zero when the snapshot is missing. The Finals use the locked qualifying seeds. The global position determines the displayed rank after each race. `LeagueMenu_SeasonRefresh` caches positions before filtering so a Diamond racer keeps position 17 when viewed at the top of the Diamond page.

`game/230/league/MM_LeagueAwards.c` shows the three current leaders at each review. At the finish only title contenders may appear on the podium. The standing and movement tables use one colour per rank, independently of racer paint and movement arrows. Replay from Standings uses saved results and never scores another race.

`MM_LeagueTrophy.c` builds the faceted Cup once and draws it through the map's native flat renderer. The spotlight, confetti and counters use menu time and never advance race randomness. Check the qualifying comparison, the locked Finals comparison, and both live and simulated champion paths with `test_racer_profiles`.

`game/LOAD/custom-characters/LOAD_PodiumPreview.c` loads the supplied dance models into host memory when the ceremony opens. It selects win or loss by podium position and by the direction of a division change. Shared roles reuse the same actor. Retail animations use the disc's second texture variant and the RenderBucket delta decoder. Multi-clip models play their available clips in sequence on the menu clock. Custom packages use the selected character's podium files. Missing or unreadable poses fall back to a portrait. Preview pages have independent texture leases so the menu can keep its own VRAM. Closing the ceremony releases all actors and pages.

`Awards_Grandstand` drives the crowd, signs and flags from the same menu clock. Check long gestures against the full animation envelope, first-place and runner-up poses, and the post-restart replay from Championship. Use `test_model_textures` to check shared page lifetime.

### Hall of Fame and celebration audio

`LeagueState.hall` lives across season replacements. `League_Score` reserves space before scoring race 20. `Season_CompleteRound` records the official Finals order once, even if the title heat ran in the background. `LeagueSession_Honours` fills missing names and kart colours while the roster is available. Keep the archive independent of current controller and lineup changes.

`game/230/league/MM_LeagueHall.c` browses newest first and loads one champion at a time. Title Run uses the saved track labels and finishes. `Awards_Encore` rebuilds the Finals podium and trophy ceremony from the archived seats without touching the current season. Preserve the champion-only view for records without a surviving calendar.

The menu clock triggers one reaction on each entrance. The highest step takes priority on a late frame. The original cast uses the three placement XA lines. Custom packages use their configured voice source and existing reactions. `NativeAudio_PlayCrowd` loads the stereo sound effects in `assets/league/crowd.ctv` separately from track emitters. The channel follows FX volume and ducks under XA. The crowd file is optional and is absent from source builds.

### Season checks

Run `test_racer_profiles` for two full seasons of controlled classifications with simulated opponents, mid-season joins, loading at the cut, tie ordering, advancement, a background champion, rollover and smaller track pools. Run `test_load_roster` for real loader selection, mixed local eligibility, 12- and 16-kart placement fields, the absent qualifier and exhibition isolation.

## Mixed qualifying draws

Each event has one draw derived from the season seed, scheduled round and heat number. `League_PackSeason` establishes a stable seed order with mid-stage additions at the back in identity order. `League_Deal` divides eligible racers into as many seed bands as there are seats. It chooses one per band, reserving the nearest slot for each local entrant. Within a band it can sample a second AI and pick whichever brings the heat closer to the pool’s mean career rating. Reserved rivals keep priority. The loader keeps its shuffled start order. Off-screen heats use the same deal on the remaining participants. The draw runs at setup and classification, with no per-frame costs.

Legs two and four of qualifying stages prioritise the strongest eligible AI rival of each local profile. AI pairings can use an adjacent slot. This keeps rematches from pulling an entire field into one band. Excluded models and absent humans do not acquire a second identity. Reopening a preview with the same roster and active players preserves the selected opponents.

### Native world map

`game/230/league/MM_LeagueMap.c` owns the world map, selection and zoom state. Island and marker positions are fixed by stage and round. `SeasonHeader.schedule` remains the only source of track identities. Resolve display titles and thumbnails on selection and preserve the saved fallback when an installed package disappears. The original tracks use the title menu's thumbnail sprites. Custom previews reuse the track preview decoder and VRAM reservation. A preview never changes `currLEV`, consumes race randomness or modifies the calendar.

Start Season and Set Lineup open the usual player count, profile and driver pickers. `game/230/league/MM_LeagueEntry.c` stages and reviews the lineup. Only confirmation commits the new season or migrates an existing draw. The map uses the same scheduled event after the review. A negative count passed to `LeagueMenu_Start` requests setup, zero spectates and positive counts launch compacted local seats. `fromMap` bypasses the picker and extra track briefing. Confirm the active profiles if they differ from the saved seats. Return to the previous controller assignments after classification. The race recap goes to the new stop or HQ after round 20.

The lineup pairs saved profile IDs or Guest with stable AI career indices and exact driver keys. `LeagueSession_Decode` checks each installed skin against its parent before restoring any drivers. `LeagueSession_Group` filters both field prediction and the live draw, `LeagueSession_Grid` checks admitted drivers and `League_Score` excludes the same families from background heats. Never delete an AI career to make a reservation. Historical ratings remain available. A v5 season with results preserves retired rows for record integrity and leaves them out of the active standings.

### Pre-race heat

`game/230/league/MM_LeaguePreview.c` renders the heat between map selection and launch. `LeagueSession_Preview` uses saved seats from the attendance mask. `LeagueSession_LoadBots` uses confirmed live seats. Both call `LeagueSession_DrawBots` for the same seeded shuffle, eligibility, draw and skin rolls. Keep this path deterministic. The local pad mapping and character snapshots only change on final confirmation. The preview caches display indices separately from grid slots and uses the overall Championship order, including the locked cut.

Each in-field pairing appears once. Either career may remember a rivalry. Present the longer head-to-head record oriented to the displayed names, prioritising local contests and then rivalry strength. No preview data goes into the save. `test_load_roster` checks repeatability, exact skin matching, player attendance, short Finals fields and asymmetric memories.

### Scheduled race results

`LeagueSession_Grid` stores owned seat keys in controller order. At classification `LeagueSession_Before` snapshots the global standings and rivalry memories, then maps confirmed finishes to driver and controller identities. `League_Score` remains the single scoring call. Only successful classification publishes the snapshot after the live and background results have settled. A failed allocation leaves the summary available. `LeagueSession_Results` reads heat zero for the live field, then the partitions returned by `League_HeatAt` for AI races. Use the same overall `Season_Standings` comparisons on both sides of a stage boundary, including the title cut. The rating change comes from `LeagueStats.change`.

`game/230/league/MM_LeagueResults.c` animates the cached heat on the menu clock and handles skip, review and navigation. No animation writes to League or consumes race randomness. Reopening via Last Race starts at the final values. Only the latest in-memory breakdown is available and the round and season must match. The heat breakdown remains session-only. Stage comparisons persist separately. Use `test_load_roster` to check classification out of controller order, rival contact, live and simulated rank changes, late qualification and placement. Keep the normal end-of-race times and the R2 summary reachable.

### Island resources

The five island layouts live in `game/230/league/LeagueIslands.inc`. The game draws the coloured triangles directly. The icons, numbers and trail use the player’s original game resources.

`NativeScenery_DrawFlat` emits one indexed UI packet per island via the host frame pool. The projection keeps depth linear for the orthographic view. The dispatcher accepts untextured mesh packets with depth writes and returns to normal decal ordering for HUD sprites. EndScene clears depth state before framebuffer packing if the final draw was a mesh. Keep the renderer checks in `test_native_scenery` and `test_gpu_split` when changing the packet format.

## Entry and race lifetime

- `game/230/MM_League.c` supplies the dedicated League screen. Only League starts set `GameTracker.leagueRace`. The game reuses the Arcade character, track, cup, player count and spectator paths. It bypasses the Arcade Chaos prompt and Arcade difficulty picker. League owns its selection in the title overlay. Returning to title and starting ordinary modes clears the flag.
- `game/league/LeagueSession.c` registers the eligible parent roster on entry. An original racer uses its retail ID, and a custom parent uses its full identity. The saved table is append-only. Resolve skins through the active family before looking up the parent. Library indices, grid positions, pad numbers and character names may all change.
- `game/LOAD/LOAD_RaceBots.c` shuffles eligible families with a local stream seeded by the league and completed race count. An exhibition with humans draws from groups of three, with an unraced preference and every fourth draw unrestricted. Keep the original cup retention and model admission logic. The actual grid may be smaller than the requested field.
- `MainGameStart_Initialize` calls `LeagueSession_Grid` **after** `VehBirth_TeleportAll`, which resets driver controllers even after the models have spawned. Bind the final driver list here, including spectator slot zero. Binding too early silently discards all traits before the first input. Rescue preserves a snapshot. Restarting binds a fresh one.
- `RacerSession_Record` owns the results boundary. `LeagueSession_Finish` verifies the round, course, player mapping, complete grid ranks, AI snapshots and finish before submitting each grid once. The normal game determines classification, including any racers still driving at the official end. The classified grid remains the sole source of the live finish order and Finals points.

## Other races

`LeagueSession_Open` snapshots the active standalone AI identities and engine classes. `LeagueSession_Conditions` reads the current course once at classification. Turn density comes from heading change per length along the navigation path. Marked jumps and ramps are counted in runs, portal discontinuities are skipped and a staged race uses one pass. `VehAIRoad_ShortcutCount` supplies the authored jump windows and any item gate that could be opened. Unmapped courses can still use the main navigation data. Item pressure depends on the enabled item categories.

`League_Score` validates the full roster before any writes. It removes all admitted AI identities from the off-screen pool and keeps every local profile out of it. The draw shuffles that pool using a private stream keyed by the League seed, round and circuit. `League_HeatCount` and `League_HeatAt` divide it evenly using the live field size. A single remaining AI takes a bye. Odd head-to-head fields use one three-way race. No earlier rounds are backfilled.

`League_SimulateHeat` uses the same `League_RaceDriver` conversion as live opponents. It estimates relative pace per lap from the racer's training, current form, racing line, engine suitability, slide execution and traffic decisions. Risks include losing time on a failed shortcut, a mistake under pressure or a hit by a nearby rival. These estimates generate order and development signals only. No kart threads, renderer work, physics steps, lap records or player statistics are generated by the simulation.

`League_ApplyField` applies the same rating and development rules within each field. Every classified round increments the global counter once. The live order stays in `LeagueHeader.lastOrder`. The flattened simulated results in `LeagueState.otherOrder` are stored with the same profile revision. The stored live size and simulated count determine the boundaries, so keep the partition rule stable for version 3 saves. The menu reads that order directly and does not rerun races.

Simulation cost is linear in active racers for a fixed lap count and bounded field size. The pairwise work stays within each heat. To tune it, compare the distribution of outcomes over repeated seeds, keeping nominal rating out of the pace calculation.

## Difficulty and controller contract

The whole League uses one saved `LeagueHeader.baseline`. A new League starts on Ultra Hard. Existing books keep their stored enum. The UI presents Easy before Normal even though Normal is enum zero. Use the ordered entries in `game/230/league/MM_LeagueDifficulty.c` to translate both ways. The saved key is the enum, never the menu row.

- **Season Lineup** stages the choice until confirmation, including the spectator path. `LeagueMenu_Lock` saves the candidate season and its difficulty in one profile revision. A failed write restores both. Cancelling the lineup discards the preview.
- **League HQ → Difficulty** changes the next event. `LeagueSession_SaveBaseline` rejects changes while a live grid is active and rolls back failed writes. It leaves completed results, the calendar, qualifying cut and every career untouched. The heat preview and `LeagueMenu_Start` read the saved selection. The normal Arcade settings and saved League format are independent.
- `LeagueSession_Grid` prepares only the admitted CPU seats after the final controller reset. A restart prepares the same profiles for that round. A rescue retains the bound state. The shared, pointer-free `sdata->raceOpponents` uses a zero event draw seed for League. Arcade and Cup draw and retain their own opponents. No League pointers, saves or rating queries enter a driving tick.

### From career to race

`game/league/League.c` rolls the original 13 skills from the parent identity and League seed. Their order is part of the career format. Eight are turning, powersliding, boost timing, shortcuts, jumps, traffic, items and consistency. The other five are line accuracy, awareness, defence, recovery and composure.

`League_RaceDriver` prepares the same race profile in live and simulated heats. `League_WithForm` adds one consistency-dependent form roll and the current confidence adjustment. It projects each skill independently using `round(centre + (career skill + form - 65) / 3)`, then clamps it to the skill range. The rounded mean is bounded to the overall band for diagnostics. Decisions consume the individual skills. Career values stay on their original scale, so a strength at a temporary cap remains available if the baseline changes.

| Difficulty | Centre | Overall | Individual skill |
|---|---:|---:|---:|
| Easy | 10.5 | 1–20 | 1–25 |
| Normal | 30.5 | 21–40 | 16–45 |
| Hard | 50.5 | 41–60 | 36–65 |
| Super Hard | 70.5 | 61–80 | 56–85 |
| Ultra Hard | 90.5 | 81–95 | 76–100 |

`game/Vehicle/VehAIProfile.h` owns these bands and the single `VehAIProfile_Resolve` mapping shared with Arcade and Cup. A driver's projected slide talent and line influence entry, while boost timing, consistency and composure affect chains. Recovery changes setup time. Precision is separate from route knowledge. Easy suppresses drift entry and optional shortcut jumps. The other tiers increase willingness and execution within safe opportunities. Speed, clearance, steering and landing checks still apply.

League supplies saved aggression, risk, revenge, patience, adaptability, flair and rivalry. A recent rivalry can increase targeting preference within reach. `VehAI_BindProfile` installs the prepared skills, preferences and decision stream. `VehAI_RaceProfile` checks the driver slot and persona before exposing the snapshot. A race validation row uses `league` or `arcade` according to the mode. Driver ratings, current standing and track win history have no role in the conversion. Handling, reserves, item effects and boost rewards follow ordinary kart rules.

## Items and engine suitability

### Item skills in the current controller

League uses the saved talents. The grid resolves these values at race entry. `VehAIItems.h` maps the live controller and simulated heats onto the same scale. No profile migration is required.

| Decision | Inputs on a 0–100 scale | Effect |
| --- | --- | --- |
| Aim | Projected item skill | Predict a crossing, line up a missile, lead a beaker or plan the second bomb press |
| Guard | (3 × defence + awareness + composure) / 5 | Determines response time and willingness to spend cover |
| Awareness | Projected awareness | Notice a pursuer, the approach to a box or a safe moment to drop a trap |
| Composure | Projected composure | Helps time defensive inputs, including hops with a TNT crate attached |
| Traffic | Traffic skill and aggression | Affects how far ahead a racer checks for crossing karts and how much a glancing bump matters when comparing lines |
| Recovery | Projected recovery and the kart’s real acceleration | Influences when the driver retries a failed exit after a hit |

For example, with awareness 80 and composure 70, changing defence from 20 to 90 raises Guard from 42 to 84. The first rocket response goes from nine to four driving ticks before normal reaction delay. A defensive opportunity gets a 64% or 89% input roll respectively. A late warning, bad angle, item cooldown or another held input can still beat the response. The roll controls a button press. It cannot guarantee a block.

League attacks use the usual `36 − floor(aim / 4)` tick interval and `58 + floor(41 × aim / 100) + bias` percent input roll, capped at 100. A remote press, shield, incoming threat, roulette stop and restart have separate timing. One choice per pickup and action type governs anticipation. A driver cannot turn a bad read into perfect knowledge by checking every tick. Breakable gates keep their difficulty timing. Arcade and Cup use the same defensive skill calculation on their event profiles. The collision-free trial field stays independent.

`VehAICombat.c` decides whether to press the normal item button. The existing item code determines the outcome. The planner can wait for the last visible fruit, save a shield, drop a trap before an accessible replacement, shoot behind, or trigger a rolling bomb near a target. Visibility, smoke, rocket warnings, existing driving inputs and committed jumps still matter. Player and AI karts use the same inventory, rocket tracking, explosion radius and boost effects.

### Background heat model

`League_RunHeat` ranks a read-only field. `League_SimulateHeat` applies the resulting order and experience once. `LeagueSession_Engine` reads native speed, steering, acceleration and turning speed loss relative to Balanced at League entry. `League_EnginePace` weighs cruise most on open tracks. Steering and acceleration matter more as navigation corner load rises from 25 to 40. The class-specific turning loss follows the rule in `VehPhysGeneral_JumpAndFriction`. Steering while drifting, masked or carrying reserves avoids that loss. The simulator estimates how much steering is protected from slide entry and boost chains. Acceleration shortens estimated losses after a hit or mistake. The result is relative pace within a heat. It never writes physical lap times.

- The start uses boost timing and composure. Drivers start in shuffled rows of four with a small one-time cost for the rows farther back. Each lap combines precision, cornering, traffic, risk, jump skill and boost opportunities. Larger packs increase uncertainty. The final lap adds composure pressure. Confidence and race form enter only once during profile preparation.
- `League_BoostRhythm` uses entry chance, the expected chain length from the shared double/triple roll, recovery delay and timing. Optional shortcuts require both intent and an estimated run-up. A separate clearance check distinguishes a failed landing from a declined attempt.
- In a 16-kart pack, `League_Lap` estimates the fraction of protected steering as `75 * rhythm / (10 + rhythm)`. Measurements on the calibration grids showed diminishing returns as reserves began to overlap. The same estimate reduces the relative contribution of cruising speed, while steering and acceleration retain their full class differences. The steering loss itself applies only to the uncovered fraction.
- A two-kart duel uses the full boost rhythm for pace because there is more room to hold long chains. Fields in between use a linear blend by number of opponents. Shortcut decisions always use the full rhythm. These estimates apply only to off-screen classification. The live controller, engine constants and physics do not read them.
- `League_Contest` samples two potential item encounters per lap when items are enabled. It draws from the allowed families by current heat position, models aim and counter timing with the live item policy, and scores nearby targets using direction, revenge and rivalry. Cover absorbs one attack. The first encounter can spend a compatible item opening a door. `LeagueRound.gateItems` restricts that opportunity to families with an enabled gate opener. TNT alone cannot substitute for a disabled potion, for example. Gate use never earns an airborne shortcut attempt or landing. Pace changes settle together after targeting. The simulation approximates the effects of inventory, traffic and projectiles.
- Results feed the ordinary career, rating and rivalry updates. For comparisons, replay the same initial field over many independent encounter draws. Check distributions by engine, skill and difficulty against live item races. A single heat can easily finish out of order.

## Individual form and career development

- `League_Driver` sets the form range to two points plus one for each full 15 points of consistency missing from 100. Consistency 100 gives ±2, 55 gives ±5, and 10 gives ±8. Form expires at race end. Neither Elo nor the current place controls this roll.
- Optional shortcut intent combines skill, jump ability, risk and line. The road planner checks the actual run-up and landing in live races. Required links remain available to all tiers. Personal flair influences optional airtime.
- `League_Practice` selects one of the 13 skills for eight starts. Each even start can move that skill one point. The seed sets the underlying trend. Clean shortcut attempts, credited attacks or recovery experience can matter in the corresponding block. Long careers pull back toward the original skill and stay within 12 points of it and 10–100 overall. A veteran already beyond a bound moves back one point on relevant updates. The initial roll order is part of the identity contract. Preserve it if adding skills. No new profile fields are needed.
- `League_Scout` gives the menu two relative skill indices. A range below eight points gets the all-rounder label. The menu keeps the numerical values hidden. One point of personality drift per classified start and rival memory continue independently.

## League career journal

`game/league/LeagueHistory.c` handles classification and queries. `game/230/MM_LeagueHistory.c` draws the feed and racer pages. The archive uses stable AI and profile IDs. Keep route choice, the engine tables and the controller independent of the record pages.

- **Track suitability** comes from the existing engine, skills and course demands. `League_BestCourse` compares the mean fraction of opponents beaten after three starts per key and lap count. Each result contributes a rounded value in basis points to a 64-bit sum. Compare equal percentages by sample size. Use a retail ID or the full custom identity, with one pass for staged courses. No track ID, favourite flag, stored percentage or personal best enters the pace or skill formula. The existing race seed still varies per round and circuit.
- **Form** uses `League_RaceDriver` for both fields. Before updating confidence, move the old value one step toward zero. Add two for first or subtract two for last. Other top and bottom quartile positions add or subtract one. Clamp to ±3. Apply it once to the next form roll before the usual difficulty mapping. The base `League_Driver` remains available for neutral tests. Players have no confidence modifier.
- **Rivals** use four slots per racer. Heat cools one point per start. Finishing adjacent within one second adds 14, another adjacent finish adds five, and two places apart adds two. Heats use a four-point pace margin for proximity. Credited hits in either direction add eight each, capped at 24 per meeting. Each start can admit one new rival with two initial points plus the encounter. The strongest memory adds up to 25 to the existing targeting preference, capped at 100. Resolve the ID to a seat only for that field. The transient 16 by 16 ledger resets at grid creation. Simulated hits use original grid slots after sorting. The six-second retaliation logic is separate.
- **History** starts at the first upgraded result. Retain the last 24 post-race ratings, peak, podiums, current and best streak, biggest rating upset and four current rivalries. Simulated rounds earn stats and confidence. Only a real finisher can supply a best time, at 960 units per second. The live race settles in `RacerSession_Record`. A separate guarded callback follows `UI_CupStandings_FinalizeCupRanks` and credits the winning slot once, even if someone else won the last round. Exhibition heats award no titles. Scheduled Finals award the global title even in a simulated heat.
- **News** stores 24 headlines. Keep one live winner story and at most one developing story from all fields per round, plus a separate Cup result. Rotate eligibility priority to keep common stories from dominating. Photo finishes need a winning margin of at most half a second, upsets require 150 rating points, streaks start at three wins, and rising or declining form requires a swing of 55 points in five starts.

`test_racer_profiles` runs two copies through 32 rounds with identical conditions and seeds but different track identities and recorded histories. It compares all simulated places, rating changes and learned attributes. `test_load_roster` checks two-way hit attribution for seats 0 and 15, title ownership, restarts and incomplete races.
