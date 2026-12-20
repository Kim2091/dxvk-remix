# Surface Wetness

While it rains, surfaces open to the sky get wet: porous surfaces darken and every surface turns glossy, as a film
of water does. Surfaces under cover stay dry. The code is `src/dxvk/rtx_render/rtx_wetness.{h,cpp}`, the shading
`src/dxvk/shaders/rtx/algorithm/wetness.slangh` and the cover map pass `rtx/pass/wetness/wetness_cover_map.comp.slang`.
Settings are `rtx.wetness.*` (see `RtxOptions.md`), in the Remix menu under RTX Volumetrics (Global) > Surface
Wetness. `rtx.wetness.enable` is off by default.

## Amount over time

The target wetness is the weather's rain amount (`RtxRasterParticles::weatherPrecipitation`: `__precip.amount`, else
the sky provider's `weather.rain`, plus `rtx.rasterParticles.rain`), or the game's own wetness when it sets the game
value `__precip.wetness` (0..1), plus `rtx.wetness.amount`. The raster particles do not have to be on for this. A game
without weather presets and without these game values stays dry unless it sets `rtx.wetness.amount`.

The wetness moves toward the target at `1 / rtx.wetness.wetSeconds` per second while it rises and
`1 / rtx.wetness.drySeconds` while it falls, on the scene clock (`__precip.timeScale` 0 holds it). The applied wetness
is that times `__precip.scale`, so an interior shows none while the outdoors keeps drying at its own pace. It reaches
the shaders as `RaytraceArgs::wetnessAmount`; 0 skips the shading work. [`RemixPrecipAPI.md`](RemixPrecipAPI.md) lists
the game values.

## Cover map

A camera-centred map of 256 x 256 cells (`rtx.wetness.coverCellMeters`, 0.5 m: 128 m across) stores, per cell, the
height along the scene's up axis of the highest surface there. Each frame `rtx.wetness.coverRaysPerFrame` cells are
refreshed with one ray straight down from 500 m above the camera against this frame's TLAS. Opaque surfaces and glass
keep the rain off. An alpha-tested surface does where its texture, read over a sixteenth of its width, is solid and it
lies at least 1.5 m above what is below it: roofs and awnings with holes cover the ground, while grass does not and
sparse foliage mostly does not. Where an opacity micromap marks a hole, the ray passes whatever the coarse read says,
so a cell under a real hole can be wet. The test is in `rtx/algorithm/precipitation_cover.slangh`, shared with the
raster particles' shelter rays. The map is read the next frame. Cells are stored at their world cell index modulo 256
with the cell's key, so a moving camera keeps what it has and new cells fill within a few frames; a cell the map does
not hold yet counts as covered.

A surface point is open to the sky when it lies no more than `rtx.wetness.coverBiasMeters` below the highest surface
of its cell: the test is soft over that distance and bilinear over the four nearest cells.

The map (`R32G32_UINT`, 512 KiB) is made on the first frame with `rtx.wetness.enable` on and released when it is turned
off. While it is off, the common binding slot 214 holds a null view, the pass is not dispatched and no shader reads the
slot.

## Shading

In `opaqueSurfaceMaterialInteractionCreate`, after the material's albedo, roughness and metallic are final (after hex
tiling, the detail layers on the second texture coordinate set and the global scales and biases) and before a clear
coat changes the base:

- the wetness at the point is the applied wetness, times the open-sky share, times the facing: 1 for upward
  surfaces, `rtx.wetness.verticalShare` for vertical ones, 0 for surfaces facing down;
- the porosity is the perceptual roughness mapped from 0.1..0.6 to 0..1, times 1 - metallic;
- the albedo is multiplied by `lerp(1, rtx.wetness.darkening, wetness x porosity)`;
- the perceptual roughness moves toward `rtx.wetness.roughness` by the wetness (never rougher than it was).

The point and the normal are the interaction's hit position and geometric normal, so a displaced (SCCR) surface is
tested at its triangle, not at its relief. Particle billboards (`Surface::isParticle`) stay dry: a wet look on a smoke or spark
card only darkens it. Both BSDFs (`rtx.opaqueMaterial.energyConservingBsdf.mode`) see the same wet albedo and roughness;
a material's own clear coat stays on top of the wet base.

The shading normal is not changed, and there are no puddles yet.

## Not on dev

The Fallout 4 alpha line also has `rtx.wetness.asCoat` and `rtx.wetness.coatWeight`, which turn wetness into a water
coat (an OpenPBR coat with water's IOR) on pixels the energy-conserving BSDF shades. They are not ported: dev's G-buffer
readers fetch a coated pixel's coat words from its material, and a water coat on a material without its own coat has
no material words to fetch, so every reader of `OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_HAS_LAYERS`, the layer images
and the RTXDI bridge would need a second source for them.

## Not handled yet

- Puddles in flat, low areas, and ripples.
- Wet surfaces under cover near the edges of roofs (driven rain), and surfaces that rain reaches sideways.
- Translucent and decal materials stay as they are.
- A host that moves its render origin (`rtx.worldOrigin`) shifts the world under the map's cells. The map refreshes all
  of them within `65536 / rtx.wetness.coverRaysPerFrame` frames (8 at the default); until then some cells may be wrong.
