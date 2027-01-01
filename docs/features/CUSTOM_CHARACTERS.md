# Custom Characters

Custom characters are added alongside the retail roster. Import a
character from a folder or an Xdelta patch.

## Preview a voice on character select

Highlight a racer and hold **L1**. The driving stats temporarily show the
controls for the highlighted racer. Tap a direction while holding L1 to
play a reaction without moving the cursor. Release L1 to browse again.

| D-pad | Reaction |
| --- | --- |
| Up | Boost |
| Down | Hurt |
| Left | Taunt |
| Right | Overtake |

Repeating a direction alternates the available takes. For vehicles with
engine sounds, Up and Down select the two boost revs. Left and Right select
the two overtaking revs. Random has no preview. Each local player can use
their own controller. A new preview replaces the one playing.

## Import a character

From the main menu, open **Options > Custom Content > Import**.

### From a folder

Choose **Folder > Character** and select a folder holding one character, in the
[character folder layout](#character-folder-layout), with at least one valid model in `models/`.
`character.ini` is optional. Without it, the review starts from the folder name, the
first retail character as base, `models/hi.ctr`, `med.ctr`, `low.ctr` and the
podium poses where present (otherwise the first racer model for every detail) and
the voices in `audio/` named after their keys.

### From an Xdelta patch

Choose **Xdelta patch**; the [requirements](CUSTOM_CONTENT.md#requirements) are
shared with track import. The importer finds the retail characters whose models the
patch changed, with their changed portrait and voices:

- Changed HI/MED/LOW models and changed podium poses are imported.
- When the patch renames the character, **Name** and **Short name** start from its
  new English names; otherwise the name combines the patch filename and the
  original character.
- When the patch changes the character's voice lines, all 16 recognized lines are
  included.

### Review the import

**Review Characters** follows the track review, if there is one. Use **Characters**
to switch candidates and **Import** to include or exclude each one. Edit **Name**,
**Short name** and **Author**, and choose the **Base character** that supplies
missing resources and the default **Mask** and **Engine**. **Models**, **Animations**
and **Voices** work as in [character management](#manage-characters), on the pending
import only.
**Confirm import** installs the selected characters; see
[review and confirm](CUSTOM_CONTENT.md#review-and-confirm).

Damaged models are refused with an error. A valid model can still look wrong, for
example when a patch also changed its textures, which are not imported. Imported
characters start active.

## Character folder layout

A character folder for import holds:

```text
My Character/
  character.ini         optional metadata
  models/hi.ctr         at least one model in models/
  models/med.ctr        optional
  models/low.ctr        optional
  models/podium_win.ctr optional, also podium_win_2, podium_lose, podium_lose_2
  icon/pixels.bin       optional portrait, with icon/palette.bin
  audio/boost_1.xa      optional voices
```

The podium poses are for the two podium texture variants: a missing variant uses
the other, a missing losing pose the winning one, and without any pose the character
stands on the podium as its HI model.

Short voices are `boost_short` and `hurt_short` (`.sfx`); voice lines are `boost_1`,
`hurt_1`, `spin_1`, `jump_1`, `taunt_1`, `protected_1`, `overtake_1` and `attack_1`,
each also with `_2` (`.xa`).

During a race, each custom racer has a five-second minimum gap between voice
events and a twelve-second cooldown before the same event can repeat. Short
reactions and spoken lines share that racer's cooldown. Each racer can have one
pending line; a queued line is discarded if another reaction puts it on cooldown.
The timers begin when playback succeeds and reset for a new race. Menu voice
previews play immediately. Retail characters retain their existing voice timing.

`character.ini` can set what the review would otherwise start from:

```ini
[character]
id = example:my-character
name = My Character
short_name = Mine
author = Character Creator
universe = Toy Story
team = Toy Box
base = polar
mask = aku
engine = turn

[assets]
hi = models/hi.ctr
med = fallback

[animations]
bump = off

[audio]
voices = custom
missing_voices = fallback
boost_1 = audio/boost_1.xa
```

`id` must be unique and stable: saved Adventure profiles refer to it. `base` names
the retail character that supplies what the folder lacks; `fallback` uses its model
for a detail. `mask` (`aku` or `uka`) and `engine` (`balanced`, `acceleration`,
`speed`, `turn` or `max`) default to the base's. `[animations]` (`turn`, `reverse`,
`bump`, `jump`) and `[audio]` take the choices described in
[Animations](#animations) and [Voices](#voices): `custom`, `fallback` or `off`, and
`fallback` or `off` for `missing_voices`. Paths are relative to the folder.

## Browse by game or team

Each player has a separate filter, cursor, scroll position and preview.
The grid shows eight columns and four rows in solo, or eight columns and
two rows per player in multiplayer. The gold marker shows how far down the
list you are. The preview shows the chosen racer's engine and its **Speed**,
**Accel** and **Turn** ratings.

Press **R1** (default keyboard **Right Shift**) to open your filter. Use
Up/Down to browse games. Confirm **Kingdom Hearts**, for example, to see
the whole cast. To narrow it down, move Right and choose a team such as
**Wonderland**. Move Left to return to games. **All Games** lets you browse
teams across all games, including teams such as **Spira** with racers
from more than one title.

| Action | Controller | Default keyboard |
| --- | --- | --- |
| Apply the highlighted game or team | Cross | C |
| Cancel the filter without losing your place | Triangle or R1 | Z or Right Shift |
| Clear your filter while the picker is open | L1 | Left Shift |
| Move a page in the picker | L2 / R2 | Left Ctrl / Right Ctrl |
| Cycle games or teams back on the grid | L2 / R2 | Left Ctrl / Right Ctrl |

Select **? Random** and press Confirm to roll within your current filter.
The portraits cycle and the cursor lands on an available racer. Confirm
again to choose them, or keep browsing. Back cancels a roll. All panels
exclude racers already confirmed by another player.

The `universe` field supplies the game name. The optional `team` field
groups families such as **Wonderland** and **Toy Box**. Older packs use
their game as the team, or **Guests** if neither label exists. Matching
labels ignore case. The menu groups **Tekken 3** under **Tekken** and
**Toy Story Racer** under **Toy Story**. Retail racers belong to
**Crash Team Racing** and the **Crash** team. Skins follow their parent.
New games and teams appear automatically from active character packs.

Use the D-pad or arrows to move. Moving beyond the visible rows scrolls the
roster. Up from the first row wraps to the last available racer in that column.
Confirm chooses a racer. For a racer with skins, use Left/Right to preview
them, Confirm to select or Back to return to the roster. A confirmed entry
is unavailable to other players. Back cancels a confirmation or lets player
one leave the screen.

For layout checks, launch with `--test-character-select --preview-players 2`,
`3` or `4`. This explicit menu preview hides missing-controller messages while
in the main-menu scene; race controller checks remain active. Without this test
option, normal multiplayer still uses the ordinary controller checks.

## Manage characters

Open **Options > Custom Content > Manage > Characters**. The list shows every
installed character with its portrait, author and whether it is active, plus the number of
active characters.

Any number of characters can be active. A newly installed character starts active.

Select a character to open its details, with its portrait:

- **Active** turns the character on or off.
- **Name**, **Short name** and **Author** open the keyboard editor
  (Enter saves, Esc cancels).
- **Base character** changes the retail character used for fallbacks.
- **Mask** switches the default mask between Aku Aku and Uka Uka.
- **Engine** chooses the default engine class.
- **Models** opens the model selector.
- **Animations** opens the animation selector.
- **Voices** opens the voice selector.
- **Delete character** removes the character's directory after confirmation.

### Skins

In a character's details, **Skin of** assigns it to a retail character or an
active standalone custom character, or makes it **Standalone** again.
The parent only controls
where the character appears: the skin keeps its own base, models, icon, audio,
mask and engine. A character with skins cannot itself become a skin. If its
parent is deleted or deactivated, the skin appears as standalone until that
parent returns; its saved choice is retained.

### Animations

Most character packs replace a model with one that has no animations, so the
character stays still while turning, reversing, bumping or jumping. The animation
selector has a row for each of these animations, and applies to every racing detail:

- **Custom** plays the model's own animation. It is offered only when the
  high-detail model has one.
- **Fallback** adapts the base character's animation: each part of the model follows
  the nearest parts of the base character. The result depends on how closely the
  model's shape matches the base: hair, tails or very different proportions may
  move oddly.
- **Off** keeps the straight driving pose.

The window below plays the highlighted animation on the high-detail model, so it
can be checked before racing. 

### Voices

The voice selector chooses where the character's voices come from:

- **Source**: **Custom** plays the package's own voices and is offered only when it
  has some; **Fallback** plays the base character's; **Mute** silences the
  character.
- **Missing**: with custom voices, **Fallback** or **Mute** for the voices the
  package lacks. It is greyed out when every voice, or none, is present.

Below, every voice is listed with what it plays: voices the package lacks are grey.
Confirming a voice plays it as a race would, so choices can be checked before racing.

### Models

The model selector has a row for each detail level: high (single-player), medium
(two-player and opponents) and low (three and four players), followed by the
winning and losing Adventure podium poses for each of the two podium texture
variants. A podium row on **Fallback** uses the model assigned to high detail, which stands
still on the podium. Graphics and grid options use the same detail rules for custom and retail characters: for example,
High Detail Split Screen uses high-detail models for the racers. Use Left and Right
to choose any model file in the character's directory, or the fallback to the
base character.

## Troubleshooting

- **Character missing from selection:** check that it is active and that `base`
  names a retail character. Characters with an invalid base stay inactive.
- **Retail model or portrait shown instead:** the file is missing, damaged or
  too large; the game falls back to the base character.
- **A record or ghost shows the base character:** the character that set it is not
  installed. Reinstalling it restores its portrait and ghost model.
- **Model with wrong colors or textures:** the model uses textures the package does
  not supply, or was made for another detail level.

### Direct development previews

Start the executable with one of `--test-character-select`, `--test-podium` or
`--test-race`, plus `--race-character local:your-character`. Character select
opens with that character highlighted. The podium test skips the presenter camera
sweep to show the real celebration without awarding progress. Race tests skip the
start countdown.

`--race-track 3` chooses Crash Cove, `--race-racers 8` chooses an eight-kart grid,
and `--windowed` overrides fullscreen for the session. Track IDs range from 0 to
17; grid sizes range from 2 to 16. Character-select and race/podium destinations
cannot be combined in the same invocation. Without these test flags, startup
continues to follow the saved settings.
