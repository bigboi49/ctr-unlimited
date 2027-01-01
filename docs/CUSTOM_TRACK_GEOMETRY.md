# Custom track geometry

Native track capacity policy is owned by
`include/platform/custom-tracks/native_track_capacity.h`. The local Godot
exporter reads that policy: 262,144 collision vertices, 65,535 collision quads,
192 MiB of retained level data and a 512 MiB package. Geometry coordinates
remain signed 16-bit; the exporter reserves headroom and permits ±512 metres
per axis at 62.5 units per metre. BSP child references have 14 index bits.

## Vertex references

Retail and small custom tracks retain the 92-byte QuadBlock with nine inline
unsigned 16-bit vertex indices. A custom mesh above 65,535 vertices uses QIX1:

| Location | Value |
|---|---|
| mesh_info + 8 | `0x31584951` (QIX1) |
| QuadBlock + 0 | Relocatable pointer to nine unsigned 32-bit indices |
| QuadBlock + 4 | `0x31584951` (QIX1) |
| QuadBlock + 8 through 17 | Reserved, zero |
| QuadBlock.draw_order_low | Bit 30 marks the extended index record |

All other quad fields and its 92-byte stride remain unchanged. The pointer
at quad + 0 must occur exactly once as an ordinary relocation entry. The
native loader checks the vertex count, quad count, array bounds, signatures,
relocation presence and every extended vertex reference before relocation.
`QuadBlock_VertexIndex` is the runtime accessor for both encodings. Use
`QuadBlock_HasSecondTriangle` for corner identity comparisons; truncating
wide indices in scratch storage can falsely turn a quad into a triangle.

The extended arrays live in the relocatable level allocation, so they follow
existing MEMPACK bookmarks and checkpoint/save-state capture. There is no
separate host registry to restore. Larger QIX1 packages require a native game
build that supports this extension; older binaries cannot read them.

## Visibility and collision workload

The complete collision mesh and its spatial BSP are resident. Collision
queries traverse intersecting spatial bounds rather than testing every quad.
This reduces per-query work but does not reduce the index range required to
identify resident vertices.

The room exporter writes retail crate collision records into overlapping BSP
leaves, separately from visible-instance lists. Item and fruit crate origins
are floor-level; their touch spheres use radius 76 and a centre 48 native units
above the origin. Leaf and ancestor bounds enclose these hitboxes. Decorative
scenery has no instance hitbox. Authored barriers use solid collision on every
face and checkpoint 255, so a divider cannot become a checkpoint or respawn
surface for either adjacent lane.

The local room exporter keeps visible artwork in scenery-model chunks and
turns off the duplicate collision-surface drawing. Each collision quad has
an instance list selected from conservative horizontal bounds. The default
selection distance is 10,000 engine units (160 metres), editable as
`scenery_view_distance` in the Godot track document. Lists are shared by
16-metre spatial cells; model bounds, rather than centres, determine inclusion.
`LevInstDef_UnPack` and `LevInstDef_RePack` convert shared lists idempotently.
Camera and driver visibility lists feed the render queue; model and primitive
projection also perform view culling.
This is distance/spatial selection, not room-portal occlusion or streaming:
nearby scenery behind walls can still be submitted, and package geometry and
textures remain resident. More rooms increase loading, memory and visibility
data even when their geometry is not drawn in the current view.

The spatial leaves, camera culling, primitive arenas and shared texture cache
remain independent budgets. Increasing index capacity is not a guarantee of
constant frame time in every dense room or in split-screen.

## Imported scenery depth

`platform/graphics/native_scenery.c` handles the exporter's uncompressed,
unlit, independent triangle stream in PGXP Perspective mode. It transforms
each newly decoded vertex once, reuses the stream's vertex cache, clips at a
16-unit world near plane, and emits indexed native packets with precise
depth. A two-word host command refers to frame-owned full-precision triangles;
it retains the ordinary registered ordering-table link and material/blend state.
This bypasses per-corner PGXP shadow writes and the retail GT3 decode round trip. Near clipping interpolates UVs and colors instead of discarding a whole
floor triangle. Unsupported command streams, animated frames, special draw
modes and fades use the existing renderer before any partial model is emitted.
Frame packet indices retire after DrawOTag. Static chunks retain only their
previous transform and projection for presentation; camera cuts, missed frames,
level transitions and state restoration invalidate that motion history.

The exporter retains the 1,800-unit packed-model triangle bound; it no longer
needs the 240-unit subdivision workaround for the old projection gate. Use the
updated native binary and PGXP Perspective when playing these exports.

Models marked `NATIVE_MODEL_WORLD_SCENERY` retain world ordering-table placement
for interaction with existing game objects. Their normal textured triangles
also carry normalized camera depth in the native vertex buffer. The legacy
fallback carries the same tag through the PGXP shadow. The fourfold near-model projection is removed from this depth value.
With PGXP Perspective, complete tagged polygons test the main target's depth
buffer; opaque texels write depth and blended texels only test it. The buffer
is cleared each scene. Partial PGXP matches, geometry-only mode, untagged retail
geometry, HUD and offscreen feedback keep their existing ordering behavior.

Custom tracks have two 6 MiB primitive arenas. Both arenas and the ordering
tables share the GPU link bridge's 15 MiB token address space; enlarging the
arenas beyond that space requires changing the bridge rather than only the
allocation size.

## Authored animated obstacles

The optional LEV word at `0x2c` points to a validated encounter allocation.
`CTRHZ002` contains a 24-byte header, 112-byte convex floor zones, 24-byte
animated-actor records and opacity curves. `CTRHZ003` keeps those table sizes
and uses each zone's former reserved word as an allocation-relative behavior
offset. A zero offset retains the eruption behavior. The reader accepts both
versions; exporters retain version 2 when no obstacle behaviors are needed.

The 160-byte behavior record contains kind, patrol period/phase, remaining
speed percentage, contact cooldown, a three-axis patrol displacement and
32 per-racer next-hit times. There are no host pointers in these records;
cooldowns are owned by the level allocation and captured with game states.
The loader validates record bounds, supported kinds, timing and coordinate
limits before gameplay accesses them. Race countdown clears contact cooldowns.

Slime models use body-phase actors. Their transforms and convex swept contact
tests share the same eased out-and-back patrol function. Instance definitions
retain their original transforms; each tick derives motion from the race clock.
Visibility bounds include the whole patrol. Contact uses normal CTR spin
damage and its immunity rules, with a separate cooldown for each racer.

Mushroom bodies animate across warning, active and rest phases. Warning rings
and cloud wisps use the existing opacity-curve actors. `NATIVE_HAZARD_SPORE_BURST`
(v3 behavior kind 4) uses normal spin damage for humans and bots, once per racer
per active pulse. Contact also respects the per-racer cooldown; warning and
rest phases are harmless. Immunity and shields use the ordinary damage path.
This mode never applies a speed percentage. New editor mushroom placements
default to this mode, while absent `spore_effect` preserves older packages.

Legacy timed-spore and continuous-aura slowdown behaviors remain supported.
Their speed query applies the strongest overlapping cloud once to human speed
targets and AI navigation/reported motion. It owns no persistent driver modifier:
exiting restores the ordinary target. Pausing freezes all encounter timing.

The PC encounter cap is 64 zones and 1,024 animated chunks. A poison-aura
behavior uses the same record and speed policy as timed spores, but remains
active after its start delay. Effect-only mushroom markers attach mist to
existing room geometry without copying the original model. `solid_trunk` adds
an independent invisible eight-sided cylinder (16 wall triangles). Its radius
and height are separate from the poison footprint; it has no top floor and
cannot become a checkpoint or respawn surface. The gizmo displays both sizes.
Cloud anchors and warning rings project onto nearby floor on sloping terrain.
Ordinary animated background props own no damage zones.

Long boost markers are subdivided into repeated retail-texture quads. Strips
longer than 12 metres project their corners onto nearby selected floor and
reject gaps. Super pads write the retail super trigger and only the AI super
boost flag: combining the normal and super flags would apply the normal fire
level immediately afterwards. The editor reports authored pad counts separately
from the geometry used to draw and collide with them.

## Repeatable performance checks

An explicit test launch can add `--benchmark-route <output-prefix>` and
`--perf-dir <directory>`. It visits 32 evenly spaced navigation points, settles
the camera for 30 frames, then records a 30-frame sampling range per view in
`<output-prefix>.views.csv`. Join these ranges with `frameCounter` in the
performance CSV. Completion is recorded in `<output-prefix>.result.json`.
It requires `--test-race`, is mutually exclusive with `--validate-race`, moves
only the test player, and exits after the tour. Ordinary games never run it.

## Interpolated presentation

`race_60fps` enables two presentations per simulation tick for single-player
original and custom tracks in PGXP Perspective. The game still receives two NTSC VBlank
callbacks per tick; no additional game, menu, animation or physics update runs.
`native_presentation.c` owns eligibility, camera-cut invalidation and dynamic
vertex history. Static scenery reprojects through its previous chunk transform,
including the projection-scale correction across depth tiers.
Original level geometry uses a camera reprojection transform, independent of
subdivision counts, near-plane clipping and draw order. The sky uses a separate
rotation-only history. GPU packet offsets are applied after interpolation history.

`native_gpu.c` records decoded draw states. `native_renderer.c` uploads geometry
once into bounded, alternating sets of GPU streams and replays those batches
with interpolation fractions 0.5 and 1.0. The vertex shader interpolates in
homogeneous view space; the opaque/translucent depth rules remain unchanged.
The renderer flushes submitted work before waiting for each display deadline.
Persistent buffers are renderer-owned and released on renderer shutdown.
World-only time-stop grading is replayed at the recorded world/HUD boundary
on both presentations. The next-tick animation clock is sampled after the two
VBlank waits, retaining its original phase as well as its update cadence.

The benchmark also writes `<output-prefix>.presents.csv`. Its per-presentation
intervals are the relevant 60 FPS measure; `frame_times.csv` still measures a
complete game tick containing both presentations. Exclude loading and the
settling frames using the same `views.csv` ranges.
