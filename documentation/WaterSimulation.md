# Water simulation

The water simulation moves the water with waves instead of a scrolling normal map. Wind waves run on their own, and a game
that uses the Remix API can add ripples where something touches the water: a splash, a wake, an explosion. The waves tilt
the light, hide each other at low angles, and the water line follows the shore. The simulation comes from NVIDIA's RTX
Remix. This page describes it as it is in Remix Plus.

It is off by default and costs nothing while it is off. At a lake in Fallout 4 it did not lower the frame rate
(measured before the larger waves in the distance were added).

## Using it

1. Open the developer menu, **Game Setup** tab, **Step 1: Categorize Textures**, click the water and tick **Water Texture**.
   This adds it to `rtx.animatedWaterTextures`. Water drawn through the Remix API uses the category bit
   `REMIXAPI_INSTANCE_CATEGORY_BIT_ANIMATED_WATER` instead. In a game with
   [world-space capture](WorldSpaceShaderCapture.md#water), water found by `rtx.worldSpaceCapture.sceneCopyWater` counts as
   animated water while the simulation is on, so there is nothing to tick.
2. The water needs a **translucent** material. Give it one in a replacement mod if it has none.
3. Turn on `rtx.waterSim.enable` (developer menu, **Water Simulation**, after **Underwater**).

The surface must be level: the simulation leaves water that slopes more than about 37 degrees alone, such as a waterfall.

Set `rtx.sceneScale` correctly first. All lengths are in meters and follow it. With a wrong scale the waves are far too large
or far too small.

The first time, the water stays as it was for a moment while the new shaders compile in the background. The menu
says whether the simulation is running, and the log prints `[GBuffer] waterSim active` when the waves show.

| Option | Default | What it does |
| :-- | :-- | :-- |
| `rtx.waterSim.enable` | off | Switches the simulation. |
| `rtx.waterSim.detail` | on | Wind waves and drop rings replace the normal maps of the water. Off, only ripples from the game are added to them. |
| `rtx.waterSim.waveSlope` | 0.035 | How steep the wind waves are: 0.01 to 0.02 is calm, 0.05 breezy, 0.08 and more choppy. |
| `rtx.waterSim.wavePeakLengthMeters` | 0.36 | The length of the largest wind waves. |
| `rtx.waterSim.wavePeriodSeconds` | 0.77 | The time such a wave takes to pass a point. It sets the speed of all wind waves. |
| `rtx.waterSim.waveDirectionDegrees`, `rtx.waterSim.waveSpread` | 30, 0.4 | The direction of the wind waves and how far they spread around it. |
| `rtx.waterSim.swellSlope`, `rtx.waterSim.swellLengthMeters` | 0.012, 1.6 | The long, gentle swell. |
| `rtx.waterSim.gustSizeMeters` | 7 | The size of the calmer and rougher patches. |
| `rtx.waterSim.silhouettes` | on | Banks and objects hide the wave troughs behind them. |
| `rtx.waterSim.restDepthMeters` | 0.04 | How far the water rests below its mesh, so that the water line follows the shore. |
| `rtx.waterSim.parallaxMaxSteps` | 32 | The most height samples per water pixel at low angles. The first option to lower for speed; 0 turns the parallax off. |
| `rtx.waterSim.resolution`, `rtx.waterSim.cellSizeMeters` | 512, 0.04 | The simulated area around the camera, about 20 m wide. Ripples exist only inside it. |

The other options are in [RtxOptions.md](../RtxOptions.md) under `rtx.waterSim`. The graphics presets do not change any of
them: the simulation is a choice of the game's setup, not a quality level.

## Together with the look of a material

A game can give each water its own flow, reflection, colour, shore line and sun sparkle
([Look of water](../docs/RemixApi.md#look-of-water-translucent-animated-normals-122-116-on-the-fallout-4-line)). The
simulation only makes the waves, so the two work together:

| Part of the look | With the simulation on |
| :-- | :-- |
| Normal map, its two scrolling layers and their flow | Replaced by the wind waves on level water, as long as `rtx.waterSim.detail` is on. Kept with the detail off and on sloped water. |
| Normal intensity | Also scales the wind waves, so a pond with a low intensity stays calmer than the sea. |
| Reflection, sun sparkle, shore line | Use the simulated waves. |
| Colour of its own, shade | Unchanged. |
| Ripples from the game | Tilt the water on top of whichever waves it has. |

The wind waves have one direction and one strength for the whole scene. A river therefore no longer flows with its
material: turn `rtx.waterSim.detail` off in a game with rivers.

## Ripples from the game

Two functions of the Remix API (1.26, [reference](../docs/RemixApi.md#water-simulation-setwatersim--addwaterdisturbance-126)):

- `AddWaterDisturbance` presses a round dent of a given radius and depth into the water at a position. It springs back and
  spreads out as waves. The runtime applies up to 32 per frame, in the order they come, so send the most important first.
- `SetWaterSim` with `clearAllDisturbances` flattens all ripples, for example when a level loads.

Both go through the 32-bit bridge, one message per call, so send a handful per frame and not one per particle. A D3D9 game
without a plugin has the wind waves only.

## How it works

- The grid follows the camera in whole cells and is anchored to the world: the waves stay where they are while the window
  moves, also when the host [moves its render origin](../docs/LargeWorldPrecision.md). Cells that enter the window start flat.
  The ripples fade out from 30% to 44% of the window's width away from the camera. The wind waves have no such end:
  where they become too small for a pixel, from about 10 m away, larger copies of the same waves take over. Without that, the
  water turned into a flat mirror in the distance.
- The grid has no height. Water at every height shows the waves of its place, so two pools above each other share them.
- Fixed steps of 1/60 s (at most 4 a frame) advance a wave equation. Heights are limited to
  `rtx.waterSim.maxHeightMeters`.
- The wind waves are two tiles of a wave spectrum, made anew every frame, which loop after 10 minutes. The longest waves are
  also part of the height field, so they hide each other.
- A view ray walks through the height field until it is below the water. The point it finds gives the wave normal and the
  place where refraction starts, and shifts the texture coordinates of the material.
- **Rings of drops** need a texture (`rtx.waterSim.rings.texture`; per texel the distance from the drop's center over its
  radius, the direction from the center, and a phase). They appear where the spray of steep disturbances lands, and
  everywhere with `rtx.waterSim.rings.rain`. Without the texture there are none.

### Shores

When a view ray looks into a trough, the water is found a little behind its flat mesh. With `rtx.waterSim.silhouettes` a
short ray looks for a bank, a pillar or a prop in between. If something is there, it is shown instead of the water. A
[displaced surface](SccrDisplacement.md) whose relief lies deeper than the water at that place is under water after all, so
the gaps between stones fill with water. This needs `rtx.displacement.enableDepthOffset`.

### Shaders

Only three compute shaders read the simulation: two for the primary rays (`gbuffer_water_slimpom`, and `gbuffer_water` for
frames with thin film or ray portals) and one for the PSR Prepare pass (`gbuffer_psr_prepare_water`). They are bound
only while the simulation runs. All other shaders are the same as without the feature.

## Sludge

`rtx.sludgeTextures` (**Sludge on Water** in the texture list), or `REMIXAPI_INSTANCE_CATEGORY_BIT_SLUDGE`, marks an opaque
layer that floats on water: slime, duckweed, scum. With `rtx.waterSim.sludge.enable`, a disturbance opens a hole with ragged
edges around it. The hole shows water of its own (`rtx.waterSim.sludge.waterTransmittance`,
`rtx.waterSim.sludge.waterMeasurementDistanceMeters`), so there must be ground beneath the layer. It closes from its edges
over `rtx.waterSim.sludge.holeLifetimeSeconds`. The rest of the layer rides the waves.

A disturbance clears as deep as its dent. Set `REMIXAPI_WATER_DISTURBANCE_BIT_SLUDGE_CLEAR_ENABLED` and
`sludgeClearStrength` to clear more, less or nothing. With a `strength` of 0 a disturbance clears without making waves.

## Limits

- **Where the water stays flat:** water seen in a mirror or through glass, in ray traced render targets, and in the light that
  bounces off water or passes through it (its shadows and the caustics of `rtx.underwater` do not follow the waves).
- **Settings that show flat water:** the neural radiance cache as indirect mode, the G-buffer modes other than Ray Query,
  weighted blended transparency (`rtx.wboitEnabled`) off, reflection and transmission PSR both off, object picking and debug
  views. The developer menu says so.
- **The first hit** of a frame with the simulation is always ray traced, also with
  [`rtx.ptPerformance.firstHit`](PtPerformance.md).
- The thin strip of a shore that lies in air above a wave trough gets its indirect light through the water mesh.
- The simulation knows nothing about objects in the water: waves pass through them. Only a disturbance from the game reacts.
- Relief of a displaced surface seen through the water has no silhouette from the simulation.
  [SCCR displacement](SccrDisplacement.md) has its own.

## From NVIDIA's version

The code comes from the dxvk-remix commits `878b12bc5e9`, `63e281adc06` and `a5894ee531d`. Different here: the shaders of its
own instead of code in every shader, own numbers in the API, the moving render origin, the normal intensity of the material,
captured water, lengths that follow `rtx.sceneScale` everywhere, and larger wind waves in the distance. Left out:
`rtx.displacement.silhouettesBehindTranslucency` (`9e2af3dacf7`), which SCCR displacement replaces, and the flag that keeps the
water mesh out of the light of dry shore.
