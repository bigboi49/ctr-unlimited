# Smooth races at 60 FPS

Expanded enables **60 FPS Racing** and **PGXP Perspective** by default.
Vanilla leaves both off. To change an existing setup, open Options → Graphics
or set `race_60fps = true` and `pgxp = Perspective` in `[Graphics]`.
The option applies immediately when you resume a race.

Single-player and two-player races on original and custom tracks render an
interpolated image between each original game update. Camera movement, track geometry, sky, imported scenery, racers and wheels are
smoothed while physics, drift timing, AI, race clocks and animation playback
keep their original cadence. The presentation clock follows NTSC timing:
approximately 59.8 images per second. This does not change track view distance.

Two-player racing keeps separate camera transforms, visible areas and
racer motion histories for the two views. Imported racers use the same
accelerated rendering path as single-player. Each camera retains its own
view when the renderer returns to it for clipping or another draw pass.

Menus, loading screens, cinematics, celebrations, two-player battles
and three- or four-player split screen retain their existing presentation. HUD counters and gameplay effects
still update on game ticks. A newly visible object or a camera cut can briefly
use its current pose instead of interpolating from unrelated history.

The simulation still runs at its original frequency. The intermediate
image blends the last two game poses, which can add up to half a game tick of
visual lag compared with displaying the newest pose immediately. The option
can be disabled if that tradeoff feels worse on your controls or display.

The renderer uploads each game frame once and reuses its GPU geometry for both
images. More scenery still costs CPU time to select, transform and submit;
distance culling does not hide every room behind a wall. A sufficiently dense
view or a host scheduling stall can still miss a presentation deadline.

## Performance Mode

On a slower PC, open **Options → Graphics** and enable **Performance Mode**.
Leave **60 FPS Racing** on and use **PGXP → Perspective** for smoother motion.
The performance option is off by default. It can also be set with
`performance_mode = true` in the existing Graphics section of `config.ini`.

This setting caps the internal image at twice the game's base resolution per
axis. It keeps lower settings intact and leaves the window size alone. It
uses your base texture filtering choice, skips the extra anisotropic samples
and reduces nearby road subdivision when extended draw distance is on.
Roads can look sharper or less filtered in the distance. Turning it off
restores your previous quality choices.

Race physics, AI difficulty and the selected viewing distance stay the same.
Character select keeps the menu's usual update rate. On Windows it now
reuses the roster and portraits until the character files change. Custom
models load in the background when first highlighted. The 3D preview can
take a moment to appear while the cursor and portrait remain responsive.
