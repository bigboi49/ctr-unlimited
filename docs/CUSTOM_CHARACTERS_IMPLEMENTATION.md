# Custom characters: developer reference

For packages, management and troubleshooting as players see them, read the
[player guide](features/CUSTOM_CHARACTERS.md). The Custom Content menu, the Xdelta
job and transaction shared with tracks and the shared menu helpers are in the
[custom content reference](CUSTOM_CONTENT.md).

## Library and identity

`platform/custom-characters/` scans `assets/characters/`. Each character has a
`character.ini` with these sections:

- `[character]`: stable `id`, `name`, `short_name`, `author`, retail `base`, default
  `mask`, `engine`, `wheels` (`on`/`off`) and `map_color` (minimap dot colour as `RRGGBB`; missing or malformed follows the base, picked in a submenu with RGB sliders and a hex field), and boolean `active` (`on`/`off`). Storage keeps `mask`, `engine` and
  `wheels` as text; `character_policy.h` owns their names and resolves a missing or
  unknown value to the base's retail default (wheels: every base but Nitros Oxide). Optional `skin` names a retail
  character or a standalone custom identity; it is independent of `base`.
- `[assets]`: `hi`, `med`, `low`, `podium_win`, `podium_win_2`, `podium_lose`,
  `podium_lose_2`, `icon_pixels` and `icon_clut` file references.
- `[animations]`: `turn`, `reverse`, `bump` and `jump`, each `custom`, `fallback` or
  `off` (`NativeCharacterSource`), shared by every racing detail. Missing keys
  are `custom`; an unknown source rejects the manifest.
- `[audio]`: `voices` (a `NativeCharacterSource`, default `custom`) and
  `missing_voices` (`fallback` or `off`, default `fallback`, stored as
  `muteMissingVoices`); an unknown choice rejects the manifest. Then
  character-local voice references keyed by retail role (`NativeCharacterLibrary_VoiceKey`):
  short voices `boost_short` and `hurt_short` (the two OtherFX grunts); lines `boost_1`–`2`
  (turbo, time crate), `hurt_1`–`2` (damage, crashes), `spin_1`–`2`, `jump_1`–`2` (big jump
  landing), `taunt_1`–`2` (mine drop, boss taunts), `protected_1`–`2` (hit blocked by a
  shield, mask or invincibility), `overtake_1`–`2` and `attack_1`–`2` (weapon launch).
  The three unused race placement lines that end each retail set are not imported and
  always play retail. The importer names each file after its key (`audio/<key>.sfx` or `.xa`).

Asset paths are relative to the character directory; absolute paths and `..`
components are rejected. Voices live directly in `audio/`. Racing models are
standalone CTR files. Icons contain 44×26 indexed pixels, low nibble first, and
16 little-endian PS1 palette words. Short voices contain eight bytes of HOWL
OtherFX metadata followed by SPU ADPCM; voice lines are channel-isolated XA clips.

`NativeCharacterLibrary_RefreshAssets` scans at startup and on entering character
selection, so random opponents do not require visiting selection first. Entries
are sorted by name, then identity. `hi` defaults to `hi.ctr`; `med` and `low`
default to the retail fallback, also written explicitly as `fallback`. A missing
model file is not a scan error: loading falls back per detail.

The library owns edits. `NativeCharacterLibrary_Save` validates an edited copy,
rewrites `character.ini` through `NativeIni_Update` (which keeps comments, audio
and unknown keys) and publishes the entry in place, so borrowed entry addresses
stay valid. `NativeCharacterLibrary_SetModel` assigns a package `.ctr` file, as
listed by `NativeCharacterLibrary_ScanModels`, to one role. `NativeCharacterModel_IsPodiumPose`
tells the roles apart by the model ID in the file: racer models carry none (-1), while podium
poses keep their dance model's. Racing details accept only racer models and podium roles only
poses; the model menu skips files of the other role. A podium role left on its fallback uses
the HI model. `Delete` removes only
an immediate child of the library root (`NativeExternalFile_IsImmediateChild`,
`NativeExternalFile_RemoveTree`, shared with track import) and rescans, which
invalidates entry pointers; the menu therefore navigates by identity.

`NativeCharacterLibrary_PrepareActive` resolves skin parents after activation;
custom identities take precedence over retail names. Missing, inactive, self or
skin parents leave the entry standalone without changing the saved key. Family
queries in `character_skins.h` derive members from the prepared active roster.
The expanded character select snapshots parents and skins and opens a per-player
member list. `LOAD_Roster.h` prepares one candidate per family and consumes a
family when a human or retained cup opponent uses any member; random selection
chooses a member afterward. Chaos Identity Crisis uses the same family policy.

Activation is a boolean in each package's `character.ini`; no separate activation
file is used. `NativeCharacterLibrary_PrepareActive` receives the base resolver
from game policy. It preserves saved choices, initializes missing preferences ON,
and persists the resolved boolean. Invalid bases are normalized OFF. There is no
active capacity: disabling never promotes another entry, and any entry with a
valid base can be enabled.

Scanning builds sorted identity and directory indexes, and scanning or editing
builds the active roster, so queries do not scan the library. Entry addresses
stay stable until a rescan; edits invalidate only the active roster.

The stable identity is independent of the directory, roster position and retail
compatibility ID. `base` resolves through `GAME_CHARACTER_METADATA[].name_Debug`
and supplies retail fallbacks. `CustomCharacter_Select` owns each driver's
resource snapshot, including identity, base, asset paths and the resolved mask
and engine. `character_defaults.h` serves each driver's default engine and mask
to vehicles, engine audio, chaos, hints and character selection, falling back to
the retail character when no custom is selected.
Different customs may share a base or coexist with that retail character.
Saved retail-only IDs must not be interpreted as current custom identities.

## Import

Folder import and the shared Xdelta job, which runs this detector after the
tracks, are described in the [custom content reference](CUSTOM_CONTENT.md#xdelta-import).
`platform/custom-characters/native_character_import.c` owns character
candidate grouping, edited snapshots, package preparation, conflicts and rollback.
It compares CTR-tools' standalone racer files by source slot and HI/MED/LOW role.
Source slots are retail IDs. When the job starts, the game supplies
`CustomCharacter_ImportSource`: each slot's racer name, which matches the racer file
names, and the indices of its long and short display names in `lang/en.lng`. A
display name differing from retail and valid as manifest text becomes `name` or
`short_name`; otherwise the name combines the patch filename and slot.
Podium poses compare `models/trophy_win/<slot>dance{,2}.ctr` and
`models/trophy_lose/<slot>lose{,2}.ctr`; only changed variants are copied, and
unchanged ones stay empty to show the HI model. They are skipped when
`models/cutscenes1.vrm` or `cutscenes2.vrm` changed, since poses drawing from those
retextured pages would show retail textures. A podium-only change still yields a
candidate, with retail racing models. Every compared role contributes to the identity hash.
A role counts as changed only when its patched file equals no retail model of the
original extraction, of any character or role: patches can write retail bytes into
roles they did not replace. Discovery fingerprints those models once (size and
64-bit FNV-1a) and confirms a matching fingerprint byte for byte. A slot without
changed roles is not a candidate. Display names come from `lang/en.lng`, so they
do not depend on this comparison.
Changed models must pass `NativeCharacterModel_Read` (see [model
validation](#model-validation)). Unchanged variants are not
copied; they default to the highest-quality imported variant, never to retail
fallback, which review can still select explicitly. Changed variants with identical
bytes are copied once and share that file.

Candidate identity is `xdelta:<key>:<hash>` and its package directory `<key>-<hash>`.
The key is the custom short name, lowercased with each run of other characters
replaced by `-`, or the slot name when the patch keeps the retail short name. The
hash is a deterministic FNV-1a fingerprint of the slot and its three source variants,
independent of patch filename and chosen fallback. It is not a cryptographic
integrity guarantee.
`NativeCharacterLibrary_WriteImportManifest` owns manifest serialization, leaving
activation unset, so the next preparation makes the new character active.
`NativeCharacterLibrary_ReadMetadata` reads a detached snapshot without publishing
or refreshing the installed library. Review state never replaces the live library.

The detector also imports changed portraits and voice resources:

- Portrait descriptors are uniquely identified in each disc's `shared.mpk` by the
  retail source icon ID and expected 44x26, 4-bpp layout. Pixel and CLUT coordinates
  sample bounded image blocks in `shared.vrm`; only the character's packed pixels
  and 16-word palette are copied. No shared VRAM image is installed globally.
- Short voices resolve the source slot's two OtherFX records through validated
  HOWL banks and compare metadata/sample bytes with retail.
- The 16 used game XA roles follow retail semantic order, including Roo's repeated
  and non-linear IDs; the three unused race placement lines that end each retail set
  are skipped. `XA/ENG.XNF` identifies file/channel/raw-sector limits separately
  on each disc. Extracted clips contain only that channel within those bounds;
  MSF disc timestamps are canonicalized. Set comparisons ignore non-audio padding
  and channel placement. If any voice audio changed, all recognized roles from the
  patched set are preserved, including unchanged lines, independently of the chosen
  fallback base. A wholly unchanged set is not bundled. `native_xa_table.h` owns
  the bounds/schema shared with playback.

Unsupported optional resources and wholly unchanged resource sets retain retail fallback.
Source slot identity is stored separately from the review's editable base. As for
installed packages, storage validates only the text; the game's base policy decides
whether a fallback base is usable. The game's retail lookup also supplies the
source slot's mask and engine names, which become the candidate's defaults.
Nonstandard loaders and composite model packs are outside this
detector.

`game/230/menu-helpers/MM_CharacterModels.c` is the common Models editor for both
installed packages and pending imports. It owns candidate-list and preview
lifetime, independent detail choices, rendering and navigation. The caller supplies
the owning save operation (installed library or staged batch). Files and previews
are prepared while opening/updating, not while drawing. Review portraits use the
same prepared icon cache and `LOAD_GetCharacterIcon` resolver as management, with
cache restoration when the review closes.

## Selection and resource loading

`CustomCharacter_PrepareAvailableCount` and `CustomCharacter_AvailableEntry`
supply the same active roster (every valid active entry, see above) to selection
and opponent preparation. Character selection snapshots it into an array it
allocates on entry; `LOAD_RosterPrepareAvailable` allocates the opponent pool,
which `LOAD_RosterRelease` frees. `MM_Characters_RestoreIDs` chooses the screen
once per entry, after the snapshot. With up to
`CHARACTER_SELECT_EXTRA_SLOT_CAPACITY` (8) active customs it uses the retail grid;
with more it uses the expanded screen. `MM_Characters_GetReference` converts a
roster entry to a character on both screens.

The retail grid places the customs in its free cells.
`D230.characterSelectGrids` contains roster references, EMPTY (-1) or
UNUSABLE (-2) cells. Only EMPTY cells accept custom entries. Navigation stays
on the requested axis without wrapping; cursors are restored by identity.
Preview transitions track roster entries separately from retail bases.
Retail icon geometry and preview sizes are preserved; with customs present,
3P/4P rows use Y=3,39,75,111,147,183.

`game/230/character-select/MM_CharactersExpanded.c` is the expanded screen. It
is included by `MM_Characters.c` after the helpers it shares with the retail
grid in `MM_CharacterSelectShared.c`. Its roster groups unlocked retail and
active custom families by team while keeping stable entry identities.
`CharacterSelectSections_Grid` sets an eight-column stride and four visible
rows for solo or two per local player in multiplayer. Portrait size depends
on the panel and aspect ratio. Each player stores their own first visible
row. Drawing calculates this row from the family cursor even while a skin
picker is open and submits only visible portraits. Solo can filter by team.
The two-player layout has side-by-side panels. Three and four players use
two tiers of compact panels. `UI_EngineStats_DrawRatings` reads the same
ratings as the standard picker for the engine from `Character_DriverEngine`.
`game/230/character-select/character_select_list.h` is the pure list model, with
no drawing or I/O. `_Move` wraps within the row or column and skips entries that
are not selectable. `_NearestSelectable` and `_ScrollTo` handle the rest of the
navigation. A character confirmed by one player is dimmed and not selectable for
the others. Hovering blocks nothing, so this screen runs
`MM_Characters_PreventOverlap` only on entry, not every frame: uniqueness is
enforced on confirm, and
`MM_CharactersExpanded_ReleaseTaken` moves cursors off a character another player
has just confirmed. Each grid follows its player's window transition and draws
whole rows only. Cursors are restored by identity on entry.

The roster view places a virtual Random action in cell zero. Real cells map
to the filtered family list at `cell - 1`. Skin lists retain zero-based
member indices. The action never enters the saved character list or race grid.
`CharacterSelectList_Roll` samples selectable families, excluding cell zero.
The animated roll only swaps icons until it checks availability again at
landing. The player then uses normal confirmation and skin selection.
`CharacterSelectList_Thumb` uses each panel's first visible row and includes
the Random cell when computing the scroll range.

`game/LOAD/custom-characters/` owns model and icon resolution through
`include/custom-characters/character_resources.h`:

- `LOAD_GetDriverModel` / `LOAD_GetCharacterPreviewModel` return custom models
  or the context's retail fallback.
- `LOAD_GetCharacterIcon`, declared in the feature-neutral `include/character_icon.h`,
  is the only character portrait resolver. It takes a `CharacterReference`, not
  a screen, driver, slot or profile context, and returns an ordinary `Icon`.
  Character reference operations reconstruct the identity and compatibility ID
  from driver/profile ownership or a recorded ID; selection provides its own
  reference through `MM_Characters_GetReference`. Callers do not inspect custom
  identities or choose fallbacks. Equal character references resolve the same
  icon regardless of their origin.

Race driver models are prepared after track assets and before pool initialization,
preserving the aligned memory reserve for pools, clipping and visibility lists.
Hub models are prepared in the main pack before allocating the reusable hub
subpacks. Their reserve covers both subpacks and the largest sector-aligned hub
pointer table, so models survive connected-hub swaps without occupying hub memory.
Driver snapshots keep one path per model role. `game/LOAD/LOAD_CharacterDetail.h`
owns the detail policy used by both retail model-file requests and custom model
resolution, including High Detail Split Screen, extended grids, special races
and standalone AI models. An empty path loads the base's retail model.
Failed, invalid or over-budget loads use retail models. Selection previews use HI.

`LOAD_CharacterAnimations.c` rebuilds a loaded custom model's animations from the
`[animations]` choices; it only processes models, and `LOAD_CharacterModels.c`
supplies the memory and, for fallback, the base's retail racer model of the same
detail, read synchronously from the bigfile into host memory. Frames store every
vertex in command-list order, so the base's frames cannot play on another mesh.
Each custom vertex instead follows the inverse-distance-weighted displacement of
its four nearest base vertices, matched in the straight pose (the middle of the
driving animation, or the static frame). Decoding follows
`RenderBucket_UncompressAnimationFrame`, including delta-compressed frames. The
result is written uncompressed with the source's frame count, one frame for off;
each axis's scale widens only when a frame would not fit a vertex byte. A detail
is rebuilt only when it plays fallback frames or turns its own off, so default
choices leave models untouched. Driver models are rebuilt in the pack beyond the
reserve, and keep their own animations when they do not fit. The management
candidate is read and rebuilt in host memory. Selection previews are read into
host memory but not rebuilt: they show only the straight pose, and a rebuild
leaves that pose unchanged.
`LOAD_FreezeCharacterModel` uses the same straight pose for the podium fallback.
An identity-and-detail-keyed race cache in `sdata` shares driver models for the
level lifetime; spawning only resolves prepared models. Beyond the drivers it
holds the custom Identity Crisis targets; see
[the Chaos implementation](CHAOS_IMPLEMENTATION.md). Selection previews use a
separate host cache of `LOAD_CHARACTER_PREVIEW_CACHE_COUNT` (twice the viewports)
identities that evicts the least recently shown one, so browsing any number of
characters never touches the menu's pack; every viewport requests its preview each
frame, so an evicted model is never still displayed. Cache reset precedes releasing
level allocations, frees the previews and preserves selection snapshots.

Host RGBA artwork follows preview ownership as well as model ownership.
`NativeModelTextures_PreparePreview` returns an opaque lease stored by the
preview or import-candidate owner. LRU eviction, reset and candidate cleanup
release that lease. A texture shared by multiple previews is removed only when
the last preview releases it; artwork retained by ordinary race/track preparation
remains session-resident. This keeps browsing a growing roster within the 256 MiB
live texture budget. Cache removal invalidates resolved renderer lookups, and
leases from an old renderer generation cannot release newly loaded textures.
Uploads remain in loading paths, never in per-triangle drawing.

Icons are prepared on opening selection or from driver snapshots during level
loading, for the driver snapshots and every installed entry with a valid base, so
profiles and management can show inactive characters; drawing performs no file
reads or uploads. Host texture bindings use the generic `DecalGlobal` registry:
providers own and unregister their bindings before releasing textures. A sorted
pointer table indexes icon identities without relocating registered icons, and
`DecalHUD` has no character-loading policy. The upload gives texels without STP a
slightly lower alpha, so semi-transparent draws blend only STP texels, such as the
portrait background, as retail VRAM icons do. Checkpoint restoration repairs model
pointers and rebuilds icon textures instead of serializing OpenGL handles.

### Podium

`Podium_InitModels` copies the snapshots of custom racers on the podium into
`sdata->customPodium`, because the hub replaces the racers before the podium loads.
`character_podium.h` resolves each rank's file for the hub's VRAM variant: the
matching pose, the other variant, the winning pose for a missing losing pose, then
the HI model, whose animations are replaced by its straight pose. The podium load
stage reads the file into the swapped hub pack, reserving room for the retail podium
files still to be queued, and gives it the dance model ID the cutscene scripts use;
a rank whose file does not fit keeps its retail dance.

Racers with the same base share a model ID, so `CS_Podium_FullScene_Init` hands each
rank its own model through `CS_Thread_SetPodiumModel`, which also picks the dance by
position and gives a model without animations the default script, so it stands
still. `CS_Podium_UpdateRankVisibility` likewise matches ranks by model when hiding
the top two during the camera pan. Only drivers draw wheels, so each rank recorded
in `sdata->customPodiumShowsKart` as showing the HI model gets a tire stand-in
thread with the base's wheel size; `DrawTires_SetStandIns` hands the list to
`RenderAllTires` until the podium ends or the level initializes.

## Content management

`game/230/custom-characters/MM_CustomCharacters.c` implements
**Custom Content > Manage > Characters**, opened and closed by the Custom Content
root ([custom content reference](CUSTOM_CONTENT.md#menu)). It mirrors track
management: rows save on change and text uses the shared game text editor. It calls
library and policy operations; it does not decide eligibility, persistence or
fallbacks. Grouped lists keep complete items visible and highlight the whole item;
the character list reserves the portrait height plus five pixels per item.

The Models page moves its frame up with `FullScreenMenu_SetCenterY` and shows
the highlighted detail through `MM_Characters_DrawPreview`, which presents a model
like a 1P selection window in the second viewport (the title scene only draws in
the first). `MM_Characters_ClosePreview` restores the viewports and the driver
instance's previous model before the candidate is released.
Both preview callers use `menu-helpers/MM_ModelPreview.c` for viewport setup,
model pose, wheel size and frame rendering, preserving selection's transitions
and layout while giving content management the same presentation.
`LOAD_GetCharacterModelCandidate` keeps one candidate in host memory, not in the
menu MEMPACK, so browsing cannot exhaust the arena; fallback rows show the base's
menu preview model. The candidate is keyed by path, base and animation choices.
`MM_CharacterModels.c` serves both the model and the animation pages through
`CharacterModelMenuSave`; the animation page previews the HI model with the pending
choices and `MM_Characters_DrawPreview` plays the highlighted animation forward,
holds its last frame for two seconds, plays it back and pauses briefly. Previews otherwise show the straight pose
(`VehFrameInst_GetRestFrame`).

## Random opponents

`game/LOAD/LOAD_Roster.h` prepares eligible entries for both field-size prediction
and AI selection. Random All includes retail and active custom characters;
Random Unlocked filters retail unlocks but treats customs as always unlocked.
Human selections and retained cup opponents are excluded by identity, not base.
Vanilla uses retail candidates; boss races and the Purple Gem Cup retain their
managed rosters.

Assignment snapshots custom resources per driver, including expanded-grid AI
slots, using the same model, icon and voice resolvers as humans. Retail fallback
models are queued once per base. Later cup rounds retain eligible opponents.
`LOAD_RosterFinalize` publishes the admitted field and prunes unused snapshots
once, after driver requests are queued; managed rosters retain only human custom
resources. The existing menu backup/restore entry
points save and restore custom snapshots together with retail IDs, so race AI
assignments cannot become human selections. Backups contain resource paths, not
borrowed library pointers or host texture handles, and are captured in native state.

## Adventure profiles

`game/custom-characters/character_adventure.h` owns the live Adventure identities
and their per-profile copies. Leaving character selection captures each human's
identity; saving a profile copies those identities rather than reconstructing them
from current driver slots. Loading resolves installed entries by stable identity
and rebuilds the usual driver resource snapshots, including the co-op partner.
Resolution is independent of the active menu roster.

Missing installations use the retail ID retained in the Adventure profile. Their
identities remain in the live profile and survive subsequent saves, allowing a
later load to resolve a reinstalled character. Empty identities mean retail;
neither legacy profiles nor a retail character sharing a base inherit a current
custom selection. Deleting a profile clears its identity slots.

`platform/native_memcard_adapter.c` appends a native identity trailer to the same
SLOTS file. The original payload and checksum remain unchanged. The trailer has
an eight-byte `CTRCHAR` tag ending in a version byte, all four profiles' two
256-byte identity strings, then, from version 2, the record identities
(`sdata->customRecordIdentitiesSaved`), and its own two-byte card CRC. Version 1
trailers still load, with retail records. Missing, unknown, truncated or invalid
trailers load as retail without rejecting the retail progress. Card cloning
includes the trailer; there is no separate sidecar file. Older builds can read the
retail payload but discard the trailer if they rewrite the file.

## Records and ghosts

`game/custom-characters/character_records.h` owns the identities of Time Trial and
Relic Race records and of ghosts. Each keeps the retail ID of the base, which
retail and older builds read, plus a 64-bit FNV-1a hash of the custom identity;
zero is retail. `CustomCharacter_FindRecordIdentity` resolves a hash among the
installed characters with a usable base, so a missing character shows its saved
base and reinstalling it restores the identity.

- Records: `sdata->customRecordIdentities` parallels the retail tracks' entries,
  and each custom track's table in `GAMEPROG.c` holds its own.
  `GAMEPROG_HighScoreIdentity` maps an entry to its slot, so `MainGameEnd` shifts
  and writes identities with the entries, and `Character_FromHighScore` gives
  record screens the portrait. The card copy moves with the progress in
  `RefreshCard_GameProgressAndOptions` and `SelectProfile_CopyGameProgressToCard`.
  Custom track record files append the identities to the entries; files without
  them still load, as retail.
- Ghosts: `CustomCharacter_WriteGhostIdentity` stores the hash behind a `CCH`
  tag in the header bytes retail leaves unused, so the ghost format and size are
  unchanged. `CustomCharacter_SelectGhost` makes the human ghost driver (driver 1)
  the installed character, on its current base, wherever the game chose the
  ghost's character. `LOAD_DriverMPK` keeps that selection, the ghost gets the HI
  detail, and `GhostReplay.c` resolves its model through `LOAD_GetDriverModel`.
  A ghost's card file name holds only the retail ID, so the ghost list reads each
  header with `MEMCARD_ReadPrefix` into `sdata->customGhostProfileIdentities`, and
  `Character_FromGhostProfile` gives the list its portrait.

Adventure summaries and save/load/delete slot portraits use the same resolver as
selection, race HUD, results, hub partner indicators and historical records.
The implementation resolves the live or saved identity, including each co-op
player. The icon owner prepares the needed resources through
`LOAD_PrepareCharacterIcons` when opening the profile UI, after card reads and
through ordinary icon refresh/finalization on checkpoint restore;
drawing only resolves prepared descriptors. Identity-keyed cache entries have
stable addresses and are not limited to the active selection roster, so profiles
can show installed but inactive characters alongside the current selection.
Missing installations or unreadable icons fall back independently to retail.
Profiles and records containing only retail IDs remain retail: matching a current
custom's base is not evidence of a saved custom identity.

## Audio ownership

Explicitly speaker-owned requests resolve custom audio, then the selected voice
language, then retail audio. Unowned requests and retail speakers use normal
language/retail fallback, even when sharing a custom character's base.

`game/custom-characters/character_policy.h` maps the base's two OtherFX IDs to
local short-voice indices and XA voice-set order to local line indices. Shared
XA tracks use the first matching local index, not retail-ID subtraction.
Speaker context follows immediate and queued playback; short-voice caches are
per driver. Options voice previews use the followed driver and restore context.

`HOWL_Voiceline.c` applies custom speech history per speaking driver, independent
of the compatibility base's `timeSet1`/`timeSet2` entries. It admits one pending
event per custom driver, rechecks at dequeue, and starts history only after a
successful immediate SFX or XA start. The gap is 150 gameplay ticks (five seconds
at 30 Hz); repetition of an event requires 360 ticks. Both constants live in
`namespace_HOWL.h`. `customCharacterVoiceCooldowns` is part of the native sData
extension, so the existing checkpoint region captures it. `Voiceline_ClearTimeStamp`
clears it with retail history. Direct menu previews bypass the event scheduler.
The focused `test_character_voice_cooldowns` suite covers shared bases, queue
limits, boundaries, failed starts, short/XA interaction, race reset and clock wrap.

`CustomCharacter_VoiceChoice` applies the voice choices, snapshotted with the
selection, to whether the package has a voice: its own file, the base's voice, or
silence. A muted short voice makes `OtherFX_Play` play nothing; a muted line ends
the voiceline as a clip that fails to play. `MM_CharacterVoices.c` serves the voice
page of both management and import review through `CharacterVoiceMenuSave`. It
previews a voice by setting `sdata->customCharacterVoicePreview` only around the
play call, so the entry speaks for its base through the same resolution as a race,
with its own short-voice cache slot.

`NativeAudio` uses the registered source resolver for playback and length,
without reading game state. Audio snapshots retain their source so restoration
does not apply a newly selected character's overrides. HOWL retains SPU cache
ownership and upload handling.

## Full-car visual packages

The local `character-tools` pipeline accepts `vehicle_presentation: "wheel_grid_16"`
for a single full-car GLB part. Set `character.wheels` to `off` to suppress CTR's
wheel sprites. The package still supplies a normal fixed `engine`; vehicle physics,
collision, controls, items and AI receive no car-specific modifiers.

The GLB supplies the ordinary `turn`, `reverse`, `bump`, `jump` clips and four
additional clips: `vehicle_turn`, `vehicle_reverse`, `vehicle_bump`, `vehicle_jump`.
Their pose counts are 21, 7, 15 and 4; each pose has 16 successive wheel-spin
samples, laid out pose first, spin second. Sample times are exact multiples of
1/30 second. The importer validates counts and exports all eight clips into each
racing detail. Humanoid idle clips cannot be combined with this format. Podium
animations are separate ordinary clips.

`game/RenderBucket/CustomVehiclePresentation.c` owns frame selection. It recognizes
the native model flag and named animation grid, checks the selected clip, and
chooses geometry without changing the instance's animation or driver state.
Front-wheel steering follows `wheelRotation`; spin follows `speedApprox` and
elapsed level time. A fixed cache sized from `GameTracker.drivers` prevents
multiple viewports from advancing wheels twice. Instance, level-time discontinuity
and presentation-generation changes reset the cache. Menu wheels remain centred.
The retail ten-minute distance statistics limit does not stop wheel animation.

Full-car adapters use a roughly 2.2-metre reference body footprint with forward along +Z.
`CustomVehiclePresentation_AdjustExhaust` places the paired smoke and boost emitters
0.112 m high and 1.088 m behind the centre, scaled with the instance; other
models retain their original sockets. `VehEmitter` consumes FP8 offsets and
`VehTurbo` converts the same sockets to whole units for flame transforms.
New full-car sources should fit that
convention or extend this owner with explicit sockets. This moves only effects,
not weapon launch, collision or pickup positions.

The Initial D adapter normalizes each source to the existing 1.12 reference
scale. It places the wheel pivots using the source arch centres and the
offset between the TMD pivot and the outside of the tyre. The saved recipe
then scales the complete presentation by 1.08 about the fixed rear socket
at Z = -1.088. The body and wheels share the same transform for the race,
preview and podium. The instance scale and gameplay footprint stay unchanged.

`character-tools/prepare_initial_d.py` is the first adapter: it reads the user's
TPK containers, standard TMD geometry and 4-bit TIM textures, keeping the AE86
body rigid and duplicating its original wheel mesh at four axle positions.
Source hashes and conversion dimensions are stored beside the GLB. Saved recipes
are authoritative. `voices: {"mode":"off"}` explicitly disables character voices
and retail voice fallback while retaining engine, item and world sounds.

## Compatibility boundaries

Custom resources cover human selection, random AI, Adventure profiles/hub driving, HI/MED/LOW racing models, HI previews, voices and
icons in race standings, progress portraits and current-race/cup/versus/battle
results, Adventure podium models, records and human ghosts. Race HUD names, podium
music and trophy girl, record names, ghost descriptions on the card and retail-only
historical records retain the retail base. MED/LOW models may
reference textures the menu preview does not load.

## Model validation

`NativeCharacterModel_Validate` (`platform/custom-characters/native_character_model.c`)
checks every model before import and before each load, against what
`game/RenderBucket/RenderBucket_QueueExecute.c` and the animation rebuild read:

- the relocation table, and every pointer the draw follows: listed in the table and
  inside the payload, or null;
- each header's terminated command list; its color count fits the scratch color cache;
- the colors and texture layouts its commands index, and the animation table its
  count implies;
- each frame and its vertex stream (packed vertices, or the delta bits of each
  vertex), including the frame an even interpolated animation reads after its last.

An invalid model fails the import with an error; at load time the racer falls back to
the retail base. Commands address 256 stack entries, more than the PS1 scratchpad
holds, so the native scratchpad extends past it (`include/render_bucket_scratch.h`).
Validation keeps drawing in bounds; it does not make a model look right, such as one
whose textures or palettes the patch changed in `packs/shared.vrm`.

Karts without wheels (`driver->wheelSize == 0`) cast a ground shadow shaped like their model
instead of the retail texture, which has wheels baked in: `LOAD_GetModelFootprint` measures the
model's detail (a racer model holds the one its level picked) from above and `VehGroundShadowFootprint.c`
draws it. Outlines are cached per model and dropped with the character model cache when a level loads.

Native custom models in the main menu use four-unit depth buckets instead of
retail's 32-unit buckets. `RenderBucket_ModelDepthShift` supplies the same scale
to depth-range allocation, every polygon lookup (including clamped and split
paths), and solid/reflected tyre sprites. The shared policy is in
`game/RenderBucket/RenderBucket_ModelDepth.h`; tyre staging captures the selected
model's scale in its native scratch extension. Mixing the retail tyre scale with
the finer model range would clamp far tyres to its front edge.
This reduces competing surfaces in dense armour and hair previews while
preserving race and retail-model ordering. The existing ordering-table allocator
still bounds the allocation; model geometry and alpha cutouts are retained.

## Compact character downloads

See the [pack guide](PACKS.md#choosing-model-quality) for the player-facing choices. The Windows installer accepts v1 and v2 character archives. A v2 pack can alias an identical authored medium mesh to the high mesh, share identical sounds of the same codec, and store repeated texture pages once per character. A character has no dependencies on another folder.

* The model envelope, pointer map and animations keep their native format. A CTX2 trailer replaces the inline CTX1 pages with a count and tuples of texture key, bank offset and full record length. Each value is an unsigned 32-bit little-endian integer. A single file named `models/shared.ctb` holds the CTB1 magic, total size and standard CTX1 page records. The four words of a page are the key, width, height and RGBA byte length, followed by pixels.
* Optional `models/detail.ctq` holds CTQ1, total size, maximum level (1, 2 or 3) and row count. Each sorted row has five words. The first identifies a page by its absolute offset in the bank. Two pairs contain absolute offsets and lengths in the detail file for Low and Medium. A zero pair reuses the bank page. The table is followed by reduced CTX1 page records. Identical reduced pages may share an offset. The short renderer key is insufficient to establish identical source pixels across poses.
* At load time the reader reconstructs one model from its requested pages, remaps texture keys only in validated native layout fields and keeps the existing texture upload checks. It never changes UVs or animation data. The installed ceiling also limits geometry selection. A missing detail file means a conventional single-level bank. Old CTX1 files continue to work independently.
* Each compact manifest carries archive checksums and the expected SHA-256 and size of each reconstructed model at its highest level. The original INI is stored when references changed. The installer uses these to verify both representations before exposing any folder. On a game without compact support it expands the highest level into ordinary files and restores aliases. The optional older ZIP export does the same before packing.

The authoring helper downsamples directly from the original page with an alpha-weighted box filter. It rejects new conflicting texture keys. It does not modify the authoring assets. Verify each archive with the Windows installer after generation.
