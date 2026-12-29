# Remix Plus changelog

The record of major Remix Plus changes on the trunk, newest first.

**What counts as major:**
- a new or removed feature or subsystem;
- an option added or removed, or a default flipped;
- a measured performance change (with the numbers);
- a Remix API change;
- a change in behavior users can see, or a fix for one.

**Rules:**
- The entry goes in the same commit as the change.
- Remix API surface changes also go in `documentation/RemixApiChangelog.md`.
- One entry per change, not per commit. Losers that were built, measured and deleted get one line each in a "Tried and removed" entry for their date.
- Entries are dated by the day the change landed on the trunk.
- History before 2026-10-03 is in the git log.

**Measurements:** unless noted, "scene A" and "scene B" are two open-world test scenes recorded from an API host and replayed, measured as an in-run A/B (option on minus off within one replay) on an RTX 5080 Laptop. Image numbers are PSNR against the option-off run. Code defaults are as in the code; several winners were on only through a game's `rtx.conf` until the P5 default flip.

Entry format:
```
### <Title>
<What changed and why, 1-2 sentences.>
- Options: added `rtx.x.y` (default off) / removed `rtx.a.b` / default flipped `rtx.c` → true.
- Measured: scene A −1.12 ms, scene B −0.46 ms (in-run A/B).   (only if measured)
- Commits: abc1234, def5678.
- Docs: [RemixApi.md](RemixApi.md)   (only if a public doc covers it)
```

## 2026-12-29

### Fix: DLSS Frame Generation no longer drags the HUD along
DLSS Frame Generation now also gets the image without the HUD, as FSR Frame Generation did. Before, it took the HUD for part of the scene, so crosshairs, bars and text shifted and left ghosts while the camera moved.
- Options: added `rtx.dlfg.interpolateHud` (default off; on = as before, for games that change the whole image after Remix draws it). Menu: Interpolate HUD.
- HDR10 output keeps the old behavior, because the image is encoded after Remix draws it.

### Fix: less flicker in dark rooms after loading or after an exposure step
DLSS Ray Reconstruction's input could stay up to 6 stops darker than intended until something reset it, and dark rooms flickered 16 to 20 % more. It is now walked back slowly until it is within one stop.
- Options: none. Changes what `rtx.rayreconstruction.smoothPreExposureSteps` (default on) does.

### Fix: the statistics overlay no longer shows in a game whose Remix plugin did not load
The overlay hides itself through an option value that only arrives with the first frame that Remix renders. Without such a frame it stayed on the screen, and neither Alt+H nor the menu could remove it. It stays hidden until then.

## 2026-12-27

### Haze: sky light through cracks no longer makes pale squares in closed rooms and caves
Air that sees less than a set share of the sky fades to seeing none. One ray in thousands escapes between two meshes of a closed room, and in a picture exposed for the room its one haze cell was a pale square.
- Options: added `rtx.atmosphere.hazeSkyVisibilityPinholes` (0.15; 0 = off). Menu: Ignore Sky Light Through Cracks.
- Commits: this commit (NUMOS submodule).

### Fix: sharp reflections and emissive light with Russian roulette on the first bounce
With `rtx.pathMinBounces` at 0, the chance that Russian roulette gives a first bounce was mixed into its solid angle PDF. Mirror reflections then read blurry textures, because the ray no longer counted as a mirror ray, and up to 13 % of the light from emissive surfaces was missing. The chance is now kept apart from the PDF, and only ReSTIR GI, which needs the product, combines them.
- Options: none. The Medium and Low graphics presets set `rtx.pathMinBounces` to 0. Nothing changes with the default of 1, which the High and Ultra presets use.
- Commits: this commit.

### Fix: no flash of light after an emissive mesh is rebuilt
When an emissive mesh is rebuilt, the NEE cache lights surfaces from the samples it saved before, for up to `rtx.neeCache.reshuffleMaxAge` frames. Bounce rays that hit the same mesh did not know about those samples and added all of its light as well, so it counted up to twice until the cache had caught up. Such hits now find the saved sample nearest to them and share the light with it.
- A new emissive surface that appears right beside a known one can light its surroundings too little for those frames.
- Options: none. Only with `rtx.neeCache.enableReshuffleResilience` (on by default).
- Commits: this commit.

### Fix: highlights of the first bounce have the right strength with lobe dithering
The dithering that spreads diffuse and specular bounces over neighbouring pixels rounded the chance of each kind to steps of 1/16, but the light was balanced for the exact chance. Specular light of the first bounce came out up to 25 % too bright and diffuse light up to 8 % too dark, depending on the material, and the diffuse light of some materials with very strong reflections was missing. A small random part now fills the steps, so both are right on average.
- Indirect highlights and reflections on some materials are a little darker, and diffuse bounce light is a little brighter.
- Options: none. Only with `rtx.enableFirstBounceLobeProbabilityDithering` (on by default). The DLSS Ray Reconstruction preset and sparse rendering turn it off.
- Commits: this commit.

### Fix: Russian roulette no longer keeps very dark paths too often
Russian roulette ends most bounce paths that carry little light and makes the survivors brighter to balance that. Its random number had steps of 1/256, so paths with a smaller chance than that survived far more often than the balance assumed. They added a little too much light, mostly as rare bright dots on dark materials. The number now has full precision.
- Options: none. Dark scenes can be very slightly darker and have fewer stray bright dots.
- Commits: this commit.

### Fix: every light can be picked in scenes with more than 255 lights
Bounces pick lights from the whole light list with a random number that had only 255 values. With 400 lights about a third was never picked, and the ones that were counted too much. Lights were then missing from bounce light until the NEE cache had found them some other way. The triangles of emissive objects with more than 255 triangles had the same fault. These picks now use random numbers with full precision.
- Options: none. Scenes with few lights look the same.
- Commits: this commit.

### Fix: hit distances of bounce rays include the pieces before cutouts, portals and glass
A bounce ray that passes a cutout, a clipped triangle or a portal goes on as a new piece, and only the length of the last piece was used. Reflections seen past foliage or fences told the denoiser a distance that was too short. The sharing of emissive light between bounce ray and NEE cache used the same length, so emissive surfaces behind foliage, fences or glass lit other surfaces up to twice as much as they should. Both now use the whole distance from the surface the ray left.
- Surfaces lit by emissive surfaces behind foliage, fences or glass can be darker.
- Options: none. The ray payload does not grow.
- Commits: this commit.

### Fix: very dark colors keep their light
Before denoising, the light on a surface is divided by its color, and afterwards multiplied by it again. The division used at least 0.01, the multiplication did not, so a color channel below 0.01 came out too dark: 0.005 showed half of its light, 0.002 a fifth. This also hit single channels of strong colors, such as the blue of a pure yellow. The limit is now 0.001.
- Options: none. With every denoiser and with DLSS Ray Reconstruction, whose color inputs are unchanged. Visible on near-black surfaces in strong light.
- Commits: this commit.

### Fix: the NEE cache drops lights that are gone
A light that was switched off or removed stayed in the NEE cache for a frame under an index past the end of the light list, and the next frame looked that index up past the end of the light mapping. Such lights now leave the cache at once, so their share of the samples goes to the lights that are left.
- Options: none. Only with `rtx.neeCache.enable`.
- Commits: this commit.

### Fix: cylinder lights reach every surface that sees part of them
The test that skips a light behind a surface looked at the middle of the tube and at a point one full length further along its axis, not at its two ends. A surface that could see only the other half of the tube got no light from it. The test now uses both ends, and the light's weight uses the nearest point of the tube.
- Options: none. Only cylinder lights, when lights are picked with RTXDI or RIS. The light BVH already used the right ends.
- Commits: this commit.

### Fix: the stronger of two overlapping decals wins in reflections and bounce light
A bounce ray keeps one of the decals that overlap where it hits, picked at random by opacity. The pick was reversed, so the more transparent decal won: of two decals with opacity 0.9 and 0.1 the strong one was kept 10% of the time instead of 90%.
- Options: none. Only where two or more decals overlap and none of them is nearly opaque. The camera's own view was not affected.
- Commits: this commit.

### Fix: SHaRC cells in view of the camera keep the light of emissive surfaces
The SHaRC update also fills the cell of the surface the camera sees. Light its bounce found on an emissive surface counted only in part, because the NEE cache adds the rest on screen, but that rest never reached the cell. Such cells were too dark near emissive surfaces, and a cell's brightness depended on whether the camera saw it. The bounce now counts in full there.
- Options: none. Only with `rtx.sharc.updatePrimaryVertex` (on by default) and the NEE cache on. `rtx.sharc.maxDepositRatio` still limits single samples, so cells lit mainly by a very small emitter stay darker than they should be.
- Commits: this commit.
- Docs: [SharcRadianceCache.md](../documentation/SharcRadianceCache.md)

### Fix: emissive surfaces seen in or through glass keep all of their light
Light that a bounce ray finds on an emissive surface is shared with the NEE cache, which samples the same surface directly, so each side adds only its part. The bounce's part was also reduced where the NEE cache takes no sample: on the second surface of a glass or mirror pixel, behind glass or a cutout that the camera looks through, in reflections on glass that a bounce ray hits, and in the picture of a raytraced render target. Most of the light of small emitters was missing there. It now counts in full. A ray that goes on through glass or a cutout after a bounce is still shared with the sample of the surface it came from, because that sample's shadow ray goes through them too.
- With `rtx.neeCache.enableModeAfterFirstBounce` at its default (specular only), light from emissive surfaces behind glass reached diffuse surfaces nearly twice. Part of the excess is gone, so such spots can be darker.
- NRC training no longer adds the NEE cache sample of a pixel's first surface to a path that starts on its second one.
- Options: none. Only with `rtx.neeCache.enable`. Small emitters that only bounce rays find are brighter and noisier.
- Commits: the commits of branch `fix/20261213-pathtracer-foundations`.

### Fix: bounce light on surfaces seen in or through glass and water
A glass or water pixel picks at random between the surface it reflects and the surface behind it, and that surface then picks its diffuse or specular bounce. Both picks used the same random number, so on the reflected surface the diffuse bounce was too dark and the specular one too bright, and the surface behind lost specular bounces. The pick between the two surfaces, and between a raytraced render target's screen and its picture, now has its own random numbers.
- Options: none. Visible mostly with the first bounce lobe dithering off (`rtx.enableFirstBounceLobeProbabilityDithering`), which the DLSS Ray Reconstruction preset and sparse rendering do.
- Commits: this commit.

### Rain drops show the scene behind them
Since 13 December a raindrop outdoors had one even light, mostly the sky's. Now every pixel of a drop shows the part of the scene that a ball of water bends into it, upside down and mirrored. What is not on screen still comes from the sky and the frame around the drop, so there is no dark line under the horizon and no bright drop in a dark room. Lamps nearby light a drop only with the share water reflects, so drops at night are no longer solid white rods.
- Options: added `rtx.rasterParticles.refractScene` (default on), "Drops Show the Scene Behind Them" in the raster particle menu.
- Costs one small compute pass and six texture reads for each pixel of a drop. GPU time is not measured yet.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md)
- Commits: the commit that adds this entry.

### No more lost device when ray tracing starts before any geometry is ready
On the first ray traced frame of a session, a scene whose acceleration structures were all still waiting had no TLAS at all, and the primary rays traced against a null descriptor. NVIDIA cards lost the device there (read of address 0). Empty TLASes are built now.
- Options: none.
- Log: `[AccelManager] ray tracing starts without any instance: empty TLASes built`.
- Commits: the commit that adds this entry.

### Direct light keeps its small shaders on frames with displacement
One loaded material with a height map locked the smallest direct light shaders (LeanCore, LeanLegacy) out for the whole picture. Displacement matters there in one place only, the shadow a displaced surface throws on itself, so two new shaders (LeanCorePom, LeanLegacyPom) add that to the small form. What a shadow ray meets on its way is read as before. The image is meant to be the same.
- Options: none.
- Shader size after optimization: LeanCorePom 620 KB, LeanLegacyPom 650 KB, against 829 KB for the Lean shader these frames ran before, and 452 and 483 KB without displacement. GPU time is not measured yet.
- Log: the `[IntegrateDirect] slim level` line names the new levels.
- Commits: the commit that adds this entry.

### The light cache update keeps its small hit shader on frames with displacement
With `rtx.integrateIndirect.sharcUpdateSerWithPom` on, frames with displacement ran the largest shaders for the SHARC update. Only the ray generation shader handles displacement there, so these frames now pair it with the small hit shader that frames without displacement use. The image is meant to be the same.
- Options: none new.
- Pipelines: up to four more are compiled at startup while that option is on and `rtx.displacement.enableIndirectHit` is off. They reuse existing shaders. GPU time is not measured yet.
- Log: the `[IntegrateIndirect]` line names the hit shader as `serHit=`.
- Commits: the commit that adds this entry.

## 2026-12-26

### Far land keeps the hue of the game's fog
The veil over far land (`rtx.skyProvider.farVeil*`) takes its two colours next to the air at the horizon. A host works them out from its game's sky, and the renderer laid them on the colour of NUMOS's air, which is whiter: Skyrim's blue mountains came out brown from the Throat of the World. The host can say now which colour its game's air has, and the veil then takes only its brightness from NUMOS.
- Options: added `rtx.skyProvider.farVeilAirColor` (default 0, 0, 0 = as before).

### Glowing surfaces keep their colour in dark rooms
Coals, lamp glass and lit windows glow at a fixed strength, and in a dark hall the exposure turned them plain white. Blended effects had a highest display level already; solid glowing surfaces can have one now, where the camera sees them directly or in a mirror. The brightest channel is limited and the others keep their ratio to it. The light they throw on the room does not change.
- Options: added `rtx.hostCalibration.glowingSurfaceMaxDisplayLevel` (default 0 = off), in the photometer's calibration section.

### Water under roofs, bridges and trees shows its own colour darker
The colour inside water (the in-scatter colour of a translucent material) was lit by the open sky everywhere. Under a dock it glowed and hid the bed, the piles and the reflections. It now gets as much of the sky's light as reaches the water at that place.
- Options: added `rtx.skyProvider.waterShade` (default 1, 0 to 1), in the haze section of the sky menu. 0 = as before.
- Costs two shadow rays for each pixel of water the camera sees and one for each indirect path that enters water. Materials without an in-scatter colour trace none.

### Replacement meshes are read when they are first drawn
All meshes of a mod were read at the start, also those that never come into the picture: a mod with 2,565 meshes and 77.7 million triangles took 20.5 seconds and 3 GB of system memory. The start now only notes which meshes a mod replaces. The first draw of one asks for it, two to six threads read, and the mesh appears once it and its color texture are there, mostly a few frames later. Until then the draw is left out. It is not shown with the game's own mesh, unless the mod keeps that or the wait gets longer than the time limit. Materials, lights and replacements without geometry are still read at the start, and so is everything with `rtx.initializer.asyncAssetLoading` off.
- Options: added `rtx.usd.loadMeshesOnDemand` (default on) and `rtx.usd.loadMeshesOnDemandTimeLimit` (default 5 seconds), in the developer menu under Enhancements.
- Reading itself takes less time: equal vertices are found with a flat table instead of a hash map (4.9 instead of 10 to 12.4 ms for 250,632 triangles, measured alone), meshes that hold triangles already skip the triangulation, and a mesh with subsets that is used twice is read once.
- A replacement of which no mesh can be read leaves the game's mesh in place. Before, nothing was drawn there.
- A reload reads the meshes that are in use again at once, and the others when they are drawn. Meshes that are no longer drawn stay in system memory.
- Log: `[ModMeshes] <mod>: N meshes known, read when first drawn` at the start, and at most one line every 10 seconds on what was read since.

### Effects have a highest level in the picture too
Foam, mist and other blended effects take their brightness from the exposure. At dusk the exposure can go by dark land alone, under a sky that is far brighter, and the foam of a waterfall glowed at three times the level it has at night. An upper limit for that level sits beside the lower one.
- Options: added `rtx.hostCalibration.emissiveBlendMaxDisplayLevel` (default 0 = off), in the photometer's calibration section.

### See-through layers in low clouds are not white
A glowing or see-through layer inside or behind a cloud of the sky was a white patch with hard edges, also where it hardly showed. The cloud's light in front of such a layer was added after `rtx.skyProvider.displayLimit`, so it kept the sky's real brightness. These layers, and stochastic alpha blended surfaces, take the cloud first and the air, the limit and the palette after it, as surfaces do.
- Options: none.

### Particles that lie on a surface keep their full strength
Every particle and glowing sheet fades out in front of the surface behind it (`rtx.particleSoftnessFactor`). A sheet that a game lays right on a surface was gone with it: the foam of a waterfall lies 7 mm in front of its water, and showed only in patches where the water itself was a little see-through.
- API: `REMIXAPI_INSTANCE_CATEGORY_BIT_PARTICLE` together with `REMIXAPI_INSTANCE_CATEGORY_BIT_DECAL_NO_OFFSET`: the instance stays a particle and has no soft fade. Before, it was drawn as a decal. With any other `DECAL` bit it still is one.
- Options: none.

### Fog that shines by itself hides bright surfaces as fast as the game's (opt-in)
With `glowFogDisplayBlend` moonlit snow kept twice as much of its light in thick fog as in a game that lays its fog over the finished picture: far mountains stood out of a night's fog.
- Options: added `rtx.skyProvider.glowFogSurfaceLight` (0 = as before): how bright a white surface is without the fog. With the surface's albedo that gives the exact blend for the light it should have, as a plain factor on the noisy light.
- `rtx.skyProvider.paletteHaze` takes a negative value: the palette colours the sky and its clouds alone, and the haze keeps the glow of lamps.

### Opacity micromaps can be baked from a small min/max copy of the texture
A bake read every texel under every micro-triangle, up to 64 each, so in scenes with much foliage the bake budget finished only a few triangles per frame and most cutouts never got a micromap. With `rtx.opacityMicromap.building.minMaxBake.enable`, Remix first builds a copy of the opacity texture that holds the lowest and highest opacity of every 4x4 texels, and of 2x2 cells of that and so on. One look at a few cells settles a micro-triangle in an even area. The texels are read only at the edges, by the same code as before, and a micro-triangle over the texel tap limit now gets a state too.
- A 4-state micromap baked this way gets at most subdivision level 6 (`minMaxBake.maxSubdivisionLevel`). Without the copy this level would leave most micro-triangles unknown. 2-state micromaps (decals) keep their level.
- The image does not change: what the bake marks unknown is still alpha tested. The exception are the indirect rays of `rtx.foliageRays.cullNonOpaqueFromBounce` and `rtx.foliageRays.cullNonOpaqueOnDiffuseRays` (both off by default), which go by the micromap states alone.
- Ray portals, split billboards, opacity that depends on the texture's color, mirrored or bordered textures, repeating textures whose size is no power of two, and float textures are baked as before.
- The copies hold at most 32 MiB at a time and are released two seconds after their last bake. If one cannot be allocated, the bake goes on without it. The budget charges the copies and the reads the new bake takes.
- `minMaxBake.check` also bakes from the texels alone and logs the differences as `[OmmMinMaxCheck]`. `[OmmCoverage]` has the meshes baked this way and the copies.
- Options: added `rtx.opacityMicromap.building.minMaxBake.enable` (off), `rtx.opacityMicromap.building.minMaxBake.maxSubdivisionLevel` (6), `rtx.opacityMicromap.building.minMaxBake.check` (off). The graphics presets do not set them: they change bake time, memory and ray cost, not the image.
- Measured: on an RTX 5080 at 3440x1440 with DLSS Quality, with both bake budgets at 1200: a wood 24.2 -> 22.6 ms of GPU time, a market in smoke 18.05 -> 17.3 ms, a street with little foliage 13.3 -> 13.5 ms. Before that a processor model over 339 meshes of an API host gives 11 to 24 times as many triangles for the same GPU time, micromap memory of about 0.7 KiB per triangle at level 6 instead of 10.7 KiB at level 8, and 30% of the baked area left to the alpha test instead of 14%.
- Checked: on a software Vulkan device the new and the old shader gave the same state for every micro-triangle within the tap limit, in 1,200 random cases with 39 million micro-triangles.
- Commits: the commit that adds this entry, and the one before it with the rules and their test.
- Docs: [OpacityMicromap.md](../documentation/OpacityMicromap.md)
- Tests: `tests/rtx/unit/test_opacity_chain.cpp`.

### Replacement switches work on objects that are already in the scene
Turning enhanced assets, meshes, materials or lights off or on (`rtx.enableReplacementAssets`, `rtx.enableReplacementMeshes`, `rtx.enableReplacementMaterials`, `rtx.enableReplacementLights`) did nothing to the objects the scene keeps between frames, such as most of what a Remix API host draws. They went on showing what they were built with. A change of one of these switches now builds them again.

### New API numbers for covers, lamps with a reach and the light from the viewer's side
The cover layer, the falloff of lights and `VIEWER_LIT` used numbers that mean other things on the dev line. They have their own now, so that both can come together.
- API 1.22: `MATERIAL_INFO_COVER_EXT` is `0x4E561010`, `LIGHT_INFO_FALLOFF_EXT` is `0x4E561011`, `VIEWER_LIT` is bit 31. A host built with the old header has to be built again.
- Options: none.
- Docs: [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### See-through layers in fog: the right distance and the right brightness

- The air in front of the see-through layers of a pixel went by the nearest of them. A thin veil of mist at the camera gave clouds on a mountain
  kilometers behind it the air of a few meters: they shone white through thick fog, with the outline of the mist cut into them. The distance now
  goes by what each layer shows and by the fog (`layer_distance.h`, unit test `test_layer_distance`).
- `rtx.skyProvider.displayLimit` limits the light of the air by the air's own brightness. It was taken after the weight of the layer, so mist
  before leaves, thin sheets and water was up to twice as bright as the mist beside them.

## 2026-12-25

### Black surfaces and DLSS Ray Reconstruction (opt-in, test)

- New `rtx.rayreconstruction.albedoGuideFloor` (0 = off): the least diffuse albedo that DLSS Ray Reconstruction is told a surface has. It takes surfaces with
  next to none for brightly lit ones. Setting them to exactly 0, as before, did not help burnt logs whose picture is almost black: they came out white.

### Exposure: a dark roof no longer turns the land outside white (opt-in)

- New `rtx.autoExposure.halo.brightLimit` (0 = off, about 0.3): the highest mean level the exposed picture may have. The meter takes the mean of the
  stops, so under a porch, in a doorway or a cave mouth it went by the dark and a snowy street outside was white. The plain mean goes by the bright
  part. It only darkens, counts a pixel up to a level of 2 and leaves out flames and other glowing effects.
- The `[Exposure]` log line names the picture's mean level.

### Host smoke can be blended as in the game
Most older games mix smoke and dust with their finished picture on its gamma scale. Blended as light, the same opacity shows thin smoke several times too strong in front of something dark: a grey of 0.3 with 10 % opacity over a display level of 0.05 adds 0.063 instead of 0.025. Dark smoke and faint additive effects came out too weak. Batches of `remixapi_DrawParticleBatch` can now be collected in a layer on that scale, which one compute pass lays over the picture: exactly the game's blend, for any number of particles and whatever the exposure.
- Options: added `rtx.rasterParticles.hostPictureBlend` (default off). UI: Raster Particles > Blend Host Particles on the Picture's Scale.
- Not seen in a game yet, not measured yet.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md), "Host particle batches"

### The About page names every SDK in use
It named the denoisers only. NVIDIA's terms ask for the name of each RTX SDK on the credits page: DLSS, RTXDI, SHaRC, NRC, RTX Character Rendering, RTX IO, Image Scaling and Reflex are there now, with FSR and XeSS.

### A game can describe its own snowfall
The raster snow was one look for every game: far fewer and smaller flakes than a game's own storm, and flakes born under a roof stayed there. A host can now send its game's snowfall: how many flakes per cubic metre, how large, how fast, how they circle, and its own flake picture. Such a snowfall fills a box around the camera with a fixed number of flakes, and one that leaves on one side comes in on the other. Whether a flake is out in the open is tested where it is drawn, with one ray per flake and frame, along the way it fell, straight up and to the sky, so it stops under roofs, porches and trees.
- Game values: added `__precip.snow` = `"<flakes per m3> <width m> <fall m/s> <box m>"`, `__precip.snowSwirl` = `"<min m> <max m> <degrees/s>"`, `__precip.snowPicture` = `"<texture hash> <columns> <rows>"`. Without them nothing changes.
- Options: added `rtx.rasterParticles.gameSnowDensity` and `rtx.rasterParticles.gameSnowSize` (default 1), then `.gameSnowSizeSpread` (default 0: nearly one size; at 1 most flakes are a third as wide and a few twice as wide), `.gameSnowReach` and `.gameSnowBrightness` (default 1). Flakes a few pixels wide are round instead of square.
- Not seen in a game yet, not measured yet.
- Docs: [RemixPrecipAPI.md](../documentation/RemixPrecipAPI.md), [RasterParticles.md](../documentation/RasterParticles.md)

### A shadow for a game's own light in the air
Effects that repeat a game's light beams can read which part of the air the light reaches: shadow rays through a coarse grid in front of the camera.
Off unless a host sets it.
- Options: added `rtx.airShadow.direction`, `rtx.airShadow.reach` (default 0 = off), `rtx.airShadow.rayLengthMeters` (400), `rtx.airShadow.newShare` (0.08).
- Docs: [RemixFx.md](RemixFx.md) ("Light in the air").

### A light from the viewer's side on people
Many games light their characters a little from the camera so that faces stay readable (Skyrim: twice the picture's average brightness, times how much a surface faces the viewer, on every person). Path traced without it, people are about a stop darker than the room around them. Instances marked `REMIXAPI_INSTANCE_CATEGORY_BIT_VIEWER_LIT`, or drawn with a texture of `rtx.viewerLitTextures`, now get such a light. It follows the average light that the halo meter reads, only the camera sees it, and it casts no shadows and lights nothing else.
- Options: added `rtx.hostCalibration.viewerLight` (default 0, off) and `rtx.viewerLitTextures`. UI: Photometer > Light on people from the viewer's side.
- Not seen in a game yet.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), "Instances and categories"

### The haze is worked out once per pixel instead of twice
With DLSS, Ray Reconstruction or FSR the composite evaluated NUMOS's haze and the fog on its clouds a second time for every pixel, only to know how much of the pixel is sky and air (the upscaler's bias mask). It now lays the same haze over that part. On water a reflected path that hit something and the rest of the pixel share one evaluation too. That is one evaluation instead of two on land, two instead of four to six on water. The picture stays the same, except that the limit for the visible sky (`rtx.skyProvider.displayLimit`) now holds for the haze in front of water as a whole instead of for each path.
- Needs a NUMOS with `numosApplySameHaze`.
- Not measured yet.

### The upscaler's sky mask can leave leaves and fogged surfaces alone
Ray reconstruction and DLSS are told to take this frame's colour, not their history, by each pixel's share of sky, clouds and air. NVIDIA's DLSS Programming Guide (3.15) asks for a mask of only 0 and 1, on single problem spots, and warns of its borders. DLSS seems to read it in blocks and to widen it: in fog the leaves around every gap to the sky turned into flat grey squares. The mask can now be 1 for sky with no surface within 3 pixels and 0 everywhere else. The composite then no longer carries the sky's share of each pixel through the haze.
- Options: added `rtx.numos.upscalerSkyMask` (default 1, every pixel as before; 2 = only open sky; 0 = off). UI: Clouds > Motion vectors.
- Not checked in a game yet: that the mask is the cause is read from the pattern of the squares.
- Commits: the commit that adds this entry.

### Ray reconstruction can get the recommended guide values for sky
NVIDIA's DLSS-RR Integration Guide (3.4) recommends a diffuse albedo of 0.5 and a reflection distance of 65504 for sky pixels and calls sky that is not set a common integration error. The runtime gave 0 for both. An option now gives the recommended ones.
- Options: added `rtx.rayreconstruction.skyGuides` (default off). UI: the ray reconstruction settings.
- Not compared in a game yet.
- Commits: the commit that adds this entry.

### By day the exposure can go by the light outdoors instead of the picture
The Halo Meter goes by the light in view, so with a wall in the shade beside it a sunny hill came out a stop too bright, its rock as white as its snow. Over eight views of one clear day sunlit surfaces moved by 1.6 stops, and in fog two places lay 2.7 stops apart. A game that never adapts can now hold the exposure to that of a grey card on open ground. A small compute pass (`auto_exposure_open_light`) works out the light there from the same sky, clouds and fog that light the scene, so it follows every weather.
- Game value: added `__sky.openExposure` = `"<share> <stops> <band>"`. Without it nothing changes and the pass does not run.
- Log: with `rtx.profile.detailedLogging` a line `[Exposure]` once a second tells the exposure, the meter's limits, these three numbers and what a clear sky asks for.
- Not checked in a game yet.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### Shafts of light and glows can look as if they were added to the finished picture
Games add these effects to their finished picture. Added as light, a faint one hardly shows in a dark room, and its color is too strong: pale shafts of daylight in a hall came out dim and turquoise. With the new option additive surfaces and the host's additive particles give the light that such a sum takes over a picture of the given brightness. Effects of full brightness do not change.
- Options: added `rtx.hostCalibration.emissiveBlendAddedOver` (default 0 = off), in the photometer's calibration section.
- Not measured yet.

### The visible sky, its clouds and the haze can each take a color of the game's
`rtx.skyProvider.displayGain` colors all of the visible sky with one factor. Many games paint each weather and hour with one color for the sky and another for its clouds, such as dark grey clouds in front of an orange dusk, and one factor made both salmon pink and the mountains in the haze turquoise. A game plugin can now send the colors of the running weather: the sky at three heights, the clouds and the haze. Only the hue changes, shapes and brightness stay the renderer's own. Reflections in water and mirrors and the rain follow, the light on the scene, the sun and the moons do not.
- Options: added `rtx.skyProvider.paletteAmount` (default 0 = off), `paletteZenith`, `paletteMiddle`, `paletteHorizon`, `paletteClouds`, `paletteHaze`, `paletteCloudLimit` (default 1: how bright closed clouds get next to `displayLimit`) and `paletteCloudCover` (default 0, for reflections), "Colors of the Game" in the haze section of the sky menu.
- Not measured yet. While it is off the sky takes one extra comparison.

### A game can give the sun's light on surfaces its own color
`__sky.shadeLight` gives the shade the color a game lights it with, but the sun kept its real one. Where a game's warm sun and bluish ambient light add up to nearly white, snow and pale rock came out pink. The new game value does the same for the sun, at the same brightness. The sky, the clouds and the haze are unchanged.
- Game value: added `__sky.sunLight` = `"<r> <g> <b> <amount>"`. Without it nothing changes.
- Not checked in a game yet.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### The visible sky can have a lower bound
`rtx.skyProvider.displayLimit` holds a bright sky down, but nothing held a dark one up. With an exposure set for a game's night, the real sky before dawn came out 4 stops darker than the one the game paints, and mountains in the fog stood out as light cut-outs before it. The new option is a colour the sky never gets much darker than. It covers the sky, its clouds, the veil over far land and their reflection in water and mirrors. Clouds and stars still stand out, and the light on the scene does not change.
- Options: added `rtx.skyProvider.displayFloor` (default 0, 0, 0 = off), "Darkest Sky" in the haze section of the sky menu.
- Not measured yet. Without a floor the sky takes one extra comparison.

### Leaves that let light through no longer switch the lighting to its slower shaders
One thin-opaque material anywhere in the game bound the Full SHARC update and query kernels, the Slim NEE assembly and the NoSss direct kernel for the rest of the session. The Lean kernels now serve such scenes too, so the picture is meant to stay the same.
- Indirect light: the Lean kernels had dropped only the start point of the shadow ray on a thin-opaque surface. They keep it now.
- Direct light: the same, as two new bits in the split pass's record. Lean is used while every thin-opaque material has thin-walled transmission (`rtx.opaqueMaterial.energyConservingBsdf.mode` "All opaque materials", measurement distance below 0.05), whose shadow hits count by their opacity alone. Other thin-opaque materials still use NoSss. The new `[FrameFeatures]` scene bit is `thinOpaqueSeeThrough`.
- Not measured yet.
- Docs: `documentation/PtPerformance.md`

### Lamps with a reach, and strong lamps that may pass the near light limit
`rtx.hostCalibration.nearLightLimit` is one value for all lights. It suits a candle, but a large fire or a sunbeam that a game makes with a spot light lost two to four stops to it. An API sphere light can now carry its own, higher limit.

A game's lamps also end at a radius of their own, while a real lamp never ends. In a room with a few lamps every wall took on their colour, also where the game leaves it to its room light. An API sphere light can now carry a reach, where its light fades out softly. Lamps out of reach are no longer sampled, so the rays go to the lamps that matter.
- API 1.22: new flat struct `remixapi_LightInfoFalloffEXT` on `CreateLight` and `UpdateLightDefinition`. Lights without it are unchanged.
- Not checked in a game yet.
- Docs: [RemixApi.md](RemixApi.md)

### The fog that shines by itself can have a second color near the camera
Many games mix their distance fog from two colors, one for the thin fog near the camera and one for the thick fog far away, and cut it off at a maximum. `rtx.skyProvider.glowFog*` had one color, and its maximum made the fog thinner at every distance, so a dark night lost most of the mist close by.
- Options: added `rtx.skyProvider.glowFogNearColor` (default -1, -1, -1 = one color) and `rtx.skyProvider.glowFogCutAtMax` (default off), in the sky settings. The defaults change nothing.
- Not checked in a game yet.

### The light without a source reaches particles and blended surfaces
`rtx.roomLight.*` only reached surfaces that indirect rays start from. Smoke, mist and blown snow, which the resolver lights by approximation, stood black in front of them. They now get the mean of its six sides.
- Not checked in a game yet.

### Long shadow terminator offsets no longer let light through walls
The shadow terminator offset moves the start of a shadow ray off its triangle. With a long limit (`rtx.shadowTerminator.maxLength`), the start could end up behind the wall in the corner of a room, and the sky behind the wall drew a white line there. The offset can now end in front of the first surface it would pass through.
- Options: added `rtx.shadowTerminator.stopAtSurfaces` (default off), in Shadow Terminator Fix. It traces one very short ray per pixel whose offset is longer than 5 mm.
- Not checked in a game yet, cost not measured.

### Option changes take effect in frames that are not ray traced
In a D3D11 game with an API host, option changes were only applied at the end of a ray traced frame. At a main menu the Remix menu's hotkey therefore seemed dead, and the menu opened by itself in the next world. Such frames apply them now, too.
- Not checked in a game yet.

### Sky and cloud work nobody sees can be left out
The NUMOS sky spent the same time in a closed room as outdoors, and baked everything anew on every frame of a slow weather change. Three options leave that work out, all off by default. The first two do not change the picture. With the third, clouds in reflections can trail a slow weather change by up to 2 %.
- `rtx.atmosphere.cloudSkipUnseenTiles`: the on-screen cloud passes leave alone the 16x16 pixel tiles in which only surfaces in front of the clouds show. This frame's depth decides, so clouds are there in the same frame a door opens on the sky. New pass `cloud_render_tiles`, compiled in the background once the option is on.
- `rtx.atmosphere.hazeSkipEmptyInterior`: in an interior without fog the v3 haze writes its empty volume once and then rests. The sky light cells and what particles read from them keep running.
- `rtx.atmosphere.cloudSecondaryLutDriftInterleave`: the cloud reflection dome keeps its turns (Cloud Reflection Interleave) while sun and weather only drift. A jump, such as a weather command or fast travel, starts it over in that same frame. Before, every change baked the whole dome, and a jump faded in over about ten frames.
- `rtx.atmosphere.aerialPerspectiveFarLutInterval` above 1 now rebuilds the distant air whole in every frame in which an input moves by more than a visible step, so a sudden change arrives everywhere at once. No change at 1, the default.
- Fixed: the sky lookup tables could be baked again on every frame, and the sky fog lookup table dropped, because their cache keys compared unused bytes at the end of a structure. Whether that happened depended on the compiler.
- Controls in the NUMOS sky menu for the three options.
- Not measured yet on a graphics card.
- Docs: `docs/cloud-temporal-filter.md` and `docs/aerial-perspective-v2.md` in NUMOS.
- Tests: `testCloudScreenTiles`, `testHazeSkipEmptyInterior`, `testBakeTurns`, `testBakeTurnsRenderer` in NUMOS.

### Meshes that only change their colors keep their acceleration structure
A host that animates the colors or texture coordinates of a mesh with `remixapi_MeshInfoRefreshGeometryEXT` (glows, mist, foam) had its BLAS refit or rebuilt and its instances built anew on every refresh, although no vertex moved. The runtime now compares the shape of the mesh with the last refresh and only copies the new vertices when it is the same.
- Options: added `rtx.hostImport.keepBlasOnContentRefresh` (default off), in Host Integration (API). The image is the same.
- `rtx.geometry.optimizeAnimatedTexcoords` no longer copies over the vertices of view models and of meshes with wind, whose buffers hold vertices that Remix computed.
- `[PerfCpu] transientPerFrame` has a new last field `content`: draws of such meshes, which `builtAssets` counted before.
- Not measured yet. In the logs of an open-world game, 15 to 40 of these refreshes per frame caused most of its 25 to 90 instance builds per frame.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)
- Tests: `tests/rtx/unit/test_mesh_refresh.cpp`.

### A limit for how far particles fade in front of surfaces
Particles fade out in front of the surface behind them over a share of the view distance (`rtx.particleSoftnessFactor`, 5 %), so 14 m away that is 70 cm: a fire in front of its logs nearly disappeared. The option limits the distance.
- Options: added `rtx.particleSoftnessMaxMeters` (default 0 = off, as before).

### The performance log accounts for the whole frame
`[PerfGpu]` timed only the ray tracing, and `[PerfCpu]` only the parts someone had thought of, so nobody could tell how much of a frame the log missed. With `rtx.profile.detailedLogging`, a sampled frame is now timed from the end of the frame before it to its own end, and two `[FrameBalance]` lines per interval split the average frame of the graphics card and of the render thread into steps that add up to it, with the time left over as `unexplained`.
- On the card, the time outside the ray tracing is split by the kind of work: the game's own draws (depth only, offscreen, output size), its compute, its copies and clears, the scene's updates, texture uploads, the overlay copy, skinning, new resources, the start of the command lists, the present with its wait for a swap chain image, and the gaps between command lists. This works for D3D11 and D3D9 games. In D3D9 games the copies count for the draws around them.
- On the render thread, the ray tracing is split by the same stage names as on the card, the scene preparation by its phases, and the other commands by their kind.
- `[PerfGpuOrder]` shows one sampled frame per interval with its parts in the order the card ran them.
- A sampled frame can take 512 stage timestamps instead of 192, so the G-buffer and sky splits work together. A frame with more is no longer dropped: the time after the limit is the stage `StagesOverLimit`.
- `rtx.profile.splitPostStages` splits what runs after the path tracing: the alpha blend out of the composition, the preparation and the evaluation of DLSS Ray Reconstruction out of the upscaling, and one stage for every effect of the post-processing stack, effects from files included.
- Frames without ray tracing (loading screens, menus) between two others no longer count in the figures per frame of `[PerfApi]`, `[PerfD3D9]` and `csThreadCpuMsPerFrame`. In an interval with a loading screen of 180 frames these were 1.6 times too high.
- `[PerfGpu]` and `[PerfCpu]` keep their format and meaning. No cost while `rtx.profile.detailedLogging` is off.
- Options: added `rtx.profile.splitPostStages` (default off).
- Not measured yet on a graphics card.
- Commits: the commit that adds this entry, and the next two on it.
- Docs: [D3D9-Performance.md](D3D9-Performance.md)
- Tests: `tests/rtx/unit/test_frame_timeline.cpp`, `tests/rtx/unit/test_frame_time.cpp`.

## 2026-12-24

### The distance limit of mirror rays can end softly
`rtx.psrMaxDistanceMeters` saves the two extra G-buffer passes on far water, but ended them at one distance, which showed as a curved line across a canal. Between the new start distance and the limit, a falling share of the pixels keeps these rays, chosen anew each frame.
- Options: added `rtx.psrFadeStartMeters` (default 0 = the hard border as before), in Rendering > PSR.
- Not measured yet.

### Opacity micromaps can be baked from a small min/max copy of the texture
A bake read every texel under every micro-triangle, up to 64 each, so in scenes with much foliage the bake budget finished only a few triangles per frame and most cutouts never got a micromap. With `rtx.opacityMicromap.building.minMaxBake.enable`, Remix first builds a copy of the opacity texture that holds the lowest and highest opacity of every 4x4 texels, and of 2x2 cells of that and so on. One look at a few cells settles a micro-triangle in an even area. The texels are read only at the edges, by the same code as before, and a micro-triangle over the texel tap limit now gets a state too.
- A 4-state micromap baked this way gets at most subdivision level 6 (`minMaxBake.maxSubdivisionLevel`). Without the copy this level would leave most micro-triangles unknown. 2-state micromaps (decals) keep their level.
- The image does not change: what the bake marks unknown is still alpha tested. The exception are the indirect rays of `rtx.foliageRays.cullNonOpaqueFromBounce` and `rtx.foliageRays.cullNonOpaqueOnDiffuseRays` (both off by default), which go by the micromap states alone.
- Ray portals, split billboards, opacity that depends on the texture's color, mirrored or bordered textures, repeating textures whose size is no power of two, and float textures are baked as before.
- The copies hold at most 32 MiB at a time and are released two seconds after their last bake. If one cannot be allocated, the bake goes on without it. The budget charges the copies and the reads the new bake takes.
- `minMaxBake.check` also bakes from the texels alone and logs the differences as `[OmmMinMaxCheck]`. `[OmmCoverage]` has the meshes baked this way and the copies.
- Options: added `rtx.opacityMicromap.building.minMaxBake.enable` (off), `rtx.opacityMicromap.building.minMaxBake.maxSubdivisionLevel` (6), `rtx.opacityMicromap.building.minMaxBake.check` (off). The graphics presets do not set them: they change bake time, memory and ray cost, not the image.
- Measured: not yet on a graphics card. A processor model over 339 meshes of an API host gives 11 to 24 times as many triangles for the same GPU time, micromap memory of about 0.7 KiB per triangle at level 6 instead of 10.7 KiB at level 8, and 30% of the baked area left to the alpha test instead of 14%.
- Checked: on a software Vulkan device the new and the old shader gave the same state for every micro-triangle within the tap limit, in 1,200 random cases with 39 million micro-triangles.
- Commits: the commit that adds this entry, and the one before it with the rules and their test.
- Docs: [OpacityMicromap.md](../documentation/OpacityMicromap.md)
- Tests: `tests/rtx/unit/test_opacity_chain.cpp`.

### A veil over far land
Games often fog mountains a few kilometres away, and real air does not. `rtx.atmosphere.hazeWorldScale` thickens the air, but makes it lower by the same factor, so summits stand above it: at 12 and at 30 times Skyrim's mountains looked alike. The veil goes by distance alone, in the colour of the air in front of the surface, and takes the limit and colour of the visible sky.
- Options: added `rtx.skyProvider.farVeilMax` (default 0 = off) and `rtx.skyProvider.farVeilMeters` (default 2500), in the haze section of the sky menu. Only with the v3 haze.
- Options: added `rtx.skyProvider.farVeilNearColor` and `rtx.skyProvider.farVeilFarColor` (default 1 1 1 = the colour of the air): the colour of the veil's thin and thick part next to the air at the horizon. Many games start their fog dark, so land a few hundred metres away keeps its outlines in front of a bright sky.
- Reflections do not get the veil, and particles and other blended surfaces far away are not veiled by themselves.

### Snow flakes have a shape
Falling snow was drawn as soft round dots of one kind. Every flake is a small clump with torn edges and a shape of its own now, turns as it falls and shows itself more or less from the side. As many flakes as before, and on average each covers as much.
- No new options. Rain and the particles of a game do not change.

### The visible sky and the light inside water can be set by the game
Many games paint a sky of another colour than a real one, and their water has one colour that fits one weather. Under closed clouds nearly all light comes from the sky, and water whose in-scatter colour was chosen for a clear day glowed.
- Options: added `rtx.skyProvider.displayGain` (default 1, 1, 1) and `rtx.skyProvider.waterLight` (default 1), in the haze section of the sky menu. Both are 0 to 16.
- No change to the picture at the defaults.

### Thin broken clouds in the NUMOS sky
A second kind of high cloud beside the cirrus streaks: altocumulus, patches of small soft cloudlets with clear sky between them, at 5 to 6 km. They follow the wind and the weather presets, cast a faint shadow and show in reflections. In the sky menu under Clouds, "Thin broken clouds", and in the weather preset editor.
- Options: added `rtx.atmosphere.cloudAltocumulusEnable` (default off), `cloudAltocumulusBaseHeightMeters`, `cloudAltocumulusCoverageMean`, `cloudAltocumulusOpticalDepth`, `cloudAltocumulusCellSizeMeters`, `cloudAltocumulusRippleAmount`, `cloudAltocumulusRippleDirection`, `cloudAltocumulusWindScale` and `cloudAltocumulusNoiseSeed`.
- Off, no pass runs for them, no memory is held and the picture is the same. The speed with them on is not measured yet.
- Cloudlets stay apart in the middle of a patch too, and have torn edges close overhead; thick patches ran together into smudges without edges. Low in the sky up to four looks along the view keep them sharp. The mean cover and the shade on the ground stay the same.

### Clouds stay white under the limit on the sky's brightness
`rtx.skyProvider.displayLimit` held the luminance of the sky and its clouds. A deep blue sky has little luminance for its blue, so a white cloud held to the same luminance got less blue than the sky beside it and looked brown. The strongest of red, green and blue counts now. A blue sky needs about twice the number for the same brightness as before.
- Behavior change only where the option is used (default 0 = off).

### Thin haze can follow the limit on the sky's brightness
`rtx.skyProvider.displayLimit` compared the light a haze adds with the limit of a whole sky. Thin haze in front of a house 50 m away never reached it, so with a low limit the sky got darker and the haze close by did not: too strong near, too weak far. With the new option the limit goes by how much of the picture the haze covers.
- Options: added `rtx.skyProvider.displayLimitThinHaze` (default 0 = as before, 0 to 1), under "Brightest Sky" in the haze section of the sky menu.
- The limit now comes before `rtx.skyProvider.hazeDisplayBlend`. Pictures change only where both are in use.

### Test scripts can see whether shaders are still compiling
Scripts that take pictures or measure speed had to guess when all shaders were compiled. The log told only the end of the startup prewarm, and nothing told about the shaders that compile later, in the background or on first use. With the new option Remix keeps a small file in the log folder that says `compiling` with the number of pipelines left, or `ready`.
- Options: added `rtx.automation.writeShaderStatus` (default off; environment variable `RTX_AUTOMATION_WRITE_SHADER_STATUS`). It belongs to the options for automated runs, which have no control in the menu.
- Commits: the commit that adds this entry.
- Docs: [UnitTest.md](../documentation/UnitTest.md), "Scripted Tests in a Game".

### Host particle batches can glow like a blended material
A host that lights smoke and mist with the game's own formula had no way to give the batch the brightness its other see-through effects have: `emission` was radiance, while theirs follows the exposure (`rtx.hostCalibration.emissiveBlendMinDisplayLevel`). The new flag `REMIXAPI_PARTICLE_BATCH_FLAG_MATERIAL_EMISSION` reads it as an emissive colour times intensity.
- Docs: [RemixApi.md](RemixApi.md)

### The light meter can leave out the haze
The Halo Meter divides each pixel by the albedo of its surface to get the light on it. Haze in front of a dark tree was divided too and counted as several times the light it is, so misty views came out too dark: about half a stop at noon, three stops with the sun at the horizon. The composite pass now stores the haze of each surface pixel and how much of the surface comes through it (in `AtmosphereForeground`, where no effect uses it), and the meter takes it off. Off by default.
- Options: added `rtx.autoExposure.halo.excludeHaze` (default off). Needs `rtx.autoExposure.halo.excludeGlowBeforeSurfaces` and the v3 haze.

### The haze can blend like a game's fog (`rtx.skyProvider.hazeDisplayBlend`)
The same idea as for the fog that shines by itself: a game lays its fog over the finished picture, where a thin fog hardly lifts a dark surface. In linear light a haze of 1.5 % in front of something in the shade is brighter than the thing itself.
- Options: added `rtx.skyProvider.hazeDisplayBlend` (default 0, 0 to 1). Haze v3 and reference only, surfaces only.
- Tried on no game yet.

### Games can set the exposure limits of a place (`__sky.exposureRange`)
Auto exposure lifts every room to the same brightness. A game that shows its rooms without adapting can now send the lowest and highest exposure for the place the player is in; the same number twice fixes it.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### A game's color for the shade
`__sky.shadeLight` gives the sky's diffuse light the color a game lights its shade with, at the same brightness: a grade made for a nearly grey ambient light turned the deep blue of a real clear sky garish. Off until a game plugin sets it.
- Tried and removed: `__grade.display`, a game's grade on display values with a straight-line contrast. It takes the shade under black; the grade's own power about mid gray, or an effect with a power about the picture's average, does not.
- Not measured yet: a dot product per diffuse sky ray.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### The fog that shines by itself can blend like a game's
A game that lays its fog over the finished picture blends display values: a thin fog hardly lifts dark surfaces. In linear light the same share lifted the dark corners of a room about four times as much. `rtx.skyProvider.glowFogDisplayBlend` weighs the fog and the surface that way.
- Options: added `rtx.skyProvider.glowFogDisplayBlend` (default off).

### Water mirrors again
Two places that carry the G-buffer to the mirror pass overwrote a translucent surface's reflection scale with 0, so water showed no mirror image of the sky and the banks.

### Water's own colour no longer follows one spot of the sky
The light a translucent material's `inScatterColor` scatters was the sky's radiance straight up. One sunlit cloud overhead could turn a whole river yellow and too bright. With a sky provider it is now the average over straight up and four directions at 45 degrees.
- Not measured yet; four more sky look-ups per ray segment inside such a material, none anywhere else.
- Docs: [RemixApi.md](RemixApi.md)

### Fog that shines by itself, for caves with glowing mist
The haze's fog needs light to be seen. Some games fill a dark cave with mist that glows on its own, and there the air stayed black. A game plugin can now lay such a fog over the scene: its color, where it starts, where it is full and how it grows. It keeps its brightness in the picture at any exposure, the light meter ignores it, and the sky has none of it.
- Options: added `rtx.skyProvider.glowFogMax` (default 0 = off), `rtx.skyProvider.glowFogColor`, `rtx.skyProvider.glowFogDisplayLevel`, `rtx.skyProvider.glowFogStartMeters`, `rtx.skyProvider.glowFogEndMeters` and `rtx.skyProvider.glowFogPower`, in the haze section of the sky menu.
- Not covered: reflections in water and mirrors show the scene without it.
- Commits: the commit that adds this entry.

### Sparse rendering no longer makes the light cache glow
With the High preset and Ray Reconstruction, corners and doorways could glow a deep red at dusk, and the glow faded only slowly. Under sparse rendering the SHARC update also took its light from pixels that were not shaded in that frame. Those hold an older frame's finished light, already scaled up by the sampling rate, so the light fed itself. Only performance mode picked shaded pixels. The update now always does, and a tile without any adds nothing that frame.
- Options: none. Frames without sparse rendering are unchanged.
- Not measured yet: the same place in a game before and after.
- Commits: the commit that adds this entry.
- Docs: [SharcRadianceCache.md](../documentation/SharcRadianceCache.md).

### The sky at dusk no longer turns white in games with a balanced sky
A real sky at dusk is many times brighter than the land under it, and an exposure for the land shows it white. Many games paint both at the same brightness. A new option keeps the visible sky, its clouds, the haze before distant mountains and their reflection in water below a brightness of the picture. The colours, the sun, the moons and the light on the scene stay as they are.
- Options: added `rtx.skyProvider.displayLimit` (default 0 = off), in the haze section of the sky menu, and `rtx.skyProvider.displayLimitContrast` (default 0.25 as before): higher values keep the light and shade of a closed ceiling of cloud, which came out as one even colour.
- Commits: the commit that adds this entry.

### Clouds and fires no longer darken the picture around them
Effects can follow the exposure (`rtx.hostCalibration.emissiveBlendMinDisplayLevel`). The Halo Meter already left them out in front of the sky. In front of a surface they counted as light, so bright clouds on a mountain made the landscape about a stop darker. With the new option a pixel counts only for what the surface behind the effect adds.
- Options: added `rtx.autoExposure.halo.excludeGlowBeforeSurfaces` (default off).
- Commits: the commit that adds this entry.

### A game's own moon surfaces
A game with its own moons can show them with their own pattern and colour, a red moon for example, instead of the face of Earth's Moon. Their light keeps `rtx.atmosphere.moon<N>.color`.
- Options: added `rtx.numos.gameMoonMaps` (empty), a folder with `moon0.bin` to `moon3.bin` in the format of `numos/nightsky/moon.bin`. A host sets it; it is never saved.
- NUMOS: `NightSkyAssets::gameMoonOwnColor`.
- Commits: the commit that adds this entry.
- Docs: RtxOptions.md, NUMOS `docs/night-sky.md`.

### A light for rooms that has no source
Games light their rooms with a light that comes from nowhere: a colour per direction, on everything. Without it, the stretches between the lamps are black in the path traced picture. The runtime can now add it to the first segment of the indirect rays, as far as they see free space, so an open floor gets it and corners, undersides and gaps stay dark. Mirrors and clear surfaces show the surfaces behind them in the same light.
- Off by default and free while off. The host sets the colours, for interiors, or outdoors at night. The radiance caches never hold this light.
- Fog does not weaken it: the light is everywhere in the air, so fog on the way sends on as much as it takes away.
- Options: added `rtx.roomLight.strength` (default 0 = off), `rtx.roomLight.reach` (0 = 1.5 metres), and `rtx.roomLight.posX`, `negX`, `posY`, `negY`, `posZ`, `negZ` (black). The colours are in
  a lamp's radiance units: `rtx.hostCalibration.lightsEv` and the pre-exposure scale them the same way.
- Commits: the commit that adds this entry.
- Docs: RtxOptions.md.
- Tests: `tests/rtx/unit/test_room_light.cpp`.

### Water and glass mirror their surroundings again
The mirror pass and the direct light pass read a translucent surface back from the G-buffer with a reflection strength of 0, so its Fresnel term was 0 and it showed no mirror image. The field that holds the strength was overwritten with the subsurface data, which only opaque surfaces have. This came in with the reflection scale of `remixapi_MaterialInfoTranslucentAnimatedNormalEXT` (`ccef66dfa52`, 16 December) and affects every translucent material, also those without the extension.
- Options: none.
- Not measured yet: a picture before and after, and the GPU time.
- Commits: the commit that adds this entry.

### The radiance cache also answers behind leaves and fences
The SHARC query refuses a surface that is closer to the previous one than the diagonal of a cache cell, because the two may share a cell. It measured only the last piece of the ray. A ray that passes through a hole in a leaf, a fence or another cutout, or through a portal, starts again there, so a surface shortly behind the cutout counted as too close however far the ray had come. The path then sampled a light and could trace another bounce where the cache had an answer. The test now takes the length of the whole ray, as the test for glossy rays beside it already did.
- Options: none.
- Presets: nothing to set. Rays that meet no cutout or portal are judged as before, apart from the rounding of the stored length (half precision).
- Not measured yet: how many more hits the cache answers in foliage (`cacheHit=` and `missClose=` in the `[SceneStats]` log line), and what that saves.
- Commits: the commit that adds this entry.
- Docs: [SharcRadianceCache.md](../documentation/SharcRadianceCache.md)

### The first rain no longer waits for its shaders
The compute shaders that move, spawn and light raster particles compiled in the frame of the first raindrop or the first effect of a host, which stopped the game for seconds when the shader cache was empty. With `rtx.rasterParticles.enable` on, they are now part of the shader preparation at start, or of the one that follows when the option is turned on later.
- Options: none.
- Measured before the change, in a Fallout 4 session: `raster_particles_simulate` 1.4 s and `raster_particles_spawn` 1.8 s, one stop of 3.3 s. The stop after the change is not measured.
- Measured, compile time cold on an RTX 5080, median of five: `raster_particles_spawn` 2.2 s, `raster_particles_simulate` 1.9 s, `raster_particles_host_light` 1.1 s. The first start with the option on compiles that much more, on the worker threads.
- Commits: the commit that adds this entry.

### Geometry that follows the wind no longer asks for opacity micromaps
With `rtx.windDeform.enable`, leaves with holes had a micromap baked that their swaying BLAS never binds, because a BLAS with a micromap cannot be refit. It took bake time and memory from geometry that needs one. Such an instance now asks once its geometry stands still. The picture does not change.
- Swaying geometry in a merged BLAS and software micromaps (`rtx.alphaBake.softwareOmm`) keep theirs, because both work while it sways.
- Log: `[OmmCoverage]` counts these triangles as `notUser` with the reason `sways`.
- Options: none.
- Measured: not yet.
- Commits: the commit that adds this entry.
- Docs: [D3D9-Performance.md](D3D9-Performance.md)
- Tests: `tests/rtx/unit/test_omm_coverage_rules.cpp`.

### Surface tables grow with headroom, and the NEE cache searches the previous frame's table with its own size
The surface, surface material, surface mapping, billboard and primitive ID prefix sum buffers were created again whenever the scene outgrew them, at exactly the size it needed. While a world streams in, that repeats every few frames, and each new surface or material buffer is also filled in full instead of with its changes. They now grow by an extra quarter, as the transform and instance buffers already do.
The NEE cache translates the triangles it remembers with the previous frame's prefix sum, but searched it with this frame's surface count. When the scene grew or shrank, triangles near the end of the table were looked up on a wrong surface for that frame. The search now uses the count the table was made with.
- Options: none.
- Measured: calculated for a scene that grows by 50 surfaces per frame to 60,000: the surface buffer is created 17 times instead of 235, the surface material buffer 11 times instead of 59, and the two prefix sums 8 times instead of 1,200. Cold compile time on an RTX 5080: `update_nee_cache` 0.77 to 0.78 s, `update_nee_cache_layers` 0.76 to 0.77 s, the other shaders are the same.
- Commits: the commit that adds this entry.

### Moving geometry with cutouts no longer allocates a structure per frame
A structure with an opacity micromap must not be refit, so skinned geometry with one, such as hair or clothes with holes, is built in full on every frame it moves. Each of these builds created a new buffer and acceleration structure, and the old ones waited in a pool for `rtx.numFramesToKeepMergedBlas` frames. The geometry now alternates between two structures, as particles do with `rtx.rebuildParticleBlas`. The second one is released 60 frames after the geometry stops moving or is hidden, and sooner when little video memory is left. The picture is the same.
- Options: none. It is always on, because it only avoids allocations.
- Logs: `[AccelMem]` counts `micromap rebuilds`, and how many micromap and particle rebuilds went into a spare. Its pool numbers now include the spares, and so does the GPU crash record.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_mesh_refresh.cpp`.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)

### Fix: swaying geometry is refit again and never with an opacity micromap
With `rtx.windDeform.enable`, a swaying geometry with an opacity micromap was fully built on most frames, because a structure with a micromap must not be refit. On frames where only the wind changed it was still refit, which can lose the device. Swaying geometry is now built without a micromap and refit every frame. Its cutouts are alpha tested in the any-hit shader.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: the first billboards of a frame no longer need another build before them
The build of the box for billboards and beams used the scratch buffer before anything had allocated it. A frame with billboards and no other build could crash.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: a hidden retained instance with a mesh replacement stays hidden when it is rebuilt
An API instance that its host hid (`rtx.retainedHiddenPolicy` 2) became visible again at the next rebuild when a mod replaces its mesh, for example at a shift of the scene origin or after the texture cache was cleared. Instances without a mesh replacement were not affected.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: DLSS runs when only Ray Reconstruction is missing
On a system that supports DLSS but not DLSS Ray Reconstruction, for example without `nvngx_dlssd.dll`, no upscaler ran while `rtx.enableRayReconstruction` was on, until the user opened the upscaler settings. The runtime now turns Ray Reconstruction off for the session, so DLSS upscales and NRD denoises with its own lighting settings. The log says so, and the saved user settings stay as they are.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: sun shadows in the haze jumped when the render origin moved
With `rtx.atmosphere.hazeSunShadowMap` the v3 haze reads the sun's shadows from a map that is built over several frames. The map's place was kept relative to the render origin, so for up to 16 frames after a move of the origin the shadows and sun shafts in the haze were off by that move. The map now keeps its place in the world.
- Options: none.
- Commits: the commit that adds this entry, NUMOS 54b949d.

### Fix: rolling fog jumped when the render origin moved
The wisps and banks of the v3 haze (`rtx.atmosphere.hazeRollTurbulence`, `hazeRollPatchiness`) were placed by the position relative to the render origin. Each time a host moved that origin, the whole pattern changed to another one while the player walked. NUMOS now adds the origin, as the clouds already did, so the fog stays in its place in the world. With `hazeRollFeatureMeters` at 0 the wisps are sized from the fog's visibility, so during a weather change they grow or shrink. They now do that around the camera, not around the world's zero point, so the fog does not race past a player who is far from it.
- Options: none.
- Commits: the commit that adds this entry, NUMOS e1b7e75 and 5ba36b2.

### Fix: what a moved render origin left behind
On the frame the render origin moves, six things did not follow it:
- Runtime particles were simulated before the history pass had moved them and the previous frame's positions. The pass now runs before the scene data is prepared.
- Raster particles, dust and ray portals did not move at all.
- With the light list unchanged for a few frames, a light whose data was the same before and after could keep the moved copy of last frame in its buffer slot. The next two uploads now write every slot.
- The bounds that decide whether a replaced game light is still in view moved, although they are relative to the light. Such a light could be dropped while it still lit the picture.
- At 4K without upscaling, the pass over the ReSTIR GI reservoirs asked for more thread groups in one row than Vulkan guarantees. It now runs in rows.
- While it rained, the ground was dry for up to eight frames, because the cover map of `rtx.wetness.enable` was tied to render positions. The map is kept in the space of the light caches now, which does not move.

The pass also keeps its constants apart from those of the game's own draws.

Three things that are off by default followed too little as well:
- The neural radiance cache covers a box around the place where the camera was when it started. It now starts again when the camera has travelled half the way to the box's edge.
- The underwater caustics and the noise that fades geometry at the view distance jumped at a move. They stay in place in the world now.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md), [Wetness.md](../documentation/Wetness.md).

### Turning a haze option on in the menu no longer pauses ray tracing
The sky composite's variants for `rtx.atmosphere.hazeFogLightTable`, `hazeRollNoiseTexture`, `hazeSkyFogLut`, `hazeCloudFogShortcut` and Legacy haze already had the plain variant to draw with until they are compiled. Their compile still counted as one that ray tracing waits for, so the first use of a variant paused ray tracing for the 13 to 19 s it takes with an empty cache. They compile in the background now.
- Options: none.
- Presets: nothing to set, because the picture does not change.
- Commits: the commit that adds this entry.

### Fix: a flat band in the haze along the horizon and around roofs and posts
With the v3 haze, a pixel of open sky next to an outline took the fog columns of the sky for something behind it, and used the outline's own column alone. That gave a flat band one fog cell wide, with a step at its edge. The sky's columns now count for the sky.
- Options: none.
- Commits: the commit that adds this entry, NUMOS bb9c3fc.

### Per-frame draws that a mod replaces can be kept
A `DrawInstance` draw whose mesh a mod replaces was built again from every part of the replacement each frame, although nothing had changed. `rtx.enableExternalPreservePath` now covers these draws, also when the host GPU-instances them. The option had lost its use, since plain `DrawInstance` draws are kept without it. The comparison behind it covers the whole draw state, the mesh's vertices, the draw's own material and changes of the loaded mods. Mod replacements of retained instances, which were kept already, no longer build a draw state for every part each frame.
- Options: `rtx.enableExternalPreservePath` keeps replaced draws (default off, as before).
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md).
- Tests: `remix_testhost --replaced-draws N`.

### Objects that stand still follow a changed tint, fade or alpha test
A draw submitted every frame with `DrawInstance` keeps its instance while nothing about it changed. That comparison left out the draw's blend state, so an object that did not move kept its first tint (`remixapi_InstanceTintEXT`), texture factor and alpha test (`remixapi_InstanceInfoBlendEXT`), its first ray visibility and its first clip plane. The comparison now covers them. Draws of the D3D9 frontend that are submitted one by one get the same fix.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_external_draw_description.cpp`.

### Fix: textures that lost their detail while in use
The runtime counts how many objects use each replacement texture, and unloads the detail of those that nothing uses. When a host destroyed a texture that objects still drew with, the texture's place in the table went to another one, and the old objects later counted themselves off the new texture. Its count could reach zero while it was on screen, which left it blurry, and the log showed `releaseTexture: ref count underflow`. The same could happen after the runtime emptied the table to free memory. Every place now remembers which texture its users took.
- Options: none.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_texture_slot_uses.cpp`.

### Small fixes from the review of the open pull requests
- Opacity micromaps: the mesh that has waited longest only gets its share of the bake budget when its textures are loaded and there is memory for it. Otherwise it took the share every frame and baked nothing, and other large meshes kept waiting. Meshes of 65,533 to 65,535 triangles use 32-bit micromap indices.
- Wind: trees with generated smooth normals sway along the right normals again. The BLAS refits respect `rtx.maxBlasBuildScratchMB`. The three `rtx.wind` options are in the menu.
- Replacement meshes: the parts of a first-person weapon no longer share their vertices, which the view model correction may rewrite. Skinning on the CPU writes a packed normal in its own size.
- The performance overlay no longer leaves out a frame and shows the next one as twice as long. Dragging "Write the File at Frame" no longer writes a file for every value on the way.
- Options: none.
- Commits: the commit that adds this entry (pull requests #155, #164, #165, #180 and #185).

## 2026-12-23

### Snow, moss, dust and sand that settle on surfaces (Remix API 1.22)
Many games lay snow or moss on rocks, logs and roofs in the shader, from above, and not in the models or their textures, so it was missing in the path traced picture. A material of the Remix API can now carry such a cover: it lies where the surface faces up, a noise texture breaks up its border, and its textures are projected in world space, so the pattern runs on from one object to the next and stays in place when the game moves its origin. It is one more entry in the material's layers and needs no extra geometry and no baked texture.
- API: `remixapi_MaterialInfoCoverEXT` on `CreateMaterial`, version 1.22.
- Options: none. Materials without a cover render as before and read no new texture.
- Measured: compiled size only, not yet run in a game. The G-buffer and indirect light shaders grow by 0.1 to 3.2 %.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_remix_api_discovery.cpp`, `tests/rtx/unit/test_remix_api_version.cpp`, the bridge's API read and write test.
- Docs: [RemixApi.md](RemixApi.md)

### Blended effects can have a lowest level in the picture
Flames, sparks, mist and glows are drawn by a game over its lit image at a fixed level. Here their emission followed the scale of the glowing surfaces (`lightsEv` + `emissiveOffsetEv`), so a scale that suits lamps and windows could leave flames darker than the wall behind them. The new option raises all blended emitters by one factor, so that an effect of intensity 1 shows at least at the given exposed level.
- Options: added `rtx.hostCalibration.emissiveBlendMinDisplayLevel` (default 0 = off), in the photometer's calibration section. The cap of `rtx.hostCalibration.exposureRelativeEmissiveBlends` applies afterwards.

### Rippled water can sparkle
Some games add small bright glints to their water, on every ripple that leans one fixed way, whatever the view and the sun do. Without them such water looks dull next to the original. A host can now ask for them per water: `sparkleStrength` and `sparklePower` of `remixapi_MaterialInfoTranslucentAnimatedNormalEXT` (revision 3, flag `SPARKLE`). They are lit by the sun and the moons where these really reach the water, cloud shadow included, and carry no noise. Materials without them render as before. Not tested in a game yet.
- Options: none. API: revision 3 of the struct (body of 72 bytes); shorter bodies are read as before.

### Water can reflect more than real water
`reflectionScale` of `remixapi_MaterialInfoTranslucentAnimatedNormalEXT` was limited to 1, so a host could only weaken the reflection of a water surface. Games give their water a much stronger mirror at steep angles than the 2 % of real water, and the ripples show mostly through it. A value above 1 (up to 64) now raises the reflectance at normal incidence and keeps the curve toward a full mirror at grazing angles. The rest goes into the water as before, so no energy is created.
- Options: none. API: the field's range is [0, 64]; values up to 1 behave as before.

### The sky's light from below the horizon can be switched off
Below the horizon the sky repeats the brightness at the horizon, which stands for the ground outdoors. In a room nothing is down there: the floors of many games stop short of the walls, and the light from below came in through the gap and turned the foot of the wall white. In one hall 79 % of all light that leaked in came from below. A game plugin can now take it away in interiors; windows and openings in the roof keep their light.
- Options: added `rtx.skyProvider.belowHorizonLight` (default 1 = as before), in the haze section of the sky menu.

### New: a lamp can be kept from burning out what is right next to it
A game's lamp shines from a point in the air and never gives more than its own level. A light moved to the tip of the flame gives its
candle, hearth or wall a hundred times that. `rtx.hostCalibration.nearLightLimit` is the most a single sphere light gives a surface: its
falloff goes from 1 / d^2 to 1 / (d^2 + s^2), with s from the light's own strength, so light further away hardly changes. It holds for
surfaces, reflections of the light and fog alike. Lights with a projected image are left out.
- Options: added `rtx.hostCalibration.nearLightLimit` (default 0 = off).

### Glow maps can work as in a game's own shader
A game's lighting shader draws surface colour x glow colour x glow map, while Remix shows the glow map alone and drops the
colour, so warm windows glowed white. For hosts that send the game's glow colour with every glow texture.
- Options: added `rtx.hostCalibration.glowTextureFollowsSurface` (default off).

### Gaps between the walls of a room can stay dark
Where the camera looked through a crack between two pieces of a cave or a room, the sky outside showed as a bright white line. Many games draw no sky in rooms at all. With the new option off such a gap is black, also in mirrors and water, while the sky still lights the room through its windows.
- Options: added `rtx.skyProvider.visibleToCamera` (default on = as before), in the haze section of the sky menu.

### Fix: a white picture after looking up while a night turned into a day
The Halo Meter holds the exposure while almost only sky is in view. Waiting from night to noon with the camera up kept the night's exposure, and everything turned white. A bright sky now limits how far a held exposure may be off. The glow of effects in front of the sky no longer counts: it can follow the exposure, so an effect that fills the view could drive it to its floor.
- Options: added `rtx.autoExposure.halo.holdMaxStops` (default 2; 0 = the old behavior) and `rtx.autoExposure.halo.excludeGlowBeforeSky` (default on).
- Commits: the commit that adds this entry.

### A game can bring the colors of its own sky
Some worlds of a game have a sky that no weather on earth gives. With `rtx.skyProvider.visibleToCamera` off, camera, mirror and water rays that leave the scene now see three colors blended by height instead of black. They are display colors: they keep their place in the picture at any exposure, and the exposure ignores them. The sky provider still lights the scene.
- Options: added `rtx.skyProvider.backdropZenith`, `backdropMiddle` and `backdropHorizon` (default black, as before) and `rtx.skyProvider.backdropDisplayLevel` (default 1), in the haze section of the sky menu.
- Clouds and auroras the game draws itself can belong to that sky: with `rtx.skyProvider.backdropLayerDistanceMeters` (default 0 = off), glowing see-through layers farther away than this show in their own display colors at the same level, and no light falls on them.

### Fix: possible GPU page fault from a volume lighting fetch
A texture fetch in divergent control flow in the RTXDI volumetrics' `evalVolumetricNEE` page-faults the GPU in ray query compute kernels on NVIDIA drivers (NVBUGS 7020086). The SDK at `c04c1de` makes every lane fetch from a valid coordinate. The submodule stays unmodified; only its pin moves. Port of upstream `d22f9608c`, taken from dev.
- Options: none.
- Commits: the commit that adds this entry.

### Build: NUMOS shaders rebuild after any NUMOS shader change
The `numos_shaders` build step depended only on NUMOS's committed pass table, so after a NUMOS update that changed only `.slang` files an incremental build kept the old SPIR-V. `scripts-common/numos_shaders.py` now writes a depfile listing every file under NUMOS's `shaders/` (and the directories, so added or removed files count), NUMOS's tools, the pass table, the script and slangc, and meson hands it to Ninja.

### Fix: a surface that was layered once no longer stays layered
Decals, particles and blends that add light are kept apart from the solid surfaces, in a structure of their own. A surface that was drawn that way in one frame stayed there for as long as it existed, also when the game drew it solid from the next frame on. First-person parts cannot be hit there as solid surfaces at all, so the picture in a scope that a game first draws while it raises the weapon never appeared, and the painted lens behind it showed instead. Every draw now sorts its surface anew.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: 32-bit indices read as 16-bit in CPU geometry reads
`GeometryBufferData::getIndex32` read only the low 16 bits of each 32-bit index. Meshes with more than 65,535 vertices got wrong opacity micromaps, light conversion centres and ray portals. From dev #118.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: API games report the Remix UI as open during the first-use welcome screen
`remixapi_GetUIState` returns `REMIXAPI_UI_STATE_BASIC` while the first-use welcome screen is shown, so a host that releases the mouse for the Remix menu does so there too. From dev #118.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: a DLSS, Ray Reconstruction or XeSS that cannot start no longer leaves the picture unwritten
A failed start of DLSS or DLSS Ray Reconstruction, which mostly happens when video memory is nearly full, was only written to the log: the runtime kept the empty context, so the final image stayed unwritten on every frame. Both now report a failed start and a failed frame, and the runtime switches once to FSR, then XeSS, then TAA-U, whichever works. The DLSS quality mode is not lowered. The frame that fails shows the rendered image stretched to the output size. There is no new attempt on every frame, because each failed start keeps memory inside NGX. DLSS starts again when the user changes the DLSS preset or restarts the game. The log and both menus say which feature failed, what runs instead, and whether video memory was nearly full. XeSS had the same gap: when it could not start or stopped working, the image was copied unscaled into a corner of the output on every frame. It now switches once to TAA-U in the same way. Port of part of upstream `f664a3e9fc8`; the XeSS part is ours.

### Fix: a DLSS or Ray Reconstruction that cannot start no longer leaves the picture unwritten
A failed start of DLSS or DLSS Ray Reconstruction, which mostly happens when video memory is nearly full, was only written to the log: the runtime kept the empty context, so the final image stayed unwritten on every frame. Both now report a failed start and a failed frame, and the runtime switches once to FSR, then XeSS, then TAA-U, whichever works. The DLSS quality mode is not lowered. The frame that fails shows the rendered image stretched to the output size. There is no new attempt on every frame, because each failed start keeps memory inside NGX. DLSS starts again when the user changes the DLSS preset or restarts the game. The log and both menus say which feature failed, what runs instead, and whether video memory was nearly full. Port of part of upstream `f664a3e9fc8`.
- Options: none.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_upscaler_fallback.cpp`.

### Less CPU time per draw: draw call cache index
A draw that matched a cached BLAS entry exactly before now finds it through a hash index instead of walking its geometry bucket, and the bucket walk itself stops at the bucket's end instead of collecting the whole `equal_range` first. Ported from upstream `da24666752a` (dev #86). The part about D3D9 fixed-function lights is left out: it conflicts with the origin shift of game lights, and hosts on the API never use it. The legacy default opaque material is cached as well, by TheEffeminateKing.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: hangs and crashes after failed GPU submissions, presents and allocations
Out of video memory, several failures left the runtime waiting forever or recording on null handles. Every failed queue submission or fence wait now goes through the GPU crash handling and exits with the crash dialog: a dropped command list never signals its fence or semaphores, so the old path for errors other than device loss could hang later waits. A present that throws discards its half-recorded command list and still signals the frame latency fence, in the regular and the external (API host) presenter, so the next frame does not wait forever. A swap chain that keeps failing to hand out an image is recreated at most three times, then the frame skips its present with a warning. Query pools that cannot be created skip their queries instead of recording on a null pool, a compressed clear allocates its zero buffer before it records barriers on the image, and an allocation that requires dedicated memory (exported or imported memory) keeps that requirement in the out-of-memory retries. Port of part of upstream `1b1c24bf787`; our descriptor set allocation already threw on failure.
- Options: none.
- Commits: the commit that adds this entry.

### Less CPU time in bridge locks and the worker thread pool; 64 queued command buffers
The bridge client's shared command mutex and the IPC writer channel mutex are now a light recursive mutex: one atomic operation to lock and one to unlock when uncontended, and a waiting thread sleeps in `WaitOnAddress`, instead of `std::recursive_mutex` / `std::mutex` bookkeeping on every D3D9 call. Idle thread pool workers check their queue without taking the pool lock, and the counters the scheduler and the workers write sit on separate cache lines. A Vulkan queue may hold 64 submitted command buffers instead of 18, so the CS thread no longer waits on the submit thread while the GPU is busy. Ported from upstream `f99c7ddf3d6`. Upstream's merging of each D3D9 setter's two locked sections into one was already done here (`SetterLock`, which also skips the lock on devices without `D3DCREATE_MULTITHREADED`).
- Options: none.
- Commits: the commit that adds this entry.

### Fix: GPU particle emitters with different particle materials on one draw no longer share a system
Particle systems were keyed by the game draw's material and the particle description only, so USD replacement prims on one draw whose particle materials differ (for example a sky-lit and a plain emitter) shared one system and all rendered with the first emitter's material. The key now also includes the material the particles render with, mixed so that equal hashes cannot cancel, and the system stores the same key, so a spawn context whose emitter was destroyed finds its system again.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: lamp-lit surfaces boil in performance mode
Performance mode's reduced direct light no longer turns off RTXDI's initial visibility ray. With only 2 initial candidates and 1 spatial sample, a lamp hidden behind a wall or inside its shade won the pick on its unshadowed weight, the shadow ray then left the pixel dark, and walls and tables lit by lamps boiled on the Medium and Low presets. It still lowers the sample counts and the bias correction.
- Options: none (`rtx.ptPerformance.reducedDirectLight` keeps its default; its description changed).
- Measured: New Vegas Prospector Saloon, standing still, 1080p at render scale 0.75, Ray Reconstruction, RTX 5080: mean frame-to-frame change of the shown image 0.95 → 0.64 (0.60 with performance mode off); frame rate 131.7 fps both ways (3 alternating 8 s windows each).
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md)

### MathLib matrices are copied, not cast
The camera, the sky rules, the terrain baker and the light debug view passed `Matrix4` values to MathLib by casting them to `float4x4`. `float4x4` is 16-byte aligned and `Matrix4` is not, and clang loads `float4x4` with aligned SSE moves, so the clang-cl build crashed in the light anti-culling frustum on the first world frame in New Vegas. They now go through `toFloat4x4` and `toMatrix4` in `rtx_matrix_helpers.h`, which copy the matrix. MSVC builds were not affected.
- Commits: the commit that adds this entry.

### Fix: upscalers, NRC and frame generation fall back instead of crashing when they fail
Under VRAM pressure or a failing NGX call, several features crashed the game instead of stepping aside. DLSS and DLSS Ray Reconstruction now switch upscaler when their NGX context cannot be created, in the same order as for an unsupported DLSS: FSR, then XeSS, then TAA-U, whichever works (upstream goes straight to TAA-U). They use the display size as render size when NGX cannot report one. NRC switches to SHaRC (or ReSTIR GI where SHaRC is not supported) when its context fails, instead of importance sampling. These fallbacks, the existing one for a DLSS the device does not support, and SHaRC's fallback to ReSTIR GI when its cache cannot be allocated are written to the quality preset layer, which is never saved, instead of the user settings: a short failure such as a VRAM spike no longer turns DLSS or NRC off for good when the user saves the settings later. A fallback lasts until the next start, or until the user changes the DLSS preset in the user menu, which applies that preset's upscaler again; with the DLSS preset on Custom, picking an upscaler there replaces it too. The indirect mode is only in the developer menu, where the fallback blocks an edit like any quality preset value. When the graphics preset switches to Custom, which also happens when the user changes any preset-controlled setting in the user menu, the quality layer's values move into the user settings but fallbacks are dropped, so they are never saved and the failed feature is tried again. The user menu now applies the DLSS preset only when it changes, not on every frame while the menu is open, which wrote DLSS over its fallback so a DLSS that could not start failed every frame. DLSS frame generation turns itself off when a GPU submission fails, with the reason shown where frame generation's status is. NGX feature contexts are only handed out with valid parameters, and NRD and XeSS wait for the GPU to finish before they destroy objects it may still use. A failed Vulkan call or check no longer stops at a breakpoint without a debugger attached, so the error is thrown and handled. Port of part of upstream `1b1c24bf787`.
- Options: none added; the descriptions of `rtx.integrateIndirectMode` (NRC falls back to SHARC) and `rtx.upscalerType` (the fallback order) changed.
- Commits: the commit that adds this entry.

### Option: keep recently changed geometry out of static merged BLASes
A merged BLAS is rebuilt whenever any of its geometry changes. `rtx.splitBlasBucketsByVolatility` keeps geometry refit this frame apart from static geometry, but geometry that changes only every few frames went back into the static buckets on its quiet frames, so each change rebuilt a static bucket and its clutter. With the new option, geometry whose vertex data changed within the last N frames stays in the volatile buckets; a volatile bucket folds back into its static cluster no sooner than N frames after its last build (and only while `rtx.accel.clusterYoungFrames` is above 0), and the fold schedule waits the same N frames, so the full-skip fast path stays on in a static scene meanwhile. The first upload of new geometry does not count (the young-instance clusters already keep new geometry apart). Adapted from upstream `d5e548ac0e0` (`rtx.mergedBlas.separateChangingFrames`, default 30 there), on top of our volatility split rather than as a new bucket key. Not measured yet: needs a scene with geometry that deforms on some frames and not others.
- Options: added `rtx.accel.volatileGeometryFrames` (default 0 = off). Not set by the graphics presets: it changes BLAS build cost, not image quality.
- Commits: the commit that adds this entry.

### Texture streaming: less CPU time per frame, and the budget counts the mips that are really loaded
The streaming pass no longer calls `requestMips` and `scheduleTextureLoad` for textures whose request is unchanged and already queued or uploaded, which is most of them on most frames. Textures keep their asset's mip limits, so the per-frame mip checks do not read the asset, and the low-memory option is read once per pass instead of once per texture. The sampler feedback readback buffer is host-cached, since the CPU copies it out every frame. The budget now sizes the mips the loader actually uploads: at least the asset's minimum mip tail, and with `rtx.lowMemoryGpu` the smallest mips instead of a range shifted by one. Ported from upstream `a3d5ced12ba`; we already sorted by precomputed weights and cached the mip sizes.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: subsurface scattering on first-person view models
Diffusion-profile subsurface scattering did not work on view-model geometry such as first-person hands. Its subsurface rays only looked for opaque world geometry, but view-model instances carry their own instance mask, so every ray missed. The rays now also look for the shaded surface's view-model or player-model mask. View models are also shrunk around the camera by the view-model perspective correction, so their subsurface radius and the probe ray length are now shrunk by the same mean scale. Ported from upstream `fbde127dd16`.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: alpha-tested surfaces keep their subsurface scattering
Subsurface rays (the diffusion-profile disk probes, transmission and single scattering rays) never commit a candidate hit, so they missed every alpha-tested triangle. An alpha-tested subsurface surface lost its subsurface light, while direct lighting still dropped its diffuse lobe for it, so it came out too dark. The rays now treat every hit as opaque. Ported from upstream `a85ca176f64`.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: asset packages with USD layers or unknown entry types
Upstream's newer packager stores USD layers in asset packages as raw files, an entry type the runtime did not know. Looking such an entry up as a texture or buffer hit the "Unknown asset type" assert, and a release build handed out an asset without a type. The lookup now skips entries that are not stored as an image or buffer (raw files and any type this runtime does not know) and logs an error, or a warning with `rtx.automation.suppressAssetLoadingErrors`, so a loose file or an older package can still provide the asset. Port of upstream `7ee7768344d`; its USD resolver side (USDG) is not in Remix Plus.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: crash on map load with Remix Logic graphs on replacements whose meshes were not drawn
A replacement's slots were allocated only when its first mesh was drawn. A graph of a replacement whose meshes were hidden or not drawn yet attached to a slot that did not exist, so the replacement never knew about it: each submission created another graph, and when map teardown freed the replacement, the graph kept a pointer to it. A replacement now allocates every slot when it installs its bucket, before any mesh, light or graph attaches, and its first drawn mesh becomes the root without resetting the slots. Replacements without a mesh root stay on the dynamic path, and a new root gets one more dynamic update, so a graph reset right after it is recovered. A slot count that does not match the bucket is logged once (with the mesh hash) and the draw is skipped. The external-draw and retained-scene replacement paths install the bucket the same way. Port of upstream `5367af62e4c` with the CPU half of its unit test (`test_replacement_graph_lifetime`); the GPU submission half was not ported, it depends on upstream's scene submission API.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: small particles in large world units are no longer dropped
The particle geometry pass dropped every particle under 0.1 authored units, assuming the authored unit is a centimetre. With `rtx.sceneScale` 1 in a game whose unit is a metre that is 10 cm, so snowflakes and raindrops never showed. The guard now drops only degenerate sizes, and the existing screen-space test decides visibility. By penkaty.
- Options: none.
- Commits: the commit that adds this entry.

### Cached legacy default material
`LegacyMaterialData::createDefault` ran once per legacy draw and called eleven setters, each of which re-sanitizes and rehashes the whole material. It now keeps the built material per thread and rebuilds it only when one of the `rtx.legacyMaterial.*` options it reads changes.
- Options: none.
- Measured: Cry of Fear on an RTX 3080 and Ryzen 7 7700X, separate runs in the same scene: render thread 11.8 → 11.4 ms per frame (the function held 6.3% of render-thread samples before).
- Commits: the commit that adds this entry.

### Bindless buffer table: updates follow the changed slots
The bindless buffer table no longer compares every slot with the descriptor sets each frame. The buffer table records the slots it changes, a CPU mirror holds the descriptors and buffer references, and each frame in flight's descriptor set receives only the slots it has not seen yet. A descriptor is now written only when its slot changes, so a registered buffer's backing is pinned: a full-buffer write through the context no longer renames it, and a rename of a pinned buffer logs an error. A material or micromap table written whole therefore reaches the current frame's bindless reads at once. Texture and sampler tables keep their comparison.
- Options: none. `rtx.trackBindlessResourcesOnChange` off still tracks every registered buffer each frame. `rtx.parallelBindlessUpdate` now covers only the texture and sampler tables.
- Measured: pending.
- Commits: the commit that adds this entry.

### Fix: a fallback FSR that cannot start moves on to XeSS, then TAA-U
The DLSS fallback picks FSR when its DLLs are found, but whether FSR starts is known only once it has tried to create its context. Where that failed (a GPU or driver that FFX rejects), the frame rendered at the output resolution with no upscaler. The runtime now remembers that it, not the user, picked FSR, and if FSR then cannot start, the upscaler moves on to XeSS, then TAA-U, with one log line. An FSR the user picked stays, with a warning in the log.
- Options: none.
- Tests: `tests/rtx/unit/test_upscaler_fallback.cpp`.

### Capture says when it cannot write to its folder
When the capture folder is not writable, as in Program Files, a capture ended without files and without a reason. The Remix menu and the log now say so and name the folder.
- Options: none.
- Commits: the commit that adds this entry.

### Saving settings from the menu keeps what you wrote into the file by hand
The menu's save rewrote `rtx.conf` or `user.conf` from the runtime's own options. Comments, DXVK settings (`d3d9.*`, `dxgi.*`), sections for other executables, settings from another Remix version, and hand-written options that the runtime never saves by itself (such as `rtx.isReflexEnabled`) were deleted. Saving now only changes the lines of settings that changed, and says in the log when the file cannot be written. A bad entry in a texture hash list no longer stops the game from starting: it is skipped with a line in the log.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixConfig.md](../documentation/RemixConfig.md)

### Remix API: `SetConfigVariable` rejects bad values and keeps early ones
A malformed value set through the API could end the process or set the option to 0, and values set before start-up were dropped without an error. Bad values are now refused, early values are applied once the config files have loaded, and a value set from another thread is no longer lost when the render thread applies options at that moment.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Replacement meshes use less video memory
A static USD mesh with several materials is drawn as one part per material, and every part copied all vertices of the mesh to video memory. The parts now share one copy. Skinned USD meshes were kept in video memory for as long as the mod was loaded. They now stay in system memory, with a copy in video memory only while the mesh is drawn.
- Options: none. The picture does not change, so it is always on.
- Measured: not yet. A static mesh saves (parts − 1) × the size of its vertices. A skinned mesh saves its indices always, and its vertices while it is not in the scene.
- Commits: the commit that adds this entry.

### Fix: mirrored copies of a PointInstancer are no longer inside out
The front of a triangle was decided once for all copies of an instancer, from the instancer's own place in the scene. Copies that the USD stage mirrors, by a negative scale on the copies, the PointInstancer or one of its parents, showed their inside: hollow, black objects unless their mesh was double-sided. Each copy now gets its own facing, as it already did with `rtx.enableReplacementInstancerMeshRendering` off. Instance lists of the Remix API keep the facing of their base transform.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Fix: baked terrain no longer converts sRGB replacement textures twice
The terrain baker read a replacement texture with an sRGB format through the texture hardware's colour conversion and stored the result in the terrain textures, which the renderer converts again when a ray hits the terrain. Such a texture was baked too dark. Colour and emissive replacement textures are now baked without the first conversion, so they look the same as with a plain format.
- Affects: terrain textures (`rtx.terrainTextures`) with a replacement material, while the terrain baker is on. Found by reading the code, not measured in a game.
- Options: none. `rtx.linearizeSrgbTextures = False` keeps the old behaviour.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_texture_srgb_formats.cpp` covers the formats, not the bake.
- Docs: [TerrainSystem.md](../documentation/TerrainSystem.md)

### Fix: replaced surfaces in the first scene frame are no longer too dark
A replacement texture with an sRGB format could look far too dark, near and far, for as long as its object stayed in the scene. This affects any mod whose replaced surface is in the first scene frame, or first appears while its texture is still loading. For each material the runtime notes whether the texture hardware already converts the colour, and it read that from the loaded image. Without an image yet the note was wrong. An object that is kept from frame to frame is not built again when the image arrives, so its colour was converted twice from then on. The note now comes from the texture file's format, which is known before the image is loaded.
- Affects: D3D9 games with such a mod, because the runtime always keeps unchanged D3D9 objects from frame to frame and no option turns that off, and Remix API hosts whose material textures come from files. Emissive textures, and transmittance textures that follow the albedo, had the same fault. Objects first drawn after their texture was loaded were right.
- Options: none. `rtx.linearizeSrgbTextures = False` still leaves every conversion to the shader.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_texture_srgb_formats.cpp`.

### Clouds cost little where nothing can see them, and Legacy haze gets a composition shader of its own
The cloud march and rebuild ran their whole setup for every group of pixels, also where all of them are walls or ground in front of the cloud layers. Such groups are now written empty first, at every march rate. The composition with a sky provider held the code of both hazes, and Legacy paid for the registers of the one it does not use. Legacy now has a small variant, which takes over once it is compiled.
- Options: none added. Preset-independent: the same picture.
- Measured for the clouds in another game: 0.33 ms for the two passes in a closed room before the change, at 1280x800 on an RTX 5080 laptop. Not measured in this line yet.
- Commits: the commit that adds this entry, NUMOS e1b4dbc.

### Fix: two levels of the cloud shadow maps were never baked again with a fast day
The finest level that was out of date always went first. With a day of 48 minutes at 60 fps the finest levels are due again before the others have had their turn, so the two widest levels of the horizon map kept the sun of the first frame. The level that is due the longest now goes first, and the wider levels wait for a longer turn of the sun, up to `rtx.atmosphere.cloudShadowMapMaxLagDegrees`.
- Behavior change: the wider levels follow the sun in steps of up to 0.25 degrees instead of 0.1. Preset-independent: the finest level keeps its step.
- Commits: the commit that adds this entry, NUMOS 4719c4f.

### Fix: hitches of 10 to 50 ms while NVIDIA Reflex waited for the driver
Every frame waits for the driver's Reflex signal, for at most half a second. While another program or the driver itself held the kernel driver, the signal came late, although the graphics card had nothing left to do. In a trace of 7 seconds on the test laptop 10 waits took 9 to 49 ms instead of 3. The wait now ends soon after its usual time.
- Options: none added. `rtx.reflexMode` works as before.
- Measured before the change in Fallout: New Vegas on an RTX 5080 laptop, one view, three rounds of 18 s each: frames of more than twice the usual time 14 with Reflex on, 1 with it off. 63.1 fps with it on, 65.8 with it off.
- Commits: the commit that adds this entry.
- Docs: [FrameRateLimit.md](../documentation/FrameRateLimit.md), "A late answer from Reflex".

### Skinned and captured objects keep their geometry when only their material changes
The geometry of an object that is skinned, captured or updated in place belongs to that object alone, but its material was still part of what identified it. An object whose material changed, for example with a fading colour, got new geometry, a new acceleration structure and new opacity micromaps each time. It now keeps them. The structure is built again only when the change turns the object from solid to see-through or back.
- Commits: the commit that adds this entry.

### Fix: opacity micromap overflows, refits with micromaps, and draws without geometry
Several crash causes under VRAM pressure and on unusual input. A per-geometry (dynamic) BLAS that has an opacity micromap bound before or after a refit is now fully built instead, because refitting a BLAS with micromaps caused sporadic device loss; animated alpha-tested meshes with micromaps therefore build instead of refitting. A micromap's subdivision level is lowered (with a one-time warning) until its micro-triangle count fits in 32 bits, which also keeps its per-triangle data offsets and its micromap buffer size within 32 bits; the triangle array and index buffer sizes are computed in 64 bits. Very large meshes no longer overflow them. A draw without positions or vertices is checked before it changes its cached geometry, is dropped with an error instead of reaching ray tracing, and a cache entry created for it is removed again. Terrain baking skips a material whose albedo texture has no image yet. Port of part of upstream `1b1c24bf787`. Not taken: upstream's BLAS-to-micromap pins and their cache bookkeeping, which `rtx.ommHoldBoundMicromaps` and `rtx.mergedBlasNoRefitOfOmmBlas` already cover in our accel manager, and its dynamic BLAS tracking in the unchanged-scene path, which `rtx.trackDynamicBlasOnChange` covers.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: two use-after-free cases in the scene and BLAS lifetimes
Turning the view model on or off cleared the scene at once, while the GPU could still be rendering the earlier frames with resources no command list keeps alive, such as the bindless textures. The option now only requests the clear, which runs right after the option update with a flush and a wait for the GPU, before the next frame. A geometry entry that ages out of the cache now hands its dynamic BLAS and its micromaps to the current command list: with `rtx.trackDynamicBlasOnChange` off, no command list after the entry's last frame held them, while the next frame could still trace that frame's TLAS. This covers both the D3D9 draw call cache and the Remix API's retained geometry (freed after `rtx.numFramesToKeepGeometryData` unused frames, or at the frame after a scene clear). Port of upstream `715255f3170`; its other part, tracking the pooled BLASes on frames without instances, comes with the change that clears the acceleration structures on those frames (branch `port/20261210-bucket-cache-v2`).
- Options: none.
- Commits: the commit that adds this entry.

### Fix: copies of point instancers no longer use up the NEE cache's triangle numbers
The NEE cache samples glowing triangles by a number, and there are 134,217,727 of them. Every copy of a point instancer took numbers for all its triangles, so a large field of plants could leave lamps and signs elsewhere in the scene without any, and their light got noisier. Copies whose material emits no light take no numbers now.
- Commits: the commit that adds this entry.

## 2026-12-23

### Point instancers out of range cost nothing on the GPU
The culling pass hides every copy of a point instancer beyond `rtx.pointInstancer.cullingRadius`, but each hidden copy still had a surface record, a material record and an acceleration structure entry, written again every frame. An instancer whose copies are all out of range is now left out as a whole. It leaves at 1.10 times the radius and returns at 1.05 times, decided with the camera position of the same frame, so the picture is the same also after a camera jump. Instancers from the Remix API are only left out with `rtx.pointInstancer.cullHostInstancers`.
- Options: added `rtx.pointInstancer.skipFarInstancers` (default on).
- Measured in a build of the main branch: a field of 1,079,750 copies in 1,234 instancers with a culling radius that leaves about a fifth of them: 1,079,756 → 218,756 surfaces, GPU 8.2 → 6.3 ms. The two pictures match (mean difference 0.11 of 255). One run each on an RTX 5080, with other programs running.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_slot_ranges.cpp`.

### Scenes with more than two million surfaces are safe
A frame can have 2,097,150 surfaces, and every copy of a point instancer counts as one. Past that, surface numbers used to run over: ordinary objects placed after a large instancer took the number of another surface, or the one that means "none". Now ordinary objects come first, and the point instancers share what they leave. When not all fit, the farthest instancers are left out as a whole, and only an instancer that is too large on its own loses some of its copies. The log says how many copies are missing, and again when the number changes. The triangle numbers of the NEE cache stop at their own limit of 134 million instead of running over, so triangles past it are not cached as lights.
- Options: none.
- Measured in a build of the main branch: 3,208,400 copies in 1,234 instancers render without a device loss. The log names 1,128,400 copies as left out, and the render thread takes 4.7 ms per frame.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_slot_ranges.cpp`.

### The CPU cost of point instancers follows their number, not the number of copies
Every copy of a point instancer has a slot in the surface table, and the render thread went through all of them several times a frame: to build and compare the surface, material, core material and opacity tables, to refresh the parts the GPU writes, and to copy the transforms. A scene of a million small rocks spent most of its frame there. The tables now keep one entry per instancer, compare whole ranges and upload only what changed, so a frame in which the instancers stay as they are does no work per copy. The data on the GPU is the same. Transforms from the Remix API are still compared once per frame, because the host sends a new list with every draw. The performance overlay and the ray views read the new tables too.
- Options: none added. `rtx.incrementalSurfaceUpload`, `rtx.incrementalSurfaceMaterialUpload` and `rtx.pointInstancer.skipUnchangedUploads` turned off upload everything again each frame, and `rtx.accelIncrementalSelfCheckFrames` checks the new tables against ones built slot by slot.
- Measured in a build of the main branch: 1,079,750 copies in 1,234 instancers, moving camera: render thread 158.7 → 3.6 ms per frame, GPU 11.3 → 8.2 ms. The self-checks found no difference. One run each on an RTX 5080, with other programs running.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_slot_ranges.cpp`.

### Fix: a rare crash when options change while the game runs
The presenting thread and the render thread both look for changed options, to prepare the shaders for them. Both took and cleared the list of changed names without a lock, while a third place filled it. A game or plugin that changes options all the time, such as those of the sky, could crash with a damaged heap. The list, its counter and the shader preparation now have a lock.
- Options: none.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_rtx_option.cpp`.

## 2026-12-22

### Fix: "Ignore Alpha Channel" makes cutouts solid
The category on an instance or on a replacement mesh (`remix_category:ignore_alpha_channel`) only switched the object's opacity micromap off: the texture still cut holes, and rays read it on every hit. Textures in `rtx.ignoreAlphaOnTextures` looked solid but were traced as cutouts too. Both are fully opaque geometry now, for alpha-tested and for standard alpha-blended surfaces. Decals, particles and materials with an alpha state of their own are unchanged.
- Options: none.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_alpha_state.cpp`.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md)

### Fix: an opacity micromap that can never fit the budget no longer pushes out others
A mesh whose micromap needs more memory than the whole micromap budget at its lowest useful level stayed in the bake queue for good. Every frame it asked for memory, and every refusal evicted micromaps that had not been used for 900 frames. It now gets the lower level of the size cap and is rejected once.
- Options: none.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_omm_coverage_rules.cpp`.

### Specular level from the normal map's alpha
Skyrim and many Direct3D 9 games keep the strength of the highlights in the alpha of the normal map. A material that gives its own reflectance through the Remix API can now say so, and Remix multiplies the reflectance by that alpha at every texel. It needs no extra texture.
- API: `remixapi_MaterialInfoDielectricSpecularEXT` revision 3, `REMIXAPI_DIELECTRIC_SPECULAR_FLAG_LEVEL_IN_NORMAL_ALPHA`.
- Options: none. Materials without the flag are unchanged.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Fix: a shader compile or a capture no longer waits forever for a sleeping worker thread
The thread pool that finishes ray tracing pipelines and writes a capture's buffers and textures woke a worker before it counted the new task. A worker that looked in between saw no work and slept again, so the task stayed in the queue until another one was scheduled. When none followed, the last compile of a start, a frame that needed the pipeline, a quit or a capture waited forever. The task is now counted first.
- Options: none.
- Measured: with one task at a time, 3 of 41 to 788 tasks were not started within a second before (Wine, 1 and 8 workers, idle and busy processor), 0 of 9.9 million after.
- Commits: the commit that adds this entry.
- Tests: `tests/rtx/unit/test_util_threadpool.cpp`.

### Ray tracing shaders run in smaller groups on AMD GPUs
AMD's compilers let a compute shader that traces rays run in groups of 32 threads, unless the shader works on whole groups. The diagnostic counters of the software micromaps, the light sampling statistics and performance mode did, so the G-buffer, direct light and indirect light shaders ran in groups of 64, although the counters are off. The counters now add for each thread, and both of AMD's compilers choose 32 for these shaders by themselves.
- Measured: compiler statistics only, not yet run in a game. On RADV (RDNA2), the SHaRC query kernel goes from 900 to 107 spilled scalar registers and its estimated run time falls by 10 %. Over six ray tracing kernels the estimate falls by 10 to 14 %. AMD's own compiler (RX 9070) also changes from 64 to 32 in all six. NVIDIA GPUs always use 32.
- Behavior change: the `wavesMixedSunLocalPct` and `wavesSameLightPct` numbers of the `[LightSamplingStats]` log line appear only while `rtx.frameFeatures.validate` is on too. All other numbers stay.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [ShaderVariants.md](ShaderVariants.md)

### Performance overlay
An overlay on top of the game shows the frame rate, a graph of the last 10 seconds with the slowest frame, the graphics card's time per frame and the video memory in use and free, without an open menu. With frame generation on, it names the rendered and the shown frame rate. A longer version lists the most expensive GPU passes under plain names. It works for D3D9 games and API games, on every card. Alt + F or a checkbox shows it, in the new first section of the Rendering tab and on the General tab of the player menu.
- Cost: nothing while off. The pass list uses the timestamps that the runtime already takes in every 30th frame for the `[Perf]` line, so the overlay adds no GPU timer. Not measured in a game yet.
- Options: added `rtx.perfOverlay.enable` (default off), `rtx.perfOverlay.hotkey` (Alt + F), `rtx.perfOverlay.corner` (top left), `rtx.perfOverlay.scale` (1) and `rtx.perfOverlay.showPasses` (off). No graphics preset sets them, because they do not change the picture.
- Commits: the commit that adds this entry.
- Docs: [PerformanceTools.md](../documentation/PerformanceTools.md)
- Tests: `tests/rtx/unit/test_perf_overlay.cpp`.

### Ray views
The developer menu can replace the picture with colors that show where rays are expensive and why, for players who look for what costs frame rate and for mod authors who look for the mesh or texture behind it. The views are in the first section of the Rendering tab, with a legend over the picture, in D3D9 games and API games.
- Ray Cost: how long the graphics card works on the ray of each pixel, as a heat map with a scale. It needs `VK_KHR_shader_clock`, which the runtime now enables where the driver has it. On other cards the menu says that this view does not work there.
- Cutout Stops: how often a ray has to stop at a cutout to look for a hole in its texture. Cutouts with an opacity micromap are blue, cutouts without one are orange, and the menu says what to do about them.
- Kind of Tree: whether each mesh shares its acceleration structure with others, has its own, is placed several times, or counts as moving, each in its own color with its share of the picture.
- Boxes on the Way of a Ray: a button that counts how many boxes of trees and placements the camera's rays pass through, and how many the camera is inside of, with a small picture and a `[RayBoxes]` log line. It counts once for each press.
- Write the Boxes to a File: a table of every box with its place, kind, triangle count and mesh hash, as `remix-ray-boxes-<date>-<time>.csv` in the log folder, for comparing how meshes are grouped without a graphics card.
- The `[AccelSpatial]` log line names the same numbers. Its overlap number is gone: it compared the merged boxes with the size of the whole world, so it stayed low however much they overlapped around the camera.
- Slow Frames: a switch for the detailed performance log, which has a new `[SpikeRest]` line after each `[Spike]` line. It says where the time of a slow frame went that no measured part covers: building shaders, waiting for the graphics card, a present or a lock, taking in the game's draws, or the game's own work.
- Cost: nothing while off. A compute pass of its own traces the camera rays again, so no path tracing shader changed. Not measured or seen in a game yet.
- Options: added `rtx.rayViews.view` (default 0, off), `rtx.rayViews.bounce` (off) and `rtx.rayViews.boxListFrame` (0, off). None of them is saved, and no graphics preset sets them.
- Commits: the commit that adds this entry.
- Docs: [PerformanceTools.md](../documentation/PerformanceTools.md)
- Tests: `tests/rtx/unit/test_ray_views.cpp`, `tests/rtx/unit/test_frame_time.cpp`.

### Less GPU work for indirect light, decals and RTXDI on GPUs without Ray Reconstruction
- With `rtx.displacement.enableIndirectHit` off, the default, the rays of indirect light still marched the relief of the displaced surfaces they hit wherever the SHaRC passes run as ray query kernels: always on AMD and Intel, and in the inline SHaRC update on NVIDIA. Those hits now skip the march there too. Blurry reflections of displaced surfaces lose the relief on AMD and Intel, as the option's text says, and the cached bounce light of displaced surfaces can differ slightly on every GPU.
- With NRD as the denoiser, RTXDI compared the light of this frame with the last one in every frame, with a shadow ray per 3x3 pixels, although nothing read the result by default. The gradients and their memory (28 MiB at 1280x720) now exist only while the denoiser confidence or the lighting validation of ReSTIR GI is on.
- The decal pass is skipped without decals or particles, and its walk drops hits of the other kind before it evaluates their material.
- `rtx.enableUnorderedResolveInIndirectRays` is off at Medium and Low, but the ray query SHaRC kernels, which AMD and Intel GPUs run, still carried the code that resolves particles along indirect rays. They now compile it out, and an `unordered` twin with it is bound while the option is on. The idea comes from Matheus2250 (public PR #163). The query kernels also got the `layers` twins that the update kernels have, so without layered materials they no longer carry that code either.
- The SCCR shell march (`rtx.displacement.shell.enable`, off by default) is compiled out of the displaced G-buffer kernels of the default feature set. A `relief` twin with it is bound while the option is on.
- A new option runs a small pass before the SHaRC query that finishes the pixels whose indirect ray ends in the sky or in a valid cache cell, and the full shader then runs for the other pixels only. The picture stays the same. It works where the query runs as a compute shader, as on GPUs other than NVIDIA.
- AMD drivers choose whether a compute shader runs in waves of 32 or 64 threads. A new option requires a size for the compute shaders that trace rays.
- Options: added `rtx.rayQueryWaveSize` (default 0, the driver chooses; restart required) and `rtx.integrateIndirect.splitSharcQuery` (default off).
- Measured: not yet.
- Commits: e15abf19a73, 5189007fd59, de393767b61, 85709ac37b7, d3254b795a9, e37d229ca72, 6d6313bdceb, 94454601585, a6da2259f39, a7077fc415c, 78a91e69c04.
- Docs: [SharcRadianceCache.md](../documentation/SharcRadianceCache.md), [ShaderVariants.md](ShaderVariants.md)
- Tests: `tests/rtx/unit/test_wave_size_choice.cpp`, `tests/rtx/unit/test_indirect_split.cpp`.

### Fixes from the public trunk
Seven fixes that landed on the public trunk, brought to this line without its other changes.
- Glass, water and mirrors in front of the sky were too bright: a reflection or refraction ray that left the scene added the light the pixel already held a second time.
- API lights: a light that a replacement hid, or that was not drawn for a while, kept its old place in the light buffer and could be written past its end when it came back, which could crash. A light destroyed and created again in one frame no longer disappears.
- A replacement texture that fails to load no longer stops the loader threads, which left every later texture blurry until a restart. A texture whose mips could not be read keeps the ones it has.
- A mesh replaced by a mod and drawn every frame through the API is drawn again, and a draw whose replacement went away starts over.
- The Remix menu's texture list is locked: it was changed from several threads and could crash while a save loaded.
- A light with a NaN value is refused, and a buffer or image that finds no video memory no longer leaves its Vulkan object behind.
- Options: none.
- Commits: 673ddd44e77, 700deb47fca, 86925c83ffd, ac8a93b2c87, af936e50ba2, 55e362b481e, a0beb10a80d.

## 2026-12-21

### Opacity micromaps: waiting requests are no longer thrown away
The idle trim deleted micromap requests that had only waited too long for their bake, and most of the surfaces that wanted them never asked again. In four player logs each run lost 3,700 to 5,100 requests this way while about 500 micromaps were baked. The picture does not change; more foliage gets a micromap over time.
- The trim and the eviction under memory pressure now only look at micromaps that hold memory. An unfinished bake that made no progress for the whole idle time gives its memory back and keeps its place in the queue.
- A request shared by several surfaces ends only with the surface it is baked from, no longer with any of them. The others are then found and asked again, 1,024 surfaces per frame. Failed or rejected micromaps are not asked for again.
- Surfaces of retained Remix API scenes that ask again get the updates their bake needs. Before, the bake dropped them as idle.
- Log: `[OmmChurn]` has `requestsDropped`, `bakesRestarted` and "dropped while queued", `[OmmCache]` has the requests waiting without memory and the longest wait, and the trim line counts the queued requests it kept.
- Commits: see the branch `fix/20261221-keep-queued-micromaps`.

### Timing tests notice a moving camera, and a second test measures frame cost
The sky and haze timing test holds the game's input for minutes, and in four tester logs Fallout 4's idle camera started after about two of them and circled the player, so the later steps measured another view. Both tests now watch the camera, mark every step it was away in, and ask for another run in plain words. A new "Run frame cost test (about 6 minutes)" button in the user menu (General tab, "Timing Tests") measures Frame Generation, first-hit shadow rays, solid cutouts for indirect light, light cache blocks of 16 and 8 pixels, cutout maps not used, and cutouts hidden, each against baseline steps beside it.
- The start waits until the camera has been still for 2 s, and gives the game its input back when the camera keeps moving by itself.
- The game value `__remix.timing_test.running` is `1` while a test runs, so a plugin can hold the game's idle camera back.
- Log: `[FrameCostTest]` lines with every GPU stage and a `result:` line per change; both tests log the median frame time and the camera direction, and the CSV has new columns after `weather_changed`. A change that can do nothing on the player's settings says `NO EFFECT` and why.
- The frame cost test keeps baked cutout maps from being deleted while two of its steps do not use them. The steps and the order of the sky and haze test are unchanged.
- No new options.
- Commits: see the branch `feat/20261221-frame-cost-test`.
- Docs: [SkyHazeTimingTest.md](../documentation/SkyHazeTimingTest.md)

### Haze v3 cloud fog shortcut and sky fog lookup table (off by default)
NUMOS's two new haze speed-ups are wired into the composite, so they can be measured in game. The cloud fog shortcut lets a cloud far above the fog take the sky's fog instead of working its own out again (the fog light table already does this), and the sky fog lookup table works out the distant fog over the sky once a frame for a grid of directions and looks it up per pixel.
- Options: added `rtx.atmosphere.hazeCloudFogShortcut` (default off), `rtx.atmosphere.hazeSkyFogLut` (default off), `rtx.atmosphere.hazeSkyFogLutSize` (512) and `rtx.atmosphere.hazeSkyFogLutCheck` (a test, off). Menu: Atmosphere > Haze > Haze renderer has "Cloud Fog Shortcut (Faster)", "Sky Fog Lookup Table (Faster)". Not set by the graphics presets while they are measured.
- Six new composite variants (`composite_sky_provider_cfs`, `_sfl`, `_cfs_sfl` and the same three with `_haze_tables`) build `ATMOSPHERE_HAZE_CLOUD_FOG_SHORTCUT` and read the lookup table (composite binding 103). They run only while NUMOS publishes the feature, and the options stay held back (`[NUMOS]` log line) until their variant and NUMOS passes (`haze_v3_sky_fog_lut`, `haze_v3_sky_fog_check`, both optional) are compiled. With both off every shader compiles as before.
- The startup prewarm now also compiles the composite variant the configured haze options run with, so a config that turns on `hazeFogLightTable`, `hazeRollNoiseTexture`, `hazeCloudFogShortcut` or `hazeSkyFogLut` has it ready with the first frames (`composite_sky_provider_haze_tables` was compiled during play before). An option turned on later still compiles its variant in the background.
- Measured (NUMOS viewer, 1080p, composite time, busy GPU, rough): fog with the fog light table off 4.9 -> 1.9 ms with both, haze 5.3 -> 2.5 ms; with the table on 3.0 -> 1.9 ms. The lookup table pass takes about 0.1 ms.
- The sky and haze timing test has two more steps for them.
- Fixed in the timing test: the DLSS mode was logged as "Invalid" with ray reconstruction on; the time of day was always 12.00 (it now follows the sun the game sets, and the sun's angles are logged too); the restore compared options the game and its weather write while the test runs, reported them as "still differed" and could put back an old sun position. It now restores only what the test set, and names any option that does not come back.
- The timing test now says when the weather changed while it ran: on the step's line, in the CSV (`weather_changed`), in the last log line and in the menu.
- Commits: 49ce49cf085, 702620f5548 (NUMOS fde3157 on `perf/20261221-haze-numos-int3`).
- Docs: [SkyHazeTimingTest.md](../documentation/SkyHazeTimingTest.md)

### Sky and haze timing test in the user menu
A button in the user menu (General tab, "Sky and Haze Timing Test", shown while NUMOS draws the sky) measures the sky, clouds and haze on the player's machine for ten fixed settings, so testers can send per-stage timings without editing any config. It holds the game's input while it runs (about 4 minutes), Esc cancels, and the player's settings come back exactly afterwards; no .conf file is written.
- Steps: the player's settings, the planned haze settings (6 px / 160 slices, sun shadow map, sky light cells, far sun interval 2, thin-fog skip, per-pixel sun glow), then + fog light table, + stored fog pattern, + smoothed sky cells, step 5 + cloud fog shortcut + sky fog lookup table, the planned settings + cloud fog shortcut + sky fog lookup table, step 5 + half-rate clouds, step 5 + haze light every other frame, and the player's settings again.
- Per step: wait for its shaders, 3 s warm-up, 5 s frame time without GPU timestamps, then 8 s of per-stage GPU time with serialized timestamps and split atmosphere stages. The log gets `[SkyHazeTest]` lines (frame time average and 95th percentile, GPU total, the sky/haze, cloud and haze sums, every NUMOS stage, resolution, upscaler and mode, weather, time of day, camera) and one `[SkyHazeTestCsv]` row per step for a spreadsheet.
- `RtxNumos::optionsHeldBack` reports options held back while their shaders compile, so a step waits for them.
- No new options.
- Commits: see the branch `perf/20261221-haze-numos-int2`.
- Docs: [SkyHazeTimingTest.md](../documentation/SkyHazeTimingTest.md)

### Clouds: half-rate march and a free clear-sky skip; haze: lit medium and distant air spread over frames (all off)
NUMOS 37a1ae1 -> bf4c2af merges three reviewed speed-up branches. The clear-sky cloud skip is always on and changes no pixel; every other new option is off by default, so with defaults the picture is the 2026-12-21 build's.
- Clouds: in clear weather the cloud screen passes, the denoise, the cloud dome and its sky-light LUT stop after two frames that only rewrite their clear values (0.33 -> 0 ms at 1080p, 0.54 -> 0 ms at 1440p, NUMOS viewer, RTX 5080, byte-identical renders).
- Clouds: `rtx.atmosphere.cloudMarchRate` 4 (Half) marches every other pixel in a checkerboard each frame, 46-54 % of the full-rate cloud screen pass (Overcast at 1280x720: 3.87 -> 1.80 ms), a little coarser while turning. `rtx.atmosphere.cloudMarchHalfAuto` lets Auto take it where it would otherwise march at full rate (DLSS Balanced and Performance, native 510-719 lines). Both off; they need an in-game look.
- Haze: with the fog light table on, a cloud far above the fog takes the sky's fog, computed once per sky pixel (composite -0.11 to -0.12 ms in fog, 1080p). Only `composite_sky_provider_haze_tables` changes (+7.5 KB SPIR-V).
- Haze: `rtx.atmosphere.hazeLitMediumInterval` 2 lights every other haze slice every other frame (lit medium -0.13 / -0.28 ms at 6 px / 160 slices, -0.60 / -1.02 ms at 4 px / 256, for +220 MB at 6 / 160). `rtx.atmosphere.aerialPerspectiveFarLutInterval` 2-4 spreads the distant air's light over frames (-0.10 / -0.15 ms). Both off; the far LUT interval has an open defect in very fast sunrises.
- The ten new NUMOS passes are optional: each option stays at its old value, with one `[NUMOS]` log line, until its pipelines are compiled. The five half-march passes (about 4 s together) are prewarmed only when the half march is configured; the five `_interval` passes are not prewarmed.
- Menu: Atmosphere > Clouds "March Rate" and the user menu's "Cloud Resolution" have Half, Clouds has "Auto Uses Half Rate With Coarse Upscaling", Haze renderer has "Light Half the Haze Slices per Frame" and "Distant Air Light Updated".
- New NUMOS passes shipped in `numos/spirv` (69 in all): `cloud_render_march_half`, `cloud_render_march_half_fast`, `cloud_render_rebuild_half`, `cloud_render_fallback_half`, `cloud_render_fallback_half_fast`, `haze_v3_lit_medium_interval`, `haze_v3_lit_medium_roll_interval`, `haze_v3_lit_medium_table_interval`, `haze_v3_lit_medium_table_roll_interval`, `aerial_perspective_far_interval`.
- Options: added `rtx.atmosphere.cloudMarchHalfAuto` (off), `rtx.atmosphere.hazeLitMediumInterval` (1), `rtx.atmosphere.aerialPerspectiveFarLutInterval` (1); `rtx.atmosphere.cloudMarchRate` takes 4. Not set by the graphics presets: each needs an in-game look first.
- Commits: see the branch `perf/20261221-haze-numos-int2` (NUMOS `perf/20261221-haze-numos-int2`, bf4c2af).
- Docs: NUMOS docs/cloud-temporal-filter.md and docs/aerial-perspective-v2.md, [RtxOptions.md](../RtxOptions.md)

### Haze v3: fog light table, stored rolling fog noise, sky cell smoothing (all off); distant fog no longer black from high up
Three more optional ways to make NUMOS haze v3 cheaper, and a fix for the far fog seen from high above the ground. Every new option is off by default; with them off the picture is the 2026-12-20 build's except where the fix applies.
- Fog light table: the fog's sky light and the light it passes around inside itself are worked out once a frame per height and looked up by the lit medium and the composite's far fog, within 0.5 % of the full model (NUMOS check at 32768 points, every preset, sun -5 to 60 degrees, camera -50 m to 2 km).
- Rolling fog noise from a baked 256^3 R8 volume (16 MB) instead of hashed gradient noise: the same kind of wisps, not the same wisps; the pattern repeats every 32 wisp sizes.
- Sky visibility cells smoothed over their 3x3 neighbours (edge-aware) before the upsample, which removes the coarse blotches under roofs with 12 px cells.
- Fix: the aerial perspective's exponential column overflowed for rays going down through more than about 87 fog scale heights, so the far fog went black from about 2 km up in clear weather and 5 km in fog. With the fix, normal camera heights differ by at most one 8-bit level on a few dozen pixels (NUMOS viewer, ten scenes).
- The composite reads the table and noise volume only in a new variant, `composite_sky_provider_haze_tables`, which runs while NUMOS publishes either and once its pipeline is compiled (not prewarmed). Ray tracing shaders and raster particles keep the full model and hashed noise.
- The seven new NUMOS passes are optional: the sky never waits for them, and each option stays off (one `[NUMOS]` log line) until its pipelines are compiled. The test-only `haze_v3_fog_light_table_check` (about 10-18 s to compile) is not prewarmed.
- New NUMOS passes shipped in `numos/spirv`: `haze_v3_fog_light_table`, `haze_v3_fog_light_table_check`, `haze_v3_lit_medium_table`, `haze_v3_lit_medium_roll`, `haze_v3_lit_medium_table_roll`, `haze_v3_roll_noise_bake`, `haze_v3_sky_cell_filter`.
- Menu: Atmosphere > Haze > Haze renderer has "Look Up the Fog's Sky Light (Faster)" and "Log Look-Up Differences (Testing)", Rolling fog has "Wisps From a Stored Pattern (Faster, 16 MB)", Sun shadows has "Smooth Sky Light Between Cells".
- Options: added `rtx.atmosphere.hazeFogLightTable` (off), `rtx.atmosphere.hazeFogLightTableCheck` (off, a test), `rtx.atmosphere.hazeRollNoiseTexture` (off), `rtx.atmosphere.hazeSkyVisibilityCellFilter` (off). Not set by the graphics presets yet: each needs an in-game look first.
- Measured: not yet in game. NUMOS viewer (RTX 5080, 1080p): lit medium 5.7-5.9 -> 1.8-2.3 ms at 4 px / 256 slices and 1.6 -> 0.5-0.6 ms at 6 / 160 with the table, far fog in the composite 1.4-1.8 -> 0.94 ms in fog; rolling fog noise volume -1.9 to -2.2 ms (4/256) and -0.5 to -1.0 ms (6/160) in the lit medium; cell smoothing 0.03 ms.
- Commits: see the branch `perf/20261221-haze-numos-int` (NUMOS `perf/20261221-haze-numos-int`, 37a1ae1).
- Docs: NUMOS docs/aerial-perspective-v2.md, [RtxOptions.md](../RtxOptions.md)

## 2026-12-20

### Haze v3: fewer froxel rays, a sun shadow map, the sun's glow per pixel (all off)
NUMOS haze v3 gets optional ways to make the near-field haze cheaper, so larger and cheaper froxel grids can be tried without the halo around the sun breaking into squares. Every option is off by default and the picture at the defaults is unchanged (byte-identical renders of ten test scenes in the NUMOS viewer). NUMOS also no longer skips the hidden froxels on a frame that did not trace the hidden depth (Scene Shadows and Local Light Shadows both off), which left the near-field haze nearly empty there.
- The sun's glow per pixel: the sun's forward-scattering lobe is applied with each pixel's own direction instead of the froxel column's centre. The haze v3 near-field volume is then twice as deep and is read only through NUMOS's shader helpers; the raster host particles now read it with `hazeIntegratedRead`, and the runtime tells NUMOS so (`FrameInputs::hostReadsSunLobe`).
- Sun shadows in the haze from a shadow map traced from the sun over several frames (four cascades around the camera) instead of one ray per froxel, with a compare mode that logs where the two differ.
- Sky visibility on its own coarser cell grid, far-field sun checks spread over several frames, an early-out for the rolling fog's noise in thin fog, and two grid options (the depth up to which slices are evenly thin, and a cap on the grid's columns).
- New NUMOS passes the runtime builds and ships in `numos/spirv`: `haze_v3_sun_map`, `haze_v3_sky_visibility`, `haze_v3_far_sun_interval`, `aerial_perspective_froxel_filter_sky_upsample`, `aerial_perspective_froxel_lighting_traced_sunmap`. With `rtx.profile.splitAtmosphereStages`, `[PerfGpu]` lists them as `NumosHazeV3SunMap` and `NumosHazeV3SkyVisibility`.
- Menu: Atmosphere > Haze > Haze renderer has "Smooth Sun Glow Per Pixel", Rolling fog has "Skip Wisps Where the Fog Is Very Thin"; Sun shadows has "Distant Shadow Check per Column", "Sun Shadows in Haze" (traced per froxel / shadow map / shadow map on large haze grids / compare) with a sentence saying which is in use, the shadow map's size, frames, reads per spot and near-camera ray distance, and "Sky Light Check Cell Size" / "Depth Slices"; Quality has "Evenly Thin Slices Up To" and "Most Grid Columns Across the Screen".
- Options: added `rtx.atmosphere.hazeSunPhasePerPixel` (off), `rtx.atmosphere.hazeSunShadowMap` (0, rays), `rtx.atmosphere.hazeSunShadowMapResolution` (1024), `rtx.atmosphere.hazeSunShadowMapFrames` (8), `rtx.atmosphere.hazeSunShadowMapSamples` (1), `rtx.atmosphere.hazeSunShadowMapRayMeters` (0), `rtx.atmosphere.hazeSkyVisibilityCellPixels` (0, off), `rtx.atmosphere.hazeSkyVisibilitySlices` (0), `rtx.atmosphere.hazeFarSunInterval` (1, every frame), `rtx.atmosphere.hazeRollSkipThinFog` (off), `rtx.atmosphere.aerialPerspectiveFroxelLinearDepthMeters` (0, automatic), `rtx.atmosphere.aerialPerspectiveFroxelMaxColumns` (0, no cap). Not set by the graphics presets yet: each needs an in-game look first.
- Measured: not yet in game. NUMOS viewer (RTX 5080, 1080p, town scene): froxel lighting 2.6 -> 1.9 ms at 4 px / 256 slices with the shadow map (1.4 ms with the sky cells too), 0.74 -> 0.55 ms at 6 / 160; the map pass 0.055 ms at 1024 over 8 frames.
- Commits: see the branch `perf/20261220-haze-numos-wp3-wp4` (NUMOS `perf/20261220-haze-wp4a`, c053144).
- Docs: NUMOS docs/aerial-perspective-v2.md, [RtxOptions.md](../RtxOptions.md)

### Fog in the indirect sky light can be skipped while it is thin
Every indirect ray that reached the sky ran the whole v3 haze fog segment (the fog's lighting model at one point), which on a performance mode 3080 at 540p was the largest suspect for the indirect pass growing from 12.4 ms to 23.7 ms in clear weather. `rtx.skyProvider.indirectHaze` now chooses how much of that fog the indirect sky light sees, from a per-frame weight on the CPU (a uniform branch, never per ray): Off skips it, Automatic fades it out while the fog's vertical optical depth from the ground is below `rtx.skyProvider.indirectHazeMinFogDepth` (fully in from twice that), and Full keeps today's picture. Reflections in mirrors, glass and water (PSR) and the composite's reflected segment always keep the full fog. Interiors and haze test media keep the full fog in Automatic.
- Options: added `rtx.skyProvider.indirectHaze` (default 2, Full: the picture is unchanged), `rtx.skyProvider.indirectHazeMinFogDepth` (default 0.05). Not set by the graphics presets: the default keeps every game's picture, and a game chooses Automatic in its `rtx.conf`.
- Measured: not yet (needs a game run).
- Commits: see the branch `perf/20261220-haze-wp0-wp1`.

### Per-pass GPU timings for the sky and haze, and an indirect sky miss counter
`rtx.profile.splitAtmosphereStages` splits the `AtmosphereFinish` and `CloudScreen` `[PerfGpu]` stages into one stage per NUMOS pass (`NumosAPFroxelLighting`, `NumosHazeV3LitMedium`, `NumosCloudRenderNubisCubed`, ...), each without the passes nested in it, plus `NumosOther` and `NumosShapingBake`. `rtx.profile.countIndirectMisses` counts the indirect ray segments that leave the scene, in every indirect mode, and logs them per frame in `[SceneStats]` (`indirectSkyMissesPerFrame`, with `indirectHazeWeight` and `hazeFogDepth`). A sampled frame now holds up to 192 GPU timestamps (was 80), and the readback arrays match that size: the timestamp array held only 64, so a frame with more than 64 stamps wrote past it.
- Options: added `rtx.profile.splitAtmosphereStages` (default off), `rtx.profile.countIndirectMisses` (default off).
- Commits: see the branch `perf/20261220-haze-wp0-wp1`.

## 2026-12-19

### Merged buckets of small skinned geometry refit their own BLAS
Skinned meshes below `rtx.minPrimsInDynamicBLAS` share merged buckets, and a new pose dirties the bucket. The dirty bucket took another BLAS from the pool, because its own one is still in the previous frame's TLAS, and that BLAS was refit only when it happened to hold the same members, so most of these buckets were fully rebuilt. In a Fallout 4 session (RTX 5080, standing still) about 200 small skinned parts (12-958 triangles) dirtied their buckets every other frame: per 300 frames about 1,000 merged rebuilds and 1,000-1,250 refits. With the option on, a dirty bucket that kept its members refits the BLAS it already has, as per-geometry BLASes are refit, and is rebuilt into another BLAS only at `rtx.maxBlasRefitsBeforeRebuild`. A new `[AccelSkinned]` log line counts merged-bucket work caused by skinned geometry, and the merged-bucket refit-limit rebuilds are no longer counted under per-geometry BLASes in `[AccelMem]`.
- Options: added `rtx.refitMergedBucketsInPlace` (default off; Fallout 4 sets it with its `rtx.maxBlasRefitsBeforeRebuild = 30`).
- Commits: see the branch `fix/20261219-skinned-bucket-churn`.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md) ("Skinning, deforming geometry and particles")

### Swaying trees cost less per tree
With `rtx.windDeform.enable`, each swaying tree cost a buffer copy, a compute dispatch, a rebuild of its draw and a scene-changed notification every frame, which made the whole scene's BLAS bookkeeping run again (about 10 fps at 256 trees). Wind BLASes are now built for fast tracing at the rest pose and then only refit; all wind geometry of a frame is moved by one compute dispatch that reads the rest pose straight from the mesh; and a draw whose only change is its wind is updated in place, so the unchanged-scene path keeps firing and refits the wind BLASes itself (the TLAS is still rebuilt, since their bounds move). The wind pass has its own GPU stage, `WindDeform`, right before `BlasBuild`. The per-instance path no longer resets the previous positions into a mesh buffer shared with static geometry. Not yet measured or checked in a game.
- Options: added `rtx.wind.fastTraceBlas`, `rtx.wind.batchedDeform` and `rtx.wind.retainedUpdate` (all default on; off restores the old path for an A/B).
- Logs: `[WindDeform]` every 600 frames (instances, vertices, dispatches, wind-only vs full updates, unchanged-scene frames and their wind refits, fallbacks); `[PerfGpu]` stage `WindDeform`; `[PerfCpu]` transient `wind` count.
- Commits: see the branch `perf/20261219-wind-wp1a`.
- Docs: [RemixApi.md](RemixApi.md) ("Instance wind (1.15)")

### Large alpha-tested meshes get opacity micromaps, and the log says why triangles have none
In a 16-minute FO4 session on an RTX 5080, 90-94% of alpha-tested instances had a micromap but only 15-21% of their triangles: adaptive subdivision put every mesh at level 8 (65,536 micro-triangles and 16 KiB per triangle), the bake budget then finished about 2 triangles a frame, and the queue, ordered smallest first, never reached a mesh above about 500 triangles (the largest item ever reserved was 8.1 MiB) while 110-440 of 1,536 MiB of budget stayed unused. The size cap now lowers large meshes to a level whose micromap fits 16 MiB, but never below the level where the mesh would fail the texel-tap check and get no micromap; and the request that has waited longest gets half of each frame's bake budget, so a large mesh finishes while new small ones keep arriving. A new `[OmmCoverage]` line (every 300 frames with `rtx.profile.detailedLogging`) gives the alpha-tested triangles by stage (ready, building, baking, queued, waiting for texel footprints, filtered, not requested, excluded with the reason), the pending triangles by mesh size, the levels picked, and how much of the bake budget was spent.
- Options: default changed `rtx.opacityMicromap.cache.maxItemSizeMB` 128 → 16 (preset-independent: it changes memory and bake time, not the image).
- Commits: see the branch `fix/20261219-omm-alpha-coverage`.
- Docs: [OpacityMicromap.md](../documentation/OpacityMicromap.md), [D3D9-Performance.md](D3D9-Performance.md) (`[OmmCoverage]`)

## 2026-12-16

### Haze v3: cheaper lamp glow, hidden air and froxel lighting; no haze bleeding across outlines
NUMOS haze v3 does less work for the same picture, and sun shafts and outlines look cleaner.
- The lamp glow in the haze is computed once per pixel and reused by the pixel's other layers that end at the same distance, instead of once per layer (identical picture).
- Air behind walls that no pixel can see is no longer lit. The haze past it carries on the air in front of the walls.
- The froxel lighting pass skips the local-light colour that haze v3 does not use.
- The haze no longer bleeds about 8 pixels across the outlines of posts, roof edges and other near objects: bright shafts over dark posts, dark posts over bright shafts. It takes the same depth tolerance as the older haze (`rtx.atmosphere.aerialPerspectiveUpsampleDepthTolerance`), and the composite now passes the tile depth to it.
- Options: added `rtx.atmosphere.hazeNearJitter` (default 0), `rtx.atmosphere.aerialPerspectiveSunFilterRadius` (default 0), `rtx.atmosphere.hazeSunRaysEveryFrame` (default on) and `rtx.atmosphere.hazeFarSunHalfRays` (default off). The defaults keep today's picture; each option trades sharpness or reaction time for smoother edges or fewer rays.
- Menu: Atmosphere > Haze > Haze renderer has "Smooth Haze Grid Edges" and "Outline Depth Tolerance" (`aerialPerspectiveUpsampleDepthTolerance`); Sun shadows has "Soften Light Shaft Edges", "Check Sun Every Frame" and "Fewer Distant Shadow Checks" (v3 with Scene Shadows only).
- Menu: Rendering > Alpha Test/Blending has "Particle Layers in Reflections" (`rtx.unorderedResolve.psrMaxSteps`).
- Commits: see the branch `test/20261216-haze-v3-perf` (NUMOS `fix/20261216-haze-v3-volumes`, a74fa1c).
- Docs: NUMOS docs/aerial-perspective-v2.md ("Cost and outlines"), [RtxOptions.md](../RtxOptions.md)

### Haze v3: no brightening or popping in rolling-fog gaps and at fog volume edges
NUMOS fixes for walking in and out of rolling-fog gaps and local fog volumes. Behind a gap or a clearing volume, the scene could turn brighter than with no haze at all, and the next fog bank lost its front. A fog volume's edge now fades in as it crosses a froxel slice. Before, the whole slice popped. Lamp halos now follow the local fog volumes: no halo inside a clearing volume, a stronger one inside a volume of added fog. The composite binds the volumes for that (`FrameOutputs::hazeVolumes`, composite binding 100). Raster particles still take the lamp glow without the volumes. NUMOS also stops allocating four haze v3 volumes that nothing read, which saves about 37 MB of VRAM at 1080p.
- Options: none.
- Commits: see the branch `test/20261216-haze-v3-volumes` (NUMOS `fix/20261216-haze-v3-volumes`, 5bee309).
- Docs: NUMOS docs/aerial-perspective-v2.md ("Gaps and local volumes")

### Raster host particles take their light and haze at every pixel
Host particle batches read the froxel radiance cache and the haze v3 air at each corner and interpolated them, so a large smoke or fog card near the camera missed the light cones and shadows inside it (a weapon light, the weapon's shadow) and was drawn flat grey, and a corner behind the camera or off screen took the wrong haze, so the card cut through the fog. The fragment shader now reads the radiance cache (two trilinear 3D taps, no rays), the haze froxels' traced sky visibility (which scales the sky light, so smoke under bridges, overhangs and in doorways no longer takes open-sky light) and the haze v3 near field (one trilinear tap) at the interpolated world position; the air past the froxel range (fog and far field) and the lamp glow stay per corner, and the legacy aerial perspective stays per corner. The fragment shader keeps to about 4-5 direct 3D taps: running the whole haze composite in it (about 220 KB of SPIR-V) cost frames under the smoke's overdraw. Remix's own volumetric fog (`rtx.volumetrics`) is still not laid over raster particles.
- Options: none.
- Commits: see the branch `fix/20261216-raster-smoke-pixel-light`.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md) ("Host particle batches", "Media")

### Raster particles sit inside the haze and stay off the first-person weapon
Raster particles (host batches, rain and snow) took only the far field and height fog in front of them, so under haze v3 distant smoke was drawn dark and crisp over the haze; they now take the composite's own air for their distance and screen pixel (haze v3's near-field froxels, lamp glow, fog and far field, or the legacy aerial perspective's near field), so a plume fades into the haze like the buildings around it. They are also hidden at view model pixels whose first hit was replaced by a reflection or transmission (PSR) ray, such as a scope's lens: the PSR ray now carries the first hit's view model bit into the primary surface flags, which the particle test reads besides the shared flags (motion blur and depth of field see these pixels as view model too). The four depth taps are found at the jittered position the render targets saw (they were up to half a render pixel off, differently every frame), and the visibility is twice as steep across silhouettes, which removes the thin band beside the weapon and other foreground edges where a particle was partly missing. Instances only secondary rays see (`REMIXAPI_INSTANCE_RAY_VISIBILITY_FLAG_SECONDARY_ONLY`, a host's reflection copy of its raster smoke) no longer get opacity micromaps: two traced smoke systems alone took 264 MiB of micromaps in the FO4 test scene.
- Options: none.
- Commits: see the branch `fix/20261216-raster-smoke-viewmodel`.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md) ("Occlusion", "Media", "Particles in reflections")

### Particles only secondary rays see: raster smoke in reflections (Remix API 1.17)
A host that draws its smoke with `remixapi_DrawParticleBatch` lost it in mirrors, glass and water. It can now also draw the same quads as scene geometry with `remixapi_InstanceInfoRayVisibilityEXT` and `REMIXAPI_INSTANCE_RAY_VISIBILITY_FLAG_SECONDARY_ONLY`: camera rays skip the instance (its camera-ray mask bits are cleared after the billboard step), reflection, refraction and indirect rays still see it, and the batch's `REMIXAPI_PARTICLE_BATCH_FLAG_HIDE_BEHIND_PSR` hides the on-screen copy behind those surfaces. A flagged mesh may use 32-bit indices for intersection billboards while it has at most 65536 vertices, so a mesh of camera-facing quads builds no triangle BLAS. Options that remove the camera/PSR mask split (`rtx.enableBillboardOrientationCorrection` off, `rtx.useIntersectionBillboardsOnPrimaryRays` on, `rtx.enableSeparateUnorderedApproximations` off) hide flagged instances instead, with one log line. Hosts that do not chain the struct see no change.
- Options: added `rtx.unorderedResolve.psrMaxSteps` (default 128, today's limit): the most particle and decal hits a PSR ray walks; 32 matches indirect rays.
- Commits: see the branch `feat/20261216-particle-reflections`.
- Docs: [RemixApi.md](RemixApi.md), [RasterParticles.md](../documentation/RasterParticles.md) ("Particles in reflections")

### Host particles drawn without ray tracing (Remix API 1.17)
A host's own particles (smoke, dust, steam) could only be drawn as scene geometry, so every camera ray through them ran up to 128 any-hit steps with a material and lighting evaluation each, and their BLASes were rebuilt every frame. `remixapi_DrawParticleBatch` hands already simulated, textured quads to the raster particle pass instead: they are sorted back to front, lit like the traced particles (the volumetric radiance cache, the sky provider's light for a batch's sky light share), fogged and depth-tested against the scene with a soft fade, and drawn after the upscaler, but they are not seen in reflections, refractions or indirect light. Hosts that do not call it see no change. Also, raster particles (rain and snow included) are now tested against mirrors, glass and water without a sky provider too (the geometry resolver writes the PSR surface's distance in world units then), and their depth taps are weighted bilinearly, so scene edges in front of them are smooth.
- Options: none added. The Raster Particles menu shows the host batches and quads of the last frame.
- Commits: 8ac07234dcf, dedaadba40b, 340219eddf3 and this entry's update (branch `feat/20261216-raster-host-particles`). The ARM64EC shim for the new export is not added (the shim file is not ported yet).
- Docs: [RemixApi.md](RemixApi.md), [RasterParticles.md](../documentation/RasterParticles.md)

### Cheaper ray tracing through particles
Every place a primary or PSR ray crossed a particle ran the full material (all its textures), the froxel lighting and the fog attenuation, even where the particle is fully see-through, such as the empty corners and soft edges of smoke sprites. With the option on, the hit's opacity (texture alpha, vertex alpha, soft-particle fade) is read first and a hit that adds nothing is skipped. At the default threshold of 0 the image is the same: a skipped hit would have added zero to the blend. Glowing materials whose emission does not follow their opacity, parallax, eye and layered materials are always fully evaluated.
- Options: added `rtx.unorderedResolve.skipTransparentHits` (default off) and `rtx.unorderedResolve.skipOpacityThreshold` (default 0; a small value such as 0.004 skips nearly see-through hits too, a quality trade-off).
- Commits: see the branch `perf/20261216-particle-trace-cost`.

### Water can be milky, less mirror-like and soft at the shore (Remix API 1.16, struct revision 2)
Path-traced water only absorbed, reflected with full Fresnel and cut a hard line at every step of the bed, so game water that is milky, weakly reflective and fades out at the shore came out dark, mirror-like and hard-edged. Revision 2 of `remixapi_MaterialInfoTranslucentAnimatedNormalEXT` lets a host give a thick translucent material an in-scatter colour lit by the sky straight up, a reflection scale (energy-conserving) and a shore fade depth (one short probe ray per visible pixel of that material). Each is opt-in per material; with its flag clear nothing changes and no ray is traced.
- Options: none added.
- Commits: ccef66dfa52, 0e98dc4dafc, 7db5c09a7b1 and the build fix after them (branch `feat/20261216-water-look-rev2`).
- Docs: [RemixApi.md](RemixApi.md)

### Per-material water waves and flow (Remix API 1.16)
Every animated water surface in a scene shared one normal strength, one flow and one second-layer scale, so a puddle got the same waves as the sea. A host can now chain `remixapi_MaterialInfoTranslucentAnimatedNormalEXT` on a translucent material to give it its own normal intensity, primary and secondary normal motion and secondary normal scale; each value replaces its global option only while its flag is set. Without the struct, or with flags 0, the picture is unchanged: the values sit in unused words of the translucent material record and the shader reads the global options as before.
- Options: none added. The per-material values replace `rtx.translucentMaterial.normalIntensity`, `animatedWaterPrimaryNormalMotion`, `animatedWaterSecondaryNormalMotion` and `animatedWaterSecondaryNormalScale` for materials that set them.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Cheaper per-frame mesh refreshes and particle BLASes
Meshes refreshed every frame with `remixapi_MeshInfoRefreshGeometryEXT` (game particles, effect meshes) allocated new vertex and index buffers on every refresh, and particle BLASes were refit from a tree built for positions the particles had long left. A same-size refresh can now write into the surface's own buffers (a rotation of physical slices, as D3D9 discards a dynamic buffer), and particle BLASes can be rebuilt each frame into a spare BLAS, so neither allocates per frame. The image is the same.
- Options: added `rtx.hostImport.refreshGeometryInPlace` (default off) and `rtx.rebuildParticleBlas` (default off). Preset-independent: pure performance fixes with no quality trade-off.
- Logs: `[MeshRefresh]` counts surfaces written in place and allocated; `[AccelMem]` counts particle rebuilds and spare reuses.
- Commits: see the branch `perf/20261216-particle-refresh-in-place`.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)

## 2026-12-15

### Trees sway in the wind (Remix API 1.15)
Trees in the path-traced scene stood still while the game's raster moved them with its vertex-shader wind. A host can now chain `remixapi_InstanceInfoWindEXT` on `DrawInstance`: a compute pass moves the instance's vertices with Fallout 4's tree wind (`REMIXAPI_WIND_MODEL_FO4_TREE`, the game's leaf flutter and length-preserving bend, weighted by the vertex color's alpha) and the instance's own BLAS is refit, so shadows, reflections and motion vectors follow. An instance that was not drawn in the frame before starts with no motion instead of motion from an old pose, and wind BLASes are not rebuilt by `rtx.maxBlasRefitsBeforeRebuild`. Off, or without the struct, nothing changes.
- Options: added `rtx.windDeform.enable` (default off), the checkbox "Trees Sway in the Wind" under Host Integration (API).
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Grass sways in the wind (remixapi_InstanceInfoWindEXT revision 2)
Grass, drawn by the host as GPU-instanced placements, stood still in the path-traced scene. The instancing pass, which already writes each placement's ray-tracing transform every frame, now leans that transform toward the wind with Fallout 4's grass formula (`REMIXAPI_WIND_MODEL_FO4_GRASS`): a shear by an affine fit of the game's vertex weights, so tips move and the base stays, with no geometry copies or refits, and replacement meshes lean too. The previous transform uses the previous frame's wind, so motion vectors follow. Off, or without the struct, the pass computes exactly what it did before.
- Options: added `rtx.windDeform.instanceShear` (default off), the checkbox "Grass Sways in the Wind" under Host Integration (API).
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### No start-up hang when a Vulkan layer asks for DXGI
On some Windows PCs the game hung with a black screen right after vkCreateInstance. A Vulkan layer (seen with the NVIDIA present layer) created a DXGI factory from inside vkEnumeratePhysicalDevices, that call landed in the runtime's own DXGI, and the DXGI factory waited for the shared Vulkan instance that was still being created on the same thread. A DXGI factory request made on that thread during creation now goes to the system DXGI, and the log says so once. Players who hit this could work around it with `rtx.present.disableNvPresentLayer = True`.
- Commits: this branch (fix/20261215-dxgi-reentry).

### Start-up log names the Vulkan layers correctly and times the GPU listing
The "Layers the Vulkan loader offers" line read layer names from a list that was already freed, so it printed blank, repeated or joined names. The set now lives until the line is written. The runtime also logs a line before and after it lists the GPUs (vkEnumeratePhysicalDevices), with the time taken, so a start that hangs there on a dual-GPU machine or with an overlay layer shows that step in the log.
- Commits: this branch (fix/20261215-layer-log-dangling).

### Surfaces under water keep their sky light
A surface seen through water (a puddle bed, a shoreline) was integrated with the water as its medium but not marked as inside it, so its indirect rays were culled at the water surface from below and every sky miss was attenuated to 0. Such surfaces got direct light only and went black at night. The G-buffer now marks the integrated surface as inside its medium, both for transmission PSR and for primary surfaces with the camera under water. Upstream dxvk-remix has the same gap.
- Commits: this branch (fix/20261215-particle-mip-water-medium).

### The Halo Meter can weigh saturated light (`rtx.autoExposure.halo.saturatedLightWeight`)
The meter takes the plain channel average, so a scene lit by one strong hue (red lamp light) metered like a neutral one and that hue was driven about 2x over the target and clipped. The new weight meters part of the way towards the strongest channel; neutral scenes do not change.
- Options: added `rtx.autoExposure.halo.saturatedLightWeight` (default 0, the old behavior; 0.5 is a good value for games with strongly coloured lamps). Preset-independent: it changes the metering, not quality.
- Commits: this branch (fix/20261215-halo-saturated-meter).

### First-person glow can follow the exposure (`rtx.hostCalibration.exposureRelativeViewModelEmissive`)
Glowing view model surfaces (a wrist computer's screen and lamps, a weapon's lights) emitted at a fixed level, so when auto exposure lifted a dark scene by several stops they were lifted too and a lit screen became a flat, clipped colour (Fallout 4's Pip-Boy). With the option on, their emission is multiplied by `viewModelEmissiveReferenceExposure / exposure`, so they look on screen as at the reference exposure whatever the scene, as a game draws them. The light they cast on the hands follows.
- Options: added `rtx.hostCalibration.exposureRelativeViewModelEmissive` (default off), `rtx.hostCalibration.viewModelEmissiveReferenceExposure` (default 1).

### Crash fix: the texture list of the Remix menu is locked
The list of game textures that the Remix menu shows had no lock, so a texture added on one thread while another thread released one or the menu read the list could crash the runtime. It happened in New Vegas while a save loaded, when the plugin imported textures through the Remix API. Every read and change of the list now takes one lock.
- Commits: the commit that adds this entry.

## 2026-12-13

### Games can switch the night exposure off indoors (`__sky.nightCompensation`)
The Halo Meter darkens dim scenes so that nights look like night. It did the same to dim interiors, which a game may show at normal brightness. The game can now report how much of it applies (`SetGameValue`, 0 to 1, 1 without a report).
- Options: none new (gated by `rtx.weather.gameSky`).
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### Free camera: screenshot keys and moved render origins
When a key of the free camera is also a screenshot key, only the screenshot happens, so the view does not jump while the picture is taken. The key list says so. Glides, camera paths and recordings keep their place when the game moves its render origin, also when Remix learns of the move after the frame's camera.
- Options: none.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: gamepad
A gamepad can move the free camera, its lens and its speed. It is read through XInput, whose library is only loaded once the option is on and the camera is moving. The game still gets the gamepad's input, too.
- Options: added `rtx.freeCam.useGamepad` (default off).
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: framing, lenses and a clean picture
The camera window has guides for the thirds, the center, the safe area and the shape of the finished picture, buttons for common lenses, a dolly zoom that keeps the subject's size, and fields for the exact position, angles and field of view. One key hides everything that Remix draws over the picture, the DXVK HUD included, and brings it back. Guides are not in screenshots.
- Options: added `rtx.freeCam.guideThirds`, `guideCenter`, `guideSafeArea` and `guideFrameShape` (all default off) and `keyHideInterface` (H, which only acts while you move the free camera).
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: camera paths
The camera window has a **Path** tab. A path moves the camera through keys that hold a time, a place, a view direction and a lens. Keys are added at the current view or come from a recording of your own movement, and a timeline plays, scrubs, selects and drags them. The camera passes every key on a smooth curve without overshooting, in a straight line, or with a cut, which restarts the temporal effects. A path can slow down at keys, move at one speed, and repeat without a jump. Changes can be undone. The path is drawn over the picture while you edit it, but not in screenshots. Paths are saved as `.campath` text files in the `CameraPaths` folder.
- Options: added `rtx.freeCam.keyPlayPath` (P), `keyAddPathKey` (N), `keyRecordPath` (M), `secondsBetweenKeys` (3 s) and `showPathInWorld` (default on, only while the camera window is open). The keys only act while you move the free camera.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Copy a screenshot to the clipboard
**Copy Screenshot to Clipboard** stands beside **Take Screenshot** in the graphics settings menu, in Dev Settings and in the camera window. It copies the image that the screenshot would save, at full output resolution and without Remix menus, and saves no file. With HDR output, the copy is the SDR version. The image is on the clipboard as PNG and as a bitmap. The camera window warns when a key of the free camera also does something else in Remix.
- Options: added `rtx.screenshot.copyHotkey` (no key by default). When one screenshot key combination contains the other, such as Ctrl + F12 and F12, only the longer one acts.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: saved positions
The camera window keeps named positions with their view direction and lens. The camera can jump or glide to each of them. They are stored in a `CameraPaths` folder next to the game's executable.
- Options: added `rtx.freeCam.glideSeconds` (1.5 s) and `rtx.freeCam.folder`.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: a window of its own
All controls of the free camera moved from the developer menu into a small window that can be moved and resized and keeps its place. Opening it hides the developer menu, and a button brings the menu back beside it. The keys move the camera while the window is open, and the right mouse button, held outside of the window, turns it. The developer menu keeps a button that opens the window and a sentence about the camera. While the menu is open, the right mouse button now turns the camera instead of the left one.
- Options: added `rtx.freeCam.keyToggleWindow` (Ctrl + Alt + C).
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Free camera: smooth movement, lean, lens, and input that stays out of the game
The free camera now starts and stops softly, can lean or turn without limits, can follow the game camera's movement, and can glide back when it is turned off. The mouse wheel changes its speed. The mouse turns it without a held button, and the game gets no keyboard and mouse input meanwhile; the middle mouse button hands them to the game and back. Holding back input works through the bridge. Games that load Remix in their own process also need `rtx.holdGameInputInNativeHosts`, which the menu says. The camera has a field of view of its own and can be focused by hand. The first-person weapon is hidden while it is on. The game's own field of view still decides what anti-culling keeps. FSR frame generation now gets the view that is on the screen. It got the game camera's.
- Options: added `rtx.freeCam.keepHorizonLevel` (default on), `moveForwardLevel`, `movementSmoothing` (default 0.08 s), `turnSmoothing`, `followGameCamera`, `blendBackSeconds`, `hideViewModel` (default on), `holdGameInput` (default on), `keySwitchControls`, `keyMoveSlower`, `keyRollLeft`, `keyRollRight` and `keyLevelHorizon`. The ones that default on only act while the free camera is on. Key options can now name a mouse button, such as `MBUTTON`.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### New free camera
The free camera turned in the frame of the game's camera, so the horizon rolled when the game's camera looked up or down, and it was dragged along whenever the game's camera moved. It is now a camera of its own in world space: it starts where the game's camera is with a level horizon, turns around the world's up direction, stops before it looks straight up or down, and stays where you leave it. Mouse turning is measured per pixel instead of per second, so it no longer depends on the frame rate. A click of the right mouse button no longer moves the camera back; a button and the Home key do that. Camera sequences that were recorded earlier play back as before. New sequences record the free view as the camera's own view.
- Options: added `rtx.freeCam.mouseSensitivity`, `rtx.freeCam.worldUp` and `rtx.freeCam.keyJumpToGameCamera`; removed `rtx.camera.freeCameraViewRelative` (a leftover line in a config is ignored). `rtx.camera.freeCameraPosition`, `freeCameraYaw` and `freeCameraPitch` now set where the free camera starts and no longer change while you fly.
- Commits: this commit.
- Docs: [FreeCamera.md](../documentation/FreeCamera.md)

### Fix: crash when opening dropdowns in the developer menu
Dropdowns built from a plain list, such as "Primaries" of the tone mapping, have no tooltip for their entries and read an uninitialized tooltip pointer, which crashed depending on what was left on the stack.
### Fix: present-wait pacing no longer locks the frame rate under Wine and Proton
`rtx.present.presentWaitPacing = 1` waits for the previous present before a frame's ray tracing work. Under Wine a compositor can complete a present only when a screen refresh shows it, so every frame took a whole number of refreshes (on a 165 Hz screen: 82, 55 or 33 fps). 1 now does nothing under Wine; Windows is unchanged.
- Options: `rtx.present.presentWaitPacing` gained the value 2, which also waits under Wine.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)

### Fix: the glow around the sun no longer lights clouds the sun does not reach
The disk aureole dimmed the sunlight by the cloud along the view ray only, so thin gaps in a cloud deck far from the sun got bright, hard-edged, sun-coloured patches. It now follows the light from the sun to each point in the cloud and on to the camera, and takes the cloud's tint. The glow right at the sun behind a thin veil is about 10% dimmer. NUMOS moves to c18a922.
- Options: none.
- Docs: NUMOS `docs/night-sky.md`, "Disk aureole"

### Fix: DLSS Ray Reconstruction keeps its history when the pre-exposure steps
DLSS-RR supports neither exposure nor pre-exposure (DLSS-RR Integration Guide, 3.7), so each step of the pre-exposure looked like all light changing at once: the image lost its detail in one frame and took about a second to recover. The pre-exposure now steps only when the exposure moved more than 4.5 stops (was 1.5), and on a step the DLSS-RR input keeps its old scale and the output is scaled back. Two small compute passes run while the scales differ.
- Options: added `rtx.rayreconstruction.smoothPreExposureSteps` (default on); default changed `rtx.preExposure.hysteresisStops` 1 → 4.

### Fix: rain and snow that fall through a roof are lit by the room
Every rain drop refracted the open sky's light, so drops that came through holes in a roof glowed in dark rooms. A drop now shows the frame around it, and the sky only where a ray (one per drop and frame) finds it open. Snow tests its sky light the same way.
- Options: none.
- Commits: 29c0d7788d3, 21b3b19e204, this commit.
- Docs: `documentation/RasterParticles.md`, "Lighting"

### Fog can hide the sun's reflection more than it dims the sunlight
A glossy surface mirrors the sun so brightly that the share of it thin ground fog lets through still clips to white. The fog's transmittance can now be applied to the sun's and moon's reflection as a power, without changing their diffuse light.
- Options: added `rtx.skyProvider.sunReflectionFogPower` (default 1, the same dimming for both), in the sky menu under Ground fog.
- Commits: this commit.

### History resets are logged with their reason
One `[HistoryReset]` line when the temporal history, the light cache or DLSS-RR restarts, or the pre-exposure takes a step.
- Options: none.
- Commits: a7c6be4a137.

### Fix: the gaps in rolling fog keep their shape as the camera moves
The wisps' fine octaves were faded out by distance before the noise was cut into wisps and gaps, so the gaps' borders moved as one walked toward them. The shape is now the same from every distance and only softens and fades.
- Options: none.
- Commits: this commit (NUMOS submodule).
- Docs: NUMOS `docs/DESIGN.md`, "Rolling fog"

### Fix: fog dims the sun on surfaces
The sun's and moon's direct light on surfaces took the clouds' shadow but not the haze v3 fog's, so a wet road glittered in the sun through fog the sun could not be seen through. It is now multiplied by the fog's transmittance toward the light; the light the fog scatters already reached surfaces through the sky rays.
- Options: none; only with `rtx.atmosphere.hazeMode` 1 or 2.
- Commits: this commit (and the NUMOS submodule).

### Fix: rolling fog no longer turns to noise while the camera moves
A haze v3 froxel is about four times deeper than it is wide, but its rolling fog was one sample at its middle, so walking made each slice catch or miss the small wisps by chance. The fog is now averaged over the slice's depth (up to 6 samples) and band-limited to what those samples resolve.
- Options: none.
- Commits: this commit (NUMOS submodule).
- Docs: NUMOS `docs/DESIGN.md`, "Rolling fog"

### Fix: no red, green and blue flicker on walls in rolling fog
Where a gap in the rolling fog cleared, the haze v3 lookup divided by an optical depth that was only rounding, in one color channel before the others, and drew one-frame single-color blobs up to several times the fog's brightness. The ratio is now bounded and all channels fall back together.
- Options: none.
- Commits: this commit (NUMOS submodule).
- Docs: NUMOS `docs/aerial-perspective-v2.md`, "Near-half rule"

### Fix: crash when opening some dropdowns in the developer menu
Dropdowns whose entries have no tooltip (Haze Renderer and others built from a plain list) read an uninitialized tooltip pointer, which crashed depending on what was left on the stack.
- Options: none.
- Commits: this commit.

### Fix: rain no longer falls through roofs with cut-out textures, and does not darken below the horizon
The shelter tests of the rain and snow particles and of the wetness cover map treated every cut-out or translucent surface as a hole, so rain fell through roofs, awnings and overpasses whose texture has an alpha channel. Both now read the surface's opacity at the hit: solid parts and glass stop rain, real holes and foliage let it through. A drop's refracted light now comes from the sky provider's sky on its far side instead of the frame behind it, which made the rain dark in front of dark ground along a line at the horizon.
- Options: none; `rtx.rasterParticles.backgroundLight` now scales the sky provider's light where there is one.
- Commits: this branch's commits.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md), [Wetness.md](../documentation/Wetness.md)

## 2026-12-12

### Fix: the sky tables are no longer rebuilt every frame
NUMOS keeps its transmittance, multiple scattering and sky view tables while a copy of the sky settings stays the same. The rolling fog's wind offset (Haze v3) was part of that copy and moves every frame, so all three tables were rebuilt every frame, also with the rolling fog off; the `AtmosphereFinish` stage took about 4.3 ms on an RTX 5080. The Haze v3 fields, which no table reads, are now left out of the copy. The cloud voxel key is made from the same copy, so the cloud interleave is no longer reset every frame either.
- Options: none.
- Commits: this branch's commit; NUMOS a6c3d70 (unit test `testSkyLutsStayCached`).

## 2026-12-11

### Fix: less VRAM lost to free space inside memory blocks with heavily streamed game textures
A tester log on a large mod list reached 101 % of the driver's budget within four minutes with about 2.4 GiB free inside memory blocks. Streamed 11-21 MiB 4K textures shared 32 MiB scene-content blocks with smaller textures, so freeing one left a hole that a longer-lived texture pinned, and blocks were returned only when empty. (A report of 23 GB allocated on a 16 GB card came without a log; its cause is not confirmed.) Above `highPercent` new allocations also skipped draining blocks and opened new ones, and the pressure level counted all free space inside blocks as headroom, so reclaiming started late. Video memory blocks are 32 MiB instead of 128 MiB, so they empty sooner. Scene-content resources of 4 MiB or more now get device memory of their own, which goes back to the driver when they are freed; an allocation that fits no other block uses free space in a draining block before a new block is made, at every level; demand credits only free slices of 1 MiB or more; and while driver usage is above `highPercent`, empty blocks go back to the driver faster. Driver usage alone never lowers quality or asks the host to release content. `requestHostRelease` is 0 once nothing is left to release. A `[VramBlocks]` line at the `[VramBudget]` cadence reports blocks opened and freed, own allocations made, freed and live, and free and usable free space per block kind. In an allocator model with the real free list (`test_memory_block_reuse`: 1500 live textures, 15 % of them 11-21 MiB, the rest 0.25-4 MiB, 60,000 replacements), peak allocated memory fell from 1.62-1.71x the live textures to 1.12-1.16x, and chunks opened from 588-849 to 100-103.
- Options: added `rtx.vramBudget.ownMemoryMinSizeMB` (4; 0 = only resources of 32 MiB or more), on by default against the default-off rule because it is the fix; default changed `dxvk.deviceLocalMemoryChunkSizeMB` 128 → 32. `rtx.vramBudget.highPercent` no longer keeps allocations out of draining blocks. Preset-independent: it changes where memory comes from, not quality.
- Commits: this branch's commit.

### Fix: no freeze in the first world frames when materials have a coat or fuzz
The prewarm registered the `layers` shader twins only while the water coat of wetness was possible, but the frames bind them from the first material with a coat, fuzz, metal tint or thin-film IOR. Fallout 4 (mode All, coat and fuzz on, its material table sends both) loaded its first coated material in the world, and the SHaRC update and query twins, ray tracing pipelines with no stand-in, compiled there while the frames waited: 8.6 s and 9.2 s on a cold cache (RTX 5080), 17.8 s with no frame, enough for the game's hang watchdog. The prewarm now registers the twins whenever a frame can bind them (mode not Legacy with `enableCoat`, `enableFuzz` or `enableMetalTint` on, or a layered material created, or the water coat possible), and again when the first layered material appears. Defaults (mode Legacy, toggles off) register nothing new.
- Options: none.
- Commits: this branch's commit.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) "Layers variant", [Wetness.md](../documentation/Wetness.md)

### Fix: the log no longer fills with "Unknown interface query"
The D3D11 and DXGI front ends wrote two warning lines for every QueryInterface call with an interface they do not know. Fallout 4 queries two such IIDs (`d0223b96-bf7a-43fd-92bd-a43b0d82b9eb` on the DXGI device, `6f15aaf2-...` on 1D textures) constantly: about 145,000 lines filled the 20 MB log cap in 6.5 minutes, and every later line ([Haze], [PerfGpu], ...) was dropped from players' reports. Each interface and IID is now logged once (`logUnknownInterfaceQuery`, `util/com/com_query_log.h`); the call still returns `E_NOINTERFACE` as before. The D3D9 front end is unchanged.
- Options: none.
- Commits: this branch's commit.

### Haze v3: daylight indoors as measured, no fog through thin walls, the game's fog in the haze
The v3 haze (`rtx.atmosphere.hazeMode` 1 or 2) lit the air of rooms, caves and street canyons with the whole open sky, blurred the sky and lamp shadowing across walls (fog showing through thin geometry between a lit and an unlit space), and took the sun and sky out of every interior cell even though games show the sky through interior windows. With Sun Shafts (`rtx.atmosphere.aerialPerspectiveSceneShadow`) v3 now traces how much sky each froxel sees and lights its fog by it, the froxel shadow filter skips neighbours behind a nearer surface, and `__sky.interior` only switches to the indoor fog: sun and sky still come in through windows and doors as measured. The new optional game value `__sky.sealed` takes them out for a space the plugin knows is closed; with Sun Shafts off or no scene to trace, interiors keep the old answer. PSR reflections light their fog with the sun and sky visibility at the reflecting surface. `rtx.numos.gameFogInHaze` adds the game's fixed-function fog to the v3 haze (the denser of the haze's fog and the game's), which v3 otherwise drops along with Remix's volumetrics and depth fog.
- Options: added `rtx.numos.gameFogInHaze` (default off), added `rtx.atmosphere.aerialPerspectiveEdgeAwareFilter` (NUMOS, default on: it fixes a leak and costs nothing measurable). Preset-independent. `rtx.atmosphere.aerialPerspectiveSceneShadow` now also measures the sky under v3.
- Cost (estimates where marked): the sky ray on alternate frames next to the sun ray, about +0.5 ray per froxel per frame plus 4 for each fresh froxel (estimate; the offline harness has no ray tracing). Offline on an RTX 5080 (64x32x96 froxels, dev shaders): v3 lit medium 0.0407 -> 0.0418 ms, froxel filter 0.022 ms.
- Compile time (int build, RTX 5080, cold, median of 5): `composite_sky_provider` 14.75 -> 13.62 s, `composite_sky_provider_haze_check` 27.39 -> 29.28 s, `haze_v3_lit_medium` 0.35 -> 0.41 s, all NUMOS passes 17.98 -> 18.40 s. The NUMOS header change also rebuilds the sky-provider path tracing pipelines (473 runtime shaders changed, mostly by a few instructions). The 12 largest, median of 3: the `integrate_direct` ray-query variants 31.96-37.56 s at base, -1.0 to +5.2 s (+14 % at most, `integrate_direct_sun_validate_rayquery` 37.56 -> 42.80 s); they were over 30 s before this change. The measuring tool crashes on the six ray-gen variants in base and new alike.
- Commits: NUMOS bump to branch `feat/20261211-haze-v3-openness-int`, and this branch's commits.
- Docs: NUMOS `docs/aerial-perspective-v2.md`, [RemixSkyAPI.md](RemixSkyAPI.md) "Interiors", [RtxOptions.md](../RtxOptions.md)

### Haze v3: walls and furniture shadow the lamps in the haze
Under the v3 haze (`rtx.atmosphere.hazeMode` 1 or 2) lamps, fires and other local lights lit the haze as if nothing in the scene blocked them: a lamp behind a wall lit the haze on the other side, and light through a doorway cast no shaft, where Legacy shows the shadow. With Local Light Shadows (`rtx.atmosphere.aerialPerspectiveLocalLightShadows`, already on by default) v3 now traces the lamps' visibility per froxel with Legacy's froxel lighting pass (one shadow ray per froxel toward a lamp of its cluster, as Legacy does) and multiplies both the haze's lamp light and the glow around each lamp by it. The sun path from the two fixes below is unchanged. Without lamps in view, with the option off, or without ray-traced scene geometry, v3 is unchanged. Legacy is unchanged.
- Options: none added. `rtx.atmosphere.aerialPerspectiveLocalLightShadows` now also applies to the v3 haze; turn it off to get the old unshadowed lamps.
- Cost: while lamps are in view, Legacy's froxel lighting pass also picks a lamp and traces one shadow ray per froxel the lamps reach (and runs with Scene Shadows off too), and Legacy's lamp visibility filter runs. Offline on an RTX 5080 (64x32x96 froxels, one lamp per cluster): v3 lit medium +0.0006 ms, the lamp pick in the lighting pass +0.002 ms; the shadow ray itself was not measured offline, about the cost of the sun ray Sun Shafts already traces. The glow reads one more texel per lamp per pixel.
- Compile time (int build, RTX 5080, cold, median of 5): `composite_sky_provider` 18.35 -> 16.38 s, `composite_sky_provider_haze_check` 27.44 -> 28.46 s, `haze_v3_lit_medium` 0.36 -> 0.38 s, all NUMOS passes 17.58 -> 17.55 s. No budget breached. The glow reads the lamp visibility once per lamp, not per tap: per tap made `composite_sky_provider_haze_check` compile 31 -> 48 s on the dev line.
- Commits: NUMOS bump to the local-shadows commit on branch `fix/20261211-haze-local-shadows-int`, and this branch's commits (int port of the dev branch `fix/20261210-haze-sun-glow-occlusion`).
- Docs: NUMOS `docs/aerial-perspective-v2.md` (Haze v3 paragraph), [RtxOptions.md](../RtxOptions.md)

### Fix: no picture after turning on DLSS frame generation
A presenter that recreates its own swap chain (a resize, a lost swap chain, or the DLSS frame generation presenter matching its image count to the frame multiplier) now passes the current swap chain as `oldSwapchain` instead of destroying it first. On a tester's RTX 5070 Ti, a window whose swap chain had been destroyed after showing frames stayed in use for the rest of the session: every later create failed with `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR` and the game showed no picture. The presenter switch from the 2026-12-10 fix already retired the old swap chain this way, and that create succeeded on the same machine.
- Options: none.
- Commits: the commits of branch `fix/20261211-recreate-retires-swapchain`.

### Log: Vulkan instance creation names the offered layers and its duration
The log now lists the Vulkan layers the loader offers just before `vkCreateInstance`, and how long the call took after it. A tester's game hung at startup inside `vkCreateInstance` and the log ended at "Enabled Layer Names:", with no word on which overlay or driver was being loaded.
- Options: none.
- Commits: the commits of branch `fix/20261211-instance-create-log`.

### Raster particles: lamps light the rain
Rain and snow read the froxel radiance cache through `evalVolumetricConsumerNEE`, which applies `rtx.volumetrics.volumetricConsumerGain` (0.008 with the sky provider, there to keep shadowed surfaces from glowing with the air's light), so the cache's light at a particle was near zero: at night only the background share lit the rain. Particles now read the cache as the air holds it (`evalVolumetricNEE`, faded at the grid's faces), as points in the air. Checked in Diamond City at midnight in rain (FO4): the streaks were invisible before and show lit after.
- Commits: the commit that adds this entry.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md)

### Fix: RTX IO textures released or shown before their reads finished
A texture loaded through RTX IO (`rtx.io.enabled`) whose read failed to enqueue halfway, or whose RTX IO timeline could not be queried, could be published while reads were still writing it, or released while RTX IO still wrote into it. A texture is now published only after all of its reads complete, and a failed load keeps its image referenced until the reads it did enqueue are done, then is dropped. The failed texture keeps its previous image and is retried only by a forced load (hot reload), and the failure is logged. A timeline query that fails counts as not complete, and the RTX IO thread no longer flushes after RTX IO was released. Port of part of upstream `1b1c24bf787`.
- Options: none.
- Commits: the commits of branch `port/20261210-rtxio-read-completion`.

## 2026-12-10

### Haze v3: trees, cliffs and roofs shadow the sun in the haze
Under the v3 haze (`rtx.atmosphere.hazeMode` 1 or 2) the near-field haze was lit by the sun as if nothing in the scene blocked it. The sun shadow volume in v3's plan was never written, and v3 turns off Remix's volumetrics, which had the scene's shadows. So a low sun behind trees, palms or a cliff lit the air in front of them like open air: a flat orange sun glow lay over shadowed foliage and tree trunks, and there were no light shafts, where Legacy shows them. With Scene Shadows (`rtx.atmosphere.aerialPerspectiveSceneShadow`, already on by default, "Sun Shafts" in the user menu) v3 now traces the sun's visibility per froxel with Legacy's froxel lighting pass, sun only, and the v3 lit medium multiplies the sun's light (the beam and the light the fog diffuses from it) by it. Sky light and lamp glow are unchanged. Open, sunlit air is unchanged, and with Scene Shadows off v3 is unchanged. Legacy is unchanged.
- Options: none added. `rtx.atmosphere.aerialPerspectiveSceneShadow` now also applies to the v3 haze (sun only); turn it off to get the old unshadowed v3 look.
- Cost: v3 with Scene Shadows now runs Legacy's AP tile depth and froxel lighting passes (one sun ray per froxel per frame, no sky or lamp rays), about what Legacy's Sun Shafts already cost. The `composite_sky_provider` shader is unchanged; the NUMOS lit medium pass adds one texture read.
- Commits: NUMOS bump to the fix commit on branch `fix/20261210-haze-sun-glow-occlusion-int`, and this branch's commit.
- Docs: NUMOS `docs/aerial-perspective-v2.md` (Haze v3 paragraph), [RtxOptions.md](../RtxOptions.md)

### Option: chunk size of resizable BAR video memory
`dxvk.hostVisibleDeviceLocalMemoryChunkSizeMB` sets the chunk size of memory that is both video memory and CPU-writable (resizable BAR), which otherwise uses `dxvk.deviceLocalMemoryChunkSizeMB`. Smaller chunks there leave less allocated but unused VRAM; small allocations use the smaller of it and 16 MiB. The chunk size options also no longer overflow above 4095 MiB. The three chunk size options are now described in `dxvk.conf`. Port of upstream `4d26122a04a`; its unit test change is for a memory diagnostics test Remix Plus does not have.
- Options: added `dxvk.hostVisibleDeviceLocalMemoryChunkSizeMB` (default 0, which keeps the current sizes; a `dxvk.conf` setting read at startup, so it has no menu control).
- Commits: the commits of branch `port/20261210-host-visible-chunk-size`.

### Haze v3: no sun glow over far hills and mountains
The fix above shadowed the sun in the haze out to the near field's range (`rtx.atmosphere.aerialPerspectiveFroxelRangeMeters`, 1 km by default). Past it, a low sun behind a hill or mountain more than a kilometer away still lit the haze in front of its shaded face as open air, and v3's strong forward scattering drew that as a bright glow over the mountain. Legacy is also unshadowed there (Shadow Beyond Froxel Range is off by default), but it caps that forward scattering, which hides the glow. With Scene Shadows on, v3 now also traces the sun's visibility past the near field: a few sun rays per screen tile, out to 32 times the range, in front of the tile's farthest surface. The composite takes the sun's light out of the distant haze and air in front of a surface wherever the scene hides the sun. Sky, clouds and open sunlit views are unchanged, bit for bit.
- Options: none added. `rtx.atmosphere.aerialPerspectiveSceneShadow` covers it; off gives the old look.
- Cost: one new NUMOS pass, `haze_v3_far_sun`: one thread per froxel column, up to 16 sun rays each (none for a column whose surfaces lie within the range). The composite reads up to nine more texels per pixel past the range.
- Commits: NUMOS bump to the far-sun commit on branch `fix/20261210-haze-sun-glow-occlusion-int`, and this branch's commit.
- Docs: NUMOS `docs/aerial-perspective-v2.md` (Haze v3 paragraph), [RtxOptions.md](../RtxOptions.md)

### Haze v3: the sky provider composite compiles in seconds instead of 8 to 12 minutes (int line)
The int line's `composite_sky_provider` took 509 to 617 s to compile cold on an RTX 5080, so the first start and every start after a driver or runtime update waited that long in the shader prewarm. This ports the dev fix (#87, bd6bab19719): the composite runs the aerial perspective of every layer through one copy of NUMOS's haze instead of 16 inlined copies, the foreground's aerial perspective, the cloud composite and the segment haze each run through one copy, and the haze check views moved to their own variant, `composite_sky_provider_haze_check`, which only those debug views bind, so the prewarm does not compile it. NUMOS's far fog no longer asks the driver to unroll its two-node loop (NUMOS 755b03f, cherry-picked onto the int pin 73fc11d). The far-sun input of the entry above is kept, placed as on dev (1041f053ca5); the composite shader files are now the same as dev's. Each layer gets the same inputs and the same code as before.
- Options: none.
- Measured (cold pipeline compile, empty pipeline cache, driver disk cache off, `scripts/measure_shader_compile.py`, RTX 5080, Linux, median of 3): `composite_sky_provider` 616.8 s -> 15.4 s (dev 15.3 s), SPIR-V 8650 KB -> 2060 KB, byte-identical to dev's; `composite_sky_provider_haze_check` (new, debug views only, not prewarmed) 29.5 s; `composite` 0.18 s and `composite_alpha_blend` 0.04 s, unchanged.
- Also brings `scripts/measure_shader_compile.py`, the `shader-compile-time` skill and the "Compile time" rule in AGENTS.md from dev.
- Commits: NUMOS bump to branch `fix/20261211-int-sky-composite-compile`, and the commits of the runtime branch of the same name.

### Fix: turning on frame generation no longer loses the game's picture
Switching between the normal, DLSS frame generation and FSR frame generation presenters destroyed the window's swap chain and created the next one right away. The window can stay in use for a while after its swap chain is destroyed, so the driver refused the new swap chain with `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR` and no frame was shown again (seen with FSR frame generation in a D3D11 game on an RTX 5070 Ti, Windows 11). Presenter switches now hand the window's surface and swap chain to the next presenter, which passes the old swap chain as `oldSwapchain`, so the window always has a swap chain that owns it. A swap chain refused with that error is retried for up to 0.5 s. A presenter whose constructor fails no longer leaves its surface behind, and a failed create no longer leaves a stale swap chain handle that the presenter would later destroy (this build carried the handle into the destructor when the frame generation presenter failed to start).
- Options: none.
- Commits: the commits of branch `fix/20261210-framegen-window-in-use-int` (the int line port of `fix/20261210-framegen-window-in-use`).

## 2026-12-08

### Fix: OpenPBR thin film colour, and the film under a coat
The energy-conserving BSDF's thin film now integrates the interference over the spectrum as Belcour and Barla do (the CIE matching functions' Gaussian fits, converted to linear sRGB), instead of one wavelength per channel with a 40 nm damping that washed out the stronger films: 500 nm of IOR 2 on iron shows its magenta and green bands again, matching a direct spectral integral within 0.02 per channel (unit test). Under a coat the film now sees the light refracted by the coat and takes the base IOR relative to the coat; before, a film under a coat of IOR 1.5 reflected everything beyond 42 degrees (a mirror shell around the coated ball). A dielectric with the default film IOR 1.5 still shows no colour: the film matches its IOR, as in nature. Legacy mode and its film are unchanged.

### Fix: the pipeline cache is rewritten only when it can have changed
The background save ran whenever pipelines had been created, and a pipeline built from a cache hit counts as created, so every burst of hits rewrote the whole `.remix-pipeline-cache` file (about 158 MB in one D3D9 game, at most once per 30 s) without adding anything to it: about 3 GB of writes in a 47-minute session. The background save and the shutdown save now run only when, since the last save, a pipeline missed the cache or was created without creation feedback, when the last save failed (retried up to three times in a row at the 30 s spacing, and at shutdown), or once to restamp a file another runtime build saved (`rtx.pipelineCache.keepAcrossBuilds`). Until the cache holds data from a file this run loaded or saved, cache hits count as changes too, so a driver that reports hits on a cache that started empty still gets its file written. A cache over `rtx.pipelineCache.maxSizeMB` is still removed on purpose and not retried. The first save that changes the file still runs at once, and the per-burst summary line is unchanged.
- Options: none.
- Measured (a D3D9 game, by vidrug, different sessions): before, 14 sessions saved 68 times, 53 of them after bursts of hits only; after, 3 sessions of 19-34 minutes saved once each while 271-485 more pipelines came from the cache.
- Credit: Anton Putrin (vidrug).

### Fix: opacity micromaps are still baked late in a long session
The request filter's statistics table lost an entry only when its request passed the filter. A hash whose instances were destroyed first (a batch rebuilt with new geometry, a mesh sent again) stayed for good, and once `rtx.opacityMicromap.buildRequests.maxRequests` entries (5000) had piled up every new request was refused: no micromap was baked for the rest of the session. Entries that no candidate has asked for in 600 traced frames are now dropped, checked every 256 frames. `[OmmChurn]` reports the table's size against its cap, the entries dropped and the requests refused at the cap.
- Options: none (the `rtx.opacityMicromap.buildRequests.maxRequests` description mentions the purge).
- Measured (a D3D9 game, by vidrug, before and after in different sessions): with the table full after about 86 minutes in a vegetation exterior, micromap coverage 0 % and 55 ms a frame. With the fix the table peaked at 651 of 5000 entries in a 76-minute session that dropped 5943 stale ones, and coverage averaged 98 %.
- Credit: Anton Putrin (vidrug).

### Remix API: sky-lit particle materials
API particles could not take the sky provider's light, because the API always created materials without the sky-lit particle flag. A material that chains `remixapi_MaterialInfoOpaqueSkyLitParticleEXT` with `skyLitParticle` true now carries it, so particles drawn with it are lit by the sky, scaled by `rtx.particles.skyAmbientScale`. It is opt-in per material, so existing API materials keep their hash, and indoor particles stay unlit by the sky. The 32-bit bridge forwards the struct.
- Options: none. The named export `remixapi_GetSkyLitParticleMaterialVersion` returns 1.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Fix: sky light on particles
`resolve.slangh` adds the sky provider's light to sky-lit particle materials only under `RESOLVE_SKY_LIT_PARTICLES`, and nothing defined it, so such particles took only the froxel radiance cache and rendered dark against a bright sky. The geometry resolver defines it again.
- Options: added `rtx.particles.skyAmbientScale` (default 1, the sky's own light; 0 turns it off), in place of a fixed 1.0. Preset-independent: it scales an existing term and costs nothing.
- Commits: the commit that adds this entry.

### NUMOS: a different sky each session
Every session started the clouds' wind drift and evolution at zero, so each launch opened on the same clouds in the same places. The first frame now moves both to a random place within 200 km. Switching the option off returns the clouds to the fixed start, and switching it on picks a new place, so a test route can pin the sky after loading. A seed with clocks still sets the clouds' place, and a GPU device reset no longer moves the clouds back to the start.
- Options: `rtx.atmosphere.cloudRandomStart` (added, default on, an exception to the defaults-off rule at the user's request: identical clouds at every start look wrong). In the user menu: Cloud Settings > New Clouds Each Session. Preset-independent: it costs nothing.
- Commits: NUMOS efa7bcb, 82f70b1, 3ef633f (integration 591a6da), and the commit that adds this entry.

### NUMOS: no stripes on backlit cumulus flanks at a low sun
After the fix below, sunward cumulus flanks at a low sun still showed faint horizontal stripes one shadow map slice apart: the stretch from the near detail to the next stored depth, up to about 1.4 km at a 4-degree sun, was marched with two taps, and its length jumps at each slice. It is now marched with evenly spaced taps every 0.2 km (1 to 16). Cloud render (1080p viewer, 3 km altitude, median of 8 runs): 2.79 to 3.10 ms at a 4-degree sun, unchanged at 45 degrees.
- Commits: NUMOS 141953e, 9888813, and the commit that adds this entry.
### Linux build: the tools from PATH, a checked Wine prefix
The wrappers in `scripts-common/xwin` run the first `clang-cl`, `lld-link` and `llvm-rc` on `PATH` instead of `/usr/bin`, so a toolchain elsewhere (for example `/usr/lib/llvm-19/bin` on `PATH`) works. Creating the Wine prefix checks for `wineboot` and `wineserver` and stops with a message when it fails, instead of exiting silently.

### Tests: Linux fixes
`test_color_grade` compares the tone curve chart with the shader within a relative 1e-5 instead of exactly (compiler rounding differs by about 3.5e-7; a 0.5 % shoulder change still fails). `test_documentation`, `test_graph_documentation`, `test_remix_categories` and `test_particle_system_schema` find their DLLs themselves when started without arguments (`tests/rtx/unit/test_dll_path.h`). `d3d11-video` includes `<algorithm>`, and the four D3D9 test programs that failed to link with an undefined `___tracy_set_thread_name` get tracy through `util_dep`.

### Remix Logic: the runtime checks that every component is registered
At startup the runtime compares the component registry with the list in `rtx_component_list.h` and logs an error when components are missing, as in the clang-cl builds that registered none. `test_graph_documentation` checks the same count first, so a broken registry fails with a direct message. `rtx_component_list.h` now holds `kComponentCount`, which must change with the list.

### Linux build: `_MSC_VER` matches the xwin headers
clang-cl reported `_MSC_VER` 1933 to headers written for the 14.44 toolset that xwin downloads, so any header testing a version between them took the old branch. The cross file and NRD's cross-build now pass `-fms-compatibility-version=19.44`. No code in the tree tests a version in that range; the 14.44 `intrin.h`/`ammintrin.h` now declare the newer SNP intrinsic signatures.

### Linux build: a switch that misses an enum case is an error, as with MSVC
MSVC builds `libdxvk` with `/we4062`, which clang-cl accepts and ignores, so a switch missing an enum case without a `default` built on Linux and failed on Windows. The clang-cl build now passes `-Werror=switch` there. The current tree has no such switch.

### Linux build: no floating-point contraction, as with MSVC
The clang-cl cross-build (runtime and NRD) now compiles with `-ffp-contract=off`. clang folded `a*b+c` of constants as one fused multiply-add but computed the same expression at run time as a multiply and an add, so a value could differ by one ulp depending on inlining, and from the MSVC build. This made `test_color_grade` fail on Linux.
- Options: `build-win64-clang.txt` and `build_nrd.py` pass `/clang:-ffp-contract=off`.

### NUMOS: no horizontal bands on cumulus flanks at a low sun
At a low sun, sunlit cumulus flanks showed horizontal bands about 50-100 m apart: the far part of the sun path was read between two of the shadow map's stored depths, which lie over a kilometre apart at a low sun, and the interpolation took in part of the cloud behind the point. The map is now read at a stored depth and the live march covers the gap. Cloud render time unchanged within noise (1080p viewer, 2.66 to 2.68 ms at a 4-degree sun).
- Commits: NUMOS 95b7c2d, and the commit that adds this entry.

### Remix Logic components register in clang-cl builds
Builds made with clang-cl (the Linux cross-build) registered no Remix Logic components, so every graph failed to load with unknown node types. Each component's registration is now instantiated explicitly instead of relying on MSVC instantiating unused template members.

### Hot reload: a sublayer added or removed rebuilds the whole mod
A resync of the stage root `/`, which USD reports when a sublayer is added or removed, did not force the full rebuild of meshes, materials and lights that hot reload intends for it, because the root's prim path is empty and never matched. The check now tests the path itself.
### Build: `-Dshader_twins=false` for fast development builds
A development-only meson option that skips the 132 `layers` shader twins: about 24 % of the shader step (about 55 s of wall time per cold shader pass on a 16-thread machine) and about 100 MB of `d3d9.dll`. The bases are compiled exactly as in a full build. At run time a build without twins never binds the layer kernels, logs one error line, and renders layered materials without their layers; it does not crash. The option is refused together with `-Drelease_build=true`, so release and CI builds are unchanged (default `true`).
- Options: added meson `shader_twins` (default true).
- Docs: [ShaderVariants.md](ShaderVariants.md) ("Twins"), [README](../README.md) (build options), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) ("Layers variant").
### Energy-conserving BSDF: thin-walled diffuse transmission for leaves
Thin-opaque materials (`remixapi_MaterialInfoOpaqueSubsurfaceEXT` with no diffusion profile) at a measurement distance of 0.05 or less now get OpenPBR's thin-walled diffuse transmission wherever the energy-conserving BSDF shades them: the base diffuse energy is split between reflection and transmission by a share, light sampling and indirect rays see the same lobe, the transmission is scaled by what the specular lobe leaves, and such surfaces cast cutout shadows. Before, the two estimators disagreed (indirect rays halved the reflection and transmitted the albedo, light sampling saw the full reflection and almost no transmission), so sun through a leaf was nearly absent. When the single-scattering albedo texture is the albedo texture, t is the constant times the final albedo (after vertex colour, albedo scale, wetness and coat darkening), so the share stays the constant on wet, coated or tinted leaves; other textures take the wetness and coat darkening, and a constant without a texture is capped at its largest channel times the albedo, so dark and black texels keep their reflection. The RTXDI target takes the material's OpenPBR flag in Opt-in too, so it sees the leaf's reduced reflection. ReSTIR GI's final visibility ray now starts on the sample's side of a thin-opaque surface, as light sampling's does, so it no longer blocks indirect light through a leaf. The single-scattering albedo is the transmission colour and is multiplied by its texture; when that texture is the albedo texture it is read like the albedo (`rtx.subsurface.transmittanceFollowsAlbedo`). In the kernels with the layer code the transmission also passes the coat and the fuzz on both faces, so a wet leaf no longer transmits as if dry. Legacy shading and the Hanrahan model above 0.05 are unchanged. Plugins detect the change through `remixapi_MaterialInfoOpenPbrEXT` revision 6 (no new field). New furnace debug view 924 checks the energy; `scripts/verify_thin_transmission.py` checks the formulas on the CPU.
- Options: none added (preset-independent); `rtx.subsurface.transmittanceFollowsAlbedo` also covers the thin-opaque single-scattering albedo texture under the energy-conserving BSDF.
- Not yet measured: furnace, SPIR-V of the default kernels, frame time with leaf materials (foliage plan F-W3).
- Commits: 5b0ac937f0d, 42020928bc6 and the commit that adds the layers and the docs (`feat/20261208-foliage-translucency`); review fixes: 6c59f752923, 49fcca0e369, 22bdd532988 and the commit that adds this line.
- Docs: [FoliageSystem.md](../documentation/FoliageSystem.md) ("Thin-walled transmission"), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) ("Furnace debug view"), [RemixApi.md](RemixApi.md) ("OpenPBR material parameters").

### Surface wetness: particles stay dry
Opaque particle billboards (smoke, sparks) in the rain were darkened and glossed as wet surfaces when open to the sky. Surfaces flagged as particles now skip the wetness and the water coat.
- Commits: the commit that adds this entry.
- Docs: [Wetness.md](../documentation/Wetness.md) ("Shading").

### Wetness as a coat
With `rtx.wetness.asCoat`, surfaces the energy-conserving BSDF shades get wet as a clear water coat (water's IOR) over the material instead of by lowering its roughness, and porous surfaces darken through the coat; other surfaces keep the plain wetness. The coat code is only in the `layers` kernels, which latch at the first wet frame and are prewarmed while the coat is possible, so nothing changes with the option off (default kernels byte-identical apart from a stripped debug name). Frames without the `layers` kernels (mode Legacy) get no coat word, and materials created under mode All no longer make the coat possible in Opt-in.
- Options: added `rtx.wetness.asCoat` (default off), `rtx.wetness.coatWeight` (default 1). Preset-independent: a look choice, not a quality trade-off.
- Commits: ee28c38cb90, 627c09bd6fb, bc5dbe7bcc6, and the commit that adds this entry; review fixes: 74818c6b85e and the commit that adds this line.
- Docs: [Wetness.md](../documentation/Wetness.md) ("Wetness as a coat"), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) ("Coat", "Layers variant").

### Split coat PSR: sky misses and ReSTIR GI specular
Two fixes to split coat PSR (still off by default). A split pixel whose PSR ray misses (a wet street reflecting the sky) now integrates its kept surface on every frame at pdf 1, since the sky along the ray is already in the radiance; the kept surface was lit on only 1 - p of the frames before, with up to 4x the variance. The pdf of 1 is written on the frames that selected the kept surface too, which would otherwise come out (1 + p) times too bright. ReSTIR GI final shading now adds the PSR surface's ReSTIR specular on every frame with its MIS weight, also on frames that integrate the kept surface, where it was scaled down by the selection probability, and gives the NEE cache's first-bounce sample its MIS weight on those frames too; that darkening is derived from the code, not measured, so a switch keeps the old path for an A/B. DLSS-RR albedo guides, analytic-light highlights on a mirror coat and the dense passes' flags are documented as known limits.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.splitCoatPsrReSTIRGISpecularSelectedOnly` (default off: the corrected path; preset-independent, a comparison switch).
- Commits: d309df7cd05, c2adbee7a61, and the commit that adds this entry; review fixes 1ea9c6a9df0 and the commit that adds this line.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) ("Split coat PSR", "Known limits", "GPU check: ReSTIR GI specular").

## 2026-12-07

### NUMOS: the sky below the horizon continues the horizon
Below the eye's horizon the sky now continues the horizon's colour (its own azimuth's at the horizon, fading to the horizon's average 0.2 rad further down), instead of a lit ground seen through the air: a game's terrain ends short of the true horizon, so wherever a view ray passed its edge (map edges, gaps in the distant terrain) the lower half of the sky read as black. Rays that leave a surface downward and miss (indirect, reflections) also see the horizon colour now. `rtx.atmosphere.groundAlbedo` no longer lights a ground below the horizon; it still sets the ground bounce in the lower sky and on cloud bases.
- Commits: NUMOS a9d1539, fee3f73, 799e3b7 (regenerates the pass table fee3f73 left stale: ten cloud pass hashes, so clean builds no longer fail on `passes.inc is out of date`); 2218bb8a1f4, 6260fc2f92c and the commit that adds this entry.

### Energy-conserving BSDF: split coat PSR
Coated pixels where only one specular lobe is a mirror (a mirror coat over a rough or diffuse base, or a rough coat over a base mirror) can take reflection PSR: the mirror lobe leaves as a PSR ray whose surface is the primary surface, and the first hit with its other lobes stays as a secondary surface, one of the two integrated per frame. Wet streets, lacquer over wood and clear coat over rough paint get the mirror quality of PSR instead of none; the energy matches PSR off.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.enableSplitCoatPsr` (default off; preset-independent, since it changes what a material looks like rather than trading quality for speed).
- Not yet measured: SPIR-V identity of the default kernels, furnace, energy on/off, noise, NRD and DLSS-RR guides, frame time (checklist in `deploy/bsdf-plan/ROUGH-COAT-PSR.md`).
- Commits: 2ae42b13f66, e8ef02da892, 8cf4a8d890f, 43dd618a85f, 481b2143a0a, 9d0a44f67cc, 9508a4113e8; review fixes 6d989120d0c, f18acb80835, 6ce85289ca2, d20338398cf, ed50e4e29fd, 68d3d9dd1c3, 07824602db1; merge with F82 4c3b1182722, c76fb4a5408; and the commit that adds this line.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md) ("Split coat PSR").

### Energy-conserving BSDF: F82-tint metal Fresnel and authored thin-film IOR
Metals shaded by the energy-conserving BSDF can now take OpenPBR's `specular_color` as the tint of their Fresnel (Hoffman's F82-tint model), so gold, copper and brass get their coloured grazing reflection, with the energy compensation, lobe probabilities and denoiser guide following the tinted Fresnel. A white tint is Schlick's Fresnel exactly; partly metal texels tint only their metal share, and a dark tint on a low F0 is limited so the Fresnel stays non-negative. Only materials that can have a metal texel carry the tint. The OpenPBR `thin_film_ior` input (API `remixapi_MaterialInfoOpenPbrEXT` revision 5, version 1.14) sets the film's IOR, 1.5 by default. The per-pixel metalness travels in the third channel of the layer image, which grows from RG8 to RGBA8 while layered materials are loaded. Kernels without the layer code are unchanged.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.enableMetalTint` (default off; preset-independent, it is a look feature with no performance trade-off).
- Commits: bdfe478c297, c3499f054a1, 1dba6e71b1f, 8455314a422, 3fd72793675, 3a490f79ca3, 317e45f532f, 2c9ef74b6e1, and the docs commit that completes this entry.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md), "Metal tint (F82)"; [RemixApi.md](RemixApi.md), "OpenPBR material parameters"

### Fix: thick translucent first hits lost their medium with subsurface scattering off
With both `rtx.subsurface.enableThinOpaque` and `rtx.subsurface.enableDiffusionProfile` off, the G-buffer reads of the PSR prepare pass and of `polymorphicSurfaceMaterialInteractionReadFromGBuffer` zeroed `idata0` for every surface type, though for a translucent surface it is the source material index (and for a portal its portal index), so a ray entering thick glass at the first hit took surface material 0 as its medium. Only opaque surfaces have it zeroed now. Inherited from upstream (the read helper since 2023, the prepare pass since its addition in 2026-05); scenes with either option on (the default) are unchanged.
- Commits: 07a4ead9072.

### Spec/gloss metals: dirt painted only into the gloss channel becomes a non-metal
Spec/gloss content often keeps a metal's full specular level under its dirt and wear and paints the dirt only into the gloss channel, so metal-from-specular texels rendered it as rough metal at the clean metal's reflectance: bright grey blotches catching the sky where the source game shows dark grime. A gloss band now blends such texels from metal to a non-metal that keeps the texture's base colour and the standard 0.04 F0. Preset-independent: it changes how materials are read, not quality against cost.
- Options: added `rtx.opaqueMaterial.specularMetalGlossLow` and `rtx.opaqueMaterial.specularMetalGlossHigh` (default 0 and 0, off; menu: Host Integration (API)).
- Commits: this branch (`fix/20261207-metal-dirt-mask`). Not built or measured yet.

### Remix API: every pNext walk stops at 64 structs
A cyclic pNext chain from an API plugin (for example a struct whose stack slot was reused while still linked) no longer hangs the runtime: `pnext::find`, the asset key lookup, the host texture import lookup in `CreateTexture`, the API recorder and the 32-bit bridge client's material, mesh, instance and light chains now stop after 64 structs, like the newer extension lookups, and log a warning once per walk. A cut chain counts as not containing the struct, `CreateTexture` returns `REMIXAPI_ERROR_CODE_INVALID_ARGUMENTS` for one, and the bridge client sends only the structs before the cut.
- Commits: 87bb76db931, and the bridge client commit.

## 2026-12-06

### Energy-conserving BSDF: reflection PSR for mirror coats
A pixel whose OpenPBR coat and base specular lobe are both mirrors now takes reflection PSR, with the two lobes merged into one mirror lobe whose throughput is the sum of theirs, so its sampled light converges to the same image as without PSR. Glints of analytic lights on such a coat come only from the PSR ray, as for uncoated mirrors. Coat and fuzz are tested by the pixel's weights, so a coat weight of 0 from the texture or the roughness ramp no longer blocks PSR. Rough coats, fuzz lobes and diffuse bases still take none. The PSR prepare pass gets a `layers` twin, so its default kernels carry no layer code.
- Fix: under a coat, a thin film makes the base lobe present even where the base F0 is below 1/256, so a rough film blocks PSR and a mirror film keeps its iridescence in the PSR attenuation.
- Fix: a rough coat whose average reflectance (weight x average Fresnel) is below 1/256 no longer blocks PSR, so a coat weight ramp over a mirror base does not draw a PSR seam at its first non-zero texel. The seam moves to about weight 0.044 (IOR 1.5), where the dropped lobe is too faint to see.
- Commits: the commit that adds this entry; the fixes after review.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md), "Coat and PSR"
### Sharpening no longer draws a black ring around the sun
The sharpening pass after DLSS, DLSS Ray Reconstruction, XeSS and TAA-U runs on the linear HDR image before tone mapping. Next to very bright pixels such as the sun, its overshoot went far below zero, which tone mapped to a black ring, and at the sun itself it could overflow the half float target. The pass now sharpens on a reversibly compressed copy of each tap, with the compression knee at the mean brightness of the 3x3 so the strength and edge detection are the same at any exposure. Undershoot is limited to an eighth of the darkest tap and overshoot to a sixteenth of the remaining headroom, NaN and infinite input taps are sanitized, and the result stays finite. HDR values, including the sun's, pass through unclamped. Sharpening of ordinary texture detail is about the same strength as before.
- Options: none changed (`rtx.sharpening`).
- Commits: see the branch.

## 2026-12-05

### Linux build: job count from available RAM
`scripts/build-linux.sh` without `-j` picks one ninja job per 1.5 GB of available RAM above 8 GB, at most 16 and the CPU count, instead of one job per CPU. One job per CPU could run a 32-thread machine out of memory beside a game, and the usual manual `-j 8` left half the CPU idle in the C++ step.
- Options: `build-linux.sh -j` defaults to automatic.
- Measured (Linux cross-build, 16-core / 32-thread desktop, 60 GB, C++ step only, shaders already built): 183 s at `-j 8`, 121-127 s at `-j 12`. 12 jobs took 6-9 GB of RAM.

### Energy-conserving BSDF: OpenPBR thin film, and its energy fix
Where the energy-conserving BSDF shades a thin-film material, the film is now an Airy sum per colour channel (IOR 1.5, base IOR per channel from F0, interference fading with thickness like a spectral integral, the coat as the medium above it) instead of the legacy film, and the energy terms use the film's reflectance: before, they used the Schlick F0 while the lobe used the film, so a white dielectric with a film reflected more than 1. Legacy mode and non-OpenPBR materials in Opt-in keep the legacy film. The film is in the `layers` kernels only; a thin-film material selects them outside Legacy, so the default kernels stay identical. Debug view 922 (BSDF Furnace, thin film) checks the energy.
- Commits: the commit that adds this entry.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Energy-conserving BSDF: coat weight from a texture and from the base roughness
Where the coat is can now vary per texel: the coat weight is the material's weight times a channel of a coat-weight texture (OpenPBR `coat_weight` map) times a base-roughness ramp (full below a min roughness, none above a max, smooth between), so worn paint keeps rust matte. The coat and fuzz moved to a second extension entry per material (the BSDF entry), so layered materials take them too, and the per-pixel weight reaches the G-buffer passes through an RG8 layer image per surface, allocated only once a layered material is loaded. Default kernels are unchanged (SPIR-V identical to the Stage 2 tip); materials without the new inputs are unchanged.
- API: `remixapi_MaterialInfoOpenPbrEXT` revision 4 (version 1.13): `coatWeightTexture`, `coatWeightTextureChannel`, `coatRoughnessRampMin`, `coatRoughnessRampMax`, appended (body 112 bytes); the 88-byte body stays valid. Not breaking.
- USD: the coat inputs are renamed `clear_coat_*`; new `clear_coat_weight_texture`, `clear_coat_weight_texture_channel`, `clear_coat_roughness_ramp_min` / `_max`.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Auto exposure: pre-exposure steps no longer restart Ray Reconstruction
Indoors, auto exposure could fall into a repeating brightness and green-tint cycle: each pre-exposure step reset Ray Reconstruction, and the meter adapted to the restarted frames far enough to cause the next step. Ray Reconstruction is now told the pre-exposure (as DLSS-SR already was) and keeps its history across a step. The auto exposure meter also holds the exposure for 8 frames after a step. Volume ReSTIR no longer reuses reservoirs across a step, and the NEE cache's preserved light samples are rescaled on a step, as the other histories are.
- Commits: the commit that adds this entry.

### Energy-conserving BSDF: coat effects on the base, emission and light selection
The OpenPBR coat now changes the base under it as OpenPBR does: the base's dielectric F0 (and its f90) drops for the blended IOR ratio of base and coat, the base is roughened by the coat, the darkening is baked into the albedo when the material is created, and emission is seen through the coat (attenuated and tinted). The denoisers' roughness guide blends continuously from the base's to the coat's by the coat's energy share instead of switching. The RTXDI target and the light-selection weight include the coat. Materials without a coat are unchanged.
- Commits: the commit that adds this entry.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Energy-conserving BSDF: `layers` shader twins
Coat and fuzz code moved behind `OPAQUE_MATERIAL_LAYERS`. The kernels that run with default settings (integrate direct, integrate indirect SHaRC ray generation and closest hit, NEE, ReSTIR GI final shading, the three RTXDI passes, the slim RayQuery G-buffer) are built without it and get a `layers` twin with it; demodulate has an explicit `demodulate_layers` variant. The twins are bound once a coated or fuzzed material has been created (mode not Legacy) and for debug views 918 to 921, so scenes without layered materials run the kernels from before coat and fuzz. New `//!twin` directive in `compile_shaders.py` and `ShaderManager::setTwinSuffix`.
- Limits: the twins are not prewarmed, so the first coated or fuzzed material compiles them.
- Commits: the commit that adds this entry.
- Docs: [ShaderVariants.md](ShaderVariants.md), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Energy-conserving BSDF: OpenPBR fuzz
A material shaded by the energy-conserving BSDF can now have OpenPBR's fuzz: a sheen layer of fibres over the coat and the base, for cloth, velvet and dust. The lobe is OpenPBR 1.1's sheen (Zeltner et al. 2022, an LTC with MaterialX's fitted albedo and coefficients, so no table), sampled exactly; it is layered by albedo scaling, so a white fuzz over a white base still reflects exactly the light it receives, and it goes to the diffuse signal. The diffuse albedo guide of a fuzzy pixel includes the fuzz, so demodulation does not divide the fuzz by a dark base albedo; demodulation writes that guide back to the albedo texture, which composite and DLSS-RR read. Fuzzy materials never take PSR. Materials without a fuzz (fuzz weight 0) are unchanged, bit for bit. Debug views 919 (BSDF Furnace, fuzzed) and 920 (coated and fuzzed) put a white fuzz, and a white coat and fuzz, over the furnace materials.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.enableFuzz` (default off; "OpenPBR Fuzz" next to "OpenPBR Coat" in Host Integration (API)). Off, materials are built without their fuzz, as before.
- Fix (final in-game pass): changing `enableFuzz` at runtime now re-translates every draw, so instances the Remix API retains (static world objects) gain or lose their fuzz at once; before, they kept the setting they were built under.
- Fix (final in-game pass): the specular albedo guide for demodulation, NRD and DLSS-RR of a pixel with OpenPBR layers now includes them: base x (1 - w E_coat) x coat tint + w E_coat, under the fuzz's (1 - w E_fuzz). Without the coat, NRD showed bright white blotches along the normal detail on mirror-coated surfaces. Pixels without layers keep their guide bit for bit.
- Menu: "New BSDF (All Materials, Coat and Fuzz)" in Host Integration (API) is one switch for comparisons. On sets `rtx.opaqueMaterial.energyConservingBsdf.mode` to All with `enableCoat` and `enableFuzz`, and off sets Legacy. It adds no option.
- Debug view 921 ("Primary Albedo Guide after Demodulation") shows the albedo as composite and DLSS-RR read it, with the fuzz guide written back (view 23 shows the G-buffer albedo before demodulation).
- Remix API 1.12: `remixapi_MaterialInfoOpenPbrEXT` revision 3 reads the fuzz fields (`REMIXAPI_OPEN_PBR_FLAG_FUZZ`), from revision 1 and 2 bodies too; same body. USD inputs `fuzz_weight`, `fuzz_color`, `fuzz_roughness` on `AperturePBR_Opacity` (also declared in its MDL).
- Limits: a layered material has no fuzz, as for the coat; the RTXDI target function uses the base lobes only; the fuzz uses the base's shading normal; thin-opaque diffuse transmission is not attenuated by the fuzz (only its lobe probability is).
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Energy-conserving BSDF: OpenPBR coat
A material shaded by the energy-conserving BSDF can now have a clear coat (lacquer, car paint, a wet film): a dielectric GGX lobe with its own roughness and IOR over the base, layered by albedo scaling, so a white coat over a white base still reflects exactly the light it receives. The base gets what the coat lets through, tinted by `coat_color`, and its diffuse is darkened by light the coat reflects back (`coat_darkening`). The coat goes to the specular signal; the denoisers' roughness guide is the coat's where the coat reflects more than the base specular lobe, so a sharp coat over a rough base is not blurred like the base. Coated materials never take PSR. Materials without a coat (coat weight 0) are unchanged, bit for bit. Debug view 918 (BSDF Furnace, coated) puts a white coat over the furnace materials.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.enableCoat` (default off; "OpenPBR Coat" under the energy-conserving BSDF controls in Host Integration (API)). Off, materials are built without their coat, as before.
- Fix (final in-game pass): changing `enableCoat` at runtime now re-translates every draw, so instances the Remix API retains (static world objects) gain or lose their coat at once; before, they kept the setting they were built under.
- Fix (final in-game pass): a mirror coat (coat roughness near 0) is evaluated consistently with its sampling PDF, as the base specular lobe; the furnace's evaluated estimator read up to 3.98 on roughness-0 coat rows (light sampling and MIS weights were off), now within the furnace gate.
- Remix API 1.12: `remixapi_MaterialInfoOpenPbrEXT` revision 2 reads the coat fields (`REMIXAPI_OPEN_PBR_FLAG_COAT`), from revision 1 bodies too; same body. USD inputs `coat_weight`, `coat_color`, `coat_roughness`, `coat_ior`, `coat_darkening` on `AperturePBR_Opacity` (also declared in its MDL).
- Limits: a layered material (`remixapi_MaterialInfoLayersEXT`) has no coat, since its layer list holds the coat's words; the RTXDI target function uses the base lobes only; the coat uses the base's shading normal; the base's F0 is not reduced for the coat's IOR.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

## 2026-12-04

## 2026-12-09

### NUMOS: haze v3 rolling fog wisps, fog on the measured ground, ground level on water
NUMOS moves to the haze v3 sky fixes: rolling fog breaks into separate wisps with clear air between them and into 3D banks sized from the fog's visibility, the ground under the fog reflects light into it (Ground Albedo), and Ground Level: Auto counts only ground in view, remembers what it measured and follows the low land, so the v3 fog now stands on that ground and lies below a player who climbs a hill or a roof. The runtime names the translucent instance bit as ground surface, so by a lake or the sea the ground level is the water's surface and not the bed.
- Options: added `rtx.atmosphere.hazeRollWispGaps` (default 1; it does nothing while `hazeRollTurbulence` is 0, the default), Haze > Haze renderer > Rolling fog > Wisp Gaps. Default flipped `rtx.atmosphere.hazeGroundFromCamera` → false. `rtx.atmosphere.hazeRollFeatureMeters` default 40 → 0, which sizes the wisps from the fog's visibility. All three apply only while `hazeMode` is not Legacy.
- Commits: the NUMOS bump to 4496718, the ground surface mask, the UI and this entry.

## 2026-12-05

### NUMOS: weather presets with v3-only keys
A weather preset line written `v3.rtx.atmosphere.<name> = <value>` applies only while `rtx.atmosphere.hazeMode` is not Legacy. This lets the fog presets that use cloud layer 2 as ground fog (Fog, Glowing Sea, Rad Storm) turn it off under v3 and use the v3 height and rolling fog, while legacy keeps its look. Under v3 a game's `__sky.settings` `key=base` entry leaves those keys alone, and the preset editor lists them under Haze v3 overrides.
- Options: none.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### NUMOS: haze v3 fog diffusion and the sky light from the sky-view LUT
Under `rtx.atmosphere.hazeMode` 1, the sun and sky light that thick fog scatters many times now diffuses down through the layer: a two-stream (Eddington) solution with delta scaling for the forward peak and a black ground. Before, the scattering orders carried only the sun and the scattered sky light was lost, so deep fog read half as bright as the reference under a bright sky. The fog's sky light now comes from the sky-view LUT through the fog above and below it, the same radiance the reference samples. In Foggy noon, with the default, v3 is within 5 % of the 64-bounce reference on surfaces and sky, and the single-scattering sun and sky terms within 2 %. The reference's random walk now samples free flights in closed form through the height fog and ends them at the ground, so deep paths no longer die early.
- Options: added `rtx.atmosphere.hazeFogDiffusion` (default 0.95; it applies only under `hazeMode` 1, which is off by default) and `rtx.atmosphere.hazeReferenceLights` (default 0, All). `hazeReferenceMaxBounces` now goes up to 64. Haze > Haze renderer.

### NUMOS: haze v3 in reflections, refractions and indirect rays
Under `rtx.atmosphere.hazeMode` 1, reflected and refracted primary surfaces (PSR) are fogged along the bounced segment as well as along the view ray, and secondary rays that miss the scene see the sky through the fog from their origin instead of the raw sky, so puddles and water no longer reflect a clear sky through thick fog. The far haze LUT measures azimuth from the sun and packs its resolution toward it, so the glow around a low sun no longer smears across texels. Sky light reaching the fog from below now comes off a ground that is itself lit through the fog, so thick fog near the ground is no longer lit by half an unfogged sky. The reference mode keeps accumulating while a free camera stands still.
- Options: none.
- Measured (RTX 5080, haze cost over no air): 1080p native 0.30 ms in Foggy noon, 0.39 ms clear, 0.18 ms interior (legacy 0.84, 1.28, 0.82 ms); 1440p native 0.50, 0.36, 0.31 ms (legacy 1.70, 2.18, 1.42 ms).
- Commits: the commit that adds this entry.

### NUMOS: haze v3 fog content (scattering orders, droplets, rolling fog, fog volumes, interiors)
Under `rtx.atmosphere.hazeMode` 1 the fog is lit by its higher scattering orders: each order scatters less, sees less of the fog toward the sun or lamp and is less forward, so thick fog glows from within instead of turning grey, while thin fog keeps exact single scattering. Sky light now reaches into the fog only as far as the fog above and below lets it. The fog can scatter like real droplets of a chosen size (a fitted Mie phase function), roll in wisps and banks that drift with the wind (band-limited to the haze grid, so it neither flickers nor trails), and be shaped by local fog volumes (box or ellipsoid, adding, removing or replacing fog). In interior cells the exterior's sun, sky, atmosphere and height fog stay outside; the room gets its own optional fog and fog light. The reference mode grades all of it.
- Options: added `rtx.atmosphere.hazeFogOctaves` (default 3), `hazeFogOctaveScatter`, `hazeFogOctaveExtinction`, `hazeFogOctaveAnisotropy` (default 0.5 each), `fogDropletSizeMicrons` (default 0 = Fog Anisotropy), `hazeRollTurbulence` and `hazeRollPatchiness` (default 0 = no rolling fog), `hazeRollFeatureMeters`, `hazeRollWindSpeed`, `hazeRollWindDirection`, `hazeRollFollowCloudWind`, `hazeInteriorFogVisibilityMeters` and `hazeInteriorAmbient` (default 0), and the test volume `hazeTestVolume*` (default off). All apply only while `hazeMode` is 1 or 2. Haze > Haze renderer. `fogMultipleScattering` does not apply under `hazeMode` 1, which has its own.
- Commits: the commit that adds this entry.

### NUMOS: haze v3 lamp light, glow and gobos
Under `rtx.atmosphere.hazeMode` 1 the scene's lights now light the haze: each froxel integrates every nearby light in closed form along its depth (spot lights clipped to their cone), and the bright core right around a lamp, which froxels are too coarse for, is evaluated per pixel for the few lights nearest each screen tile and handed over to the froxels smoothly. Spot lights with a gobo project it into the haze: Remix bakes the gobos of the most important gobo lights (up to 8) into a small mipmapped atlas each frame with its own gobo functions, so the shafts line up with the pattern on the surfaces, and the haze reads it at the mip of its footprint. The haze is relit every frame, so moving, flickering and animated-gobo lights leave no trail. The reference mode adds the local lights with shadow rays.
- Options: added `rtx.atmosphere.hazeGlowTileMaxCount` (default 8, 0 turns the per-pixel glow off) and `rtx.atmosphere.hazeGlowWindowFroxels` (default 3). Both apply only while `hazeMode` is 1. Haze > Haze renderer.
- Commits: the commit that adds this entry.

### NUMOS: haze v3 far field
Under `rtx.atmosphere.hazeMode` 1 the haze beyond the froxel range is lit the way the froxels light it: the atmosphere from the far LUT, and the fog integrated in two Gauss-Legendre nodes of its opacity with the sun (atmosphere, clouds and fog toward the sun), the sky and the fog's multiple scattering at each node, so there is no seam where the froxels end. Debug views 935-937 check it: the far field against the froxels where both cover the same air, the haze along the range, and the composite of a black surface at infinity against the sky.
- Options: none. Debug views 935 (envelope against froxels), 936 (range profile), 937 (full sky identity).
- Commits: NUMOS haze v3 1.3: far field, debug views 935-937.

## 2026-12-04

### NUMOS: haze v3 renderer and haze reference (`hazeMode`)
A second haze renderer behind `rtx.atmosphere.hazeMode`, with legacy still the default. V3 lights the near field's medium per froxel with no history and no ray queries, integrates it with an optical-depth residual, and composites sky and surface pixels with one opacity-fraction lookup and exact per-pixel transmittance. It owns the air in front of every pixel, so Remix's volumetrics (except the particle and decal consumer cache) and the depth-based fog are off while it runs. The reference mode is a slow per-pixel path-traced march (sun and sky shadow rays, fog multiple scattering) accumulated while the camera is still, for grading the real-time haze. V3 has no local-light glow yet, and its haze is unshadowed.
- Options: added `rtx.atmosphere.hazeMode` (default 0 = legacy), `hazeEyeHeightWorldUnits`, `hazeGroundFromCamera`, `hazeReferenceShadows`, `hazeReferenceMaxBounces`, `hazeReferenceSteps`, and the test media `hazeTestMedium` (default off) and `hazeTestEmission`. Debug views 930-934: haze in-scatter, transmittance, reference error, haze only, sky identity.
- Commits: the commit that adds this entry.

### Faster shader builds: content cache, one linked shader object, one-pass rebuilds
- **One build, not two.** The build scripts build the `rtx_shaders` target in its own ninja run before the rest, so a shader change reaches `d3d9.dll` in one build instead of two.
- **No full shader rebuild on Linux.** `compile_shaders.py` maps the Wine paths (`Z:\...`) that slangc writes into its depfiles back to Unix paths, so Linux builds no longer recompile every shader variant on every build.
- **Shader cache.** Compiled SPIR-V is kept in a cache keyed on the compile command, the tool binaries and the content of every dependency, much like ccache's direct mode. A clean build dir, a branch switch, a second worktree or a touched-but-unchanged file restores variants from the cache instead of recompiling them. The cache is at `~/.cache/remix-shader-cache` or `%LOCALAPPDATA%\remix-shader-cache`.
- **One linked shader object.** The SPIR-V is linked into `d3d9.dll` from one generated COFF object, `rtx_shaders_data.obj`, instead of hundreds of MB of `xxd` hex in the headers. A shader header now holds only an `extern` declaration and the size, and is rewritten only when that shader changes. A shader edit therefore recompiles one C++ file, not the files that include 380 MB of hex. The embedded bytes are identical to the `.spv` output.
- **Dev builds.** `build-linux.sh -d` and `build.ps1 -Dev` build with `-Drelease_build=false` into a separate `...Dev` build dir. They skip the spirv-opt pass list and the second validation, so the shaders are slower on the GPU: use dev builds for iteration, never for performance numbers.
- **Fixes.** `compile_shaders.py` captures tool output through temp files, so a Wine service that inherits a tool's stdout no longer hangs the build after the last shader.
- Options:
  - New `compile_shaders.py` arguments: `-jobs N`, or env `REMIX_SHADER_JOBS` (default: CPU count), and `-object <path>`.
  - Cache env: `REMIX_SHADER_CACHE=0` turns it off, `REMIX_SHADER_CACHE_DIR` moves it, `REMIX_SHADER_CACHE_MAX_GB` caps it (default 8, oldest entries pruned).
- Measured (Linux cross-build, 9950X3D, `-j 12`, all 585 variants):

  | Build | Shaders | Rest of build | Relink |
  |---|---|---|---|
  | First build, empty cache | 435 s, about 235 MB cached | 23 s | yes |
  | No-op | 1 s (before: every variant recompiled) | 1 s | no |
  | Touched, unchanged shader | 1 s, restored | 1 s | no |
  | Edited shader | 1 s + that variant | 8 s, 1 C++ file | yes, same build |
  | Clean build dir with a warm cache | 5 s | full C++ build | yes |

- **Job counts follow the machine.** `build.ps1 -Jobs` now defaults to one ninja job per 4 GB of RAM, at most 16 and the CPU count, instead of 4. The shader step defaults to one thread per 2 GB of RAM, at most the CPU count.
- Measured (Windows, MSVC, 16-core laptop with 64 GB, `build.ps1`):

  | Build | Wall time |
  |---|---|
  | Clean, empty shader cache, `-Jobs 4` (old default) | 610 s (shaders 314 s) |
  | No-op, including `meson install` | 21 s |
  | Clean, warm cache, `-Jobs 8` | 185 s |
  | Clean, warm cache, `-Jobs 12` | 151 s |
  | Clean, warm cache, `-Jobs 16` (new default on 64 GB) | 142 s |

  No C3859, C1076 or slangc crash at any job count. cl.exe peaked at 8.2 GB in total at 16 jobs, with 42 GB still free.
- Commits: the commit that adds this entry.

### Energy-conserving BSDF: per-material opt-in and OpenPBR inputs
A material can now opt in to the energy-conserving BSDF and carry OpenPBR inputs: with the mode "Opt-in materials only" it is shaded by the new BSDF while its neighbours stay legacy. Its `specular_weight`, `specular_color` and `specular_ior` become its dielectric F0 and `base_diffuse_roughness` its EON diffuse roughness, only where the new BSDF shades it; the legacy BSDF ignores them, and materials without them keep their keys and look.
- Remix API 1.12: `remixapi_MaterialInfoOpenPbrEXT` (revision 1, with the coat and fuzz fields reserved for later revisions). USD inputs `bsdf_model`, `specular_weight`, `specular_color`, `specular_ior`, `base_diffuse_roughness` on `AperturePBR_Opacity` (also declared in its MDL); other runtimes ignore them.
- Options: `rtx.opaqueMaterial.energyConservingBsdf.mode` 1 now shades opted-in materials.
- Fix (2026-12-05): changing `rtx.opaqueMaterial.energyConservingBsdf.mode` at runtime now re-translates every draw, so instances the Remix API retains (static world objects) pick up the opt-in; before, they kept the mode they were built under until re-described.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Optional energy-conserving opaque BSDF
The legacy opaque BSDF loses the light that scatters more than once on a rough specular lobe (a white metal at roughness 1 keeps 31 to 64 percent) and its Hammon diffuse ignores the material's F0, so a non-metal with a raised F0 reflects up to 86 percent more light than it receives. The new mode multiplies the specular lobe by a multiple-scattering factor (Turquin 2019) and gives the diffuse lobe (energy-preserving Oren-Nayar, Lambert by default) only what the specular lobe leaves, from a 32x32 split-sum table generated by `scripts/gen_bsdf_energy_table.py`; the same table weighs the lobe choice and gives the denoisers their specular albedo guide. Rough metals get brighter, glossy non-metals with a raised F0 get darker in the diffuse, standard materials change little. Materials keep their data, and the Legacy mode renders as before. Debug view 917 (BSDF Furnace) integrates test materials under a white environment with the path tracer's material functions.
- Options: added `rtx.opaqueMaterial.energyConservingBsdf.mode` (0 Legacy, the default; 1 Opt-in materials only, the same as Legacy until materials can opt in; 2 All opaque materials) and `rtx.opaqueMaterial.energyConservingBsdf.diffuseRoughnessScale` (0, Lambert), under Host Integration (API). Preset-independent: they change the look, not the quality level.
- Fix (2026-12-05): near roughness 0 (below perceptual roughness 0.1) the specular lobe's evaluated value is now consistent with its sampling PDF. The PDF clamps its visible normal distribution at the fp16-safe maximum while the value did not, so light sampling and MIS saw up to 4x the right weight on mirror-like surfaces; the value is now written from the same PDF there (G2/G1 x PDF / n.l) and clamped as a projected weight. Above perceptual roughness 0.1 the value is unchanged; Legacy is unchanged.
- Commits: the commit that adds this entry.
- Docs: [EnergyConservingBsdf.md](../documentation/EnergyConservingBsdf.md)

### Specular occlusion: view angle sign fixed
The occlusion factor took n.v with the view direction reversed (it already points to the viewer), so n.v was at most 0 and every view was occluded as if grazing: the reduction did not depend on the view angle. It now uses `dot(shadingNormal, viewDirection)`; `test_specular_occlusion` checks the sign convention. Specular occlusion results measured before this fix (deploy/bsdf-plan/RESULTS.md, Stage B) were taken with the bug.
- Commits: the commit that adds this entry.

### Specular occlusion: the forced grazing option shows in the menu
While `rtx.specularOcclusion.enable` is on, the "Grazing Reflection Follows Material F0" checkbox shows checked and disabled, with a tooltip, since the option is forced on then. Known limits of the grazing rule are listed in [RemixApi.md](RemixApi.md) (Specular occlusion).
- Commits: the commit that adds this entry.

## 2026-12-03

### Specular occlusion
A path tracer traces the mesh and cannot see the relief a normal map stands for, so rough ground of wood chips or dirt kept reflecting the sky at shallow angles where the relief would block most of it. A material can now declare an occlusion value (Remix API 1.11 `remixapi_MaterialInfoSpecularOcclusionEXT`, or the USD inputs `specular_occlusion_constant` and `specular_occlusion_strength`); the runtime multiplies the material's F0 by a cone-cone estimate (Oat and Sander 2007, Jimenez and others 2016) that grows toward grazing angles and on smoother surfaces, and the grazing reflectance follows. One reflectance for every path, so RTXDI, ReSTIR GI and the denoiser guides need no change. The occluded energy is lost. Lagarde and de Rousiers 2014 is selectable for the A/B and goes once one estimator is kept. Materials without an occlusion value, and the option off, render as before.
- Options: added `rtx.specularOcclusion.enable` (default off; forces `rtx.opaqueMaterial.grazingFollowsBaseReflectivity` on), `rtx.specularOcclusion.strength` (1), `rtx.specularOcclusion.estimator` (0 = cone-cone, 1 = Lagarde), under Host Integration (API).
- Fix (2026-12-05): changing `rtx.specularOcclusion.enable` at runtime now re-translates every draw, so instances the Remix API retains (static world objects) pick up the change; before, they kept the state they were built under until re-described.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md)

### Grazing reflection follows the material's F0
Every non-metal reflected its surroundings fully at grazing angles (a Fresnel f90 of 1) whatever its F0, so a dark rough ground seen from standing height took a grey, colourless sky sheen even where the content gives it almost no specular; lowering F0 alone did not remove it. With the option the grazing reflectance is the material's largest F0 channel divided by 0.039 (times opacity), capped at 1: unchanged at the standard 0.04 and above (painted surfaces, tiles, bright metals), proportionally less below, none at zero. Computed from the F0 every path already has, so direct light, sampled reflections, RTXDI, ReSTIR GI and PSR stay consistent; the specular albedo guide for NRD and DLSS-RR follows the same rule. Near-black metals lose part of their grazing reflection. Legacy materials with `rtx.legacyMaterial.specularLevel` below 1 lose grazing reflection in proportion; leave `rtx.legacyMaterial.fresnelGrazing` at 1 with this on.
- Options: added `rtx.opaqueMaterial.grazingFollowsBaseReflectivity` (default off), a checkbox under Host Integration (API). Preset-independent: it changes the look, not the cost.
- Commits: the commit that adds this entry.

### Dielectric specular for highlights only
A material's own dielectric F0 also tinted everything it reflected, while some content draws its specular only as highlights from lights. In Fallout 4 only materials with an environment map reflect their surroundings; the shower curtain (a shiny plastic with a high specular level) came out as a grey mirror of the room where the game shows a blue curtain with highlights. With `REMIXAPI_DIELECTRIC_SPECULAR_FLAG_DIRECT_ONLY` (revision 2 of `remixapi_MaterialInfoDielectricSpecularEXT`) the F0 drives light-source highlights, and sampled reflections use at most the standard 0.04. Checked in Fallout 4 at Concord at noon: the red truck's paint keeps the game's saturated red where the full F0 gave it a pink sky sheen, and the bathroom tiles keep their highlights. Sampled reflections that ReSTIR GI reuses are evaluated with the full F0.
- Options: added `rtx.hostImport.enableDielectricSpecularDirectOnly` (default off), a checkbox under Host Integration (API). Preset-independent: it changes the look, not the cost.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "Dielectric specular (1.10)"
## 2026-12-03

### NUMOS: a game's own sunlight on surfaces (`sunGroundColor`)
NUMOS moves to 34c11e9. A game that colors its sunlight through the day reports the color on the ground; as a factor on `sunIlluminance` it compounded with the atmosphere's transmittance, so Fallout 4's 18:30 sun (4.5 degrees up) came out far weaker and duller than the game's warm orange one, and it dimmed the sky with it. `sunGroundColor` is the ground sunlight relative to a clear sun 60 degrees up; when set, the scene's sun light takes it in place of the transmittance at the sun's elevation, and the sky, clouds and haze keep the physical sunlight. Sky menu: Sun > Sunlight on the Ground.
- Options: added `rtx.atmosphere.sunGroundColor` (default 0, 0, 0 = physical). Preset-independent: a look.
- Commits: the commit that adds this entry.

### NUMOS: fog multiple scattering
NUMOS moves to 0ed0581. The height fog scattered light once, so thick pale fog came out grey and darker than the ground it hides: in Fallout 4's Foggy weather the game's fog is 1.17x the brightness of a sunlit road and Remix's 0.58x. With the new option the fog's higher scattering orders are added as a gain on its isotropic sun and sky light, bounded so a deep layer glows like the diffuse reflectance of a semi-infinite medium of the fog's albedo (about 0.63 at albedo 0.95), less in a thin layer. Sky menu: Ground fog > Fog Multiple Scattering.
- Options: added `rtx.atmosphere.fogMultipleScattering` (default off). Preset-independent: a look, at no measurable cost (a few multiplies per froxel sample).
- Commits: the commit that adds this entry.

## 2026-12-02

### Game exposure bias (`__sky.exposureBias`)
Auto exposure brings every weather to about the same brightness, so an overcast or rainy day the game draws a stop darker than sunshine looked as bright as a clear one (Fallout 4: overcast 0.65 and rain 0.58 of the clear frame's brightness in the game, about 1.0 in Remix). A game can now report an exposure bias in stops from its own light level, `SetGameValue("__sky.exposureBias", "-0.7")`, added to `rtx.tonemap.exposureBias` by the tonemappers and pre-exposure while `rtx.weather.gameSky` is on.
- Options: none new (gated by `rtx.weather.gameSky`).
- Commits: the commit that adds this entry.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md#live-sky-settings-from-the-game-__skysettings)

### Game sky values can restore the user's setting over a preset
`__sky.settings` accepts `key=base`: the setting shows the user's own value instead of the preset's, for preset looks that the game's live values replace. Fallout 4's rad storm preset stacked x35 haze and a ground cloud layer on the fog the game now reports, an opaque green wall where the game shows tinted, visible air.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md#live-sky-settings-from-the-game-__skysettings)

### NUMOS: the far haze's shadow carry is filtered and reads only visible air
NUMOS moves to 758e6ce. With `rtx.atmosphere.aerialPerspectiveFarCarryVisibility` on, the haze past the froxel range read the near field's visibility from one froxel at the pixel, which for most pixels is hidden air behind a nearby surface, so dense fog turned patchy (dark smears, blocky edges). It now averages a tent 2.5 froxel columns wide at the range and leaves out froxel columns whose deepest surface lies in front of the range. The haze debug view gets view 11, Far Carry.
- Options: `rtx.atmosphere.aerialPerspectiveDebugView` now goes to 11. Preset-independent: a correctness fix of an off-by-default option.
- Commits: the commit that adds this entry.

### Live sky settings from the game (`__sky.settings`)
A game whose weather system computes its look every frame can report the NUMOS settings that follow from it (fog visibility and color, sunlight) through `SetGameValue("__sky.settings", "key=value;key*=factor;...")` (`*=` multiplies what the presets show, `=base` restores the user's own value over a preset). While `rtx.weather.gameSky` is on, they are laid over the weather presets each frame, which then fill in only what the game does not report; previewing or tuning a preset shows the preset alone. The Weather Presets window has the switch and lists the settings the game set.
- Options: added `rtx.weather.gameSky` (default off). Preset-independent: it chooses where the look comes from, not a quality level.
- Commits: the commit that adds this entry.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md#live-sky-settings-from-the-game-__skysettings)

### NUMOS: haze and fog past the froxel range keep the scene's shadow; colored height fog
NUMOS moves to 82f50c7. The fog and air beyond `rtx.atmosphere.aerialPerspectiveFroxelRangeMeters` were lit by the unshadowed sun and sky while the near field inside it is scene-shadowed, so in shadowed or foggy views the haze brightened in a hard line at the range, and a low sun behind terrain still tinted distant haze. With the new option the far fog and air take the near field's sun and sky visibility at its far end along each pixel's ray, so the boundary is continuous. The height fog also gets a color: `fogTint` tints its scattering albedo per channel with gray extinction, so the fog's color changes but not how far one sees; it is a weather field and blends between presets. The Sky menu has both (Ground fog > Fog Tint, Sun shadows > Shadow Beyond Froxel Range) and the preset editor's Fog section has the color.
- Options: added `rtx.atmosphere.aerialPerspectiveFarCarryVisibility` (default off) and `rtx.atmosphere.fogTint` (default 1, 1, 1). Preset-independent: a correctness fix and a look setting, no cost trade.
- Commits: the commit that adds this entry.

### Fix: frame generation while the window has no swap chain
With DLSS frame generation on, minimizing the window left the frame generation presenter creating backbuffers with a zero extent and an undefined format and handing them out. While the window has no swap chain it now holds no backbuffers, reports no images, and reports the swap chain out of date on acquire, like the regular presenter.
- Options: none.
- Commits: the commit that adds this entry (from upstream dev 650d2df2, port of NVIDIA `33ef09e0e`).

### Fix: G-buffer screenshots in scenes without subsurface materials
The debug G-buffer screenshot also wrote the two subsurface buffers, which exist only while the scene has subsurface or thin opaque materials, so it handed a null image to the screenshot code in every other scene. It now skips buffers that are not allocated.
- Options: none.
- Commits: the commit that adds this entry (from upstream dev 650d2df2, port of NVIDIA `07f5c6b37`).

### Cloud screen pass controls in the Sky menu
The NUMOS cloud settings that came with the cheaper cloud screen pass (already in this build's NUMOS) get their controls under Clouds > Quality & performance: Quarter March Schedule, Skip Empty Pixels, March Ray Budget, Early Exit in Thick Cloud and Lighting LOD by Distance. Controls only. The defaults and the image are unchanged.
- Options: none; controls for `rtx.atmosphere.cloudQuarterMarchSchedule`, `cloudEmptyPixelSkip`, `cloudMarchRayBudgetMillions`, `cloudMarchEarlyExit`, `cloudLightingLodByDistance`.
- Commits: the commit that adds this entry (the menu part of upstream 12618ff9).

### Fix: texture grid thumbnails that open no menu
A texture thumbnail's button took its ImGui ID from the texture's image view alone, so thumbnails that share an image view were one widget, and clicking one of them could open no texture menu. Each button is now scoped by its texture hash.
- Options: none.
- Commits: the commit that adds this entry (upstream b3a06e46).

### Cirrus in the Sky menu and the weather preset editor
The NUMOS cirrus settings get a Cirrus section under the clouds in the Sky menu, and the weather preset editor gets a Cirrus section with the four settings that blend between weathers (enable, coverage, optical depth, height), so a game's weather presets can turn cirrus on per weather. Randomize draws coverage and optical depth (0 to 1.5) and leaves the height alone.
- Options: none added; controls for the `rtx.atmosphere.cloudCirrus*` settings.
- Commits: the commit that adds this entry.

### NUMOS: cirrus clouds; the FO4 pin is public again
Backport of RemixProjGroup/dxvk-remix#64. NUMOS moves from 9fd04a5 to 41842c6 (Kim2091/numos-sky main). 9fd04a5 was never pushed; its tree is identical to the public 0c58803 ("Clouds: steadier history in motion and on weather jumps, no aureole on surfaces"), so the pin is now fetchable and nothing changes for the haze and clouds this build already had. 41842c6 adds cirrus: a thin streaked ice-cloud sheet above the other layers, drawn from a baked tiling map rather than marched, with a 22-degree halo, a faint shadow and sun dimming, a `Cirrus` weather preset appended after the existing ones, and four weather fields (enable, coverage, height, optical depth) that blend between presets like layer 2. Off by default: with it off the pass does not run, and the cloud shadow map's extra layer changes renders by at most 1/255 in about 0.002% of channels.
- Options: added `rtx.atmosphere.cloudCirrusEnable` (default off), `cloudCirrusBaseHeightMeters` (9500), `cloudCirrusCoverageMean` (0.6), `cloudCirrusOpticalDepth` (0.25), `cloudCirrusStreakDirection` (30), `cloudCirrusWindScale` (2), `cloudCirrusNoiseSeed` (1), `cloudCirrusHaloStrength` (1). Preset-independent: a look, not a quality/cost trade.
- Commits: the commit that adds this entry (upstream 2b8999c8).

### Sprite sheets that animate only the emissive texture
Backport of RemixProjGroup/dxvk-remix#63. A USD material with a sprite sheet and `enable_emission_animated_only` steps only its emissive texture through the sheet; its albedo, normal and other textures keep the whole UV range. Opaque and translucent materials; the Remix API does not expose it. Materials without the input render as before.
- Commits: the commit that adds this entry (upstream de082d45).
### Surface wetness
Rain left every surface dry, where a game's own rain darkens roads and makes them glossy. With `rtx.wetness.enable`, surfaces open to the sky darken by their porosity and turn glossy toward a water film as the weather rains, wetting and drying over time. A camera-centred cover map (one downward ray per cell against the TLAS, a share of the cells per frame) keeps surfaces under roofs dry; vertical surfaces get less, downward ones none. The amount follows the weather presets' rain, or the game value `__precip.wetness`.
- Options: added `rtx.wetness.*` (`enable` default off; amount, wetSeconds, drySeconds, darkening, roughness, verticalShare, coverCellMeters, coverBiasMeters, coverRaysPerFrame). Preset-independent: the cover map costs one ray per refreshed cell.
- Commits: the commit that adds this entry.
- Docs: [Wetness.md](../documentation/Wetness.md), [RemixPrecipAPI.md](../documentation/RemixPrecipAPI.md)

### Raster particles: air and fog in front, glass and mirror rules
Raster particles were drawn over the frame's air and fog unfogged, and showed in mirrors and portals as if they were windows. Each particle now takes the sky provider's aerial perspective and height fog along the ray to it, as the composite gives a blended surface at that distance (transmittance on its light, in-scatter added by its alpha). At a reflection or transmission (PSR) pixel, a particle nearer than the PSR surface (its distance from the geometry resolver's `m_atmosphereForeground.w`) is drawn whole; behind it, a mirror or portal hides it and glass tests it against the depth seen through it. Rain and snow are not drawn while the camera is in a medium. No new G-buffer target: the PSR distance is only known while the sky provider runs, and the near-field air and froxel fog are not applied (documentation/RasterParticles.md).
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md), "Glass, mirrors and portals" and "Media"

### Per-material dielectric specular (Remix API 1.10)
Every non-metal reflected a fixed 4% at normal incidence, while spec/gloss content authors a specular strength and colour per material. In Fallout 4 the bathroom's painted wall tiles (specular 0.86, mint) were matte where the game shows strong mint highlights, and hair (specular 0.05) took a grey sheen from 4% on every card layer. A host can now give a material its own dielectric F0 with `remixapi_MaterialInfoDielectricSpecularEXT`, scaled per texel by the specular level of a spec/gloss map. Materials without it are unchanged, and their material keys stay the same. Checked in Fallout 4's bathroom against the game's frame: the wall tiles get the game's two broad highlights, and the hair cards lose their grey sheen.
- Options: added `rtx.hostImport.enableMaterialDielectricSpecular` (default off), a checkbox under Host Integration (API). Preset-independent: it changes the look, not the cost.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "Dielectric specular (1.10)"
### Over-driven game effects keep their colour
On the physical emissive scale, an over-driven coloured effect (a Fallout 4 Fat Man fireball: a palette orange times 39) blew out to white in the tone mapper. With the new option, the brightest channel of a blended surface that emits (every blend type but the multiplicative ones) is capped at a display level for the current exposure and the other channels are scaled with it, so the fireball stays orange; effects below the cap keep their physical emission. An earlier version placed every blended emitter at a display level relative to the exposure in the game's units; that dimmed moderate effects to near nothing at night (Fallout 4's molotov fire, emissive 1.5, which the game's own eye adaptation brightens), and its per-channel clip still turned an over-driven orange white.
- Options: added `rtx.hostCalibration.exposureRelativeEmissiveBlends` (default off) and `rtx.hostCalibration.emissiveBlendDisplayLevel` (default 0.5; Fallout 4 uses 1.0, display white), in the photometer's calibration section. Preset-independent: they change the look, not the cost.
### Palette bands: a palette row per particle
A game that picks each particle's palette row (Fallout 4's fire: white-hot core, violet edges, then orange) could only get one row per material, because the made albedo bakes one row. Revision 2 of `remixapi_MaterialInfoMappingAlbedoEXT` makes the palette albedo as up to 64 bands of rows stacked along V, and the host moves each particle's V into the band of its row, so particles keep their own colour in the path-traced scene (lit, reflected, denoised as before).
- API: `remixapi_MaterialInfoMappingAlbedoEXT` revision 2 (`paletteBands`, `paletteRowEnd`), `REMIXAPI_MAX_PALETTE_BANDS`; QueryStructSupport reports revision 2.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "The made albedo"

### Raster particles: rain and snow drawn over the path-traced frame
Rain drawn by a game as blended geometry costs every ray that crosses it and is smeared by the denoisers and the upscaler. Raster particles are GPU-simulated emitters drawn in linear HDR after the upscaler and DLSS-NR and before the post-processing stack: lit by the volumetric radiance cache, depth-tested against the scene at render resolution, stopped under cover by shelter rays against the TLAS. Rain and snow are runtime-owned camera-volume emitters whose amounts come from the weather presets (`weather.rain`, `weather.snow`, blended like the sky) or the `__precip.*` game values. They are not seen in reflections, refractions or shadows, and fog in front of them, glass and mirrors are not handled yet ([RasterParticles.md](../documentation/RasterParticles.md), "Not handled yet").
- Options: added `rtx.rasterParticles.*` (`enable` default off; budget, spawn budget, rain and snow amounts and looks, shelter, light gain, background light, ambient, anisotropy, minimum width, view-model hiding, debug view). Graphics presets set the particle budget and spawn budget: Ultra 131072 / 16384, High 131072 / 8192, Medium 65536 / 8192, Low 32768 / 4096.
- Measured: Fallout 4, Sanctuary in CommonwealthRain at noon, 1920x1080 output, DLSS Performance, RTX 5080: the `RasterParticles` stage takes 0.06 ms (p50 and p95 0.07, rain amount 1, about 27,000 drops). The game's own rain, path traced as six blended sheets, cost about 3.8 ms of GPU time there (gpuRemixMs p50 12.9 ms with it, 9.1 ms with the plugin hiding it; GBuffer 2.8 to 1.75 ms, direct lighting 1.7 to 0.85 ms). One run each, not an in-run A/B, so the second number is approximate.
- Commits: the commit that adds this entry.
- Docs: [RasterParticles.md](../documentation/RasterParticles.md), [RemixPrecipAPI.md](../documentation/RemixPrecipAPI.md)

### Game effects glow relative to the exposure
A game draws its blended effects (fire, explosions, muzzle flashes, sparks) after its own exposure, so their brightness is a display level, not a physical one. On the physical emissive scale they blew out to white at night and faded next to the sun. With the new option, a blended surface that emits (every blend type but the multiplicative ones) emits at a display level relative to the current exposure. Checked in Fallout 4 at midnight: the flamer's flame and the Fat Man's fireball keep their orange and their structure where they were white blobs. The emission is clipped at display white per channel in the game's units before it is placed, as the game's blend clips each layer: an over-driven orange (a palette colour x20) stays orange instead of turning white in the tone mapper.
- Options: added `rtx.hostCalibration.exposureRelativeEmissiveBlends` (default off) and `rtx.hostCalibration.emissiveBlendDisplayLevel` (default 0.5; Fallout 4 uses 1.0), in the photometer's calibration section. Preset-independent: they change the look, not the cost.
- Commits: the commit that adds this entry.

### Alpha-blended particles glow only where they are opaque
A particle with standard (or reverse) alpha blending and emission glowed over its whole card, transparent texels included, because the particle opacity approximation added the emission in full. Fallout 4's flaming debris showed as glowing rectangles. The game adds source x alpha, and with the new option the approximation does too. Surfaces that are hit stochastically already weight their emission by the hit chance and are unchanged.
- Options: added `rtx.emissiveFollowsAlphaBlend` (default off), a checkbox in the photometer's calibration section. Preset-independent.
- Commits: the commit that adds this entry.

### Distortion volumes for RemixFX (Remix API 1.9)
A host can describe screen distortion (a game's refraction and heat-haze shells, which only bend the view behind them and are solid spheres when path traced) as spheres with the new `SetDistortionVolumes`. The runtime hands them to RemixFX effects at binding 17 with their count in the frame data, and each effect decides how they bend the view; nothing is traced.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "Distortion volumes"; [RemixFx.md](RemixFx.md#distortion-volumes)

### A game's grade on top of the color grade
A game integration can hand its own color grading (a weather's or a location's look) to the tone mapper's grade through the `__grade.saturation`, `__grade.contrast`, `__grade.brightness` and `__grade.tint` game values, applied on top of whatever grade shows, every frame. `SetColorGrade` replaces the grade, which would override the user's preset; the game grade combines with it.
- Options: added `rtx.tonemap.gameGrade` (default off), a checkbox next to the grade preset. Preset-independent: it changes the look, not the cost.
- Commits: the commit that adds this entry.
- Docs: [RemixGradeAPI.md](../documentation/RemixGradeAPI.md)

### Game-driven RemixFx effects run on every preset
The Medium and Low graphics presets turn `rtx.postfx.enable` off, which also skipped every external effect, including effects that stand in for a game's own screen effects (an explosion's flash). With the new option, an enabled effect that follows a game value the game currently sets runs even while post effects are off; the other optional effects still follow `rtx.postfx.enable`.
- Options: added `rtx.postfx.external.runGameDrivenWithPostFxOff` (default off), a checkbox in External Effect Files. Preset-independent: it is about which effects a game needs, not a quality trade.
- Commits: the commit that adds this entry.
- Docs: [RemixFx.md](RemixFx.md#binding-a-parameter-to-a-game-value)

### RemixFx parameters follow game values
A RemixFx effect can now bind a parameter to a game value: `param.<id>.gameValue = <key>` in the effect file, and while a plugin sets that key with `SetGameValue`, its value replaces the parameter (clamped to the declared range; the panel shows it greyed out). Post effects had no input from the game, so a game's own screen effects (an explosion's flash and radial blur, damage blur and tint) could only be tuned by hand. The game specifics stay in the effect file and the plugin; the runtime only reads the key the file names.
- Options: none (an effect-file directive).
- Commits: the commit that adds this entry.
- Docs: [RemixFx.md](RemixFx.md#binding-a-parameter-to-a-game-value)

### Lightning strikes from the game
A game can now trigger the sky's lightning: each new `__sky.lightningStrike` game value is one strike, optionally at a render-space position, and `__sky.lightningFromGame = 1` stops the random automatic strikes. In FO4 the clouds flashed at random times of their own, never with the game's rad storm strikes. NUMOS already took a strike per frame (`FrameInputs::lightningStrike`), but the runtime set it only from the Test Strike button.
- Options: none (game values).
- Commits: the commit that adds this entry.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md#lightning-from-the-game-__sky)

### DLSS under Proton for games that load our DXGI
Games that load our `dxgi.dll` (FO4 through the D3D11/DXGI forwarders) had no DLSS or Ray Reconstruction under Proton: Proton's NVAPI (DXVK-NVAPI) needs DXVK 2.1's `IDXGIVkInteropFactory` to find the Vulkan instance, our DXGI factory lacked it, `NvAPI_Initialize` failed, and NGX reported `NVSDK_NGX_Result_FAIL_PlatformError`, so the upscaler fell back to FSR. The factory now answers that interface with the runtime's Vulkan instance. Windows is unaffected (its NVAPI never asks for it).
- Options: none.
- Commits: the commit that adds this entry.

## 2026-12-01

### Light gobos on API lights (Remix API 1.8)
A host can now give an API sphere light a gobo by chaining the new flat struct `remixapi_LightInfoGoboEXT`, which names an API-uploaded texture by its hash, as USD lights do with their `inputs:shaping:gobo:*` attributes. Game lights that carry a gobo texture can project it without a USD mod.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "Light gobos (1.8)"; [LightGobos.md](../documentation/LightGobos.md), "Data flow".

### First hit Auto traces on NVIDIA GPUs without measuring
Auto no longer runs its raster measuring windows on NVIDIA GPUs, where it already started on Trace and Trace measured cheaper. A tester's GPU hung inside the raster first hit draw at the start of a 5-minute re-measurement (device lost, VK_EXT_device_fault instruction pointer fault). The raster path still runs when `rtx.ptPerformance.firstHit` is set to Raster, and other vendors still measure.
- Options: the meaning of `rtx.ptPerformance.firstHit = 2` (Auto) changes on NVIDIA GPUs; no option added or flipped.
- Commits: the commit that adds this entry.

### The NvAPI workaround is logged once
`DXGI: NvAPI workaround enabled, reporting AMD GPU` was logged on every adapter description query. Fallout 4 queries every frame, so it made up 84,615 of about 89,000 lines in a 12-minute tester log. It is now logged once per process.
- Options: none.
- Commits: the commit that adds this entry.

### Linux cross-build with clang-cl
The x64 runtime builds on Linux with clang-cl, lld-link and the Microsoft CRT and Windows SDK files from xwin, so a Linux machine can produce the `d3d9.dll` and `_output/` folder a Proton install uses. Wine runs the Windows-only shader tools, and NRD.dll is cross-built with the same wrappers. `scripts/build-linux.sh` is the entry point, and the README has the setup steps. Thanks to CR (sambow23) for the original pull request.
- Options: none. A Linux build uses the new `build-win64-clang.txt` cross file.
- Commits: CR's "Add native Linux clang-cl build support", "Linux cross-build: cover dev's build steps and keep MSVC behavior", and the commit that adds this entry.

## 2026-11-23
## 2026-11-24

### Fix: mesh replacement lights on GPU-instanced draws light every placement
When an API host GPU-instances a draw (one draw, many placements) and a mod's mesh replacement for it carries lights, only the first placement got the lights. Each placement now gets its own lights. A placement keeps its light while it stays put or moves, so lights do not flicker when the host's list changes, and an unchanged list costs nothing per frame. The anti-culling light bounds cover all lit placements. Past the cap, the placements nearest the camera are lit.
- Options: added `rtx.maxReplacementLightsPerInstancedDraw` (default 256, 0 = no limit).
- Commits: the commit that adds this entry.

## 2026-11-22

### Fix: window glass turned opaque on the Medium and Low presets
Medium and Low turned stochastic alpha blending off, so alpha-blended surfaces such as window glass resolved as opaque primary hits and hid everything behind them (a tester saw a black window instead of the yard). Every preset now keeps it on, as the other presets and New Vegas RTX already did.
- Options: default changed `rtx.enableStochasticAlphaBlend` → true on the Medium and Low presets.
- Commits: the commit that adds this entry.

### Fix: the RTXDI notice names the pinned commit
ThirdPartyLicenses.txt named an older RTXDI commit after the submodule moved to c04c1de. The SDK's LICENSE.txt is the same at both commits.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: game render targets stayed in VRAM after every pause-menu opening
The D3D9 frontend's queue of draw-call states kept a full copy of each draw it passed on, because `DrawCallState` has copy operations and no move operations, so `std::move` out of the ring copied. Each slot held its draw's textures and buffers until the ring of 6144 slots wrapped around to it, which takes thousands of frames when an API host sends most draws through the Remix API. The game's screen-sized and half-sized menu render targets that a draw had sampled (16 MiB and 4 MiB each at 2560x1600, 63 MiB at 7680x2160) therefore stayed alive after the game released them, one set per pause-menu opening. The queue's consumer now clears the slot it pops.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: ray reconstruction gets the bias-current-color mask
DLSS ray reconstruction was never given the bias-current-color mask, so its Anti-Ghost toggle (on by default) and NUMOS's sky-layer share had no effect with ray reconstruction, and emissive blended surfaces that change in place, such as an in-world UI screen, a menu cursor or a flickering sprite, left trails. Ray reconstruction now takes the mask whenever DLSS already would: with Anti-Ghost on, or while NUMOS writes the mask.
- Options: none. The ray reconstruction Anti-Ghost toggle in the developer menu now applies.
- Commits: the commit that adds this entry.

### Fix: emissive surfaces fade in volumetric fog
The composite multiplies a surface's lit radiance by the volumetric fog's transmittance, but a surface's own emission reaches the composite in the shared radiance, which it adds unfogged, so glowing signs and lamps shone through `rtx.volumetrics` fog at full strength. The primary G-buffer pass now fogs the emission of the surface a camera ray hits by the volumetric transmittance up to it, as it already did for particles in front of the surface. NUMOS haze and the depth-based fallback fog already covered emission, so neither changes.
- Options: added `rtx.volumetrics.emissionIgnoresFog` (default off), the earlier behavior, under Volumetrics, Show Advanced Material Options. The presets do not set it: it is a correctness fix with no cost.
- Commits: the commit that adds this entry.

### Post-processing: bloom follows depth of field and motion blur
The default stack order is now Depth of Field, Motion Blur, Bloom, then tonemapping, the order of common engines. Bloom ran first, so the two lens blurs blurred its halos a second time and spread them by the depth and motion of whatever lay under each halo. Bloom still runs in linear HDR on the upscaled image, before tonemapping and after the exposure meter. It does not depend on exposure, because it blends the image towards its own blur without a threshold.
- Options: default changed `rtx.postfx.stackOrder` → `depth_of_field,motion_blur,bloom,tonemapping,ntsc_vhs,lens_effects,srgb_dither`. A saved order keeps its own sequence, and Reset to Default Order in the stack panel applies the new one. The presets do not set it.
- Docs: [PostProcessingStack.md](PostProcessingStack.md)
- Commits: the commit that adds this entry.

### Fix: the raster first hit's shaders are part of the prewarm
With Path Tracing: Performance and First Hit on Auto, NVIDIA GPUs prewarmed only the traced path, so the first frame of Auto's raster measurement waited for a shader compile (7.3 s in one session). The startup prewarm now covers the visibility buffer kernels whenever First Hit can pick raster.
- Options: none. Preset-independent: it follows the mode the presets already set.
- Commits: the commit that adds this entry.

### Fix: merged BLASes that cached buckets use stay in the pool
Frames without ray tracing, such as menus, aged the merged BLASes out of the pool while cached buckets still traced them. Such a BLAS was not kept alive for frames in flight, so it was freed under the GPU when its bucket changed, which can lose the device. Pool garbage collection and the VRAM trim now leave those BLASes in the pool.
- Options: none.
- Commits: the commit that adds this entry.

## 2026-11-22

### Render origin: R6, the history pass of a shift
On the frame the render origin moves, one compute pass adds the shift to the screen-space history that keeps render-space positions: the previous primary world position, every page of the ReSTIR GI reservoirs and the runtime particles. The froxels and volumetrics reproject through the camera history and need nothing, and the NEE cache keeps its sample positions in cache space.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md), "Origin shifts".

### Render origin: R5, world caches in cache space
SHaRC, the NEE cache and NRC key their cells, and the NEE cache stores its samples, in cache space: render space moved by origin - first origin, which does not move at a shift. DLSS, DLSS-RR, DLSS frame generation and FSR frame generation get the camera in cache space, so a shift is no camera move for them. NRD stays in render space. Without a render origin cache space is render space and nothing changes.
- Options: none.
- Commits: the commit that adds this entry.

### Render origin: R4, merged BLASes baked relative to an anchor
With a render origin, each merged bucket is baked relative to its own anchor, the bounding-box center of its members snapped to 64 units, and its TLAS instance carries anchor - origin. A shift rebuilds and refits nothing, and the bucket's vertices are as precise as its extent allows. The ray offset takes the largest bucket-local coordinate of the frame as the floor of its position error. A re-sent per-frame draw whose transform only differs from its shifted one by rounding keeps the shifted one, so its BLAS stays clean. Without a render origin the anchors and the floor are zero and nothing changes.
- Options: removed `rtx.accel.originTranslation`.
- Commits: the commit that adds this entry.

### Render origin: R3, lights follow a shift
At a shift every light the runtime keeps moves by the shift and keeps its buffer slot, stable identity, gobo and gobo start time: API lights, their replacements, externally tracked lights and the hash-keyed game lights (moved, not copied, so pointers to them stay valid). Last frame's light buffer moves too, so RTXDI's previous samples and their gobos are not off for a frame. Game lights with a USD replacement are keyed again at their moved positions, and a re-sent light within 2 cm of its moved entry keeps it. The age-out of sleeping lights after a kept cut stays.
- Options: none.
- Commits: the commit that adds this entry.

### Render origin: R2, instances follow a shift
At a shift every instance's current and previous transforms move by the shift without dirtying a BLAS, eye parameters included. The retained scene then sets the exact transform of every built entry, hidden ones included, from the host's transform in double, and moves USD-replaced entries in place instead of rebuilding them. The pinned entries of the first retained implementation are no longer dropped at a shift. A retained transform sent without an origin on `DrawRetainedInstances` is kept relative to the render origin of the frame it was sent in.
- Options: none.
- Commits: the commit that adds this entry.

### Render origin: R1, one origin with four doors
The runtime keeps one render origin per frame in double (`RenderOrigin`, owned by the scene manager) and re-expresses what it keeps when it moves. The game values `__mcrtx.world_origin.*` (read as double), the origin on `DrawRetainedInstances`, the ORIGIN_SHIFT frame event and game values written with `SetGameValue` for a host whose camera is D3D9 all declare it. Each shift logs one `[RenderOrigin]` line (up to 32), and a second, different origin in one frame is logged once and ignored. Every camera's history moves at a shift, not only the camera set up in that frame, and an API camera is always kept in double.
- Options: removed `rtx.worldOrigin.preciseCamera` (now always on) and `rtx.scene.originShiftEvent` (the event behavior is the only one). `rtx.worldOrigin.enable` stays.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md), "Origin shifts".

### Render origin: R0, tests
`test_render_origin` checks the arithmetic of declarations, shifts and rebasing on a 4096 grid and on a grid that is not a power of two. The test host's `--far-world X Y Z` moves its scene far from the origin, `--origin-door gamevalue|retained|event` and `--origin-grid G` send it relative to a render origin through one door, and `--fly` moves the camera through the scene so the origin moves in one run.
- Options: none.
- Commits: the commit that adds this entry.
### Fix: replacement lights no longer stop taking updates
Externally tracked lights (mesh replacement lights, game light replacements, retained scene lights) stopped copying updates after `numFramesToKeepLights / 2` updates, whether or not the update changed anything, so a light on a moving mesh froze and edits after a hot reload were lost. A light now only sleeps after that many updates in a row that change nothing, and any change wakes it. The comparison covers every member an update copies, not the hashes, which leave out the radiance, the volumetric scale, the light flags and the gobo. A sleeping or updated light keeps its buffer index and identity, so it keeps its temporal data.
- Options: none.
- Commits: the commit that adds this entry.

### Light gobos: flipbooks, motion and filtering, and fixes from a review
Gobos gained the full attribute set of the upstream change: aspect, wrap modes, strength, invert, alpha, color space, scrolling, rotation, shake, time offsets and flipbooks with blending and four loop modes, filtered with one anisotropic fetch from the pixel or froxel footprint and the emitter size, with a short volumetric history in the cones of animated gobos. Fixes since: one channel textures show as gray, lights on moving API lights no longer flicker, flipbook lookups stay inside their cell at every mip, textures without mips clamp at the mip they have, gobos on game lights are upright in Z-up and left-handed worlds, and the tangent decodes as the CPU encodes it. From the review: the side of the image that is right now follows the handedness of the main camera instead of `rtx.leftHandedCoordinateSystem`, so a left-handed game needs no option, and the handedness holds while the camera is missing. Child lights of a light replacement get an upright image whichever way the game light points. Each wrap mode has its own sampler, so anisotropic taps no longer wrap to the opposite edge of a clamped, extended or mirrored image. A large emitter softens the edge of a clamped image like its content. A camera at the receiver no longer gives a NaN footprint. The debug view no longer starts the clock of a gobo that plays once before it renders, and its tooltip lists every gobo option. A light's conversion no longer allocates a gobo each frame.
- Options: none. `rtx.leftHandedCoordinateSystem` no longer affects gobos.
- Commits: d8b25944f, 559f5f349, f12ff753f, 05eac1b20, e7d10197b, 6cb71ca5b, and the commit that adds this entry.
- Docs: [LightGobos.md](LightGobos.md), [documentation/LightGobos.md](../documentation/LightGobos.md)

### Path Tracing: Performance moves in both menus
In the developer menu its settings took up the top of General. They are now under Pathtracing, Performance, collapsed by default. In the Alt+X menu its toggle moves from the Graphics tab to the top of the General tab, the first page the menu shows.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: color grades could flicker black with DLSS-NR
With a grade that has negative matrix terms, such as Warm Amber, the tone curve could return a channel below zero, and the DLSS-NR fast tone mapping pass turned it into NaN in the network's input. That pass and the inverse pass now clamp to 0 to 1, and a pixel whose curve output was negative keeps its original HDR color.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: RtxOptions.md matches the runtime's documentation writer again
Regenerating `RtxOptions.md` with `scripts/gen_rtx_options_md.py` gave a different header and appended environment variable names, which the runtime's writer does not, so `test_documentation` failed. The script now writes the runtime's format.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: gobos wait for a resident texture and track its mip size
A gobo whose texture was not loaded sampled the black dummy texture, which turned its light off. The light now renders without its gobo until the texture has an image, and the gobo's mip selection follows the resident top mip every frame. The light debug view shows such a gobo as not rendered.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [LightGobos.md](LightGobos.md)
### Fix: runtime packages carry the NUMOS license and notices
The install copied only NUMOS's SPIR-V and night sky data, so binary packages had no copy of its Apache-2.0 license, its NOTICE, or the MIT notice of its community contributors. The install now also copies `LICENSE`, `NOTICE`, `THIRD_PARTY_NOTICES.md` and `licenses/` into the `numos` folder and fails if one is missing. `ThirdPartyLicenses.txt` has a NUMOS section with the notice, the contributors' license and the night sky data credits.
- Options: none.
- Commits: the commit that adds this entry.

## 2026-11-21

### Fix: a `def` light override no longer resets the light
A `light_<hash>` prim written as `def` instead of `over` took schema defaults for every attribute it did not author, so a replacement that only added a gobo put the light at the world origin with no radius, unit intensity and no shaping, and the light vanished. A light named after the light it replaces is now an override whether it is a `def` or an `over`: only its authored attributes replace the game or API light's values. Child lights under it still take schema defaults when they are `def`.
- Options: none.
- Commits: the commit that adds this entry.

### Weather Presets window redesigned
The Weather Presets window was cluttered: about twelve rows of global controls sat above the presets, every setting was listed whatever a preset overrode, and sliders stretched across the window. The window now has a one-line header (folder, unsaved count, Save, Reload, and Files & seeds, which shows the seed and file tools in tabs), a status strip (game weather, the preset bound to it, what shows, Follow game weather, Ease, the preset without a game weather, and a Look... menu for tuning and saving the current look), and a resizable split between the preset list and the editor. The editor lists only the settings the preset overrides, by section with a count in each header, as label, fixed-width value and an x that removes the override; Add setting... searches the rest, and Show all settings lists the inherited ones dimmed, where a click overrides one. The name renames on a click, the weathers show as chips, and Save as new file moved to a menu. Presentation only: the same preset data, file format and behavior.
- Options: none.
- Commits: the commit that adds this entry and the one before it.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)
### Lights: the debug view draws every light type, spot cones and gobos
The light debug view drew every sphere light as a plain disc, so spot lights looked like point lights, and it skipped distant and dome lights. It now draws each light type in its own color with a legend: sphere and spot emitters at their true radius, spot cones with the dashed inner edge where the softness ends, rect and disk outlines with their facing arrow and shaping cone (the rect pyramid follows the legacy and ratio scaling cone options), cylinder caps with the axis, the area a gobo projects onto at the end of a spot cone, a direction gizmo with the angular diameter for each distant light, and a panel for the dome light. An optional dashed range hint shows where a light's inverse-square illuminance falls below a threshold. The hover tooltip adds the light's source (game, replacement, externally tracked, Remix API, fallback, sky provider), intensity, inner cone angle and the gobo's texture, size, index, field of view, rotation, scale and offset. The view still draws from the render thread's snapshot, built only while the view is on.
- Options: added `rtx.lights.debugShowCones` (default on), `rtx.lights.debugShowRange`, `rtx.lights.debugRangeThreshold`, `rtx.lights.debugShowDistantAndDome` (default on), `rtx.lights.debugShowSphereLights` / `SpotLights` / `RectLights` / `DiskLights` / `CylinderLights` (default on), `rtx.lights.debugColorMode`, `rtx.lights.debugLabelMode`, `rtx.lights.debugMaxDrawDistance`, `rtx.lights.debugMaxLights` (default 1024), all debug-only and not saved, under Lighting > Light Statistics. Removed `rtx.lights.debugDrawLightHashes`, which `rtx.lights.debugLabelMode` = 1 replaces. The view is off by default, and the filters inside it default to showing everything. Preset-independent: debug only.
- Commits: the commit that adds this entry.

### Lights: gobos on spot lights
Replacement sphere lights with shaping can project a texture, a gobo, like a slide projector, authored with the `inputs:shaping:gobo:file`, `:scale`, `:offset`, `:rotation` and `:fov` USD attributes. The gobo's color multiplies the light and blocks it outside the projected texture, in every path that evaluates sphere light shaping (RTXDI, LightBVH, the NEE cache, the integrators and volumetrics). Ported from our upstream change 816f427d0 (on NVIDIA's main).
- Options: added `rtx.lights.enableGobos` (default on, since it only changes lights that author a gobo), in the Light Gobos section of the light settings. Preset-independent: it costs nothing on lights without a gobo.
- Packing: the gobo uses the sphere light's spare bytes (data0.w high half, data2) and flag bit 3. Flag bits 1 and 2 (view model, distant light cloud shadow) are unchanged.
- Not applied: NUMOS froxel local-light injection evaluates the shaping cone itself and lights a gobo light as a plain spot.
- Commits: the commit that adds this entry.
- Docs: [LightGobos.md](../documentation/LightGobos.md)

### NUMOS: separate star, moonlight and moon disc brightness
Night Gain scaled the stars, the Milky Way and the moons by one factor, and the moons and stars were lit by the sun after Sun Intensity and a weather preset's sun illuminance, so raising the stars blew out the moon and raising the sun brightened the night. The whole night sky is now lit by a fixed reference sun (the default sun), and three gains on top of Night Gain set the stars and Milky Way, the moonlight, and the visible moon discs apart. They fade in through twilight like Night Gain and leave daylight unchanged. Exposure follows the moonlight, not the discs. The look at default settings is unchanged; a config with a non-default Sun Intensity or sun illuminance gets a different night (a brighter sun no longer brightens it), which the new gains make up for.
- Options: added `rtx.atmosphere.starGainStops`, `rtx.atmosphere.moonlightGainStops`, `rtx.atmosphere.moonDiscGainStops` (stops, default 0), in the Sky > Night tab and the user menu's night page.
- Commits: the commit that adds this entry (NUMOS submodule bump and menu rows).

### Fix: D3D9 suite fails hung and crashed runs
`tools/remix_replay/d3d9v2_scenarios.sh` passed a run's "the run finishes" check whenever the testhost had printed "frames done", so a run that then hung until the timeout, was killed or exited with an error still counted as finished. The run step now records the testhost's exit code (and a timeout) in the run's `out-` file, and the check also requires exit code 0.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: NUMOS sky panel note overlapping the first control
While a weather preset was showing, the note that its settings are set by the preset was drawn inside the Sky section's tab bar, so it overlapped the first control of the open tab (Sun Intensity on the Sky tab). The note and the shader load warning now sit above the tab bar.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: weather preset Sunlight strength stuck at zero
In the weather preset editor, a color-and-strength row such as Sunlight split its value into a color and a strength, so a strength of 0 stored black and lost the color, and no later strength could bring the light back. The row now keeps its last nonzero color (white if it never had one) and builds the value from it, so raising the strength from 0 restores the light with its hue.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: bridge CreateMesh hang with a mesh extension
The bridge client's `CreateMesh` walked the `pNext` chain without advancing, so any mesh created with a non-null `remixapi_MeshInfo::pNext` hung the game. It now drops each mesh extension with a warning and sends the mesh.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md)

### Fix: bridge skinned meshes
The bridge client sized a skinned mesh's blend weights and blend indices as `count * bonesPerVertex * vertexCount`, but the API's counts are already the totals, so it read far past the plugin's arrays and could crash or send garbage. It now sends exactly `blendWeights_count` floats and `blendIndices_count` indices, so skinned meshes work through the bridge.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md)

### The frame generation dropdown is the only frame generation switch
The dropdown could show FSR while FSR frame generation stayed off with the status "selected but inactive": it wrote the hidden `rtx.fsrfg.enable` switch on the derived-settings layer, so a saved `rtx.fsrfg.enable = False` in `user.conf`, a stronger layer, won. Both hidden switches are removed, and `rtx.frameGenerationType` alone decides whether DLSS or FSR frame generation runs. Every status other than active or off now names its reason in the menu and logs it once per change as a `[FrameGen] status:` line: not supported (with the missing DLL, the NGX reason or the missing queues), failed (with the error from the log), off for the session after repeated prepare failures, waiting for the swap chain or the frame generation presenter, and paused while presents have no ray-traced frame. The D3D9 and D3D11 swap chains report which presenter they created, and a D3D11 frame generation presenter that cannot start or cannot recreate its swap chain reports that error. The D3D11 swap chain also drains and releases the FSR presenter before it idles the device at shutdown, as the D3D9 one does.
- Options: removed `rtx.dlfg.enable` (env `RTX_DLFG_ENABLE`) and `rtx.fsrfg.enable` (env `RTX_FSRFG_ENABLE`). Use `rtx.frameGenerationType` (env `DXVK_FRAMEGEN_TYPE`) instead. Stale values in a config file are ignored, and the next save of that file drops them.
- Commits: the commit that adds this entry.

### Light debug view no longer crashes
Turning on `rtx.lights.enableDebugMode` could crash at once, most often with Remix API lights. The view read lights through pointers into the light tables from the UI thread while the render thread freed and rebuilt them: garbage collection erased lights after the list was built, and the light prepare rebuilt the list and replaced API lights without the lock. The render thread now copies what the view shows into a list of plain values at the end of the light prepare, only while the view is on, and the view reads only that copy. The lock that the render thread held from the first light added in a frame until garbage collection is removed, and the light clear that a light settings change in the menu triggers is now queued for the render thread's next light prepare.
- Options: none.
- Commits: the commit that adds this entry.

### FSR frame generation no longer races device teardown at quit
About one quit in four with FSR frame generation logged `waitForIdle: Operation failed`, because the device was idled while the FFX proxy's present thread could still be presenting. The swapchain now drains and releases the FSR presenter before it idles the device, every device idle waits for the proxy's queued presents, and the frame generation object waits for them before destroying its contexts.
- Options: none.
- Commits: the commit that adds this entry.

### RemixFX effect states and parameters apply live
`rtx.postfx.external.effectEnabledStates` and `rtx.postfx.external.effectParameterValues` were read only when effects loaded, so a mod that set them through the Remix API's config call, or a config file change, did nothing until the next reload. A change now applies to the loaded effects at the end of the frame it is set in, with parameter values clamped to their bounds as at load. The unused `RtxExternalEffects::setParameter` is removed.
- Options: none added. The two options now have change callbacks.
- Commits: the commit that adds this entry.
- Docs: [RemixFx.md](RemixFx.md), [RemixFx-Shader-Guide.md](../documentation/RemixFx-Shader-Guide.md)

### FSR or XeSS instead of TAA-U where DLSS is unsupported
When DLSS is the selected upscaler (the default) but the GPU cannot run it, Remix now picks FSR, then XeSS, then TAA-U, whichever runs first, instead of always falling back to TAA-U. An upscaler the user picked other than DLSS is left alone. The Auto graphics preset on non-NVIDIA GPUs sets the FSR and XeSS presets to Performance, which matches the 0.5 resolution scale it already sets for NIS and TAA-U.
- Options: none. Auto preset on non-NVIDIA GPUs now also sets `rtx.fsr.preset` → 1 (Performance) and `rtx.xess.preset` → 1 (Performance).
- Commits: the commit that adds this entry.

### FSR frame generation turns off when its prepare pass keeps failing
A failed prepare dispatch counts as a present without inputs again, so frame generation is configured off after a few failures instead of showing every real frame twice. After 30 failures in a row it stays off for the rest of the session, with one log line and an "off" status in the frame generation menu. The user's config is not changed.
- Options: none.
- Commits: the commit that adds this entry.

## 2026-11-18

### Animated water no longer renders black facing the camera
Blending the two animated water normal samples could tilt the normal below the surface, so every translucent lobe rejected the ray and the pixel was black; the dark water then drove auto exposure up. The blend is now kept in the upper hemisphere (translucent and layered opaque water), and a translucent shading normal facing away from the viewer falls back to the geometry normal.

## 2026-11-17

### Light replacements for API lights
`light_<key>` prims in mods now replace, tune or turn off lights that a plugin creates through the Remix API, as they already did for D3D9 game lights; API lights never got a replacement lookup, so modders could not touch the lights of hosts like Fallout 4. The key is the light's hash, or the host's `remixapi_AssetKeyEXT` key and aliases when it chains one on `remixapi_LightInfo`; unauthored values come from the API light, every update is merged again, and a hot reload updates live lights.
- Options: none. The existing "Enable Enhanced Lights" (`rtx.enableReplacementLights`) also covers API lights. Preset-independent: it applies mod content and costs nothing without mods.
- Logs: one `[LightReplacement]` line per matched light, and `apiLightsReplacedPerFrame` in `[PerfCpu]`.
- Fix: keyed meshes and materials now fall back to their default key (mesh hash, material content hash) after the key and aliases miss, the same order as lights, so existing `mesh_`/`mat_` replacements keep matching when a host starts sending `remixapi_AssetKeyEXT`.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), "Light replacements".

### Frame generation on the D3D11 host path
DLSS Frame Generation and FSR Frame Generation now work for D3D11 hosts such as Fallout 4, which presented only through a normal presenter, so selecting frame generation in the menu did nothing there. The D3D11 swapchain that presents Remix's output switches to the DLSS or FSR frame generation presenter when that type is selected and supported, and back when it is turned off; it presents without V-Sync while frame generation runs, keeps the Reflex present markers on the submission queue as the D3D9 path does, and presents normally if the frame generation presenter fails to start.
- Options: none. `rtx.frameGenerationType` now also applies to D3D11 hosts.
- Commits: the commit that adds this entry.

## 2026-11-11

### Weather Presets window easier to read
The preset settings are laid out as a table of override tick, label and control, with the label column as wide as the longest label, so no label is cut off. Settings a preset does not override show their value at full opacity in a secondary text color on a faint field instead of at half opacity, hints and status lines use that secondary color instead of the disabled one, the preset list sizes to its names with the share percentage in its own right-aligned column, and the color rows are spelled "color". Presentation only: the same controls, behavior and preset file format.
- Options: none.
- Commits: the commit that adds this entry.

## 2026-11-10

### Distant alpha-tested surfaces solid to indirect rays off NVIDIA
On GPUs other than NVIDIA, performance mode's indirect rays, SHARC update rays and the shadow rays from their hits treat alpha-tested surfaces such as foliage as solid where the ray leg that reaches them is at least 4 m long, so distant foliage stops a ray at its first leaf instead of re-tracing through its gaps; nearer cutouts keep the alpha test. It reuses the existing alpha-as-opaque flag with a distance compare per hit. NVIDIA GPUs are unchanged. No AMD or Intel timing exists yet, so the gain is unmeasured.
- Options: added `rtx.ptPerformance.indirectAlphaOpaqueDistance` (meters, default 4, applies only off NVIDIA, 0 = off). Not written by any preset, like every performance mode tuning option. New `[SceneStats]` field `indirectAlphaOpaqueFrom=`.
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md) ("Cheaper indirect rays")

### Adaptive cache update interval reads the resolvable hit ratio
The adaptive SHARC update interval of performance mode compared cache hits over every first indirect query with its threshold, so the too-close and footprint misses (3.7-48.1%, median 18.0%, and 0.2-27.1%, median 2.9%, of first queries in an FO4 session), which no update can fill, kept it at every frame in most views. It now compares hits over the first queries without the rejected, too close and footprint misses. Over 188 [SceneStats] windows of that session the old ratio was 41.8-92.0% (median 72.7%, at or above 90% in 4% of windows) and the resolvable one 76.8-98.3% (median 94.1%, at or above 90% in 84%); it dropped to 77-88% when the camera reached new areas, so the 0.90 default stays.
- Options: `rtx.ptPerformance.cacheUpdateRelaxHitRatio` now applies to the resolvable hit ratio (default 0.90 unchanged). Preset-independent. Menu label "Relax Above Resolvable Hit Ratio"; the menu shows both ratios. New `[SceneStats]` field `cacheHitResolvable=`; the `[PtPerformance] Cache update interval` line prints the resolvable hit ratio.
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md) ("Adaptive update interval", "Counters")

### First hit Auto traces on NVIDIA until measured, path tracing's sun sample order restored
First hit Auto now runs the traced first hit on NVIDIA GPUs from its start and whenever its first evaluation gets too few samples for both paths, and the rasterized one on other GPUs, as it already did without GPU timestamps; the raster path lost on the only NVIDIA GPU measured. Levels with diffusion-profile SSS sample the dedicated sun after the local light again, so the SSS block draws its random numbers first, as before the local shadow cull. Other levels draw no random numbers for the local light, so full path tracing gives the same image as before the cull, not only the same expected value.
- Options: none added or removed. Preset-independent.
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md) ("Auto", "Direct light")

### PT Lite folded into Path Tracing: Performance
PT Lite offered nothing performance mode cannot do, and no preset turned it on any more, so it is removed. The building blocks performance mode used from it move into its own options with the same defaults, and performance mode behaves as before. PT Lite never reached a public branch, so the dead `rtx.ptLite.*` keys are dropped without a warning.
- Options: moved `rtx.ptLite.reducedDirectLight`, `reducedVolumetrics`, `combinedDenoiser`, `reducedDenoiser` and `secondaryMipBias` → `rtx.ptPerformance.*` (defaults unchanged). Removed `rtx.ptLite.enable`, `sparseRendering`, `simpleSecondaryRays`, `secondaryRayMaxDistance` and `cacheUpdateInterval`. The `[SceneStats]` field `ptLite=` is gone.
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md) (PtLite.md is folded into it)

### RT mode renamed to Path Tracing: Performance
The mode traces every pixel's light paths with one cached bounce, so it is path tracing, not a hybrid renderer. Its menu label is now "Path Tracing: Performance" and its options move from `rtx.rtMode.*` to `rtx.ptPerformance.*` with the same defaults. The name "RT mode" stays free for a future hybrid. `rtx.rtMode.*` never reached a public branch.
- Options: renamed `rtx.rtMode.*` → `rtx.ptPerformance.*` (all 18, defaults unchanged). Log tag `[RtMode]` → `[PtPerformance]`, `[SceneStats]` field `rtMode=` → `ptPerformance=`.
- Commits: the commit that adds this entry.
- Docs: [PtPerformance.md](../documentation/PtPerformance.md) (was RtMode.md)

### RT mode on the Medium, Low and Very Low presets, Auto selects Medium at most
The Medium, Low and Very Low graphics presets switch RT mode on, and Ultra and High switch it off, on every GPU vendor and with or without Ray Reconstruction. Presets write only `rtx.rtMode.enable`, never RT mode's tuning. Very Low no longer switches PT Lite on, because RT mode replaces every option PT Lite reads for itself, so Very Low now runs Low's settings. Auto selects Medium where it selected Medium or High (RTX 30 series above 8 GB, RTX 40 and 50 series), and Low where it selected Low, so a fresh install runs RT mode on every GPU.
- Options: `rtx.rtMode.enable` is now written by the presets (default still off). `rtx.ptLite.enable` is no longer written by any preset. `rtx.graphicsPreset` Auto no longer selects High.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode menu groups and summary
The RT Mode block of the developer menu groups its controls under Sampling, First Hit, Indirect, Direct and Cache. RtMode.md opens with a summary of what RT mode changes against path tracing, its defaults and its behavior per GPU and denoiser, lists which `rtx.ptLite.*` options RT mode reads, and states that no preset writes RT mode options. PT Lite stays a separate mode; no PT Lite option is dead.
- Options: none added or removed. Preset-independent.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### SHaRC on every GPU vendor by default
Every graphics preset, PT Lite and RT mode now select the SHARC radiance cache on any GPU with its device features (`shaderInt64`, `shaderBufferInt64Atomics`, `shaderFloat16`, 16-bit storage, `rayQuery`), as upstream does, instead of on NVIDIA only; GPUs without them keep ReSTIR GI. Off NVIDIA, SHARC always runs as compute kernels with inline ray queries, whatever `rtx.renderPassIntegrateIndirectRaytraceMode` says, so no ray tracing pipeline runs the cache there (the AMD device losses on record were all in the first `vkCmdTraceRaysKHR` of a frame).
- Options: none added or removed. Default changed: the graphics presets set `rtx.integrateIndirectMode` to SHARC on AMD, Intel and other GPUs with the features.
- Logs: the device feature dump lists `shaderBufferInt64Atomics`, `shaderFloat16`, `storageBuffer16BitAccess` and `uniformAndStorageBuffer16BitAccess`; `[RTX] SHARC is not supported: the device lacks <feature>.` names the missing feature; `[RTX] Graphics preset indirect lighting:` and `[RtMode] Indirect light in RT mode:` name the path. The RT Mode block of the developer menu shows the indirect path in use.
- Not covered: a 64-bit atomics fallback for GPUs without `shaderBufferInt64Atomics`. Not yet run on AMD or Intel.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode's cache miss reasons and adaptive cache update interval
RT mode's counters now say why the SHARC radiance cache gave no light at a first indirect hit (rejected, too close, footprint too narrow, no cell, cell without samples) and how many first indirect rays left the scene, so darkening can be traced to update starvation or to the query's own tests. The cache update interval adapts: every frame, and every other frame only while the smoothed first-hit cache hit ratio stays above a threshold; it returns to every frame when the ratio drops 0.02 below it, on camera cuts and on turns of more than about 2 degrees per frame. Each update still samples its own pixel with a fresh random stream.
- Options: added `rtx.rtMode.cacheUpdateAdaptive` (default on; `rtx.rtMode.cacheUpdateInterval` applies only while it is off) and `rtx.rtMode.cacheUpdateRelaxHitRatio` (default 0.90). Preset-independent: no preset turns RT mode on. Controls, the effective interval, the smoothed hit ratio and the miss shares are in the RT Mode block of the developer menu.
- Logs: [SceneStats] added `missReject=`, `missClose=`, `missFootprint=`, `missNoEntry=`, `missUnfilled=` and `sky=`; one `[RtMode] Cache update interval` line per change, at most one every 120 frames.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode's cheaper direct light: local shadow cull and two light BVH candidates
In LightBVH mode with the dedicated sun sample, the direct pass traces the sun's shadow ray before the local light's, and skips the local shadow ray, dropping its light, where its unshadowed contribution is below a share of the visible sun's (biased dark by at most that share in sunlight, unchanged in shade, decided per pixel). RT mode turns the cull on at 0.02 and resamples 2 BVH candidates per primary light sample instead of 4, without writing the `rtx.lightSampling.*` options.
- Options: added `rtx.lightSampling.bvhLocalShadowCullRatio` (default 0, off), `rtx.rtMode.localShadowCullRatio` (default 0.02), `rtx.rtMode.lightCandidates` (default 2, in place of `rtx.lightSampling.bvhPrimaryCandidates` while RT mode is on). Preset-independent: no preset turns RT mode on. Controls in the Light Sampling block and the RT Mode block of the developer menu.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode's indirect ray shortcuts as separate options
The three shortcuts of `rtx.ptLite.simpleSecondaryRays` have their own options in RT mode, so each can be measured and kept on its own: alpha-tested surfaces solid to indirect, cache update and secondary shadow rays; simple shading at indirect hits (albedo, opacity and emission only, at `rtx.ptLite.secondaryMipBias`); and a length limit on indirect rays. All are off by default (alpha as opaque darkens indirect light under foliage, simple shading changes metals seen indirectly). In RT mode `rtx.ptLite.simpleSecondaryRays` and `rtx.ptLite.secondaryRayMaxDistance` no longer apply. The constant buffer fields are now `secondaryRayFlags` (`SECONDARY_RAY_FLAG_*`), `secondaryRayMaxDistance` and `secondaryGradientScale`, with the same layout.
- Options: added `rtx.rtMode.indirectAlphaAsOpaque` (default off), `rtx.rtMode.indirectSimpleShading` (default off), `rtx.rtMode.indirectRayMaxDistance` (default 0, off). Preset-independent: no preset turns RT mode on. Each has a control in the RT Mode block of the developer menu.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### Lean indirect kernels without the NEE cache
The indirect pass gets a LeanLightSampler level: POM and the translucent and thin-opaque NEE visibility handling compiled out as in Lean, with secondary NEE kept on RIS and the light BVH, so frames without the NEE cache (RT mode always) no longer fall back to the Full SHARC update and query. It covers the ray tracing pipelines (inline and SER update, query raygen and hit) and the Ray Query compute shaders (SHARC update and query, and the integration without SHARC and NRC), so AMD and Intel GPUs get a lean indirect kernel too. The variant tables gained a `compute` key bit and the LeanLightSampler entries; prewarm registers the new permutations.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode's first hit Auto measures both paths and keeps the cheaper one
`rtx.rtMode.firstHit` = Auto, now the default, times the raster first hit plus the G-buffer pass against the traced G-buffer pass from the GPU stage timestamps (30 warm-up frames, then 60 samples per path, trimmed mean) and keeps the cheaper path, because the raster pass loses on some GPUs (RTX 5080 Laptop in an open-world scene at Ultra Performance: GBuffer 0.53 -> 0.49 ms, RasterFirstHit 0.97 ms) and wins by far where alpha-tested camera rays are expensive (21-35 ms on Intel). It measures again after RT mode or Auto is turned on, after a render resolution change and every five minutes, and then switches only to a path at least 10% cheaper. Without GPU timestamps it traces on NVIDIA and rasterizes elsewhere.
- Options: `rtx.rtMode.firstHit` default 1 (Raster) -> 2 (Auto); Auto used to rasterize. Preset-independent: no preset turns RT mode on. The developer menu shows Auto's path and both times under the First Hit combo, and the raster sub-options stay editable under Auto.
- Logs: one `[RtMode] first hit Auto:` line when Auto picks or switches. [SceneStats]: added `firstHitAuto=` (`raster`, `trace`, or `-` when Auto is not selected).
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode runs sparse rendering at its own rate
While DLSS Ray Reconstruction is on, RT mode now runs upstream's sparse rendering whatever the preset or `rtx.sparseRendering.enableSparseRendering` says, at its own rate, so only part of the pixels are lit each frame and Ray Reconstruction fills the rest. The rate is resolved in code and latched per frame, so no option is written, and every consumer (the active-pixel list, the 1 / rate scaling, RTXDI, the direct, indirect and NEE passes, the SHARC update, the history reset and the logs) sees the same state. Without Ray Reconstruction RT mode shades every pixel. The SHARC update tiles of PT Lite and RT mode no longer skip an unshaded source pixel: they take one of the tile's shaded pixels instead, so the cache fills at the same rate as without sparse rendering instead of about the sampling rate times slower.
- Options: added `rtx.rtMode.samplingRate` (0.228 at 2227x1238) and `rtx.rtMode.samplingRateResolutionExponent` (0.83), which give about 0.4 at a render resolution of 1485x928. Preset-independent: they belong to RT mode, which no preset sets. `rtx.ptLite.sparseRendering` no longer applies in RT mode.
- [SceneStats]: added `sparseRate=`, the rate sparse rendering applies this frame, 0 while it does not run.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### Removed: the indirect gather and the shadow ray reuse of PT Lite and RT mode
Every failure of the gather came from pixels that share one random sample (the N x N fill, its pre-denoiser average), which NRD and Ray Reconstruction keep as blotches and boiling, and the shadow ray reuse shares visibility the same way across pixel blocks. Both are deleted, so every shaded pixel traces its own indirect and shadow rays, and the indirect pass and NEE assembly always take upstream's active-pixel path. The default was already a block size of 1, which traced every pixel.
- Options: removed `rtx.integrateIndirect.reducedResolution`, `rtx.rtMode.indirectGatherBlockSize`, `rtx.ptLite.indirectGatherBlockSize`, `rtx.ptLite.indirectGatherJitter`, `rtx.ptLite.indirectGatherHistoryFrames`, `rtx.ptLite.indirectFireflyClamp`, `rtx.ptLite.indirectFireflyClampFloor`, `rtx.ptLite.indirectFireflyClampNewPixels`, `rtx.ptLite.darkPixelTraceThreshold`, `rtx.ptLite.reflectionMaxRoughness`, `rtx.ptLite.shadowRayInterval`.
- Also removed: the fill and accumulation passes and their history images, debug view 917 (Reduced Indirect Gather), the [PerfGpu] stages IndirectFill and IndirectAccumulate, the [SceneStats] fields `indirectGatherBlock=`, `indirectGatherHistory=` and `gatherTraced=` (with its lattice, smooth and edge shares), and the shadow reuse images and bindings of the direct pass. `cacheHit=`, `extraBounce=` and `extraCacheHit=` stay.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md), [PtLite.md](../documentation/PtLite.md)

### Fix: the startup prewarm compiles the SHARC pipelines the frames use
The prewarm ran before the opacity micromap support was recorded, so it registered every SHARC update and query pipeline without the micromap flag while the frames bind them with it. On a cold pipeline cache the first 3D frames then waited about 5 s for two of them and compiled the other 14 in the background. Micromap support is now recorded before the prewarm, and the integrate indirect prewarm reads the micromap state through the same getter as the frame.
- Options: none.
- Commits: the commit that adds this entry.

### RT mode traces one indirect ray per pixel by default
RT mode's indirect gather now defaults to a block size of 1, so every pixel traces its own indirect ray and nothing is shared or pre-averaged. With 3x3 blocks, FO4 showed a block mosaic without the average and rapid boiling with it, the same failure as PT Lite's 2x2 gather in HL2: the denoiser keeps noise that neighbors or frames share. RT mode's savings come from cheaper rays instead (one bounce ending in the SHARC cache, an extra bounce on a miss, the NEE cache off).
- Options: `rtx.rtMode.indirectGatherBlockSize` default 3 → 1, range 1 to 4. At 1 RT mode adds no average before the denoiser.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode's gather fill never leaves a marked pixel black
In RT mode a pixel the indirect pass left to the fill, but that finds no neighbor at the fill's weight (the two passes rounding differently), now takes its nearest lattice neighbor's indirect light instead of none. The fill's neighbor test was checked for the FO4 exterior mosaic and is not its cause: it rejects depth steps relative to the camera distance at any render resolution, and pixels without a matching neighbor already trace their own ray. The mosaic came from the raw lattice samples, which the two entries below fix. PT Lite is unchanged.
- Options: none. Debug view 917 shows the fallback pixels in orange, and [SceneStats] counts them as filled.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode: an extra bounce on cache misses, a full-rate cache update, no first-bounce Russian roulette
RT mode lost most bounce light in FO4 interiors: a ray that missed the SHARC cache (about a third at the first hit inside, two thirds after walking into a new area) ended with one light sample. Such a ray now continues for one more bounce and still ends at the next cache hit or light sample, while a cache hit ends the path as before. The cache also filled slower than in path tracing: the update ran at PT Lite's interval of 2, and Russian roulette at the first bounce (RT mode used a minimum of 0 bounces) ended up to 40% of the update paths and of the lattice rays, which the 3x3 fill then copied as dark or 1 / p bright blocks. RT mode now updates every block every frame and uses a minimum of 1 bounce.
- Options: added `rtx.rtMode.cacheMissExtraBounce` (default on) and `rtx.rtMode.cacheUpdateInterval` (1 to 4, default 1, in place of `rtx.ptLite.cacheUpdateInterval` in RT mode), with controls under the RT Mode toggle. RT mode's minimum bounce count is 1 instead of 0. Preset-independent (part of RT mode, which no preset turns on).
- [SceneStats] line: `cacheHit=` now counts the first indirect hit only. Added `extraBounce=` (rays that missed the cache and hit a second surface, over first hits), `extraCacheHit=` and `cacheUpdate=` (update tile size / interval). `bounces=` shows 1-2 in RT mode with the defaults.
- Cost: a second ray for the rays that miss the cache, the update at twice PT Lite's rate (`IndirectSharcUpdate`, about 1.5 ms at Balanced in full path tracing in FO4), and the lattice rays that Russian roulette no longer ends. Not measured yet.
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode always averages its indirect gather over one full cycle
RT mode now averages its gathered indirect light over at least the block size squared in frames (9 at 3x3) before the denoiser, also while `rtx.ptLite.indirectGatherHistoryFrames` is 0, its default. Without the average, Ray Reconstruction received the raw 3x3 fill, and the binary lattice samples (lit or shadowed light samples at cache misses, the unsampled lobe) showed as a black and white block mosaic in FO4. The accumulation keeps PT Lite's history resets and its firefly clamp, including the clamp of new pixels to the floor, which is active in RT mode now. PT Lite and full path tracing are unchanged.
- Options: no new options. `rtx.ptLite.indirectGatherHistoryFrames` now only raises RT mode's average above the block size squared. Preset-independent (part of RT mode, which no preset turns on).
- Cost: the accumulation pass (`IndirectAccumulate`) runs in RT mode, a full-screen compute pass at render resolution with two RGBA16F and one R32 history image pair (not measured yet).
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### RT mode ends indirect paths at the first hit, turns the NEE cache off and gathers at 3x3
RT mode now ends each indirect path at its first hit, where it takes the light from the SHARC radiance cache or, on a cache miss, from one light sample. It also turns the NEE cache off and gathers indirect light in 3x3 blocks, to cut the cost of the indirect passes (not measured yet). All of it is resolved in code (path bounces, `NeeCachePass::resolvedEnable()`, the gather block size), so no preset or user option is written and RT mode off is unchanged.
- Options: added `rtx.rtMode.indirectBounces` (1 or 2, default 1; RT mode also uses a minimum of 0 bounces, so Russian roulette runs from the first bounce) and `rtx.rtMode.indirectGatherBlockSize` (2 to 4, default 3), with controls under the RT Mode toggle in the developer menu's General section. In RT mode a nonzero `rtx.ptLite.indirectGatherHistoryFrames` is raised to at least the block size squared. Its default is 0, so RT mode has no average before the denoiser unless it is set. They are part of RT mode, which no preset turns on.
- [SceneStats] line: `bounces=` shows the bounce limits in effect, and `neeCache=` whether the NEE cache runs. In RT mode it also shows `gatherTraced=` (the share of gathered pixels that traced their own indirect ray, split into `lattice=`, `smooth=` and `edge=`), `cacheHit=` (the share of indirect hits the SHARC radiance cache supplied light for) and `countedFrames=`, read back from the GPU three frames late without waiting for it.
- Commits: the commits that add and update this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### Fix: a pause in presenting closes the performance log window
With `rtx.profile.detailedLogging`, a gap of more than 5 s between two ray traced frames (the game not presenting: an unfocused window, a dialog, a debugger) was booked as one frame. It turned a window's average into a few fps with a `CPU/sync-bound` verdict, and a window still open when the game was then killed was never logged. Such a gap now logs `[PerfFrame] no frame for N s before frame F ...`, logs the frames before it as a short window, and starts a new window without the pause.
- Options: none.
- Commits: the commit that adds this entry.

### Fix: the present options apply from the first present, not the first ray traced frame
The `rtx.present.*` values (pacing, queue limit, gate wait, trace CSV) and the option-read globals were copied to the present path and the submission thread only inside a ray traced frame. Until the first one, in menus and loading screens, `[PresentPacing]` showed `presentWaitPacing=0` with `rtx.present.presentWaitPacing = 1` in `rtx.conf`, and the present trace CSV stayed closed. Pacing itself only holds back ray tracing work, so in game it was on. The copy now runs on every Remix present.
- Options: none.
- Commits: the commit that adds this entry.

### The [PerfGpu] line lists the present-wait gap as idle time, not as a stage
`PresentGateGap` is the GPU idle time between the early pre-gate submit and the rest of the frame while `rtx.present.presentWaitPacing` waits for the previous present. It was sorted in among the GPU stages, so it read as 1-2 ms of Remix GPU work; it was already left out of `gpuRemixMs`. It now follows the stage list as `| GPU idle, not in gpuRemixMs (p50/p95/max/avg ms): PresentGateGap=...`.
- Options: none. The `rtx.present.presentWaitPreGateFlush` description says where the gap is reported.
- Commits: the commit that adds this entry.

## 2026-11-09

### Fix: a pipeline cache from another runtime build is discarded, and a crash while using it drops it
A new runtime build loaded the 140 MB `.remix-pipeline-cache` the previous build had saved, and the driver's shader compiler then crashed at startup on two G-buffer pipelines; the same SPIR-V compiled cleanly with the cache moved aside. The file was checked against the GPU and driver only. Its header now also holds the runtime build (version, build tag, and the module's size and write time), and a file from another build is discarded with a `[PipelineCache] discarding the saved pipeline cache (another runtime build: saved by ..., this is ...)` line. Files saved since the cache stopped checking the build carry no build stamp and are discarded once. While loaded data is in use, `<exe>.remix-pipeline-cache.loading` marks the run; it is removed when the startup prewarm finishes, after a minute without compiles, or when the device is destroyed. A marker that another process left behind means that run ended while it compiled against the cache, so the next start discards the cache instead of loading it again.
- Cost: every runtime update compiles every Remix pipeline again (minutes on NVIDIA, much longer on some AMD drivers). `rtx.pipelineCache.keepAcrossBuilds` restores the old behavior for players who update often on a stable driver; the load marker still protects them.
- Options: added `rtx.pipelineCache.keepAcrossBuilds` (default off; Dev Settings checkbox "Keep Compiled Pipelines Across Runtime Updates"). Not part of the graphics presets: it is cache policy, not quality or performance.
- Commits: the commit that adds this entry.

### The session status line names the V-Sync state
The 60 s `[Session]` status line names the V-Sync state, which follows the game's present interval unless the menu overrides it. V-Sync at a 60 Hz refresh caps the frame rate and quantizes slower frames, which reads as low GPU use in a report.
- Options: none.
- Commits: the commit that adds this entry.

### V-Sync choice is saved
The "Enable V-Sync" checkbox was never saved, so every launch fell back to the game's own V-Sync setting, which caps 60 Hz screens at 60, 30 or 20 fps. The choice is now saved with the other user settings and wins over the game's setting. Frame generation still runs with V-Sync off and leaves the saved choice unchanged.
- Options: `rtx.enableVsync` is now saved (user setting; not part of the presets).
- Commits: the commit that adds this entry.

### DLSS render size line and override warning
When DLSS or DLSS-RR picks a quality profile, the log names the render size NGX returned and the range it allows. A size far above the profile's usual scale gets a warning naming a driver-level DLSS override, which renders at native resolution whatever the Remix menu says.
- Logs: `[DLSS] <upscaler> <profile> for WxH: NGX render size WxH (allowed WxH to WxH)`, a warning when overridden.
- Options: none.
- Commits: the commit that adds this entry.

### Startup log: the effective option values cut long values
The effective RtxOption dump at startup wrote long values, such as a texture hash list of 147 KB, in full. It now writes the first 160 characters and the entry count, as the merged config dump already does; rtx.conf keeps them in full.
- Options: none.
- Commits: the commit that adds this entry.

### The user menu's problem section is short and plain
The Problems and Logs sections of the user menu General tab are now one Help section. With no problem it is a Report a problem button (opens the newest report file's folder with the file selected, or the log folder when the game integration names no report file) and, when `rtx.faultNotice.supportUrl` is set, a Get Help button. After a crash in the previous session it says in one sentence what happened, then which file to send, with Show file, Get Help and one Dismiss. Exception details, the log and crash dump folders and the virtual file system note moved into a Details section that is closed by default. A dismissal now belongs to that crash's report, so a later crash shows again. The on-screen toast shows only the short sentences. The problem list accepts an optional third field, `id|text|details`.
- Options: added `rtx.faultNotice.supportChannel` (default empty, set by the game integration); removed `rtx.faultNotice.supportText`. Both only change menu text, so the graphics presets do not set them.
- Commits: the commit that adds this entry.

### The problem notice names the one file to upload
The game integration can name the one file to attach to a bug report, such as a zip of the previous session's logs. The problem notice then shows "Upload this file: <path>" in place of the log and crash dump folders, and the problem section of the user menu gets "Show File to Upload", which opens Explorer with the file selected, and a Copy Path button. The log half of the same change (logs opened for appending, never truncated) is already on this line.
- Options: added `rtx.faultNotice.uploadFile` (default empty, not saved, set by the game integration through SetConfigVariable; no menu control). Preset-independent: it is a diagnostic path, not a quality setting.
- Commits: the commit that adds this entry.

## 2026-11-08

### PT Lite traces every pixel's indirect ray by default
Scene replays with Ray Reconstruction off, scored against path tracing for blotches in dark areas and for flicker over 10 frames, put the remaining blotches and boiling on the gather's fill. At block size 1, PT Lite's flicker matches path tracing (7.1 against 7.0) and its blotches halve (dark room 10.6 to 6.2, walk 13.6 to 7.3), for 0.4 to 0.8 ms more GPU time than block size 2; it stays 10 to 15% cheaper than path tracing. Moving the gather grid every frame made blotches and flicker worse, so it is off.
- Options: defaults changed: `rtx.ptLite.indirectGatherBlockSize` 2 → 1, `rtx.ptLite.indirectGatherJitter` on → off. Part of PT Lite; no preset sets them.
- Commits: the commits that add and update this entry.

### PT Lite can trace dark pixels at full rate
Dark areas lit mostly by bounce light are where a rare bright ray copied over a whole gather block shows most. A new threshold makes pixels whose direct light is darker than it trace their own indirect ray, at most half the pixels of a block per frame. The indirect pass now marks the pixels it leaves to the fill (hit distance -1), and the NEE assembly and the fill follow that mark instead of repeating the neighbor search, which the threshold needs and which saves the assembly's search.
- Options: added `rtx.ptLite.darkPixelTraceThreshold` (default 0, off; 0 to 10 in pre-exposed luminance), with a control under the PT Lite toggle. Part of PT Lite; no preset sets it.
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite limits fireflies of newly seen pixels too
The firefly clamp of PT Lite's gather average started only with a pixel's second averaged frame, so at disocclusions and camera cuts a rare bright ray could start the average unclamped and stay as a blotch. Pixels with less than two frames of average are now limited to the clamp floor. It applies only while the average runs (`rtx.ptLite.indirectGatherHistoryFrames` above 0).
- Options: added `rtx.ptLite.indirectFireflyClampNewPixels` (default on), with a control under the PT Lite toggle. Part of PT Lite; no preset sets it.
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite moves its indirect gather grid every frame
The pixels of one gather block shared a traced ray in every frame, so their noise stayed correlated in the same groups and NRD's history could build them into block-sized patches. The block grid now moves by a random offset of up to one block every frame, so the groups change. It adds a few instructions per pixel to the gather decisions and launches up to one block row and column more.
- Options: added `rtx.ptLite.indirectGatherJitter` (default on, applies at block sizes 2 to 4), with a control under the PT Lite toggle. Part of PT Lite; no preset sets it.
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite can trace every pixel: indirect gather block size 1
`rtx.ptLite.indirectGatherBlockSize` was clamped to 2 in the option, the C++ getter and the shader, so setting it to 1 still traced one pixel per 2x2 block and filled the rest. Every "all shortcuts off" measurement therefore still ran the 2x2 fill, whose noise is shared by groups of pixels and stays in dark areas as blotches after NRD. Block size 1 now turns the gather and fill off and traces every pixel, while the rest of PT Lite (the SHARC radiance cache ending, the optional accumulation and clamp) keeps running.
- Options: `rtx.ptLite.indirectGatherBlockSize` range 2-4 → 1-4 (default stays 2).
- Measured: block size 1 alone, 39.4 vs 39.6 on the older score, and every shortcut off, blotch 9.8 dark room / 10.0 walk against path tracing's 0.6 / 1.3: both runs were still at block size 2.
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite no longer averages its gathered indirect light and traces full secondary rays and volumetrics by default
In dark areas PT Lite was much brighter and blotchier than path tracing with NRD. The pre-denoiser average kept rare bright bounces for many frames, the simple secondary rays shaded the surfaces they hit without normal maps or alpha test, and the reduced froxel grid lost visible light shafts. These three shortcuts cost nothing measurable or very little, so they are off by default.
- Options: defaults flipped `rtx.ptLite.indirectGatherHistoryFrames` 8 → 0, `rtx.ptLite.simpleSecondaryRays` → false, `rtx.ptLite.reducedVolumetrics` → false. They are part of PT Lite, which the Very Low preset switches on; no preset sets them.
- Measured (HL2 scene replays with NRD; blotch score x1000 in the darker half after removing the brightness offset, path tracing against itself 0.6 dark room / 1.3 walk): history 0 with full secondary rays, dark room brightness offset +35.6 → +6.8, blotch 14.4 → 9.3, walk 26.5 → 22.4, GPU 5.8 ms either way. Full volumetrics: walk blotch 18.3, about +0.15 ms.
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### Remix API 1.7: engine palette lookups, brightest-channel alpha and named made albedos
Plugins that still converted textures on the CPU because 5a's pass did not match the engine can now move them: `remixapi_MaterialInfoMappingAlbedoEXT` describes a shader's palette lookup (u from one channel, linearized, raised to a gamma, looked up in linear space and shaded by the gray value) and registers the made albedo under the hash the plugin's converted texture had, so texture lists, replacements and captures keep matching. `REMIXAPI_ALPHA_SOURCE_ALBEDO_MAX_RGB` takes the opacity from the brightest channel, for masks whose background is black in every channel. Materials that give the same made hash share one texture. 1.6 mappings make the same textures under the same keys. A made albedo is an RGBA8 copy, so these cases save the plugin's decode, not memory.
- Options: none.
- Commits: the commit that adds this entry, with the `--material-mapping` cubes 3 and 4.
- Docs: [api-vnext-design.md](api-vnext-design.md) (section 7.7), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [frontend-conformance.md](frontend-conformance.md)

## 2026-11-07

### Remix API 1.7: layered materials
Plugins can hand Remix an engine's layered materials instead of baking them on the CPU: `remixapi_MaterialInfoLayersEXT` puts up to four layers (an albedo, normal and roughness each, with a tint) over an opaque material, each masked by a component of the vertex color, a channel of a mask texture or its own albedo alpha, applied in order or as a weighted sum for terrain splats. The opaque material blends them per hit, since vertex weights vary per vertex and no per-material bake can hold them; the layers hang off the material's extension entry, so materials without layers render as before and pay one extension check. 5a's GPU pass makes the layer slots the material cannot read as they are and puts a mask texture into the layer's albedo alpha. The layers change albedo, normal and roughness only, so visibility, opacity micromaps and the terrain baker are unchanged. The bridge carries the struct for 1.7 clients. The minor version moves to 1.7 without a new slot.
- Options: none.
- Commits: the commit that adds this entry, the bridge round-trip test after it, and the testhost cases `--layers-texture` and `--layers-vertex`.
- Docs: [api-vnext-design.md](api-vnext-design.md) (sections 7.4 and 7.6, Phase 5b), [RemixApi.md](RemixApi.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [frontend-conformance.md](frontend-conformance.md)

### Remix API 1.6: material descriptions, instance tints and compressed textures as is
Plugins can describe their materials instead of converting their textures: `remixapi_MaterialInfoMappingEXT` says which channel of which texture feeds each input of an opaque material, with a scale and bias, where the opacity comes from (albedo alpha or luminance, an alpha texture, or none), how the vertex color applies, an albedo tint, floor and palette. Slots the material reads as they are use the texture itself, BC included; the others are made once, when the material is created, by a GPU pass that samples the sources as they are, so nothing is decoded on the CPU and the shared material code of the path tracer is unchanged. `remixapi_InstanceTintEXT` and `REMIXAPI_INSTANCE_UPDATE_TINT` tint an instance through its texture factor, so one material serves every tint. BC1 to BC7 in every variant upload as they are through `TextureInfoHostImportEXT::vkFormat`, which `QueryFormatSupport` reports with `REMIXAPI_FORMAT_USE_TEXTURE`, and the bridge carries the new structs and the texture's `VkFormat` for 1.6 clients. The minor version moves to 1.6 without a new slot.
- Options: none.
- Commits: the commit that adds this entry, and the testhost cases `--material-mapping`, `--instance-tint` and `--bc-textures` after it.
- Docs: [api-vnext-design.md](api-vnext-design.md) (sections 7.1 to 7.3 and 7.5, Phase 5a), [RemixApi.md](RemixApi.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [frontend-conformance.md](frontend-conformance.md)

### The v-next calls through the bridge
32-bit plugins get the v-next API: for clients that pass version 1.5 or later, the bridge carries `CreateBufferFromData`, `ReleaseBuffer`, `CreateMeshFromBuffers`, `CreateHostBuffer`, `BufferWritten`, `UpdateMeshFromBuffers`, `SetSceneConventions`, `DescribeInstances`, `UpdateInstances`, `DestroyInstances`, `ImportD3D9Buffer` and `ImportD3D9TextureVNext`. The game's own buffers and textures cross as bridge object ids, so their bytes never cross again; `CreateBufferFromData` sends its bytes once through the data channel, and `BufferWritten` copies a host buffer's range into the shared heap on the calling thread. All calls are asynchronous, apart from a texture import that asks for the runtime's hash. Flat extension structs are forwarded as bytes on the v-next calls, and bone palettes and material overrides on instances. `QueryFormatSupport` answers from a format table shared with the runtime, which now checks its decode against it. Clients before 1.5 keep their null slots and wire format.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [api-vnext-design.md](api-vnext-design.md) (sections 6.3 and 6.6, Phase 4), [RemixApi.md](RemixApi.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Remix API 1.5: D3D9 buffers and textures
Plugins on the D3D9 path can hand the runtime the buffers and textures they created on the game's device instead of copying their contents. `ImportD3D9Buffer` names a vertex or index buffer for the buffer meshes; the mesh calls copy its ranges in the device's command stream order, and MANAGED and SYSTEMMEM buffers upload their dirty range first, as a draw does. `ImportD3D9TextureVNext` copies a D3D9 texture on the GPU into an API texture, under the plugin's hash or, with `REMIXAPI_D3D9_TEXTURE_IMPORT_RUNTIME_HASH`, under the hash the D3D9 path gives the image, so replacements and `rtx.conf` texture lists made for the game's own draws name it. The texture import is written fresh, since the game-port line it was to be ported from is not on this branch. `UpdateLight` and runtime-derived D3D9 geometry keys, also planned for this phase, are not part of it (design section 4.11).
- Options: none.
- Commits: `f1b3a1720`, and the `remix_testhost` case `--d3d9-buffers` after it.
- Docs: [api-vnext-design.md](api-vnext-design.md) (section 4.11, Phase 4), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Remix API 1.4: scene conventions, instances by id and instance streams
Plugins can name their instances with their own ids and the engine's object identity, change parts of them in place, declare their conventions once and place many copies from one buffer. `DescribeInstances` creates or replaces retained scene entries by id; with `remixapi_ObjectIdentityEXT`, a new generation of an engine object starts a new instance without history unless it sets `INHERIT_HISTORY`. `UpdateInstances` moves and hides instances in place and rebuilds them from a kept description for material, texture transform, category and stream changes, which keeps their history. `SetSceneConventions` declares the matrix layout, front face, texture origin and, optionally, the world's axes and units; it applies only to content made through the v-next calls, so old-path content, captures and mods keep their meaning. `remixapi_InstanceStreamEXT` reads per-copy placements (matrices or position, rotation and scale) from a host-readable buffer into the existing GPU instancing path. Buffer meshes also get an asset key from their asset name. The `[SceneRetained]` line now counts the instances made and rebuilt in place, which the new testhost cases compare. The slots stay null through the bridge, and the calls are not recorded yet.
- Options: none.
- Commits: the commit that adds this entry, and the testhost cases after it.
- Docs: [api-vnext-design.md](api-vnext-design.md) (sections 4.6, 4.7, 4.10 and 5, Phase 3), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [frontend-conformance.md](frontend-conformance.md)

### D3D9 host path: Shutdown keeps the game's device, begin-scene fires every frame
`Shutdown` released a registered D3D9 device until it was destroyed, and its `IDirect3D9Ex` too, also when a plugin had registered the game's own device; the game then crashed on its next call. It now does that only for a device made through the API's `IDirect3D9Ex` (`Startup` or `dxvk_CreateD3D9`), and for any other device releases only the reference that registering took. On the same path, the begin-scene callback fired only on the first frame, because only the API's `Present` and `RenderD3D11` ended the frame; the device's own `Present` now ends it too, so the callback fires on the first submission of every frame. Hosts that own their device see no change.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi.md](RemixApi.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Light updates and format queries through the bridge
32-bit plugins can now update their lights in place: for clients that pass version 1.1 or later, the bridge forwards `UpdateLightDefinition` (with every light shape, as `CreateLight` does) and `AutoInstancePersistentLights` to the server, which calls the runtime with the light's runtime handle, so the light keeps its identity instead of being re-created. Older clients keep the stubs and their `GENERAL_FAILURE` result, as the design asks (section 6.2). The bridge client also fills `QueryFormatSupport`, which answers 0 for every format because the bridge has no `CreateMeshFromBuffers`, and `QueryStructSupport` reports the light structs on `UPDATE_LIGHT_DEFINITION`. The other 1.2 and 1.3 slots stay null.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [api-vnext-design.md](api-vnext-design.md) (section 6, Phase 1b), [RemixApi.md](RemixApi.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Skinned meshes through the bridge
The bridge's mesh serializer read `bonesPerVertex` times too many blend weights and indices for every vertex, past the end of the plugin's arrays, because it multiplied counts that already cover every vertex (`bonesPerVertex * vertices_count`, as `remix_c.h` defines them). It now sends exactly the counts it is given, so 32-bit plugins can create skinned meshes with `CreateMesh`. Client and server share the serializer, so the wire format stays the same on both sides.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Remix API 1.3: deforming and skinned meshes from buffers
Buffer meshes can now change and be skinned without leaving the engine's formats: `UpdateMeshFromBuffers` reads a vertex range again from the buffers a mesh was made from (`REMIXAPI_MESH_FLAG_UPDATABLE`), and `REMIXAPI_MESH_FLAG_DEFORMING` has the runtime read it once in each frame that draws it. Both decode on the GPU and refit through the RefreshGeometryEXT path, so instances keep their history and their previous positions. Sources are host memory the plugin keeps writing (`CreateHostBuffer` and `BufferWritten`, which copies the range on the calling thread) and DYNAMIC D3D11 buffers (`REMIXAPI_BUFFER_FLAG_HOST_WRITES`). Blend weights (float, half, UNORM, with the implied-last-weight flag) and blend indices (8-, 16- and 32-bit integers, D3DCOLOR order) are decoded by a new skin mode of the interleave pass into what GPU skinning already reads, and `remixapi_InstanceInfoBonePaletteEXT` takes the bones in the engine's matrix layout and stride. The slots stay null and the palette is dropped through the bridge.
- Options: none.
- Commits: `39d0f496d` (interleave skin decode) and the commit that adds this entry.
- Docs: [api-vnext-design.md](api-vnext-design.md) (sections 4.4, 4.5 and 4.9, Phase 2), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md)

### Remix API 1.2: meshes from buffers
Plugins can make a mesh from their own vertex and index buffers plus a layout description, instead of converting every vertex to `remixapi_HardcodedVertex` on the CPU. `CreateMeshFromBuffers` copies the ranges the submeshes read on the command stream and decodes them on the GPU (half-float, UNORM/SNORM and packed formats, scale and bias, BGRA swizzle, 16- and 32-bit indices, submesh ranges of shared buffers), and returns an ordinary mesh handle. Buffers come from host memory (`CreateBufferFromData`) or from a registered D3D11 device (`ImportD3D11Buffer`); `QueryFormatSupport` reports the decodable formats. The interleave pass gained an exact-decode branch for this; the D3D9 decode is unchanged. Three new `[SceneInput]` reasons: `bufferRange`, `unknownBuffer` and `format`. The slots stay null through the bridge.
- Options: none.
- Commits: the commit that adds this entry, after `daabb6026` (interleave exact decode).
- Docs: [api-vnext-design.md](api-vnext-design.md) (section 4, Phase 1), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md), [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md)

### Remix API 1.1: struct discovery
The first step of the v-next API: two interface slots, handed only to callers that pass 1.1, tell a plugin which chained structs each function reads (`QueryStructSupport`) and which ones were skipped (`TakeIgnoredStructs`), in the runtime and through the bridge. A new inline loader retries with `REMIXAPI_VERSION_BASELINE` on 1.0 runtimes, so a 1.1 plugin still loads there with the new slots null. The bridge client's `CreateMesh` no longer hangs when a struct is chained on the mesh info.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [api-vnext-design.md](api-vnext-design.md), [RemixApi.md](RemixApi.md), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

### Remix API: version-sized interface copy
`remixapi_InitializeLibrary` writes only the part of `remixapi_Interface` that the client's version knows, in the runtime and in the bridge client, so the table can grow without overrunning older clients. The version check moved to a shared header with a unit test, and the bridge zero-initializes struct fields that it does not forward. Port of upstream `4ea991be3`.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixSDK.md](../documentation/RemixSDK.md#extensibility), [RemixApiChangelog.md](../documentation/RemixApiChangelog.md)

## 2026-11-06

### Remix API plugin guide
A step-by-step developer guide for writing a game plugin or wrapper against the Remix API: the 64-bit and bridge ways in, version negotiation, the hosting modes, a first frame, materials, textures, skinning, categories, lights, retained instances, config variables, identity and history, debugging, mods and the threading and lifetime rules. A new `examples/remixapi/first_frame.c` is the guide's complete first frame. `RemixApi.md`, `RemixSDK.md`, `RemixApi-Migration.md` and `api-host-path-migration.md` now match the code on light persistence and updates, material replacement keys, `dxvk_RegisterD3D9Device`, `dxvk_GetSharedD3D11TextureHandle`, `SetConfigVariable`, the version rule and what the bridge forwards.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Plugin-Guide.md](../documentation/RemixApi-Plugin-Guide.md), [RemixApi.md](RemixApi.md)

### RemixFX shader guide
A developer guide for people new to RemixFX: setup, a first effect explained line by line, scene inputs, passes, history and file textures, porting from ReShade, debugging, performance, shipping precompiled SPIR-V, and control through the Remix API. A new `vignette` example is the guide's first effect. `RemixFx.md` now matches the loader on unlisted metadata failures, compiler search, defines, include paths, rebuild granularity, error prefixes and when the persisted options are read, and `lut_color_grade` states that it indexes its LUT with linear values.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixFx-Shader-Guide.md](../documentation/RemixFx-Shader-Guide.md), [RemixFx.md](RemixFx.md)

## 2026-11-05

### RT mode: a hybrid renderer mode with the raster first hit and alpha surfaces drawn in raster
RT mode (`rtx.rtMode.enable`, default off) is a second hybrid mode next to PT Lite: it runs PT Lite's building blocks (`PtLite::active()` is true in either mode, so the `rtx.ptLite.*` options apply) and owns the raster first hit, which moves out of PT Lite because it was measured as a loss there. The raster alpha test now makes the resolver's own decision for the cases Half-Life 2 actually has, which the old texture-only rule drew solid (one alpha-tested record per frame in the alley scene): vertex color alpha, sprite sheets, view position and view normal texture coordinate generation, and ordered alpha-blended surfaces (not particles, decals or emissive blends) cut at `rtx.resolveTransparencyThreshold` while stochastic alpha blending is off, which is where the resolver stops on them too. The texture coordinate generation and vertex color fetch of `surfaceInteractionCreate` moved into `surfaceRawTextureCoordinate` and `surfaceVertexColor`, which the raster vertex shader shares.
- Options: added `rtx.rtMode.enable` (default off, a user setting), `rtx.rtMode.firstHit` (0 Trace, 1 Raster, 2 Auto, which rasterizes; default 1), `rtx.rtMode.rasterAlphaTest` (default on) and `rtx.rtMode.rasterBlendedAsCutout` (default on). Moved `rtx.ptLite.rasterOcclusionCulling` and `rtx.ptLite.rasterLogIntervalFrames` to `rtx.rtMode.rasterOcclusionCulling` (default on) and `rtx.rtMode.rasterLogIntervalFrames` (default 0). Removed `rtx.ptLite.rasterFirstHit`. Controls: "RT Mode" with its sub-controls under the PT Lite controls in the developer menu's General section, and an "RT Mode" checkbox beside "PT Lite" in the user menu. Preset-independent: no preset turns RT mode on until the raster pass's own cost is measured.
- [RasterFirstHit] line: adds `blendedCutout=` after `alphaTested=`. [Perf] line: `ptLite=` is the PT Lite toggle, and `rtMode=` and `firstHit=` (1 when the last frame took its first hit from the visibility buffer) follow it.
- Debug views: 915 and 916 are now "Raster First Hit Coverage" and "Raster First Hit vs Camera Ray".
- Commits: the commit that adds this entry.
- Docs: [RtMode.md](../documentation/RtMode.md)

### PT Lite limits fireflies in its gathered indirect light and gathers at 2x2 by default
In dark areas lit by a bright source, such as Half-Life 2's fire-lit rooms, PT Lite showed bright blotches of indirect light with NRD. A rare indirect ray that finds the source is spread over its whole gather block by the fill and kept by the accumulation for many frames, so NRD receives a stable bright patch instead of the single-pixel outlier its anti-firefly removes. The accumulation now limits a pixel's new illumination to a multiple of its average from the second averaged frame on, never below a floor in pre-exposed illumination, keeping the color. A clamp alone cannot rescue 4x4 blocks: it removed the blotches only by taking away a quarter of the dark room's light. PT Lite therefore gathers in 2x2 blocks, averages over 8 frames and runs NRD's pre-pass again. Costs: rare bright bounce light loses some energy, so areas lit only by such bounces get slightly darker than with path tracing; disoccluded pixels are not limited on their first frame.
- Options: added `rtx.ptLite.indirectFireflyClamp` (default 16, 0 to 64; 0 turns the limit off) and `rtx.ptLite.indirectFireflyClampFloor` (default 30, the lowest limit in pre-exposed illumination), with controls under the PT Lite toggle in the developer menu's General section. Defaults flipped: `rtx.ptLite.indirectGatherBlockSize` 4 → 2, `rtx.ptLite.indirectGatherHistoryFrames` 16 → 8, `rtx.ptLite.reducedDenoiser` → false. They are part of PT Lite, which the Very Low preset switches on; the other presets do not set them.
- Measured (HL2 scene recordings replayed with NRD, splotch score against path tracing, lower is better; brightness relative to path tracing): dark fire-lit room 0.071 → 0.010 (path tracing 0.010), brightness 0.86 → 0.93; fire-lit alley walk 0.036 → 0.005 (path tracing 0.002), brightness 1.00 → 0.96. GPU frame in the dark room, same conditions, power-limited clocks: 9.53 → 9.86 ms (path tracing 12.06 ms).
- Commits: the commits that add and update this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

## 2026-11-04

### PT Lite runs a cheaper NRD
With Ray Reconstruction off, NRD was the largest single cost of PT Lite in Half-Life 2 (about 5.2 ms p50, more than the whole indirect pipeline), with two instances for direct and indirect light. PT Lite now resolves in code, without writing options: one combined NRD instance instead of two (`rtx.ptLite.combinedDenoiser`, through the new `RtxOptions::resolvedDenoiseDirectAndIndirectLightingSeparately`, which every read of the option now uses; the direct-specular hit distance replacement follows it), and fewer NRD passes (`rtx.ptLite.reducedDenoiser`: ReBLUR without the pre-pass and temporal stabilization passes, ReLAX with pre-pass radii 0 and at most 3 a-trous iterations, applied to copies so the denoiser menu's settings stay). Estimated, not measured: the combined instance about halves NRD's cost, the reduced passes take another 15 to 30% of what remains. Costs: softer contact shadows and longer trails behind moving shadows (direct light takes the combined history), more noise for a few frames at disocclusions, slightly more flicker without stabilization, rougher reflection tracking without the specular pre-pass. Neither applies with Ray Reconstruction.
- Options: added `rtx.ptLite.combinedDenoiser` (default on) and `rtx.ptLite.reducedDenoiser` (default on), with checkboxes under the PT Lite toggle in the developer menu's General section. They are part of PT Lite, which the Very Low preset switches on; the other presets do not set them.
- [Perf] line: `separateDenoisers=` and `reducedDenoiser=`.
- Commits: the commit that adds this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite averages its gathered indirect light over frames and scatters the traced pixels
With Ray Reconstruction off (NRD, as on AMD and Intel GPUs), PT Lite's 4x4 indirect gather showed blotchy patches of indirect light, and with Ray Reconstruction on it flickered and stayed noisy. One frame's fill interpolates about one ray per 16 pixels, so its noise is block-sized, which ReBLUR's per-pixel spatial filter leaves as splotches; and every block traced the same slot, so the whole screen carried one interpolation pattern that moved in step each frame. Two changes: each block now starts the dither order at a slot hashed from the block and the current cycle of N^2 frames, so the traced pixels form noise while every pixel of a block still traces once per cycle; and a new pass after the fill averages each pixel's filled light over up to 16 frames before demodulation, following the surface point through the world-space motion vector and restarting where the stored camera distance does not match (disocclusions, camera cuts, history resets). The average is kept as illumination (radiance divided by the demodulation albedos), so texture detail does not smear; pixels that trace their own reflection keep this frame's specular light. Both NRD and Ray Reconstruction receive the averaged signal. The hashed start also applies to `rtx.integrateIndirect.reducedResolution` outside PT Lite; the average does not. Estimated, not measured: one more full-screen compute pass of about 0.1 ms at 1707x1067, and about 73 MB of history images while PT Lite runs. Lighting changes reach indirect light up to 16 frames later than before, on top of the denoiser's lag.
- Options: added `rtx.ptLite.indirectGatherHistoryFrames` (default 16, 0 to 32; 0 turns the average off), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it.
- [Perf] line: `indirectGatherHistory=` gives the history length in effect. [PerfGpu] gains IndirectAccumulate.
- Commits: the commit that adds this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### PT Lite gathers indirect light at reduced resolution instead of reading an irradiance cache
PT Lite's indirect light is now a final gather at reduced resolution: one pixel of every 4x4 block traces the indirect continuation ray per frame and ends it in the SHARC radiance cache, as path tracing with `rtx.sharc.indirectFromCache` does, and the other pixels are filled before the denoiser from the traced pixels within 3 pixels of them on the same surface (plane distance and normal weights as before, now falling off linearly with the distance, so a regular lattice is interpolated bilinearly). The traced pixel moves through the block in a 4x4 ordered dither over 16 frames. Pixels without a traced neighbor on their surface (edges, thin geometry), mirror and glass pixels, and pixels smoother than `rtx.ptLite.reflectionMaxRoughness` trace their own ray every frame; the smooth ones keep their traced reflection and take their diffuse light from the neighbors. The gather runs together with sparse rendering: each block traces its first active pixel in the dither order, and inactive pixels are left to Ray Reconstruction. This replaces the irradiance cache lookup at the primary surface, whose world-space cells showed as soft blotches at affordable sample counts, while the ray through one bounce into the radiance cache hides the cells. `rtx.integrateIndirect.reducedResolution` outside PT Lite keeps its 2x2 blocks, its fill result and its exclusion of sparse rendering. Estimated, not measured: about 1/16 of the indirect rays of the one-ray-per-pixel path plus the forced pixels, against the irradiance lookup about the same ray count with no lookup, irradiance resolve or second grid deposit, and a fill pass that reads up to 9 neighbors.
- Options: added `rtx.ptLite.indirectGatherBlockSize` (default 4, 2 to 4) and `rtx.ptLite.reflectionMaxRoughness` (default 0.35; pixels smoother than this trace their own reflection), with controls under the PT Lite toggle in the developer menu's General section. Removed `rtx.ptLite.irradianceCache`, `rtx.ptLite.irradianceLookupJitter`, `rtx.ptLite.irradianceMinSamples`, `rtx.ptLite.irradianceTargetSamples`, `rtx.ptLite.irradianceAccumulationFrames` and `rtx.ptLite.irradianceCapacityLog2`. They are part of PT Lite, which the Very Low preset switches on; the other presets do not set them.
- Debug views: added "Reduced Indirect Gather" (917: traced lattice pixels, filled pixels, pixels traced for smoothness or for lack of a neighbor). Removed the PT Lite Irradiance Cache Cells, Irradiance Lookup and Cached Irradiance views (586 to 588).
- [Perf] line: `indirectGatherBlock=` gives the block size in effect, 1 while the gather is off. [PerfGpu] loses IndirectLookup and IndirectIrradianceResolve.
- Commits: the commit that adds this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)

### Tried and removed: PT Lite's irradiance cache
- An irradiance cache of camera-visible surfaces (a second SHARC grid filled at the update paths' primary vertex, its own resolve, and a per-pixel lookup with a 5x5 same-surface filter, jittered lookups and sample-count weights) read at the primary surface. Built and looked at in Half-Life 2, not timed: the cells stayed visible as soft blotches even with the jitter, while one ray per pixel through the radiance cache looked clean. Replaced by the reduced-resolution gather above (the commit that adds this entry).

### PT Lite can find the first hit of camera rays by rasterization
`rtx.ptLite.rasterFirstHit` (default off) rasterizes the surfaces camera rays can hit into a visibility buffer (surface and triangle IDs plus reversed-Z depth) right before the G-buffer pass, and the G-buffer pass takes each pixel's first interaction from it: the camera ray is intersected analytically with the raster triangle, and the resolve loop continues from that interaction with rays (glass, mirrors, portals, decals, alpha blending), or traces where the pixel has no raster surface or the ray misses it. The draw list is built on the GPU from the accel manager's surface table, never the game's draw stream, so the D3D9, Remix API and other frontends all get it: one record per opaque-TLAS surface in the primary ray mask, frustum culling, two-pass depth-pyramid occlusion culling (surfaces visible last frame first, the rest tested against their depth), and point-instancer masks read from the TLAS records. Face culling follows the ray tracing facing rule, and blending-disabled alpha-tested surfaces are alpha-tested while rasterizing, which removes the camera rays' alpha-test re-traces on foliage. Materials are still evaluated by the G-buffer pass, so the image matches the traced first hit except at alpha-tested edges, where the screen-space texture footprint can pick another mip level than the ray cone. Frames the pass cannot cover completely (split billboard geometry, intersection billboards on primary rays, orthographic cameras, NRC, ray-traced render targets, feature validation, WBOIT off, the RayGen G-buffer modes) trace as before. Not measured yet. Graphics pipelines can now bind the bindless texture, buffer and sampler sets.
- Options: added `rtx.ptLite.rasterFirstHit` (default off), `rtx.ptLite.rasterOcclusionCulling` (default on) and `rtx.ptLite.rasterLogIntervalFrames` (default 0, the [RasterFirstHit] line), with controls under the PT Lite toggle in the developer menu's General section. Preset-independent: off until it is measured.
- Debug views: "PT Lite Raster First Hit Coverage" (which pixels took their first hit from the visibility buffer) and "PT Lite Raster First Hit vs Camera Ray" (the raster hit against one traced camera ray).
- Commits: the three commits that add and extend this entry.
- Docs: [PtLite.md](../documentation/PtLite.md)
### PT Lite traces direct shadow rays for half the pixels per frame
PT Lite's direct light pass now traces the shadow rays of directly seen surfaces (the chosen light's and the dedicated sun sample's) for one of every 2 blocks of 16x4 pixels per frame, alternating each frame. The other pixels reproject to last frame's pixel through the previous camera and reuse the visibility stored there when it belongs to the same light (followed across the light table by the light mapping), the same surface point (camera distance within 2%) and is at most 2 frames old; otherwise they trace. Only the ray is skipped: the light sample, the BSDF and the outputs are this frame's, so the visibility is filled before demodulation and the denoisers see a complete signal. Shadows of moving objects can trail by up to 2 frames, and penumbrae of area lights get slightly noisier. Two R32G32_UINT images at render resolution (about 11 MB each at 1485x928) hold the visibility while it is on.
- Options: added `rtx.ptLite.shadowRayInterval` (default 2, 1 to 4; 1 traces every pixel every frame), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it.
- Commits: the commit that adds this entry.

### PT Lite updates the SHARC radiance cache from part of the screen per frame
PT Lite's SHARC update now launches from one of every 2 blocks of 16x8 update tiles per frame, in a diagonal pattern that rotates each frame, so each block updates every other frame. Tiles whose source pixel shows a surface that moved or deformed this frame update every frame, so the cells a moving object reaches fill as fast as before. Each tile still visits every source pixel position. Indirect light gets a little noisier and follows lighting changes about half as fast. With PT Lite off the update runs every tile every frame, as before.
- Options: added `rtx.ptLite.cacheUpdateInterval` (default 2, 1 to 4; 1 updates every block every frame), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it.
- Commits: the commit that adds this entry.

## 2026-11-03

### PT Lite traces simpler rays after the primary hit
PT Lite now traces every ray after the primary hit more cheaply: the indirect, reflection and SHARC update rays, and the NEE shadow rays from the surfaces they hit (including the NEE cache sample). Alpha-tested surfaces are solid to them with no alpha test, so the resolve no longer re-traces past cutout texels and a shadow ray ends at the first cutout candidate without reading its texture. Their hits read only the albedo, opacity and emission textures, 2 mips coarser than the ray cone selects, with no normal, tangent, roughness, metallic or height maps. They end at 100 m, where an indirect ray takes the sky's light and a shadow ray stops looking for occluders. Primary rays, PSR mirror and glass reflections, RTXDI and the primary shadow rays keep the full alpha test. Indirect light under foliage gets darker, and rough reflections lose surface detail. The saving is largest on GPUs without opacity micromaps.
- Options: added `rtx.ptLite.simpleSecondaryRays` (default on), `rtx.ptLite.secondaryRayMaxDistance` (meters, default 100, 0 = full length) and `rtx.ptLite.secondaryMipBias` (default 2), with controls under the PT Lite toggle in the developer menu's General section. They are part of PT Lite, which the Very Low preset switches on; the other presets do not set them.
- Commits: the commit that adds this entry.

### PT Lite samples direct light with fewer RTXDI candidates and rays
PT Lite now resolves the RTXDI settings in code to a cheaper level than the preset's: at most 2 initial light samples per pixel (4 by default, 3 with Ray Reconstruction) with no visibility ray for them, at most 1 spatial reuse sample (2) and 2 in disocclusions (4 by default, 2 with Ray Reconstruction), and basic instead of ray-traced bias correction in spatial and temporal reuse, which removes one ray per spatial sample. Temporal reuse, the direct integration's shadow ray for the chosen light (which also clears occluded samples from the reservoir) and the dedicated sun ray stay. Shadows and scenes with many lights get noisier.
- Options: added `rtx.ptLite.reducedDirectLight` (default on; off keeps the preset's RTXDI settings in PT Lite), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it. The `[Perf]` line's `rtxdiInitialSamples` reports the count in effect.
- Commits: the commit that adds this entry.

### PT Lite lights fog with a coarser froxel grid
PT Lite now resolves the volumetric fog settings in code to a cheaper level than the preset's: at least 16 render pixels per froxel across (the Ultra and High presets use 4), at most 32 depth slices (48) and 64 ReSTIR depth slices (128), at most 8 initial light samples (32) and 4 spatial reuse samples (8) per ReSTIR cell. With the Ultra or High preset that is about 24 times fewer froxels, each tracing one shadow ray, and about 30 times fewer ReSTIR cells. Fog light and light shafts get blurrier. Switching the reduction on or off rebuilds the froxel grid and restarts its history. NUMOS clouds are not affected.
- Options: added `rtx.ptLite.reducedVolumetrics` (default on; off keeps the preset's volumetric settings in PT Lite), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it.
- Commits: the commit that adds this entry.

### PT Lite lets sparse rendering run
Sparse rendering (shading part of the pixels and letting DLSS Ray Reconstruction fill the rest) now runs in PT Lite wherever the preset turns it on, as it does with path tracing. PT Lite's SHARC update launches only from the pixels sparse rendering shades this frame, because an unshaded pixel holds an older frame's continuation; with sparse rendering the update therefore takes fewer samples per frame. Keeping sparse rendering off in PT Lite cost about 1.2 ms of RTXDI and direct lighting in scene A.
- Options: added `rtx.ptLite.sparseRendering` (default on; off keeps sparse rendering off in PT Lite), with a control under the PT Lite toggle in the developer menu's General section. It is part of PT Lite, which the Very Low preset switches on; the other presets do not set it.
- Commits: the commit that adds this entry.

### PT Lite and the Very Low graphics preset
PT Lite is the path tracer with corners cut, for GPUs on which full path tracing is too slow: rasterized or cached work where that costs less, rays where they pay, with a look of its own. It decides in code which features it runs and writes no other option, so switching it off restores the preset's settings. In this first step it takes indirect light from the SHARC radiance cache after one ray per pixel and traces that ray at one pixel of every 2x2 block per frame, on any GPU that supports the cache (items R1 and R7 of the PT Lite plan). The Very Low graphics preset is Low plus PT Lite, at Low's resolution scale, so the mode's gain is measured against Low.
- Options: added `rtx.ptLite.enable` (default off), with a control in the user menu's Preset Settings and in the developer menu's General section. `rtx.graphicsPreset` gains the value 6, Very Low, which switches PT Lite on in the preset layer; the other presets leave the toggle to the user. The developer menu locks the two indirect-light controls the mode runs on its own while it is on.
- Commits: the commit that adds this entry.

### SHARC in Ray Query mode runs through its ray tracing pipelines on NVIDIA
`rtx.sharc.indirectFromCache` made the SHARC update and query compute dispatches wherever the indirect pass runs in Ray Query mode. Those are ray query kernels of the same kind whose compute dispatch faults the device on NVIDIA's driver, so on NVIDIA they now follow the indirect integration and run through the ray tracing pipelines in Ray Query mode as well; other GPUs keep the compute dispatches.
- Options: none added. `rtx.integrateIndirect.rayQueryComputeKernel` now also brings the SHARC compute dispatches back on NVIDIA.
- Commits: the commit that adds this entry.

### Device loss on the first ray-traced frame with Ray Query indirect integration on NVIDIA
With `rtx.renderPassIntegrateIndirectRaytraceMode` = 0 (Ray Query) and an indirect mode other than SHARC, the indirect integration ran as a compute shader, and that dispatch faulted the device on its first frame (a read of an invalid address, the same address every run) on an RTX 5080 Laptop, while the ray generation shader built from the same code (mode 1) runs clean. The SPIR-V of the two kernels is identical apart from the execution model, and so are their descriptor sets, so the fault is in the driver's compute path, not in the kernel. On NVIDIA GPUs, Ray Query mode now traces the same ray query kernel as a ray generation shader; other GPUs keep the compute kernel. The non-NVIDIA presets select ReSTIR GI with Ray Query, which is this path.
- Options: added `rtx.integrateIndirect.rayQueryComputeKernel` (default off; on, NVIDIA runs the compute kernel again).
- Commits: the commit that adds this entry.

### Device loss in the temporal passes: stale surface indices no longer reach the previous frame's TLAS
A hit on the previous frame's TLAS is resolved through the previous-to-current surface index mapping, which was built from each instance's stored previous index. That index goes stale while an instance is out of the surface table (hidden, culled or toggled), and when the instance returned it took over the mapping entry of the instance the previous TLAS really has at that index, so those hits read another instance's surface and material records, decoded with the wrong layout, and the garbage texture and sampler indices faulted the GPU. The mapping now accepts an index only when the previous frame's table held that instance there, a stored index is cleared on every frame the instance is out of the table, and the visibility shader reads a previous-TLAS hit's material with the record's own type. With `rtx.accelIncrementalSelfCheckFrames` on, stale indices are reported as `[SurfaceMappingCheck]`.
- Options: none added.
- Commits: the commit that adds this entry.

### The previous frame's TLAS can be kept out of the temporal passes
RTXDI temporal bias correction and the denoiser gradients trace visibility rays against the previous frame's TLAS when ray reconstruction is off; `rtx.accel.usePreviousTlas` turns that off, so those rays trace the current TLAS from the previous positions, which is what they already do with ray reconstruction on.
- Options: added `rtx.accel.usePreviousTlas` (default on, the previous behavior).
- Commits: the commit that adds this entry.

### A refit-limit rebuild never lands in a BLAS the previous TLAS references
With `rtx.maxBlasRefitsBeforeRebuild` set, a per-geometry BLAS that reached the limit was rebuilt in place, while the previous frame's TLAS, which the temporal passes still traverse, referenced it. The rebuild now goes into a fresh BLAS like every other full build. With `rtx.accelIncrementalSelfCheckFrames` on, a full build into any BLAS the previous frame's TLAS references is reported as `[AccelGuard]`.
- Options: none added; `rtx.maxBlasRefitsBeforeRebuild` keeps its default of 0.
- Commits: the commit that adds this entry.

### Device-loss diagnostics on NVIDIA without Aftermath
The VK_AMD_buffer_marker pass markers and the VK_EXT_device_fault report, which other GPUs always get, can be turned on for NVIDIA GPUs, and the report names the buffer that holds or recently held each faulting address, from a registry of buffer device addresses kept while the option is on. The `[GpuStall]` line after a long fence wait no longer calls it a recovery, since a device reset signals fences too.
- Options: added `rtx.deviceFaultDiagnostics` (default off; env `DXVK_DEVICE_FAULT_DIAGNOSTICS`; restart required).
- Logs: `[DeviceFault]` lines in remix-dxvk.log after a device loss.
- Commits: the commit that adds this entry.
### Reduced-resolution indirect light
A new option traces indirect light at one pixel of every 2x2 block per frame, rotating through the block over four frames, and fills the other pixels from traced neighbors on the same surface before demodulation, so it works with NRD as well as with Ray Reconstruction. The fill averages illumination (radiance divided by albedo) with normalized weights, so it softens indirect light without making it darker or brighter. Edge and thin-geometry pixels, mirrors and glass keep tracing. Disoccluded pixels are filled like any other, so the denoiser has less fresh signal there. It is the PT Lite item R7 and covers the importance sampled and SHARC indirect modes, including `rtx.sharc.indirectFromCache`. It does nothing with ReSTIR GI or NRC, and sparse rendering does not run while it is in effect. Not measured on a GPU yet.
- Options: added `rtx.integrateIndirect.reducedResolution` (default off). Not set by any graphics preset: PT Lite is applied on top of whichever preset is active.
- Commits: the commit that adds this entry.
- Docs: the PT Lite plan, `docs/rt-mode-plan.md` on branch `docs/20261022-rt-mode-plan`, item R7.

## 2026-11-02

### Indirect light from the radiance cache on any GPU
A new option runs SHARC as the indirect integrator whatever `rtx.integrateIndirectMode` selects, so GPUs whose preset picks ReSTIR GI can trade it for one traced indirect ray per pixel plus a cache lookup at its hit. It is the first PT Lite item and decides the mode in code, so presets and `user.conf` keep their `rtx.integrateIndirectMode`. Where the indirect pass runs in RayQuery mode, the SHARC update and query now run as compute shaders with inline ray queries instead of ray tracing pipelines, as upstream does.
- Options: added `rtx.sharc.indirectFromCache` (default off). Not set by any graphics preset: PT Lite is applied on top of whichever preset is active.
- Commits: the commit that adds this entry.
- Docs: the PT Lite plan, `docs/rt-mode-plan.md` on branch `docs/20261022-rt-mode-plan`, item R1.
## 2026-11-04

### Ray tracing waits for the TLAS build
The barrier after the TLAS builds ordered them only against later acceleration structure builds, so ray tracing and compute ray queries could start reading a TLAS before its build finished. It now covers the ray tracing and compute shader stages, like the barriers after BLAS compaction. This is a candidate cause of a device loss on an AMD Radeon 610M on the first ray traced frame of a session (a read of an unmapped address in the first pass that traces); that is not yet confirmed.

### No crash or hang when the window is minimized during a present
When acquiring a swap chain image returned suboptimal or out of date while the window had a zero-sized client area, for example during alt-tab or a minimize, the present recreated a swap chain that could not exist. With suboptimal it then read the semaphores of the destroyed swap chain, and the runtime crashed with `std::out_of_range` in `Presenter::getSync`. With out of date it retried in a busy loop until the window was restored. The present now skips the frame until the window is restored, still firing its frame latency signal. A New Vegas RTX player on an Intel Arc B580 hit the crash.
- Options: none.
- Commits: the commit that adds this entry.

### NUMOS shaders compile in the background
The prewarm wait screen no longer waits for the NUMOS passes, and frames no longer skip ray tracing while they compile. On an RX 6700 XT with a cold cache the wait screen stayed up 101 minutes, and closed one second after `cloud_render` finished. The NUMOS passes still start compiling at startup, but no frame waits for them. Until NUMOS's small core passes are ready the sky has no NUMOS sky, sun or moon, as when its shaders fail to load. Until the on-screen cloud pass is ready the directly visible sky has no clouds. Until the cloud dome pass is ready reflections and indirect light have no clouds. These passes are held back by switching off, for that frame only, the NUMOS settings that dispatch them, so NUMOS restarts their temporal history when they first run. The log names each held-back pass and when it becomes ready. The pipeline cache still saves only once no compile is in flight.
- Options: none.
- Commits: the commit that adds this entry.

### The shader prewarm compiles one NUMOS cloud render variant
The startup prewarm compiled both on-screen cloud passes, `cloud_render` and `cloud_render_fast`, although a frame uses only the one `rtx.atmosphere.cloudPerformancePreset` selects. Both are very large shaders: `cloud_render` alone took 97 minutes to compile on an RX 6700 XT. The prewarm now registers only the selected variant (the reference variant while `rtx.atmosphere.cloudProfilingMode` is 9), and the other compiles when a setting change selects it.
- Options: none.
- Commits: the commit that adds this entry.

### SER SHARC update on frames with displacement
On a frame with displacement the SHARC update ran inline with displacement compiled in, so it marched the height field at every hit on a displaced surface although `rtx.displacement.enableIndirectHit` was off, and it got no SER. With the option on, such frames bind the existing Full TraceRay and SER update, whose hit shader has no displacement, as SHARC query hits already do. The launch from the primary surface keeps its displacement attenuation. The POM-kept slim levels (`rtx.integrateIndirect.slimKeepPom`) keep the inline update.
- Options: added `rtx.integrateIndirect.sharcUpdateSerWithPom` (default off). Not set by the graphics presets: screenshots so far show no difference above frame noise, from one exterior view only.
- Measured: a D3D9 open-world exterior at a low sun, 1485x835 with DLSS-RR: GPU frame 39.1 to 32.9 ms, IndirectSharcUpdate 8.3-9.5 to 2.7 ms (in-run A/B, two phases on between three off). Screenshots from one camera differ no more between on and off than between two off phases. Interiors not measured.
- Credit: Anton Putrin (vidrug), pull request #3.
- Commits: the commit that adds this entry.

### Low graphics preset traces one indirect bounce
The Low preset now traces one indirect bounce instead of two, because Low measured no faster than Medium. With SHARC, the query at the first indirect vertex still returns the cache's multi-bounce radiance and the update paths follow `rtx.sharc.updateBounces`, so only cache misses lose their second bounce. Where the presets select ReSTIR GI, Low becomes single-bounce GI.
- Options: none added. Per preset, `rtx.pathMaxBounces` is Ultra 4, High 4, Medium 2, Low 1 (was 2).
- Measured before the change (RTX 5080 Laptop, 2560x1600, DLSS Balanced, volumetrics off): Medium 20.4 ms, Low 20.6 ms GPU.
- Commits: the commit that adds this entry.

### The pipeline cache survives runtime updates
The saved `.remix-pipeline-cache` was discarded whenever the runtime DLL changed, so every update compiled every Remix pipeline again, over 90 minutes on an RX 6700 XT. The file is now checked against the GPU and driver only (vendor, device, driver version and `pipelineCacheUUID`), as the Vulkan pipeline cache data itself is: the driver keys each pipeline by its shader code and state, so an update compiles only the shaders it changed. Files saved by earlier builds load too. The `rtx.pipelineCache.maxSizeMB` cap still applies, so a cache that outgrows it across many updates is dropped and rebuilt.
- Options: none.
- Commits: the commit that adds this entry.

### Sparse rendering: RTXDI spatial reuse no longer reads inactive neighbors
With sparse rendering on and `rtx.sparseRendering.enableRtxdiReuseForInactivePixels` off, nothing writes an inactive pixel's slot in the reservoir page that spatial reuse reads, so the slot holds an older frame's reservoir, with that frame's light indices and sample count, or the transmission PSR payload the G-buffer parks in that page. Spatial reuse took those slots from neighbors as reservoirs, which can pick the wrong light and carry it forward through temporal reuse. It now reads an inactive neighbor as an empty reservoir. This is the suspected cause of colored light building up at sampling rates around 0.6, not yet confirmed in game.
- Options: none. Frames without sparse rendering, or with RTXDI reuse for inactive pixels on, are unchanged.
- Commits: the commit that adds this entry.

## 2026-11-01

### GPU device loss when a BLAS drops an opacity micromap in flight
Rebuilding or releasing a BLAS let go of the micromaps it held while an earlier frame's TLAS could still be traced through them, so a large micromap's memory was unmapped under the GPU (page fault, then device loss). Those micromaps now stay alive until the current command list completes.
- Options: none.
- Measured: replay of an open-world recording lost the device in 5 of 7 runs before, 0 of 8 after.
- Commits: the commit that adds this entry.

### D3D9: a static object that comes into view no longer takes a look-alike's place
A draw streamed through a discarded buffer whose bytes match an object elsewhere took that object's slot, up to `rtx.uniqueObjectDistance` away. Each object entering the view while the camera moved reset a look-alike's history and opacity micromaps for a frame and removed it from its place, which can show as flicker on alpha-tested objects. Such a draw now takes no slot farther away than its own size, and prefers a slot drawn in the previous frame over a stale one.
- Options: none.
- Measured: `ring-static` scenario, per 300 frames: history resets 13 -> 0, micromap topology resets 6 -> 0. All 73 objects stay in the scene, where 63 did.
- Commits: the commit that adds this entry.

### Game sky returns at once after switching away from the NUMOS sky
While NUMOS renders the sky, the game's sky draws are rejected with a growing back-off of up to 2048 frames. After switching back to the game's sky they kept waiting that out, so the sky stayed black for up to 2048 frames. Changing the sky mode now clears every draw's back-off.
- Options: none.
- Tests: new D3D9 suite scenario `sky-fog-switch`. `sky-fog-numos` now expects the sky draw's back-off and rejection, as `sky-numos` does, and also checks that the ground and crate stay in the scene.
- Commits: the commit that adds this entry.

### VRAM: replacement-texture mips and micromaps follow the scene, one mesh cannot take the micromap budget
A ten-minute run of a modded D3D9 game went from 1.3 to 10.7 GB of driver usage with no leak: material textures grew from 1.1 to 4.2 GB, because sampler feedback keeps the sharpest mip ever sampled until a budget shortage resets it (a reset in that run showed that the same area needed 1.9 GB), and free space inside chunks grew to 2 GB around them. One mesh also reserved 850 MiB of the 1536 MiB micromap budget. Replacement textures now drop mips nothing sampled for a while, down to the largest mip sampled in that time and never below 256 pixels. Micromaps unused for a while are evicted at any pressure level. A 4-state micromap that would reserve more than 128 MiB gets a lower subdivision level. Material textures in draining chunks load again into other chunks at the same mip count. A streamed opacity texture that shrinks no longer rebakes its micromaps, since the array holds the sharper bake.
- Options: added `rtx.vramBudget.idleMipFrames` (3600; Ultra 7200, High 3600, Medium and Low 1800; 0 = never), `rtx.vramBudget.idleMicromapFrames` (1800; Ultra 3600, High 1800, Medium and Low 900; 0 = only at the cache limit), `rtx.opacityMicromap.cache.maxItemSizeMB` (128; 0 = no limit) and `rtx.vramBudget.relocateDrainingTextures` (default on). All four default on, against the default-off rule, because they are the fix.
- Image and stutter: a dropped mip loads again from disk when it is sampled, so a surface seen from up close after a long time can be blurry for a moment. An evicted micromap bakes again, and its mesh alpha-tests every ray until then. A mesh over the size limit alpha-tests more rays for good. Unknown micro-triangles keep the alpha test, so micromap changes do not alter the image.
- Measured (memory only, shared GPU, API replays at 2560x1600): in one scene with 753 micromap users, driver usage 5598 → 5193 MiB, micromap budget 1437 → 1032 MiB, and the triangles covered by ready micromaps 96.6% → 99.8%. In the other scene the cache stays at its limit (6203 → 6357 MiB, within what chunk placement moves between runs), and covered triangles go 4.0% → 7.0%. Image of the second scene: 51.7 dB against the options off.
- Log: `[VramBudget]` counts textures that dropped idle mips and textures relocated. The new `[OmmCache]` line says what fills the micromap budget.
- Not done: dropping scene geometry copies after the BLAS build, since hit shading reads them on every ray. Lowering `rtx.opacityMicromap.cache.maxBudgetSizeMB` is left at 1536, because it trades micromap coverage for memory.
- Commits: the commit that adds this entry.
- Docs: [D3D9-Performance.md](D3D9-Performance.md)

### D3D9: a view model of skinned draws always has its camera
A skinned draw set up no camera, so a view model made only of skinned draws had a view-model camera only in frames with a plain view-model draw, such as a muzzle flash. In those frames the view model moved to its corrected place (`rtx.viewModel.scale` and the field of view) with its original hidden, and after them the copies were dropped while an original that had not changed since stayed hidden, so the view model jumped when firing and could vanish. A skinned draw of the view-model class now sets up the view-model camera, and the first one in a frame stands for the frame. Main-camera skinned draws still set up no camera.
- Options: none. `[D3D9v2]` lines with `rtx.d3d9v2.log` gain `viewModelFrames` and `viewModelCameraFrames`, and a skinned draw's `changed` line names the parts of its material that changed.
- Tests: D3D9 scenario skinned-view-model-effect, and check SV2 on skinned-shared-palette.
- Commits: the commit that adds this entry.

### RTXDI denoiser confidence is off by default
Without Ray Reconstruction, RTXDI's confidence signal could swing across a whole room several times a second in a still scene, and ReLAX blurred direct shadows away each time. It is now off by default, which Ray Reconstruction's settings already did. ReLAX may respond more slowly where direct lighting changes.
- Options: default flipped `rtx.di.enableDenoiserConfidence` to False.
- Commits: this change.

### NRD 4.18 from source
NRD moves from the prebuilt 4.13 package to version 4.18.0, built from an unmodified `submodules/nrd` submodule while configuring (`scripts-common/build_nrd.py`, SPIR-V only, encodings 2 and 1, quad intrinsics off because the runtime does not enable `VK_KHR_compute_shader_derivatives`). A build needs CMake 3.30 or newer, a Vulkan SDK for its SPIR-V compiler, and network access on the first configure to fetch NRD's pinned MathLib and ShaderMake. Denoiser choices are unchanged. NRD's inputs now get their own copies, because 4.18 uses its outputs as scratch while reading its inputs, and the runtime used to pass one image as both. Switching the denoiser at runtime now recreates the NRD instance, so the ImGui switch really changes denoisers.
- Options: removed REBLUR's performance mode, hit distance D, hit distance anti-lag and specular probability thresholds, which NRD removed. Added controls for REBLUR's fast history clamp and responsive accumulation minimum.
- Memory: 2 RGBA16F full-resolution images for the input copies, shared between denoisers and allocated only while NRD denoises.
- Commits: this change.

### NRD input fixes for every denoiser
Fixes that apply to ReLAX and REBLUR alike, none of which touch Ray Reconstruction. Sampling tuned for Ray Reconstruction no longer stays active on the NRD path with FSR, XeSS, TAA-U, NIS or a GPU without DLSS, because every path without Ray Reconstruction now gets the default preset. First-bounce misses report a distant hit instead of 0, which NRD read as a skipped lobe, so reflections of the sky keep their specular tracking. History length follows a low pass filtered frame time, so one hitch no longer cuts it in half. The direct denoiser reconstructs specular hit distance, which holds zeros wherever the diffuse lobe was sampled. NRD receives camera jitter in pixels with the sign it documents, which also corrects its disocclusion threshold bonus. NRD's history now stays at a pre-exposure of its own, so an exposure step no longer clears every denoiser's history; only a drift of more than 4 stops does.
- Options: `rtx.rayreconstruction.preserveSettingsInNativeMode` now applies only while NRD is not denoising.
- Commits: this change.

### AMD FSR SDK 2.4.0: FSR 4 on Vulkan
The FSR submodule moves from FidelityFX SDK 1.1.4 to AMD FSR SDK 2.4.0, ported from `d8146a274` by KingVulpes, so `rtx.upscalerType` 5 and `rtx.frameGenerationType` 2 run the newest version the GPU supports. AMD lists the ML upscaler for RX 6000, 7000 and 9000 discrete GPUs and selected Ryzen processors, and ML frame generation for RX 9000 GPUs and later. NVIDIA, Intel and older AMD GPUs get the non-ML FSR 3.1.6 upscaler and frame generation 3.1.6 with swapchain 3.1.7. The ML path has not been run yet because the test machine has no supported GPU.
- On AMD GPUs the device enables the features AMD's Vulkan sample enables for ML (cooperative matrix, 8-bit float, compute derivatives, subgroup size control), and retries without them if device creation fails. Other vendors' devices are unchanged.
- The menus and the log say which path runs and why it is not ML. If no version can start or the DLLs are missing, the frame renders at the output resolution without upscaling, and the menus and the log say so. A version that fails to start falls back to the non-ML version.
- Frame generation now configures before its prepare dispatch, the order FSR Frame Generation requires, and passes the reset to the prepare dispatch.
- `amd_fidelityfx_vk.dll` is replaced by `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll` and `amd_fidelityfx_framegeneration_vk.dll`, about 73 MB against 9 MB. A deploy has to copy all three.
- Options: added `rtx.fsr.forceNonMl` (default off), shown only on GPUs that offer the ML version. The `rtx.upscalerType` values are unchanged.
- Commits: the commit that adds this entry.

### D3D9: a draw that changes only its fog is no longer a repeat
A draw of a scene-owned object whose only change was its fog state was treated as unchanged, so the object kept its old fog and a fog state reached only through such draws never found its USD replacement material. Such a draw now records the new fog and keeps the draw for the replacement, without rebuilding the object.
- Options: none.
- Commits: the commit that adds this entry.

## 2026-10-30

### Remix API: repeated materials, identical transforms and the texture lock
`CreateMaterial` with a live hash and an identical description now returns before the conversion, so the material's retained users do not rebuild. With different data it now replaces the material, which was ignored before although its users rebuilt. An identical transform in `UpdateRetainedInstances` now changes nothing, where it paid for a matrix inverse and left the instance off the preserve path with no settle queued. `CreateTexture` holds the API mutex only to queue the upload, not while it creates the image and staging buffer and copies the data. The merged BLAS cell size is now derived from `rtx.sceneScale` by default, because without a cell size API hosts get overlapping merged BLASes. It also applies to D3D9 games, where the traced result is the same.
- Options: default flipped `rtx.accel.autoCellSize` → true.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)
### D3D9 performance guide
A new guide for people who make or tune mods for D3D9 games without the Remix API: how to find what limits the frame, what the presets and costly features do, the bridge's frame latency settings, content authoring, and how to read the `[Perf]`, `[D3D9v2]`, `[VramBudget]` and `[AccelMem]` lines.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [D3D9-Performance.md](D3D9-Performance.md)

### Remix API performance guide
A new guide for plugin and host developers: how to get the best CPU and GPU performance from an integration, with the measured costs, and how to read the performance logs.
- Options: none.
- Commits: the commit that adds this entry.
- Docs: [RemixApi-Performance.md](RemixApi-Performance.md)

### Sparse rendering: sampling rate scaled by render resolution
From upstream `e14940d58`: the graphics presets set a sampling rate at a reference render resolution (4K with DLSS Auto) and an exponent, and the rate scales with the actual render resolution, so low render resolutions keep more of their pixels and high ones skip more. Sparse rendering turns off when the scaled rate exceeds `rtx.sparseRendering.maxSamplingRate` (0.75), and a quality slider tunes the rate around the scaled value. The presets use upstream's tuning one level down, since the High preset runs upstream's Ultra path settings: High 0.357 with exponent 0.69 (upstream Ultra), Medium 0.228 with 0.83 (upstream High), Low 0.125 with 0.83 (upstream Medium). The stochastic alpha blend neighbor search can be sparse-aware (more iterations at lower rates, no radius growth at inactive pixels), which High and Medium enable, and it can average up to 4 matching neighbors.
- Options: added `rtx.sparseRendering.enableAdaptiveSamplingRate`, `samplingRateResolutionExponent` (0.69), `quality` (0.5), `maxSamplingRate` (0.75), `enableSparseAwareAlphaBlendSearch`, and `rtx.stochasticAlphaBlendAverageSearchMatches` (default off). `rtx.sparseRendering.samplingRate` default 1.0 → 0.357. The High, Medium and Low presets set enableAdaptiveSamplingRate, samplingRate, samplingRateResolutionExponent and enableSparseAwareAlphaBlendSearch.
- Commits: see the merge of feat/20261029-upstream-sparse-autorate.

### Sparse rendering: dense volumetrics on primary hits by default
From upstream `3af4a39b7`: the volumetric integration at primary hits runs at every pixel again instead of only the active ones, which avoided over-sharpened, mosaic-like fog in foggy scenes. Sky pixels already ran dense.
- Options: default flipped `rtx.sparseRendering.enableSparseVolumetricsPrimaryHit` → false.
- Commits: see the merge of feat/20261029-upstream-sparse-autorate.

### Sparse rendering: history and cache resets, sky fog at inactive pixels
The bug fixes from upstream's sparse rendering commit `e14940d58`, without its sampling rate changes. A change of the sparse rendering sampling rate, or sparse rendering turning on or off, resets the denoiser history, so the image settles at the new rate at once. The RTXDI reservoir buffer is cleared when it is created, and a cleared record reads as an empty reservoir, so RTXDI reuse no longer picks up garbage from pixels that have not been active since a resolution change. The NEE cache is reset when the render resolution resources are recreated. With sparse volumetrics on sky pixels and dense sky composition, inactive sky pixels now get the fog's transmittance on a dome light sky and the aerial perspective.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-sparse-fixes.

### Sparse rendering: alpha-blended particles no longer too bright
From upstream `c4165bc3b`: under sparse rendering, alpha-blended surfaces lit by the stochastic alpha blend neighbor search took the neighbor's lighting after demodulate had scaled it by the inverse sampling rate, so particles and smoke were 1/rate too bright (1.7x at the High preset's rate of 0.6, 2x at Medium's 0.5). The neighbor's lighting is now scaled back by its sampling rate.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-sparse-fixes.

### RTXDI: best light sampling fixes
From upstream `c57f4644c`: Sample Best Lights no longer leaves block-shaped artifacts or biases direct lighting. The RTXDI submodule moves from 7835387 to NVIDIA's 639c99f (the same pin as upstream, still unmodified), where a rejected random light counts as a null sample and the best light of each block is the one with the highest target function instead of the brightest pixel; the passes jitter the previous frame's best light lookup by up to one pixel, so pixels at block edges sometimes use the neighboring block's light. Upstream's `rtx.di.enableBestLightJitter` option is not taken: the jitter is always on.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-rtxdi-best-light.

### RTXDI: per-pixel spatial reuse neighbors
From upstream `0618cab63`: RTXDI spatial reuse picks random neighbor offsets per pixel instead of one set per wave, which removes the horizontal streaks and shimmer on hard shadow edges and along the screen border that the denoiser could not resolve.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-rtxdi-best-light.

### Crash fixes: malformed shaders in the bridge, OMM candidates
From upstream `0384d427d`: the bridge client rejects a vertex or pixel shader whose bytecode it cannot walk to its end token (pixel shader 1.4's three-dword texcrd and texld instructions are now sized correctly) instead of reading past the buffer, and the opacity micromap manager no longer keeps raw pointers to renderer-created instances or keeps its candidate set across a reset, both of which left dangling pointers that crashed the next scan. Skinning also skips a draw whose blend weight stream is unbound. Upstream's change to stage all 256 bone matrices is not taken: the D3D9 path already reads bones above the highest one the game set as identity.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-crash-fixes.

### Secret replacements survive the asset load
From upstream `c8a654180`: the mod loader builds secret replacement variants (a mod's secret replacements) in its scratch table, and the merge into the live table dropped them, so they never appeared. The merge now moves them across on a full load and keeps the live list on a filtered hot reload, which does not walk secrets.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-small-fixes.

### Eyes keep their shading under the free camera
From upstream `ca69e0453`: the D3D9 frontend no longer applies the free camera's correction to an eye draw's texture transform, which holds the eye parameters, so eyes no longer disappear or distort while the free camera is on.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-small-fixes.

### Remix API: SetConfigVariable takes the option update lock
From upstream `da9aeaa35`: `remixapi_SetConfigVariable` writes the option's value under the option update mutex, which the render thread holds while it applies pending option values, so a host setting options from its own thread no longer races that pass.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-small-fixes.

### Particles: spawn direction independent of triangle shape and instance scale
From upstream `b205e8799`: the particle spawn pass normalizes the triangle normal after the object-to-world transform, so the triangle's corner angle and the instance's scale no longer change the initial speed of particles emitted along the normal, and degenerate triangles or zero-scale transforms fall back to a fixed normal instead of producing NaN.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-small-fixes.

### Developer menu: drag speed after Alt+Tab
From upstream `e675d2ef5`: the overlay reads the modifier keys from raw input instead of the window's key state, which raw keyboard input does not update, so a Shift or Alt released while the game was out of focus no longer stays held and keeps value drags slow or fast after Alt+Tab.
- Options: none.
- Commits: see the merge of fix/20261029-upstream-small-fixes.
### Depth-based fog no longer covers an authored sky
With volumetrics off, the depth-based fog was laid over every sky pixel at its full extent, so a game's rasterized sky or the NUMOS sky showed only the fog color, black under dark fog. Sky pixels are now fogged only when nothing authored the sky this frame: no game sky draw, no sky provider and no dome light.
- Options: `rtx.fogApplyToSky` (default on) now applies only to sky pixels without an authored sky.
- Tests: D3D9 suite scenarios `sky-fog` and `sky-fog-numos` check the sky's brightness in a screenshot under dark fog.

## 2026-10-29

### Bridge: query completion, upload ownership and present teardown (upstream `3f75d648b`)
Ported by hand from upstream `3f75d648b`, which corrects the bridge transport work. Event queries now report the GPU's real completion through the shared result slots instead of "the server has run the Issue", a D3DGETDATA_FLUSH sent while a request is in flight reaches the next request, and Issue and GetData are serialized under the device lock. Source games wait for create results again, so a failed create is reported to the game instead of answered with D3D_OK. Queue reads return values instead of references into the rings, and the client reads the device create result before it releases the response. With the shared heap, each buffer and surface upload sends its own copy of only the uploaded range or packed rows, so the game can write the next lock before the server has read the previous one. A discarded buffer is freed on every unlock path, a failed copy allocation returns `E_OUTOFMEMORY` from Unlock, and the allocator searches every segment, frees retired uploads before it grows the heap and waits for space at the 32-bit limit. The Present semaphore keeps a credit when the server finishes a present before the client waits for it (the maximum count is one above `presentSemaphoreMaxFrames`). Presents are serialized with window teardown: `WM_DESTROY` marks the window closing and waits for queued presents, a present to a closing window returns `D3DERR_DEVICELOST`, and device release waits for the server's acknowledgement.
- Options: the built-in default for one Source game `sendCreateFunctionServerResponses = False` is removed, so Source games use the global default (True). The setting still works in bridge.conf.
- Not taken: the module bridge's per-command read position (that bridge leaves its data ring unprotected here), the `consumeResponse` split (the client releases response data only at `pop_front()` here), the UP-draw invalidation (already present), and the tests that run a 32-bit app against a built bridge and runtime. New unit tests: `test_query_results`, `test_present_semaphore`, `test_shared_heap_allocator`.
- Also fixed: with `sendAllServerResponses`, ShowCursor left its response's value unread.
- Bridge protocol: the query block and the shared heap upload layout changed, and the server acknowledges device destruction. Deploy the client `d3d9.dll` and `NvRemixBridge.exe` together.
- Commits: see the merge of fix/20261029-upstream-bridge-correctness.
### RTXDI is the default light sampler
Light sampling defaults to RTXDI again. Across games, light BVH sampling gave clearly worse direct lighting than RTXDI in many scenes, so it stays available as a plain option for scenes with many lights.
- Options: default flipped `rtx.lightSampling.mode` 1 (LightBVH) → 0 (RTXDI). LightBVH (1) and Auto (3) are unchanged.
- Presets: not preset-driven. The mode is a plain option that a game's `rtx.conf` sets, and no preset or app profile sets it.
- Startup: the RTXDI passes are always prewarmed and their resources follow `rtx.useRTXDI`, so the default mode needs no extra warm-up. The light BVH select variants and the dedicated-sun direct variants are prewarmed only when the mode can use them, and a later switch to LightBVH or Auto queues them through the changed-settings prewarm.
- Commits: see the merge of feat/20261029-rtxdi-default.
### G-buffer: slim variant coverage check and Full fallback reporting
The RayQuery G-buffer's slim variant table now lives in `rtx_pathtracer_gbuffer_variants.h` with a list of the feature combinations that run the Full kernels on purpose, each with a one-line reason (RayGen modes, validate, WBOIT off, debug views and object picking, PSR off, raytraced render targets, the thin-film override, intersection billboards on primary rays, thin-film materials, portals, dynamic-mask billboards). A `static_assert` and the new unit test `test_gbuffer_variant_coverage` walk every combination of the indirect mode, PSR, raytraced render targets, stochastic alpha, debug view, object picking, validate, WBOIT, SSS options, thin-film override, primary billboards and scene content, and fail when one selects Full without a listed reason, so a feature that forgets its slim variant no longer falls back silently. At runtime the `[Perf]` summary names each bound slim level's share of the frames and the last Full frame's cause, a frame whose table entry is Full logs a one-time warning with its feature variant, mode key and blocking entry, and the `[GBuffer] slim level Full` line names its expected case (`expected=<name>`) or `noSlimEntry`. The D3D9 suite gains `gbuffer-nrc`, `gbuffer-pom-sss` and `gbuffer-pom-sss-nrc` (a POM ground and a thin-opaque diffusion-profile crate from a testhost mod), which fail on any `slim level Full` line outside validate runs, and every scenario fails on a Full line without an expected case. A tester's report (`featureVariant=10 nrc=1 noEntryForModeKey modeKey=0x7b`) is the debug feature set, bound while the developer menu picks or highlights objects, so it stays Full; its `blockedBy=Lean(sssProfile):pom` lines bind LeanPom, the leanest level that keeps POM. Kernels and image are unchanged.
- Options: none. Preset-independent: diagnostics and checks only.
- Measured: MEASURED_PLACEHOLDER
- Commits: see the merge of perf/20261029-gbuffer-slim-coverage.
- Docs: [ShaderVariants.md](ShaderVariants.md#slim-variant-tables)
### D3D9 frontend: fixed-function skinning and refits across topology changes
Fixes skinned meshes that stayed behind (stuck in midair, an elevator body that did not ride with its door, view-model hands that came apart from the gun while firing), skinned objects built again every frame, and stretched triangles between batched props.
- A skinned draw whose view moved relative to the camera its skinning is decomposed with is updated instead of skipped as a repeat, and a change of its world matrix alone is an update, never a move (the bones place it). The decomposition camera is one set this frame (the draw class's, else Main's) before one of the last frame, so the draws of one frame share it.
- A skinned draw's place for matching is the median of its bones, so a bone a game parks far away (some games park bones at 1e29) no longer makes a new object every frame. A draw with bones that are not finite is dropped and its object keeps its last pose.
- Geometry is refit only when its draw keeps the vertex and index counts, topology and index data it was built with. Draws without indices all share an empty index hash, so a batched prop whose vertex count changed was refit over the old topology.
- Such a draw that does not jump is rebuilt in place and keeps its history: same instance, its new positions as its previous ones, so its motion is its transform's only. A new object that takes over a stale one's history also takes its last surface index, so temporal reuse continues. The direct line counts `topologyRebuilds=`, which are not `historyResets`.
- Options: `rtx.d3d9v2.earlyChangeTestSelfCheckFrames` also prepares repeats of scene-owned objects in full and compares them with the scene's copy (`[D3D9v2] repeatMismatch`, `verified=` / `verifyMismatches=` in the direct line). The inputs line counts `skinNonFinite=`.
- Tests: D3D9 scenarios skinned-view-walk, skinned-root-motion, skinned-parked, skinned-uninit, skinned-swap, skinned-shared-palette and ring-props.
- Commits: see the merge of fix/20261029-d3d9-skinning.

### TLAS refit while the instance list is unchanged
Each TLAS is updated (refit) instead of rebuilt while its instance list keeps the same length, order, BLASes and point-instancer layout, so only transforms and masks change. A full build follows every 16 refits, on any list change, and when more than a quarter of the instances moved since the last full build. The opaque TLAS refits from the previous-frame buffer into the current one, so the previous-frame TLAS stays intact.
- Options: added `rtx.accel.tlasRefit` (default on: a same-image performance fix, preset-independent), `rtx.accel.tlasRefitRebuildFrames` (16) and `rtx.accel.tlasRefitMovedFraction` (0.25). The `[AccelMem]` build line counts the refits.
- Measured: scene B (about 600 CPU instances plus 21k point-instancer slots in two TLASes), interleaved separate runs: TlasBuild stage 0.43 → 0.05 ms in held frames, 0.26 → 0.15 ms while moving; whole frame equal or faster (moving median −0.08 / −0.13 ms, held −0.57 / +0.11 ms, noise). The trace passes did not slow down. Image 49.3 dB against trunk with trunk against itself at 49.2 dB. D3D9 suite with refit on: only the 6 known ring-static fails, and instance counts equal to trunk's.
- Commits: see the merge of perf/20261029-ptlas.

### Tried and removed: TLAS changes
- `PREFER_FAST_BUILD` for the TLAS: TlasBuild 0.43 → 0.41 ms, whole frame unchanged within noise. Removed.
- Partitioned TLAS (`VK_NV_partitioned_acceleration_structure`): not built. The TLAS costs about 0.4 ms, 97% of its instances are point-instancer slots that GPU culling rewrites every frame, and a PTLAS needs its own descriptor type through every ray tracing pipeline layout.

### NUMOS: quality level in the graphics presets
NUMOS gets a quality level that the graphics presets set, so mid-range GPUs no longer pay the full cost of the clouds and the haze: at Balanced and coarser upscaling the clouds marched every pixel, which cost about 7-10 ms per frame on an RTX 4060 Laptop. Level High is the full quality. Level Medium takes the quarter cloud march at every resolution and a coarser near-field haze grid, and level Low also uses the faster cloud sun shadows and half the cloud sample cap. The Ultra preset sets level High, the High preset sets level Medium, and the Medium and Low presets set level Low; Auto follows the preset it picks, and a user-set level overrides the preset's. The High preset therefore runs the quarter cloud march at any upscale, which cuts NUMOS from about 4.7 to 1.9 ms per moving frame at 1114x626 to 1080p with DLSS Balanced on an RTX 5080 Laptop. Seeds no longer carry the level. The far-field haze table also updates only every 8th frame while no pixel uses it, as in interiors.
- Options: added `rtx.atmosphere.qualityLevel` (0 High, the default; 1 Medium; 2 Low), set by `rtx.graphicsPreset`. Its control is "Sky Quality Level" in the developer menu's sky Clouds and Haze quality sections.
- Measured: moving frames, 1114x626 render to 1080p with DLSS-RR Balanced, RTX 5080 Laptop, CloudScreen + AtmosphereFinish. By level, Scene A: before 4.22 + 0.54 ms, High 4.34 + 0.42, Medium 1.54 + 0.43, Low 1.11 + 0.41. Scene B: before 4.19 + 0.54, High 4.26 + 0.41, Medium 1.48 + 0.41, Low 1.10 + 0.41. NUMOS viewer at the same resolution: cloud pass 2.29 ms at High, 0.85 ms at Medium, 0.72 ms at Low; in a cloud 3.16, 0.96 and 0.95 ms. High's image matches the previous build: bit-identical in the viewer, 56.8 dB (the replay noise floor) in scene A.
- Commits: 81b1d3ed6, c7a9921ab, and the submodule bump to NUMOS 6ba250d (NUMOS 7e6d70f, 424cf08, 6ba250d).

### DLSS Ray Reconstruction: CNN presets with a user-supplied older DLL
`rtx.rayreconstruction.preset` accepts the CNN presets A, B and C again (values 1-3), which cost much less than the transformer models on Turing and mobile GPUs (testers saw a flat 4.5-5.6 ms for transformer RR). The 310.9 SDK and DLL no longer have them, so they work only when the user puts an `nvngx_dlssd.dll` older than 310.4 in the runtime folder (`.trex`) in place of the shipped one. The runtime reads that DLL's file version, logs it (`[DLSS-RR] nvngx_dlssd.dll: ... CNN presets A to C are available/unavailable`), shows the CNN entries in the user menu only when the DLL accepts them (the developer menu always shows them), and falls back to the Default preset with one warning and a menu note when it does not. No DLL is shipped for this.
- Options: `rtx.rayreconstruction.preset` gains A = 1, B = 2, C = 3 (default stays Default). Not wired into the graphics presets, because it depends on a DLL the user supplies.
- Tested: a 310.2.1 `nvngx_dlssd.dll` loads with the 310.9 SDK and creates the feature with preset A (an open-world replay, no errors). D3D9 suite 370 pass, 6 fail (the 6 known ring-static fails).
- Commits: see the merge of feat/20261029-cnn-rr.

### G-buffer: slim variants for NRC with stochastic alpha
With NRC and `rtx.enableStochasticAlphaBlend` (the default), the G-buffer runs the inline PSR stochastic alpha feature set, which had no slim variants, so every such frame ran the Full primary and PSR kernels (`[GBuffer] slim level Full (full: featureSet featureVariant=6 nrc=1)`). That feature set now has Slim, Lean, SlimPom and LeanPom variants with the same predicates as the other sets, and a `rtx.frameFeatures.validate` kernel. The image is unchanged.
- Options: none. Preset-independent: the same image, chosen per frame from the frame features.
- Measured: an open-world replay with NRC, 2 interleaved runs per build: GBufferPrimaryRays p50 5.86 -> 4.48 ms (median; before 5.67, 6.05; after 4.25, 4.72), G-buffer stages 6.17 -> 4.71 ms; frame time within run-to-run noise (held frame median 27.35 -> 27.20 ms). Slim level `Full (featureVariant=6 nrc=1)` -> `Lean`. Image PSNR against the release build 54.4 / 53.1 dB, at the release self-level of 51.8 dB.
- Commits: e9afd411b, merge 56115ec95.

### G-buffer: unused material and alpha blend work skipped
The bit-identical parts of upstream's register-count commit `8e2dd3931`: a material with zero emissive intensity no longer reads its emissive texture or runs its emissive texture stage, thin-film Fresnel runs only for thin-film materials, and the primary pass keeps the initial stochastic alpha surface in registers instead of storing and reloading it for every pixel. The decal pass, PSR Prepare and the G-buffer readers load the stored view direction only when the cone radius marks one, and PSR Prepare skips its radiance read and write for pixels without a diffuse layer. The image is unchanged.
- Options: none. Preset-independent: pure performance.
- Commits: 1457b4b87, 8e2208f44, merge 56115ec95.

### Composite pass: sky provider code in its own shader variant
The composite shader now has two variants. The base one leaves out the sky provider's clouds, aerial perspective, sky disks, cloud motion vectors and bias-mask writes, and it skips the atmosphere foreground read. The sky provider variant runs only while a sky provider renders a frame. The sky code raised the whole pass to 128 registers on NVIDIA (upstream: 80), which cut occupancy even in games that never use it. The image does not change. The alpha-blend pass also takes upstream's changes: it writes its radiance only where the surface is valid, skips the geometry-hash read for the first search tap, and honors `rtx.stochasticAlphaBlendShareNeighbors`.
- Options: none. The change is preset-independent, because it only changes which code is compiled into the pass.
- Registers (RTX 5080 Laptop, driver 617.14): composite 128 -> 80 (sky provider variant 128), binary 476 KB -> 79 KB; alpha blend 55 -> 47. RDNA3 (amdllpc): 144 -> 96 VGPRs.
- Measured: scene B, sky provider off, volumetrics on, 4 interleaved runs per build: Composition p50 0.99 -> 0.67 ms (median; before 0.98, 0.99, 0.99, 0.77; after 0.65, 0.78, 0.67, 0.66). With the sky provider on, the pass is unchanged (1.23 vs 1.21 ms). Image: A vs B PSNR at the A vs A noise floor, 59.2-59.7 dB with the sky provider off and 51.6-52.0 dB with it on (A vs A 51.1-52.7 dB).
- Commits: see the merge of perf/20261029-composition.

## 2026-10-28

### Developer menu: settings search
A search field at the top of the developer menu finds any RTX option by full name or description (case-insensitive, every space-separated word must match) and lists up to 200 matches, with an editor for each, in place of the tabs. The editors use the same option widgets as the normal controls, so edits go to the user layer and show the reset button and layer tooltip; hash sets and hash lists show their entry count only.
- Options: none.
- Commits: 4c5dd103b.

### Bridge: less work per command, fewer round trips
The bridge server looks up handles without inserting and caches the last device, keeps its performance counters as plain per-thread values, and keeps its read position on its own cache line, away from the client's. The client answers ShowCursor and GetAvailableTextureMem itself (the texture memory value refreshes at most once a second and after Reset, ResetEx and EvictManagedResources), and the server reuses one buffer for query results. World matrices 250 to 255 are always sent, since hosts use repeated values there to carry the camera. GetDevice and GetDirect3D return a wrapper's outer device once it registers itself with the new `BridgeClient_SetOuterDevice` export. The bridge log adds time per command type, Present's share, and thread CPU time from the cycle counter. 
- Options: none.
- The shared-memory layout changed: the bridge client (d3d9.dll) and server (NvRemixBridge.exe) must come from the same build.
- Commits: a04b1e92e..e5e0a1552.

### High preset matches upstream RTX Remix Ultra, and is the top automatic preset
The High preset now uses upstream RTX Remix's Ultra path settings (1 to 4 bounces, separate direct and indirect denoising, NEE cache, unordered emissive particles in indirect rays, Ultra volumetrics, Ultra NRC) with the High SHaRC update, which costs about half of Ultra's. The automatic preset now picks High on Blackwell GPUs too (it picked Ultra), so High is the default on Ada and Blackwell. Ultra stays available as the heavier option.
- Options: preset values only; `rtx.graphicsPreset` default stays Auto.
- Commits: 87d1877ef.

### Sparse rendering launches direct lighting over the active pixels only
With sparse rendering and `rtx.sparseRendering.compactActivePixels` on, Integrate Direct (RayQuery mode, every slim level and both halves of the split Lean kernels) and Integrate NEE now launch one thread per entry of the active-pixel list through an indirect dispatch, instead of one per screen pixel with the inactive threads exiting at once. Each thread lights the same pixel it lit before. The RayQueryRayGen mode of Integrate Direct keeps its full-screen launch.
- Options: none new. `rtx.sparseRendering.compactActivePixels` turns it off for comparison.
- Commits: fe10cbc89, dba9dc563.

### Sparse rendering builds a list of the active pixels
With sparse rendering on, the compaction pass now also appends every active pixel to one dense list and writes indirect dispatch args for it, so later passes can launch one thread per active pixel instead of one per screen pixel. The Sparse Rendering menu shows the active pixel count. Nothing changes with sparse rendering off.
- Options: added `rtx.sparseRendering.compactActivePixels` (default on; it only acts while sparse rendering runs). It is preset-independent, because it changes how the passes launch, not what they compute.
- Commits: 72b88a2b0.

### SCCR shell tracing is off by default
`rtx.displacement.shell.enable` now defaults to off in every preset. Shell tracing keeps deep relief attached across triangle edges, but in D3D9 tests it roughly doubled the G-buffer pass. Displacement still uses SCCR; turn shell tracing on in the Displacement settings where the relief needs it.
- Options: default flipped `rtx.displacement.shell.enable` → false.
- Commits: 3fc6c709a.

### High, Medium and Low graphics presets turn on sparse rendering
The High, Medium and Low presets now turn on sparse rendering when Ray Reconstruction is on, at a per-pixel sampling rate of 0.6 (High), 0.5 (Medium) and 0.357 (Low): primary lighting is traced for that share of pixels and Ray Reconstruction fills in the rest. Ultra keeps it off for full image quality. In a GPU-bound D3D9 test, turning it on at the same settings took about 25 fps to about 60-70 fps.
- Options: presets now set `rtx.sparseRendering.enableSparseRendering` and `rtx.sparseRendering.samplingRate`; Custom is unchanged.
- Commits: 2468953be, 461016094.

### NUMOS comes from the public numos-sky repository
The `submodules/numos` submodule now points at the public NUMOS repository (`Kim2091/numos-sky`, Apache-2.0) instead of a private one, so a clone of this tree can fetch it. The pinned version contains the previous NUMOS code plus three cloud fixes for stormy weather (crease-free cloud type fields and hex-tile sampling in the vertical optical depth and light paths) and plain-language setting descriptions.
- Options: none.
- Commits: c9a0a4240.

### D3D9 v2: static draws streamed through discarded ring buffers keep their objects
A host that streams every draw through a ring of dynamic buffers, locking the next one with DISCARD and copying the same bytes, sent static geometry in a new buffer at a new offset every frame. Those draws were never repeats (their inputs held the buffer versions), passes in different ring buffers never merged, and the instance matcher told look-alikes apart only by position within 32 occurrences of draw order, so culling and order changes moved objects into each other's slots, which rebuilt them without history and reset their opacity micromaps: static meshes flickered while the camera moved. A dynamic draw's streams are now described by the bytes it draws (a hash of its drawn vertex range per dynamic stream, the range read for other streams), so an unchanged draw is a repeat, passes merge by content, and the matcher takes a slot of the same bytes first, at the same position, else the nearest, whatever the draw order. A draw whose bytes change every frame, such as a deforming look-alike, matches as before.
- Options: none (always on).
- Cost: one XXH3 pass over each dynamic draw's drawn vertex range on the D3D9 thread, the bytes the preparation just copied.
- Log: `[D3D9v2] inputs` shows `matchContentExact` and `matchContentNear` per frame. `repeat` compares a coarse-keyed draw with known bytes with the last draw of the same bytes at the same place, not the same occurrence of its key.
- Test: `ring-static` and `ring-static-precombined` in `tools/remix_replay/d3d9v2_scenarios.sh` ([frontend-conformance.md](frontend-conformance.md)).
- Commits: 0853881bd (test), 104a369e0 (fix).

### NVIDIA RTXDI/RTXCR shader files restored to upstream
`RtxdiApplicationBridge.slangh` and `rtxcr_material.slangh` carry NVIDIA's proprietary notice, so Remix Plus no longer edits them: the bridge is byte-identical to upstream `923c61528` and the RTXCR material file to upstream `b474e56b0`. Our RTXDI bridge changes moved to the new `rtxdi_application_bridge_ext.slangh`, which wraps the bridge's light-sample, ReSTIR GI reservoir and G-buffer surface functions (pre-exposure scaling, the froxel cloud shadow, the no-subsurface select path), and `visibility.slangh` gains a `traceVisibilityRay` overload for the bridge's two-component texture coordinates, so RTXDI rendering is unchanged. The RTXCR changes could not move out of NVIDIA's functions and are dropped: subsurface scattering no longer reaches view models (first-person hands and weapons) or the player model, the subsurface light samples no longer apply the view-model light filter, and a rejected subsurface sample is dropped again instead of falling back to the shaded point, so skin with diffusion-profile SSS can look darker.
- Options: removed `rtx.subsurface.acceptAnySubsurfaceHit` (was default off) and `rtx.subsurface.missFallbackToCenter` (was default on), with their menu controls and `RaytraceArgs` fields.
- Commits: 92eafd546, c58aa4bee, 187e43b80.

## 2026-10-27

### Fix: the logged version names the commit that was built
The version string (`DXVK_Remix: remix-main+<hash>` in the log, and the DLL version resources) was computed when the build directory was configured, so a build directory configured at an older commit kept printing that commit's hash (rc1 showed 527daec0). `vcs_tag` now runs `scripts-common/vcs_version.py` at every build for the runtime and the bridge, so the hash follows the commit being built without a reconfigure. The hash is left out only when the commit's tag equals the project version.
- Options: none.
- Commits: b1b98e78f.

### Developer menu: the Anti-Culling header stays visible with the free camera
With the free camera on, Rendering > Anti-Culling used to disappear, which read as a missing feature. The header now stays and shows "Off while the free camera is on." in place of its controls. Anti-culling itself stays off in free camera mode.
- Options: none.
- Commits: a3eddc758.

### Remix API 1.x accepts 0.1000.x callers
The runtime's version check (`isVersionCompatible`) and the bridge client's accept callers built against the 0.1000.x header of `rebased-9-19` and rc1 when their own major is 1, because the interface table and the structs are the same as 1.0's. Plugins built for rc1 keep working unrebuilt, and the version-gated struct reads still apply to them. Every other 0.x caller, such as NVIDIA's 0.6.x or another fork's 0.1003.x, is still rejected.
- API: version check only, `REMIXAPI_VERSION` stays 1.0.0 (see `documentation/RemixApiChangelog.md` and [RemixApi-Migration.md](RemixApi-Migration.md), section 2).
- Commits: d41d1d892.

### NGX loads the runtime's feature DLLs first
NGX now searches the runtime directory first for feature DLLs (DLSS, DLSS-RR, DLSS-G, DLSS-NR), then the game's directory, then the working directory. A game that ships its own older copies, such as Portal with RTX's nvngx_dlssg.dll, no longer replaces the runtime's DLLs, and frame generation presets that need the runtime's DLSS-G build work again. To use a different DLL build, replace the file in the runtime directory.
- Commits: eabe8adeb.

### Opacity micromaps follow in-place topology changes
Geometry an entry owns is rebuilt in place when its triangles change, but the instance kept its opacity micromap source hash, requests and staged texel footprints, keyed by the instance. Footprints were then computed under the stale hash from the new triangles, and a bake could run on a table of the other size (`[OmmBake] rejected: ... texel-density table (N)`). An in-place rebuild now drops the instance's micromap data and makes it a candidate again, footprints are only computed for the triangle count their source hash was made from, and a bake that still finds a table smaller than its triangles drops it and waits for a new one instead of being rejected.
- Options: none (always on).
- Log: `[OmmTopology] frames a-b: topologyResets=N staleTexelTables=M` every 300 frames when non-zero.
- Test: `topology-churn-omm` in `tools/remix_replay/d3d9v2_scenarios.sh` ([frontend-conformance.md](frontend-conformance.md)).
- Commits: aeecd5af2.

### D3D9: draws that read past a vertex stream are rasterized, not dropped
The vertex range check returned Ignore, which removed the draw from the frame, raster included, while the old D3D9 path drew it. A failing draw now falls back to plain rasterization and stays out of ray tracing, and the check is exact: per stream element the ray tracing copy reads, the last vertex ends at `first + stride * (n - 1) + offset + size`, so a last vertex whose stride runs past the buffer end no longer fails (its copy is zero-padded).
- Options: none (always on).
- Log: `vertexRange` moved from the rejections to a new raster-fallback group, `[SceneInput] ... rasterFallback=N ...`.
- Test: `bad-values` gains a draw whose texcoord stream is one vertex short; `vertexRange=2`, `rasterFallback=2`.
- Commits: 8efd4371e.

### D3D9 v2: look-alike dynamic draws keep their own objects
Draws from dynamic or rewritten buffers are identified by shaders, layout, material and strides only, so look-alike objects share one key and were told apart by position alone. A draw could take another object's slot, refit that object's BLAS in place and keep its old positions as motion history, which showed as stretched, smeared geometry and flicker. Such a draw now takes a slot of its own shape (material, primitive and vertex count) before distance decides, and the backend rebuilds entry-owned geometry without history, and drops the instance's previous transform, when a draw does not continue the last one: the boxes do not overlap after growing by a quarter of the object's extent, or the center moved more than the extent (skinned and vertex-shader geometry: a whole extent of growth and two extents of travel).
- Options: none (always on).
- Log: `[D3D9v2] direct` shows `historyResets=N (jumps J) refitMotionMax=M`, `[D3D9v2] inputs` shows `matchShapeRejects`, and the first 32 resets log `[SceneHistory] reset at frame ...`.
- Test: `ring-reorder` in `tools/remix_replay/d3d9v2_scenarios.sh` ([frontend-conformance.md](frontend-conformance.md)).
- Commits: 8aca7c109.

### Cloud motion vectors and depth for upscaling and frame generation
NUMOS clouds are laid over the image in the composite, but the primary depth and screen-space motion vectors still belonged to the geometry under them, so frame generation (DLSS-G, FSR) and the temporal upscalers (DLSS, ray reconstruction, XeSS, FSR, TAA-U) moved the clouds with the ground and smeared them when the camera moved above a cloud deck. The composite now writes, where a cloud's opacity passes a threshold, the cloud's depth and motion vector into those buffers, reprojecting the cloud render's transmittance-weighted mean distance as a world-fixed point with the previous view-projection. The motion vector blends from the surface's to the cloud's over ±0.15 around the threshold and the depth switches at the threshold, because frame generation and the upscalers take one layer per pixel. Linear view Z, virtual motion vectors and everything the path tracer, denoisers, SHaRC, fog and volumetrics read are unchanged, and the upscaler bias mask is as before. Wind drift is not in the motion vectors yet.
- Options: added `rtx.numos.cloudMotionVectors` (default on) and `rtx.numos.cloudMotionVectorCoverage` (default 0.5). UI: Clouds > Motion vectors.
- Debug view: added "Cloud Motion Vector Mask" (914).
- Commits: a5be9671a.

### Tone curve anchor and shoulder in the color grade
The tone curve's anchor (where the shoulder starts, 0.18) and shoulder (how late and hard it bends, 0.01) were constants in the shader. They are now grade fields, so presets, blends, mixes and the Remix API carry the curve shape with the grade, and the tone curve chart has a handle for each. The defaults are the old constants, so the built-in presets are bit-identical (unit test `test_color_grade`). The clamps (anchor 0.01..0.5, shoulder 0.001..1) keep the curve monotonic and below the peak. Contrast still pivots on mid gray.
- Options: none. Preset files gain `grade.anchor` and `grade.shoulder`, and a missing key takes the default. The Color Grade editor has Curve Anchor and Curve Shoulder fields.
- API: `remixapi_ColorGradeEXT` gains `anchor` and `shoulder`, and an exact 0 in either takes the default. `REMIXAPI_COLOR_GRADE_VERSION` stays 1, since the struct has not shipped. docs/RemixApi.md, "Color grading (named exports)".
- Bridge: the grade crosses as 16 floats instead of 14, so the client and server must come from the same build.
- Commits: in the commit that adds this entry.

### Tone curve chart: draggable handles
The tone curve chart in the developer menu's tone mapping settings has handles that edit the settings that shape the curve, each handle one setting: a triangle on the input axis for the global exposure, a dot on the curve for the edited grade preset's contrast, and, with HDR output, a dot on the peak line for the peak brightness. A drag keeps the grab offset and shows the value, a double-click resets the setting to its default, the cursor changes over a handle, and the hover readout stays. The contrast handle edits the preset as the Color Grade fields do (unsaved until Save, Revert undoes it); on a built-in preset it is a read-only ring.
- Options: none added. The handles write `rtx.tonemap.exposureBias` and `rtx.tonemap.hdrPeakNits` on the layer the developer menu edits, and `grade.contrast` of the edited preset.
- Commits: in the commit that adds this entry.

### Color grade presets: editable in game, blended, and driven through the Remix API
The grade before the tone curve is data instead of a switch in the shader: a color matrix, color balance, saturation and contrast (rtx_color_grade_math.h), folded into one matrix and a contrast that the tone map passes read as push constants. The built-in grades become read-only presets with the same values: their folded constants are the old shader matrices bit for bit, and the tone curve chart gives the same values through the old and the new path (unit test `test_color_grade`). Preset files live in `rtx-remix/colorgrade`, one `<name>.conf` per preset in `rtx.conf` syntax, like the weather presets. The developer menu's tone mapping settings edit them live (Save, Save As, Revert, Delete; built-ins only Save As), the user menu has a preset picker, and the runtime blends from the grade on screen to each new one, eased, so a new target during a blend does not jump. Games pick, set, mix and save grades through five named exports, which the bridge forwards.
- Options: added `rtx.tonemap.gradePreset` (default "None", a user setting, so a game's rtx.conf can pick a default), `rtx.tonemap.gradeBlendSeconds` (default 0) and `rtx.tonemap.gradePresetDirectory` (default `rtx-remix/colorgrade`); removed `rtx.tonemap.grade`. All three are in the developer menu; the grade is a look, so the graphics presets do not set them.
- API: `remixapi_SetColorGradePreset`, `remixapi_SetColorGrade`, `remixapi_MixColorGradePresets`, `remixapi_GetColorGrade`, `remixapi_SaveColorGradePreset` and `remixapi_ColorGradeEXT` (sType 0x4E560004). docs/RemixApi.md, "Color grading".
- Bridge: the client exports the five names (d3d9_lss.def ordinals 41-45) and the server calls the runtime's exports. The command enum changed, so the client and server must come from the same build.
- Commits: in the commit that adds this entry.

### Tone curve credits: TheGreatHmmmmm, inspired by Prism
The tone curve and color grade in `tonemap_operator.slangh` are TheGreatHmmmmm's code under the MIT license, inspired by Prism by Jon, so the file, `CREDITS.md` and `ThirdPartyLicenses.txt` name TheGreatHmmmmm as the author and keep Prism's MIT notice for the code the curve is based on. The menus and the README no longer call the curve Prism: the primaries combo is "Tone Curve Primaries" with "Primaries 1" and "Primaries 2".
- Options: none.
- Commits: in the commit that adds this entry.

### Fix: dark frames when the pre-exposure steps
Ported from a game port branch. A pre-exposure step cleared the SHaRC cache, so for a frame or two every indirect path that ended in the cache returned almost nothing and the frame went dark. This is the same failure camera cuts caused before 442eb7060. The cache now keeps radiance at the pre-exposure of its last clear and converts on every read and deposit (`SharcArgs::cacheToFrame`), so a step keeps it. It clears only when the pre-exposure drifts more than 6 stops from the cache's. The SHaRC SDK submodule is unchanged.
- Options: none.
- Commits: in the commit that adds this entry.

### Tone mapping: a tone curve chart
Ported from a game port branch. The tone mapper's settings get a collapsible Tone Curve chart: the neutral curve that reaches the screen, with the current grade, primaries and peak, against input stops from the 0.18 anchor, beside the grade alone without the shoulder and the peak. Hovering reads the values. The chart evaluates a CPU copy of `tonemap()`, which must change with the shader.
- Options: none.
- Commits: in the commit that adds this entry.

### Screenshots: hotkey and user menu button, with HDR and SDR files in HDR
Ported from a game port branch. Print Screen or the user menu's Take Screenshot button saves the frame with the game's own UI and without the Remix menu or the DXVK HUD, copied at present and written by a worker thread so the game does not hitch. SDR output saves one 8-bit PNG of the back buffer; HDR10 output saves `<exe>_<date>_<time>_HDR.png` (16-bit BT.2020 PQ, 1.0 = UI nits as the present blit encodes it, with a PQ ICC profile, cLLi, sBIT and cHRM and no cICP chunk, as the NVIDIA app and SKIV write it, so Discord and SDR viewers show it right; the profile is CC0, `rtx_screenshot_pq_icc.h`) and `_SDR.png`, mapped from it as an HDR10 image is shown on an SDR display: paper white = 1, Prism's curve with a peak of 1 per channel in BT.709, clipped, gamma 2.2. The D3D9 swap chain, the external presenter and the D3D11 path (`FinishRemixFrame`) all capture; HDR files come only from D3D9 HDR10 output.
- Options: added `rtx.screenshot.hotkey` (default Print Screen) and `rtx.screenshot.folder` (default empty: a `Screenshots` folder next to the game's executable). UI: user menu, General > Screenshots, and the developer menu's Dev Settings (Take Screenshot, Screenshot Key, Screenshot Folder). Preset-independent: neither is a quality setting.
- Removed: the developer menu's "Include G-Buffer" checkbox (DDS dumps of intermediate images); its Take Screenshot button now saves this capture. The `DXVK_DUMP_SCREENSHOT_FRAME` test capture and its `rtx.captureDebugImage` G-buffer dumps are unchanged.
- `rtx.diagnostics.screenshotRequest` (host mark screenshots, "Save Screenshot to Log Folder") is saved by the same capture, at its old path and name, now also correct in HDR (converted to SDR, and without the Remix menu, which HDR draws into the back buffer). The asset exporter's PNG writer, added for it, is removed.
- Print Screen: Windows sends only its key up, so the ImGui Win32 backend submits a key down first, as later Dear ImGui versions do.
- PNGs are encoded with the Windows Imaging Component (an OS component, no new dependency).
- License: `rtx_screenshot_pq_icc.h` is a libjxl-generated profile whose copyright tag states CC0, included unmodified; `CREDITS.md` and `ThirdPartyLicenses.txt` name it.
- Commits: in the commits that add this entry.

### HDR output can be turned off in the user menu
Ported from a game port branch. `rtx.tonemap.hdrEnabled` is in the user menu (Other Settings, "Allow HDR Output (after restart)") and in the developer menu's tone mapping settings, so players can opt out of HDR without editing a file. `hdrEnabled`, `hdrPeakNits`, `hdrPaperWhiteNits` and `hdrUiNits` describe the player's display, so they are user settings and save to `user.conf`.
- Options: none added or removed.
- Commits: in the commit that adds this entry.

### Host settings: chosen settings in the user menu
Ported from a game port branch. A host setting registered with the new `REMIXAPI_HOST_SETTING_FLAG_USER_MENU` (0x4) also appears in the user menu's General tab, under Game Settings, with the same live control as in the developer menu's Host Settings tab. The flag value goes through the bridge unchanged, so the bridge needs no rebuild.
- Options: none.
- API: `REMIXAPI_HOST_SETTING_FLAG_USER_MENU` added to `remix_c.h` (documentation/RemixApiChangelog.md).
- Commits: in the commit that adds this entry.

### Menus show the release version with the product name
Ported from a game port branch. The user menu title, the startup message, the welcome window and the About tab show the release version from the build ID (its last word, when it starts with a digit) after the product name, such as "Remix Plus 1.0.0". A build ID without such a word shows the name alone.
- Options: none.
- Commits: in the commit that adds this entry.

### Night Brightness in the user graphics menu
Ported from a game port branch. The user menu's Graphics tab has a Night Settings section with a Night Brightness slider for `rtx.atmosphere.nightGainStops` (0 to +10 stops), shown while the NUMOS sky draws. The option is now a user setting, so the player's value saves to user.conf.
- Options: `rtx.atmosphere.nightGainStops` is now a user setting.
- Commits: in the commit that adds this entry.

### Denser user graphics menu with a fixed Donate button
Ported from a game port branch. The user menu (Alt+X) wasted most of its space on margins, a large memory bar and tall rows, so it is laid out again. A fixed area at the top holds the frame rate limit, a one-line video memory bar and, when `rtx.gui.donateUrl` is set, a large Donate button that cannot be scrolled away; the tab pages fill the rest of the window, their controls share one aligned label column, and a window wider than 64 font sizes shows each tab's sections in two columns. Section titles and the frame limit status use the theme's accent color. The footer buttons are rounded and of one height, Save takes the theme's accent color only while there are unsaved changes, and the NUMOS cloud quality and resolution choices draw their label on the left like the other rows.
- Options: none (the `rtx.gui.donateUrl` description now names the user menu).
- Commits: in the commit that adds this entry.

### Optional Donate button in the welcome window, the About tab and the user menu
Ported from a game port branch. A game's `rtx.conf` can set `rtx.gui.donateUrl`; the welcome window, the About tab and the top of the user menu's General tab then show a Donate button that opens it. Only https links are shown. It is empty by default, so nothing shows.
- Options: added `rtx.gui.donateUrl` (default empty; Dev Settings > UI Options > Donate Link).
- Commits: in the commit that adds this entry.

### Configurable product name, and a Remix Plus section in the About tab
Ported from a game port branch. The startup message, the welcome window, the developer menu title and the VRAM note show `rtx.gui.productName` where they said "Remix Plus", so a game's `rtx.conf` can name its own RTX release without game names in the runtime; the license text keeps the name RTX Remix. The About tab gains a Remix Plus section that says what the fork is, lists its major additions in player terms and states that it is not an official NVIDIA product; when the product name is not "Remix Plus" it starts with "<name> is built on Remix Plus.".
- Options: added `rtx.gui.productName` (default "Remix Plus", what the menus showed before; Dev Settings > UI Options > Product Name). Not a quality setting, so not part of the graphics presets.
- Commits: in the commit that adds this entry.

### Problem notice for mod conflicts, broken installs and crashes
Ported from a game port branch. A small notice on top of the game names the problems the game integration reports, and a crash or GPU crash in the previous session, together with the real log and crash dump folders and a configured help link, so players send the right files instead of only reporting that something broke. The notice stays until the user menu is opened, where a Problems section has buttons to open both folders, open or copy the help link and hide a problem for good. The game integration reports through `SetConfigVariable`, and the help text and link come from the game's `rtx.conf`, so the runtime has no game-specific text.
- Options: added `rtx.faultNotice.enable` (default off), `rtx.faultNotice.supportUrl` and `rtx.faultNotice.supportText` (default empty), and `rtx.faultNotice.hostReport` (set by the game integration, not saved). The first three are also in the developer menu under Dev Settings > UI Options.
- Commits: in the commit that adds this entry.

### User menu: DLSS-NR, haze and clouds, a developer menu guide, and a larger, scaled layout
Ported from a game port branch. The Alt+X user menu gains the DLSS 3D-Guided Neural Generation settings (General tab), NUMOS haze and cloud settings in place of the RTX Volumetrics section (Graphics tab, only while the sky mode is NUMOS), and a Developer Menu Guide tab that explains the developer menu's tabs, what is safe to change, and how settings are saved and reset. The menu opens centered at about half the screen's width and 70% of its height, is resizable, and draws in the menu font at a size picked from the atlas to match the output height (20 px at 1080p, 28 px at 1600p, 40 px at 2160p), with spacing, padding, tooltip width and a half-width widget column scaled to match and section headers in the theme's accent color.
- DLSS-NR: the user menu shows the runtime's own DLSS-NR drawer (`DxvkNeuralUplift::showImguiSettings`) without its Advanced Settings (pass count, network preset, highlight recovery, volumetric improvement), which stay in the developer menu. Without DLSS-NR support the section says so.
- Options: none added or removed. `rtx.atmosphere.aerialPerspective`, `aerosolDensity`, `hazeWorldScale`, `fogVisibilityMeters`, `aerialPerspectiveSceneShadow`, `aerialPerspectiveLocalLights`, `cloudEnabled`, `cloudCoverageMean`, `cloudDensity`, `cloudTypeMean`, `cloudShadowStrength`, `cloudPerformancePreset` and `cloudMarchRate` are now user settings, so menu changes save to `user.conf`; a game's `rtx.conf` values for them still apply until a player changes them.
- Presets: DLSS-NR is an opt-in effect and the haze and cloud settings are scene look, so the graphics presets and the DLSS preset set none of them.
- Commits: in the commit that adds this entry.

### Tonemapping: Prism with a modified curve, a grade, and HDR10 output
Ported from a game port branch. The selectable operators (ACES, Hable, AgX, Lottes, Psycho17, GT7, Neutwo) and Prism's full operator with its authoring solver are removed. Prism's design stays as the only tone mapper: a smooth per-channel Reinhard shoulder in Prism's primaries (selectable), after an optional grade, shared by the apply and DLSS-NR passes. HDR10 output follows Windows: with HDR on for the game's display, the curve rolls off to the peak brightness, the float back buffer holds the image relative to UI white so the game's UI composites over it unchanged, and the present blit converts to BT.2020 PQ on an RGB10A2 ST.2084 swap chain; with HDR off the output is plain SDR and no HDR controls are shown. HDR10 output is a D3D9 swap chain feature: the D3D11 path presents SDR.
- Options: added `rtx.tonemap.grade` (default None; Warm Amber and Olive Green are optional looks), `rtx.tonemap.primaries`, `rtx.tonemap.hdrEnabled` (on: follow Windows), `rtx.tonemap.hdrPeakNits` (1000), `hdrPaperWhiteNits` (203) and `hdrUiNits` (203); removed `rtx.tonemap.tonemapOperator` and every `rtx.tonemap.hable.*`, `agx.*`, `lottes.*`, `psycho17.*` and `prism.*` option, including `rtx.tonemap.prism.shoulderFunction` and the Prism tone curve chart.
- Also: `VK_EXT_swapchain_colorspace` is enabled, and `vk::PresenterDesc` holds 8 surface formats (16-bit back buffers wrote 5 into its 4). On a device with several swap chains, only the scene output sets the HDR state and draws the Remix menu.
- License: Prism's MIT notice is in `tonemap_operator.slangh`, `CREDITS.md` and `ThirdPartyLicenses.txt`. The notices of the removed RenoDX, GT7, Lottes and AgX operators are removed, with the PQ helpers only GT7 used.
- Commits: in the commit that adds this entry.

### Auto exposure: the channel-average meter only, centered lower; tonemapper controls trimmed
Ported from a game port branch. The Perceptual auto exposure (a Stockman-Sharpe Yf histogram with a cone-contrast observer) is removed, leaving the channel-average incident-light meter and all of its extensions, and the meter's center weighting now sits 10% of the frame height below the middle so the sky at the top of the frame weighs less. Color grading and User Brightness are removed from the tonemapper; User Brightness only reached the DLSS-NR passes and pre-exposure, not the main tonemap pass. The validated exposure defaults are unchanged.
- Options: removed `rtx.autoExposure.mode`, `rtx.autoExposure.lightAdaptTau`, `darkAdaptTau`, `targetAdaptedYf`, `maxExposure`, `rtx.tonemap.colorGradingEnabled`, `colorBalance`, `contrast`, `saturation`, `rtx.userBrightness` and `rtx.userBrightnessEVRange`. The Exposure Histogram debug view is removed.
- Commits: in the commit that adds this entry.

### Remix API version 1.0.0
`REMIXAPI_VERSION` goes from 0.1000.1 to 1.0.0 for the next release, so the Remix Plus API is a line of its own, distinct from NVIDIA dxvk-remix (0.x) and other forks (0.1003). Under the existing version check the runtime and the bridge client now reject every 0.x caller, including binaries built against the 0.1000.x header of `rebased-9-19` and rc1, and accept 1.x callers whose minor is at most theirs; the interface table and the structs are unchanged. `remix_replay` initializes the runtime with its own header's version and decodes recordings by their recorded version, so recordings made at 0.1000.x still replay. A migration guide for integrators coming from `rebased-9-19` is in [RemixApi-Migration.md](RemixApi-Migration.md).
- API: `REMIXAPI_VERSION` 1.0.0 (see `documentation/RemixApiChangelog.md`). Rebuild plugins, sample hosts, the bridge client and server, and tools that load the runtime against the new header.
- Options: none.
- Commits: in the commit that adds this entry.
- Docs: [RemixApi-Migration.md](RemixApi-Migration.md).

## 2026-10-26

### External frame export for editors
A host can share the presented frame with another Vulkan device or process through the new named export `remixapi_ConfigureExternalFrame`: every Present copies the back buffer into an exported R8G8B8A8_UNORM image and hands it over with a ready / released pair of binary semaphores, so an editor shows Remix's output in its own viewport without a CPU readback.
- Options: none. The export is off until a host calls the function, and costs one check per Present while off.
- API: `remixapi_ConfigureExternalFrame`, `remixapi_ExternalFrameEXT` (`REMIXAPI_STRUCT_TYPE_EXTERNAL_FRAME_EXT` = `0x4E560003`), `REMIXAPI_ERROR_CODE_FEATURE_UNAVAILABLE` (`0x4E560001`). `remixapi_Interface` is unchanged.
- UI: "External frame: off / WxH / unavailable: <reason>" in the developer menu's Development tab.
- While the export is on, Present returns only once the copy's submission is in the Vulkan queue (a CPU wait for the command stream and submission threads, not for the GPU), so the consumer can wait on the ready semaphore right away.
- The copy is taken before frame generation and before the developer menu is drawn, so the image carries the rendered frames without either.
- Commits: a5cde1d84, 2252baa1c.
- Docs: [RemixApi.md, External frame](RemixApi.md#external-frame)

### DLSS Frame Generation preset (DLFG Lite)
Ported from upstream `09808cc70` and `97355c1a1`: DLSS Frame Generation can run NVIDIA's lightweight model (preset C) instead of the standard model (preset A), switchable at runtime, which recreates the feature without a restart. `nvngx_dlssg.dll` now comes from the `rtx-remix-ngx_sdk_dlfg` package version 5 (310.9.16) instead of `submodules/dlss` (310.9.1), because only the newer library knows the lightweight model; the `submodules/dlss` pin is unchanged. A failed feature creation or evaluation no longer leaves the swapchain image undefined: the rendered frame is copied in its place, and picking a preset clears the failure. NGX calls are serialized by one mutex because the frame generation thread and the render thread both call NGX.
- Options: added `rtx.dlfg.litePreset` (default false, preset A). Graphics presets: Ultra and High leave it at the default, Medium and Low set it to true (preset C), as upstream does.
- UI: "DLSS Frame Generation Preset" (A / C) under Frame Generation when DLSS Frame Generation is selected, and also while it has failed; the status line names the active preset.
- Also from upstream `c1a891bf8`: graphics pipeline handles are read under the pipeline lock, and the submission queue recycles a finished command list before it wakes threads waiting for the queue to drain. Its third fix, the duplicate swapchain acquire wait in DLSS Frame Generation, was already in the trunk (`616df3dc2`).
- License: the package's LICENSE.txt (NVIDIA SDK license of July 26, 2018 with the RTX supplement of September 18, 2018) is reproduced in `ThirdPartyLicenses.txt`.
- Commits: e915abe4a.

### Stress mode for timing and lifetime bugs
New debug options under `rtx.debug.stress.*` make the backend's threads lag and reuse slots early, so the bugs that need a loaded machine (such as the task-slot crash fixed on 2026-10-25) show up in the testhost. `delayUs` and `delayChance` add a random delay at the start of worker thread pool tasks, command stream chunks and scene command drains; `forceSlotReuse` leaves the worker pools one task slot per worker and rewinds the staged bone matrix blocks at every draw; `seed` picks the random sequence and is logged as `[Stress] on: ... seed=<n>`, so a failing run repeats. While stress is off each site costs one load and one predictable branch. The options are in the developer menu under Stress Mode and are never saved. `tools/remix_replay/d3d9v2_scenarios.sh` runs the whole suite stressed with `STRESS=1 SEEDS="1 2 3"`.
- Options: added `rtx.debug.stress.delayUs` (0, off), `rtx.debug.stress.delayChance` (0.1), `rtx.debug.stress.forceSlotReuse` (false), `rtx.debug.stress.seed` (1).
- Test: unit test `util_threadpool` runs the lagging-consumer case under stress. A runtime with the old task-slot bug put back passes skinned, skinned-passenger, repeat and api-caller-threads unstressed and crashes or hangs in all of them stressed. The whole suite (d3d9 and api) under stress, seeds 1, 2 and 3: 380 pass, 0 fail each. [frontend-conformance.md](frontend-conformance.md), "Stress mode".
- Commits: 56b89d6c6, 67880cbf9, 2d2299c96, 6c3aab2ea.

### Fix: ray tracing pipeline compiles no longer hang when the finalizer pool is full
A ray tracing pipeline compile keeps one finalizer task per extra join until its own join returns, and the finalizer retried until a task slot was free. When the compiles in flight held every slot, nothing could free one and the compile hung. With the full pool this needed more joins in flight than 1024 slots per thread; stress mode found it at frame 0. A compile now joins on its own thread when no slot is free.
- Options: none.
- Test: stressed suite, twice-overlay and twice-overlay-first (hung before, pass now).
- Commits: a233176a8.

### DLSS-NR works out of the box: SDK package 2 and its DLL ship with the runtime
The DLSS-NR package (`rtx-remix-ngx_sdk_dlnr`) moves from version 1, which had only headers, to version 2, as upstream did in 09808cc70, and the build installs its `nvngx_dlssnr.dll` (310.9.16) next to `d3d9.dll`, so DLSS-NR no longer fails with FeatureNotFound when no DLL was deployed by hand. Version 2 drops the global tone strength input and combines the per-material control mask with the automatic character mask instead of replacing it, so the control mask is now written and passed whenever DLSS-NR runs, and Volumetric Improvement works with Auto Mask on. `ThirdPartyLicenses.txt` names the DLL under the NVIDIA RTX SDKs license, whose text is unchanged.
- Options: added `rtx.neuralUplift.maskBlendMode` (default None, which keeps the control mask's values). `rtx.neuralUplift.useAutoMask` now adds the automatic mask to the control mask instead of replacing it. Preset-independent: it changes the look, not the cost.
- Commits: in the commit that adds this entry.

### DLSS-NR loads only through the NGX core
The snippet backend, which loaded nvngx_dlssnr.dll directly and redirected its GetModuleFileNameW import to get past the DLL's caller check, is removed: it bypassed a restriction NVIDIA put in the DLL. DLSS-NR is now created and evaluated only through the driver's NGX core, like any game, and NGX's own availability answer is the only gate. NGX looks for feature DLLs in the game's directory first (the executable's directory, or the working directory when the executable is in the runtime directory), then the working directory, then the runtime directory, so an nvngx_dlssnr.dll placed beside the game takes precedence over the runtime's copy. At NGX startup one log line names the nvngx_dlssnr.dll in use, its file version and NGX's availability answer, and the menu's not-available text lists where NGX looks.
- Options: removed `rtx.neuralUplift.backend` and `rtx.neuralUplift.bypassCallerCheck`.
- Commits: in the commit that adds this entry.

### The Weather Presets window is the weather editor, with seed tools, and older preset files are imported
The pop-out Weather Presets window (Sky > Weather > Open Weather Presets) replaces the tree editor in the Weather tab, with the layout and workflows of the older game preset window: Save, Reload from file and Load preset file (any `.conf` path, copied into the preset folder), one preset list (the game's presets, then the built-in ones) with Add, Duplicate and Delete, an editor with Rename, Save as new file, Enabled, live Preview and a per-preset Revert, "Tune this weather with the Sky sliders..." (Save look / Cancel), "Save current look to this weather", a Weathers list (Add current weather, Add by id, Remove), and sections Clouds, Second layer, Wind, Atmosphere, Sun, Lightning, Fog and Other settings, each setting ticked to override it. Every NUMOS weather field has a row, with the range of its Sky tab slider. The seed tools moved from Setup into the window: Randomize shows a random weather (each weather field with a row drawn uniformly from its slider range, placement, heights and colors kept, the user's settings untouched) and puts its seed in the box, Load from seed applies a seed, and Save seed as preset writes the seed's look to a new preset file. The preset files gain `x<value>` multipliers on the user's own setting (per channel for colors) and `weather.enabled = false`, and `rtx.weather.legacyPresetFile` converts each section of an older `[name]`-section preset file into a preset file once (a same-named preset is replaced, keeps its bindings and is backed up as `.conf.bak`), which brings back hand-tuned looks such as a Glowing Sea. The conversion table is in [RemixSkyAPI.md](RemixSkyAPI.md#older-preset-files).
- Options: added `rtx.weather.legacyPresetFile` (NoSave, default empty: no import; a text field in the window's Files section).
- Commits: fb6860d14 and 8779e4c22 (cherry-picked), and the commit that adds this text.

### Remix Plus menu theme
A new "Remix Plus Theme" (plum, rose and cream) is the default menu theme. Fields and checkboxes have a lighter fill and a light border so they stand out from the window, and the shader progress bar and frame-limit text follow the theme accent.
- Options: `rtx.gui.themeGui` gains `RemixPlus` (value 3) and defaults to it; values 0-2 are unchanged.
- Commits: in the commit that adds this entry.

### Third-party notices for the public binary build
`ThirdPartyLicenses.txt` was missing the notices of several components the runtime compiles in or ships next to it. It now carries DLSS (current SDK license), XeSS and its third-party programs, FidelityFX, NVAPI, OpenVR, the RTX IO components (libdeflate, GDeflate), ImPlot, GLM, the Pixar HdMeshUtil notice, the RenoDX, Prism, GT7, Lottes and AgX tone mapper notices, simplex noise, the Khronos CC-BY-4.0 attribution for the software opacity micromap index, the Blender notice for the NUMOS atmosphere, Roboto Mono, Detours, OpenUSD, oneTBB, Dear ImGui, sentry-native, Crashpad, the CUDA runtime and NVRTC, and NVIDIA Reflex, and it names NRD, RTXDI, SHaRC, NRC, RTXCR and DLSS as the components under the NVIDIA RTX SDKs license.
- Options: none.
- Commits: in the commit that adds this entry.

### The UI names Remix Plus and states it is not NVIDIA's
The About box said "Produced by NVIDIA Lightspeed Studios", and the menus, the welcome window, the splash message and the crash dialog called the build RTX Remix. NVIDIA's SDK licenses forbid implying NVIDIA sponsorship or endorsement, so these now name Remix Plus, and the About box says it is a community fork of NVIDIA RTX Remix, not affiliated with or endorsed by NVIDIA. The upstream credits list stays, introduced as credits for work on RTX Remix. Window IDs, files, internal identifiers and log tags are unchanged.
- Options: none.
- Commits: in the commit that adds this entry.

### The Remix menu uses Inter instead of NVIDIA Sans
The NVIDIA Sans fonts carry no redistribution grant, so they are no longer embedded in `d3d9.dll`. Menu text now uses Inter 4.1 (SIL Open Font License 1.1, unmodified, in `src/dxvk/imgui/fonts/Inter`): Inter Medium for regular and large text, Inter Bold for bold text. Digits still use Roboto Mono Regular so numbers keep a fixed width.
- Options: none.
- Commits: in the commit that adds this entry.

### RTXDI used unmodified from NVIDIA
`submodules/rtxdi` now points at NVIDIA's own repository (NVIDIA-RTX/RTXDI, branch `remix`, commit 7835387, the same tree as the commit upstream dxvk-remix pins) instead of the RemixProjGroup fork, whose last commit edited three SDK volumetrics headers. The NVIDIA RTX SDKs license allows modifying only sample code, so the edits moved into our own code with the same results: the fog sun gain is folded into the scattering terms the fog integral reads, the surface consumer gain and grid-edge fade wrap `evalVolumetricNEE` (`evalVolumetricConsumerNEE`), and the RTXDI application bridge applies the cloud shadow on the sun and moons in the volume integrate pass. The cloud sky ambient term in the froxel cache, which was always off, is gone. `ThirdPartyLicenses.txt` has an RTXDI section with NVIDIA's notice.
- Options: none changed. `rtx.volumetrics.fogSunVisibilityGain` is floored at 1e-6 in the fold, so 0 leaves a negligible trace of the cached light in the fog instead of none.
- Commits: def86d1d8, merged in the commit that adds this line.

### Fix: skinned draws with a per-character view no longer move the camera or swap characters
A host that moves a fixed-function skinned character's root translation into the draw's view matrix (a fixed-function proxy for a game can do this) made that view the frame's main camera whenever a skinned draw came first: a camera cut and one back, a frame rendered from the wrong place, clouds anchored there, and anti-culling turned off. All copies of a model also shared one bone centroid, so skinned objects were paired with the wrong character. Skinned draws (any fixed-function vertex blending, also one whose single bone the runtime bakes into its transform) now set up no camera once a Main camera is known, their skinning is decomposed with the frame camera the app thread matched them with (a skinned draw that comes before the frame's first camera waits on the render thread until that camera is set up), the skin centroid is matched in the frame camera's world space, and a camera cut counts only when the camera has not returned by the next frame (the per-frame cut flag in object lifetime is gone, the kept cut covers it).
- Options: none.
- Measured: `skinned-view-root`, 720 frames: 719 camera cuts and 2 skinned updates per frame from swapped characters before; after, only the scenario's one real camera jump is a cut, and no character swaps. With `rtx.d3d9v2.log`, each kept cut logs the draw that set up the Main camera (`[D3D9v2] camera cut kept at frame`).
- Test: the `skinned-view-root` scenario in `d3d9v2_scenarios.sh` ([frontend-conformance.md](frontend-conformance.md), skinned-view).

### Fix: atmosphere settings migrate before the startup shader prewarm
The deprecated atmosphere scale keys (`rtx.atmosphere.cloudWorldCompression` and the others that became `rtx.atmosphere.worldScale`) migrated at the first atmosphere frame, after the startup prewarm, so the prewarm ran with the old values and the migrated ones changed the options during play. They now migrate before the prewarm.
- Options: none.
### Fix: D3D9 objects drawn from rewritten buffers no longer leave a copy behind
A software-skinned body in a moving vehicle (Vice City's player while driving) could show a second copy at its position of a frame or two before. Three changes fix it.
- **Leaving in the same frame.** The D3D9 frontend hides an object the game stopped drawing in the frame it stops. Before, the object stayed in the scene until the app thread's destroy arrived one or two frames later.
- **Matching by first vertex.** A draw from a rewritten or dynamic buffer is matched to its object by the world position of its first vertex. Before, it was matched by its world translation, which is the same for every draw a game writes in world space with an identity world matrix.
- **Taking over motion history.** A new object that replaces an object of the same mesh in the same frame takes over its motion history (previous transform and previous positions), and a second update of a deforming object in one frame refits it in place with its history.

The geometry hash memo also keys on the vertex declaration and the first stage's texcoord index, so a draw of the same bytes through another texcoord set no longer reuses the other set's texcoord hash, and the D3D9 change test compares every stage's texcoord index.
- Options: none. `[D3D9v2] direct` reports `recreations=`, `hiddenUnseen=` and `historyResets=`.
- Test: `skinned-passenger` and `texcoord-index` in `tools/remix_replay/d3d9v2_scenarios.sh`.
- Commits: merged in d171cd3a5.

## 2026-10-25

### Fix: a second D3D9 swapchain no longer ends the scene frame
Every swapchain's Present ended the scene frame, so a game with a second window split each frame in two: the frontend aged its objects twice as fast and the ray traced image went into the wrong back buffer. Only the scene output ends the frame and shows the ray traced image now: the implicit swapchain, or, while it has never presented, the first other swapchain that presents (until it is destroyed). Other swapchains present their own back buffer, without the Remix GUI, the Reflex frame markers or a Remix frame count, and drawing into their back buffer no longer changes the scene's resolution.
- Options: none.
- Test: the `multi-output` case (`--d3d9 multi-output` against `--clean`, and `--d3d9 multi-output-extra`), [frontend-conformance.md](frontend-conformance.md).

### Fix: Remix API calls from several threads on the API's D3D9 device
The API's D3D9 device wrote API commands into the command stream without a lock, so calls from two host threads could interleave, and a draw on one thread could overtake another thread's flush of the batched mesh creates it uses. The device is now locked like the D3D11 host (every API command and the device's own calls take the device lock), and every drain of the batched creates (draw-time flush, `remixapi_Present`, the per-present light flush) emits under the API's mutex. The swapchain's end-of-frame command also takes the device lock. Lock order: the API's mutex before the device lock; the command stream thread takes neither.
- Options: none.
- Test: the `caller-threads` case (`--caller-threads 4` against `--caller-threads 1`), [frontend-conformance.md](frontend-conformance.md).

### Fix: the VRAM pressure level follows demand, not free space inside chunks
The pressure level followed the driver's usage, which counts the free space inside the allocator's chunks. That space cannot go back to the driver while one live resource sits in its chunk, so on 8-12 GB cards it alone (0.9-1.9 GB in one game's logs) held the level at Elevated or above and halved the micromap cache and shrank the replacement-texture budget without a real shortage. The level, and the level and usage the host sees, now follow demand: driver usage minus that free space, which new allocations fill first. While driver usage alone is above the Elevated threshold, idle pooled BLASes, oversized scratch and spare empty chunks are freed at level 0 too, which costs no quality. The separate host level is gone, since it is now the same level.
- Options: default changed `rtx.vramBudget.elevatedPercent` 80 → 90 (its value when the level last followed demand). `freeIdleAccelMemory` and `releaseEmptyChunks` also act while driver usage is above `elevatedPercent`; `highPercent` also decides when allocations skip draining chunks.
- API: `remixapi_GetMemoryPressure` reports the runtime's own level; `usageBytes` is demand as before.
- Test: testhost `--vram-budget 8192` (fills 4 MiB textures to 93% demand, frees three of four, refills to 96%). Trunk: FAIL, runtime level 3 at 31.6% demand with driver usage at 97.4%. Fix: PASS, level 0 at 31.6% demand (driver usage 97.4%, reclaiming), and the refill went into the free space (driver usage flat) until demand reached 90.9% (level 1) and 96.4% (level 2). The new `--light-resend` and `--light-recreate K` options join `--light-updates`.
- Commits: b740aac77.

### Input checks at the scene interface, and the first conformance cases
Every call into the scene interface and the Remix API entry is now checked: non-finite transforms and cameras, empty or inconsistent meshes, unknown or repeated handles are rejected, and non-finite positions, indices past the vertex count, non-finite texture transforms, clip planes and bones, too many bones and missing bones (identity, as in D3D9) are fixed. Each is counted in one `[SceneInput] rejected=<n> fixed=<n> ... <reason>=<n>` line every 300 frames when anything was counted. The D3D9 frontend skips and counts a draw whose indices reach past its vertex buffer (a 64-bit range check per stream, always on), a destroy of a mesh drops its pending batched create, and the instance matcher no longer matches a NaN position. The new `bad-values` and `lifecycle` cases run on both testhost frontends (`docs/frontend-conformance.md`).
- Options: removed `rtx.validateCPUIndexData` (the range check is always on and skips the draw instead of throwing).
- Remix API behavior: `DrawInstance`, `CreateRetainedInstance(s)` and `UpdateRetainedInstance` return `INVALID_ARGUMENTS` for a non-finite transform or a null bone or instance array with a count; `CreateMesh(Batched)` drops empty or inconsistent surfaces and returns `INVALID_ARGUMENTS` when none is left; `UpdateRetainedInstance` of a destroyed handle no longer brings it back.
- Commits: ef1f48fd5.
- Docs: [frontend-conformance.md](frontend-conformance.md).

### Fix: micromaps age only on frames that trace the scene
Opacity micromap use and eviction ages (the LRU's `rtx.opacityMicromap.cache.minUsageFrameAgeBeforeEviction` and the VRAM budget's trims, `requestTrim`) counted device frames. A host that rasterizes frames without ray tracing (a menu drawn by the game, a game's lockpick screen) aged every micromap during them, so the first trim after about 600 such frames evicted the whole cache, including micromaps the scene's merged BLASes were built with, and the next ray-traced frame rebuilt and rebaked everything at once: a 4 s GPU stall and device loss on a laptop RTX 5080. The manager now counts traced frames (`onFrameStart`, once per device frame that builds the acceleration structures) and stamps and ages micromaps by that count, so raster-only frames age nothing and the micromaps the scene holds (refreshed each traced frame by `keepMergedBlasMicromapsInUse`) are still young when tracing resumes. Evictions forced by a lower VRAM budget are unchanged.
- Options: none; the eviction and trim ages are now in traced frames.
- Commits: eddae1bbe.

### Retained commands apply in command-stream order
Retained instance commands go to the scene's queue straight from the API thread, while everything else a host sends (`CreateMesh` and the batched mesh flush, `SetupCamera`, `DrawInstance`, D3D9 draws, `DestroyMesh`) is ordered on the command stream. Every drain applied all queued batches, so a drain that ran late on the render thread also applied batches pushed after it was emitted, up to the next frame's frame marker and origin: an instance could be built before its mesh was registered, moves, hides and destroys landed a frame early against the draws around them, a device frame could run the retained frame twice and the next none, and two moves in one drain rebuilt an instance instead of relocating it. a game showed distant terrain blocks and other objects flickering or missing for a frame while the player moved.

Each batch now carries a sequence number taken when it is pushed. Every drain carries the sequence number pushed so far when it was emitted (`SceneCommandQueue::issued`): `DrawRetainedInstances`, `DestroyMesh` and `DestroyMaterial` capture it in their command-stream lambdas, and the D3D9 and D3D11 injections capture it where they emit `injectRTX`. A drain applies batches up to its bound and no further, so retained commands take effect where the host made them relative to its other calls. At most one retained frame marker applies per device frame; a later one waits, with the batches behind it, for the next frame (which may then apply two, so a backlog shrinks). The batches no longer record their meshes: a mesh created before an instance is registered before any drain bounded after the instance. A retained instance that still finds no mesh is rebuilt when the mesh registers (below).
- Options: none.
- Commits: be5a4cfd4, 015a99702; it replaces a330ac004 and 821bd2ff2 (holds on mesh registration).

### Fix: retained instances built before their API mesh is registered are rebuilt
Retained instance commands reach the scene through their own queue, while `remixapi_CreateMesh` registers the mesh through the command stream. A drain that ran before the registration built the instance with no mesh, and a first registration of a mesh handle noted no change, so the instance stayed empty. A host that rebuilds a mesh by creating the new mesh and its instance and then destroying the old ones lost objects for good (a game's distant terrain blocks, rebuilt as the player walks). `AssetReplacer::registerExternalMesh` now notes a new handle as a changed asset, as material registration already does, so the waiting entry is rebuilt; the asset epoch is left alone.
- Options: none.
- Test: `remix_testhost --clusters N --stream K --create-first` rebuilds K cubes a frame in that order; every cube must stay visible.
- Commits: 933bb1001.

### Fix: the HUD toggle works when dxvk.hud selects no item
With `dxvk.hud = 0` or no HUD configuration (Half-Life 2 RTX ships `dxvk.hud = 0`), the HUD had no items, so Alt+H toggled an empty HUD. Such a configuration now gets the items of `dxvk.hud = 1`, and the HUD starts hidden until it is toggled on (a runtime value, not saved). Configurations that select items are unchanged.
- Options: none; `rtx.showDxvkHud`'s description says how the fallback works.

### Fix: a host's cleared per-draw render state no longer marks every draw
A host that clears the per-draw marker render state to a sentinel with the marker bit set (for example 0xFEFEFEFE) put every draw on the per-draw path. `rtx.d3d9v2.perDrawRenderStateUnmarkedValue` names that value, and a draw whose render state equals it is never marked.
- Options: added `rtx.d3d9v2.perDrawRenderStateUnmarkedValue` (default 0 = none, so other hosts are unaffected), with a hex field in the D3D9 frontend panel. Integer options in config files now accept `0x` hex as a 32-bit pattern, and decimal values for unsigned options their whole range. Values above 2147483647 were rejected before, so such an option silently kept its default (unsigned options are stored as int).
- Test: the new D3D9 scenario `per-draw-sentinel` draws every unmarked draw with 0xFEFEFEFE.

### Fix: fixed-function skinning reads no bone matrix past the staged ones
Blend indices can name bones above the highest world matrix the game has set, and the skinning task read those past the bone matrices it had staged. Such bones now get the identity matrix, the value the D3D9 state holds for a world matrix that was never set.
- Options: none.

### Fix: crash or hang when the CS thread falls far behind the D3D9 thread
The D3D9 geometry worker pool reused a task slot as soon as its task had run, even while the draw that owned the slot's result still waited in the queue for the CS thread. A CS thread more than about 5,500 draws behind (a game in the background, a shared GPU) then read another draw's geometry hashes as its bone matrices and crashed, or waited forever for a result. A slot is now reused only after its task has run and its result was read or dropped, and when no slot is free the D3D9 thread runs the task itself, so no geometry hash, bounds or skinning result is lost. `Future` and the D3D9 draw record are move-only, so a queued draw no longer copies its bone matrices. A memoized geometry hash takes no task slot. A block of staged bone matrices is written again only after every skinning task that reads it has finished.
- Options: none.
- Test: unit test `util_threadpool` covers held, dropped, moved and canceled Futures, result lifetimes, and a consumer that falls behind by more draws than the pool has slots. Its held-Future case gives a later task's result with the old pool. Release: D3D9 suite 181 pass / 0 fail against I6f; scene A 56.4 dB and scene B 53.6 dB against trunk with 0 `[SceneCheck]` lines, testhost 5/5. R1 hit the known intermittent device loss at frame 11979.
- Commits: 0a29467fc.

### Fix: skinned Remix API instances keep their geometry and are refit every pose
A skinned instance drawn every frame on the transient lane got a new geometry entry every other frame: the retained scene's settle step stamped the instance (`preserveInstance`, which sets `BlasEntry::frameLastTouched`) before its draw in the same frame, and `RetainedScene::acquireGeometry` read that stamp as "already updated this frame". It then built a fresh entry, so half of all pose changes were full BLAS builds of new geometry without previous positions (motion vectors), and the skinned characters lagged behind their pose. Geometry now records the frame a draw updated it (`Geometry::frameUpdated`), which preserve stamps do not touch. The transient lane's instances are also no longer queued for settling, because their own draws and `keep()` stamp them. `rtx.scene.selfCheckFrames` now also checks every skinned BLAS every frame: it must hold the drawn pose, be built or refit from the skinned vertices, not read skinning submitted after the build, and keep its entry and vertex history. Failures are logged as `[SceneCheck]`. `remix_testhost --skinned N --skinned-dense` draws skinned cubes large enough to get their own BLAS, skinned on the GPU.
- Options: none.
- Test: testhost `--skinned 32` and `--skinned 32 --skinned-dense` with the check: before the fix, 30 `[SceneCheck]` lines (all 32 geometries recreated every other frame; per-geometry BLAS built 16 / refit 16 per frame); after the fix, 0 lines (refit 31 per frame, plus the `rtx.maxBlasRefitsBeforeRebuild` rebuilds). D3D9 suite 181 pass / 0 fail against I6f with equal counters. Scene A 56.7 dB and scene B 53.7 dB against trunk with 0 `[SceneCheck]` lines, R1 exit 0, testhost 6/6. The scene A replay's per-geometry build and refit counts are identical before and after.
- Commits: 3c9a5ab88.

### Fix: debug builds no longer assert on the RTXDI reservoir alias with Light BVH light sampling
The Light BVH select pass binds the RTXDI reservoir buffer as a write, so it takes the buffer back from the transmission PSR data that aliases it, and the integrators register their reservoir reads whenever RTXDI or the select pass fills the reservoirs (`RtxOptions::primaryReservoirsActive`). Development builds no longer stop at frame 0 with `[AliasedResource] WAR hazard detected`; release output is unchanged.
- Options: none.
- Test: a debugoptimized build runs every D3D9 scenario without the alias assert (the instancer scenario stops at an unrelated `rtx_hashing.h` assert). Release: D3D9 suite 181 pass / 0 fail against I6f with equal counters; scene A 56.4 dB and scene B 53.7 dB against trunk with 0 `[SceneCheck]` lines, testhost 5/5. R1 hit the known intermittent device loss at frame 11981.
- Commits: 8b7a74245.

### Changed: the backend names no D3D11 or DXGI type, and the Remix API's D3D11 host is a frontend (interface step I6f)
The D3D11 host (`RegisterD3D11Device`, `RenderD3D11`, `DrawScreenOverlayD3D11(Ex)` and the `Prepare` / `Import` / `Replace` / `ReleaseD3D11Texture` calls) moved to `src/frontends/api/api_d3d11_host.cpp`, built with the D3D11 module, and reaches the backend through neutral calls in `rtx_remix_api_device.h`. The build check now also rejects any backend include of `src/d3d11/`, `src/d3d10/`, `src/dxgi/` or `src/dxbc/` and any D3D11, D3D10 or DXGI SDK or module type, with no allowlist; `util_shared_res` moved to `src/d3d9/d3d9_shared_res`. Images, counters and the Remix API are unchanged.
- Options: none.
- Test: D3D9 suite 181 pass / 0 fail against I6e; scene A 56.5 dB and scene B 53.6 dB against trunk with 0 `[SceneCheck]` lines, R1 exit 0, testhost 5/5.
- Commits: b3f71eba3, 9a0a04c03.

### Fix: `remixapi_Present` resizes when either window dimension changes
After presenting, the API's D3D9 device resizes its swapchain to the window's client area. It did so only when both the width and the height had changed, so a window resized in one dimension kept a stretched back buffer, and every Present leaked a swapchain reference. It now resets the swapchain when either dimension differs and releases the reference.
- Options: none.
- Commits: 2a73792a3.

### Fix: `dxvk_CopyRenderingOutput` releases the back buffer
Each call took a reference on the device's back buffer surface and never released it, so a host that copied an output every frame leaked one back-buffer reference per call. It now releases it, and a failed `GetBackBuffer` leaves the final-color copy out instead of dereferencing null.
- Options: none.
- Commits: 9f2a1db64.

### Fix: `remixapi_StartupInfo::combineGuiInFinalColor` takes effect
`Startup` and `dxvk_CreateD3D9` stored the field in a variable nothing read, so the external presenter (`rtx.gui.enableExternalPresenter`) always drew the Remix GUI into the final color. They now set the presenter's flag, so a host that passes false gets the GUI only through `dxvk_CopyRenderingOutput` with the GUI output type, as the field documents. A host that zero-initializes `remixapi_StartupInfo` now passes false; `dxvk_CreateD3D9` still sets it for non-editor hosts.
- Options: none.
- Commits: 08f4e7ba9.

## 2026-10-24

### Changed: the backend names no D3D9 type, and the Remix API's D3D9 device is a frontend (interface step I6e)
The Remix API's D3D9 device (Startup, `dxvk_CreateD3D9`, `dxvk_RegisterD3D9Device` and the `dxvk_` calls that take D3D9 objects) moved to `src/frontends/api/`, and the backend reaches the registered host device only through an abstract `RemixApiDevice`. The value types a draw is made of moved to `rtx_scene_types.h` on the frontend door, the D3D9 record carries the camera classifier's `CameraClass`, and the build check is absolute: no backend file includes the D3D9 module or names `DrawCallState`, `D3D9Rtx`, a D3D9 SDK type or a D3D9 module type, with no allowlist. Images, counters, hashes and the Remix API are unchanged.
- Options: none. The D3D9 frontend draws its own option controls (Parameter Tuning heuristics, Shader Support, the memoized-hash self-check) at the same places in the menu; the API-only build, where they have no effect, no longer shows them. `scripts-common/frontend_debt.txt` and the `[DescriptionParity]` development check are deleted. `d3d9v2_scenarios.sh` runs beside a game.
- Test: D3D9 suite 181 pass / 0 fail, scene counters equal I6d's apart from timing, memory and the particle scenarios' random triangle counts; scene A 56.6 dB and scene B 53.7 dB against trunk, R1 exit 0 with 0 `[SceneCheck]` lines, testhost 5/5.
- Commits: 10b0cc4db, 04a375ca8, 0a7a540f3, 6f3d29bea, 9e04c621b.

### Changed: the D3D9 frontend describes its draws, and `DrawCallState` leaves the backend (interface step I6d)
The D3D9 frontend now hands the scene complete `SceneInstanceDesc` descriptions (legacy material, texture transform and texgen, clip plane, skinning record, raster flags), finalizes its own draws with the scene interface's camera query, and owns `DrawCallState` with its D3D9 heuristics and its geometry and skinning futures in `src/frontends/d3d9/`. The backend builds every draw record from a description and receives final geometry hashes and bounds, so no backend file names `DrawCallState` any more. Images, counters and hashes are unchanged; a scene entry no longer keeps the original D3D9 geometry buffers alive.
- Options: none. Interface: `SceneInstanceDesc` gains `legacyMaterial`, `textureTransform`, `texGen`, `clipPlane`, `vertexShader`, `raytracedRenderTarget` and `skinning` (replacing `boneTransforms`); `SceneInterface` gains `lastSetupCamera()` and `resolveMaterial()`. `DrawCallService` and `rtx_frontend_draw_call.h` are deleted.
- Test: development builds check every D3D9 description against the frontend's own draw (`[DescriptionParity]`, deleted in I6e). Gate: D3D9 suite 179 pass / 0 fail, parity 18682 descriptions / 0 mismatches, scene A 56.4 dB and scene B 53.6 dB against trunk.
- Commits: 7e7e23249, f9085b6a7, 4fdcd3007.

### Fix: declined per-draw D3D9 draws are drawn
A host-marked per-draw draw that the transient lane declines (a particle emitter, a light-converted texture or a particle material) was dropped with "External mesh has no submeshes", because the per-frame external path looked its geometry up as an API mesh. That path now takes the description's own submeshes, skips the API mesh-replacement lookup for frontend-resolved draws, and never preserves them, so the draw is built with its own camera, cull mode, material, particles and effect light. The transient lane also tested a D3D9 draw's light-converter tag against its translated material, so a light-tagged per-draw draw was taken without its effect light. It now tests the draw's legacy material hash, as the external-draw path does. Remix API draws take both paths as before.
- Options: none.
- Test: D3D9 scenario `per-draw-declined` in `tools/remix_replay/d3d9v2_scenarios.sh`.
- Commits: b54c99feb.

### Changed: the backend keeps its own draw record (interface step I6c)
The scene now builds and stores `SceneDraw`, a per-submesh record without the D3D9 draw state, instead of the D3D9 frontend's `DrawCallState`, which derives from it until I6d. Hashes, images and mods are unchanged; the scene's stored draws and BLAS inputs no longer carry the D3D9 fog, depth, stencil and shader state. `scripts-common/frontend_debt.txt` drops from 33 to 11 files.
- Options: none.
- Measured: images unchanged (scene A 56.5 dB, scene B 53.6 dB against trunk, at the self-level); D3D9 suite 162/0.
- Commits: 077cc64f7, 813b4d041, c1cb8905d.

### Changed: D3D9 SDK types leave the backend (interface step I6a)
The backend's lights, fog, legacy materials and texture loaders use neutral types instead of `D3DLIGHT9`, `D3DFOGMODE`, `D3DMATERIAL9` and the D3D9 format names, and the D3D9 frontend converts its state into them. Values and layouts are unchanged, so light, fog, material and asset hashes, and with them existing mods, stay the same. Only the Remix API's own D3D9 device still names D3D9 types; `scripts-common/frontend_debt.txt` drops from 45 to 33 files.
- Options: none. The fog list in the developer menu shows the modes as None, Exp, Exp2 and Linear.
- Commits: a21b067cf.

### Changed: D3D9 camera classification and constant buffers moved into the D3D9 frontend (interface step I6b)
The backend no longer classifies D3D9 draws into cameras or holds the D3D9 constant buffers: the D3D9 frontend classifies with the translator's camera rules and sets cameras up through the scene interface, and its raster replays own the constant buffers they override. The rules and buffers are the same, so images do not change, and API cameras still come only through `SetupCamera`.
- Options: none.

### Added: the API-only build and the D3D9 debt ratchet (interface step I5)
The runtime builds without the D3D9 frontend: D3D9 draws are then only rasterized, and the Remix API is the only way into the scene. The frontend build check now also keeps the interface headers free of `DrawCallState` and D3D9 types, and fails when a backend file outside `scripts-common/frontend_debt.txt` (45 files today) starts naming one. The list only shrinks; interface step I6 empties it.
- Options: added the meson option `enable_d3d9_frontend` (default true) and `scripts/build.ps1 -ApiOnly`, which builds it in `_Comp64ApiOnly` without installing or deploying.

## 2026-10-22

### Added: host-marked per-draw draws in the D3D9 frontend
A D3D9 host can mark draws with a render-state bit, so the D3D9 frontend keeps them out of its change test and handover: a marked draw is described on the scene's transient lane in every frame it is drawn, with its own camera by the backend's camera rules (a different FOV makes it a view-model draw) and its fog in the frame's fog order. It never replaces a camera that earlier draws set up and never makes the scene rebuild retained or direct entries, so a host can toggle the mark per draw without the flicker a per-frame `rtx.d3d9v2.direct` toggle caused. The transient lane now takes frontend descriptions with inline geometry, and owns deforming geometry per entry.
- Options: added `rtx.d3d9v2.perDrawRenderState` (default 0 = off) and `rtx.d3d9v2.perDrawRenderStateBit` (default 0). Not in the graphics presets: a compatibility hook, not a quality or performance trade.
- Test: D3D9 scenario `per-draw` in `tools/remix_replay/d3d9v2_scenarios.sh`.
- Commits: 2658ef732.
- Camera rule: marked draws keep their own camera and do not supply the frame's Main camera.

### Fix: SHaRC keeps its cache across camera cuts
The SHaRC radiance cache was cleared on every history reset: camera cuts, view-history invalidation, resolution and mode changes, and any skipped frame. Indirect paths that end in an emptied cache return almost nothing, so the whole frame went dark for a moment after a cut and then brightened as the cache refilled. The cache holds world-space radiance, so it is now kept across these. It is still cleared on activation, capacity and policy changes, pre-exposure steps, and gaps longer than `rtx.sharc.staleFrames`.
- Options: none.
- Commits: 442eb7060.

### Fix: BVH and OMM scratch buffers start on the scratch offset alignment
Every acceleration structure and micromap build address must be a multiple of `minAccelerationStructureScratchOffsetAlignment`. The per-build slices kept that alignment only relative to the buffer start, and the scratch buffers were sub-allocated with the driver's buffer alignment, so a buffer could start off the boundary. They now request it, as the shader binding table does. Found while checking the BLAS scratch paths for the scene A replay's device loss at frame 11979; not known to be its cause.
- Options: none. Same image.
- Commits: 0a31442c1.

### Changed: logs, crash reports, frame rate limit, mod order and captures, backported from a game port branch
Game-independent tool, log and menu work from a game port branch.
- Crash reports stay local: no Sentry DSN, no upload helper (`RtxSentryRunUploadHelper` export and the bridge's `--sentry-upload-only` are gone), no usage tracking or consent flow. Crashpad still writes the minidump; the crash dialog is OK-only and names the reports and logs folders. The first-use guide's data-collection checkboxes and the user menu's Permissions tab are removed.
- Logs: a tagged diagnostic line kind is written for its first 10 lines, then at most once every 5 minutes with a held-back count (errors get 50); `remix-dxvk.log` stops at 20 MB except for errors and status lines; the previous session's log is kept as `remix-dxvk.prev.log`; `[Session]` lines give the key settings, resolution and a 60 s status, the real log folder (also under a virtual file system), a clean shutdown and a device loss. The runtime log, `bridge64.log` and `bridge32.log` are opened for appending with delete sharing and are never truncated. Swap chain recreation failures name their cause. Open Log Folder buttons in the user menu and the developer menu, with bug report instructions and the newest report file when the host names one.
- Performance lines: an always-on `[Perf]` line every 30 s of ray traced frames (verdict: V-Sync, frame limit, GPU, render thread, or the game and bridge; frame time percentiles, GPU busy share, heaviest GPU stages, waits, present intervals, scene size), `[PerfSlow]` for slow stretches, `[PerfSummary]` every 10 minutes, and a short 30 s `[PerfBridge]` line on each bridge side. `[FrameTiming]` is replaced by `[Perf]`.
- Screenshots on request: setting `rtx.diagnostics.screenshotRequest` saves the next back buffer (before frame generation) as `<log folder>\screenshots\<value>.png`.
- Frame rate limit: `rtx.frameRateLimit` caps the frame rate before the game starts its next frame (the Reflex limiter with Reflex on, the bridge client for 32-bit games, else the present thread), with steady pacing and `[FrameLimit]` statistics ([FrameRateLimit.md](../documentation/FrameRateLimit.md)). User menu > Display Settings: a number box with a Set button and a status line, under Brightness.
- Remix mod order: one precedence order for every asset kind and the texture search paths (folder names, then `lightspeed_mod_dependencies`; a later mod wins), and ownership files `rtx-remix/mods/owners/<mat|mesh|light>_<HASH>` let the mod manager's file-conflict order decide clashes ([RemixModOrder.md](../documentation/RemixModOrder.md)). Enhancements > Mod Conflicts shows the order and every clash. A first load reports what it replaces as changed, so draws built while it loaded pick up its replacements. New tool `tools/remix_mod_owners` writes a mod's ownership files ([RemixModPackaging.md](../documentation/RemixModPackaging.md), [RemixModsForPlayers.md](../documentation/RemixModsForPlayers.md)). Game-independent: it works on Remix mod folders only and does not touch a host plugin's own mesh replacements.
- Captures: `rtx.capture.metersPerUnit` sets the stage's metersPerUnit when `rtx.sceneScale` is tuned for the look; hidden, freed and ignored instances are left out; distant lights are captured once. The SCCR presets set `rtx.displacement.shell.maxDistance` as a multiple of `rtx.displacement.referenceWorldUnitsPerUv` (the same distances at the default 256).
- Not taken: the problem notice's upload file and the menu branding options (the problem notice and branding are not on this line), that branch's D3D9 point-light asset key and API material capture by game texture hash (a game-specific wrapper protocol, and a replacement lookup this line does not have), and the world-unit capture doc.
- Behavior: a clash between Remix mods without ownership files or dependencies now goes to the later folder name for meshes, materials and lights too (it went to the earlier name).
- Options: added `rtx.frameRateLimit` (0, off; user setting; not part of the presets), `rtx.log.writeAllRepeats` (off; on while `rtx.profile.detailedLogging` is on; developer menu checkbox), `rtx.diagnostics.screenshotRequest` (empty, not saved; Development > "Save Screenshot to Log Folder"), `rtx.capture.metersPerUnit` (0; Capture > "Meters per world unit"), `rtx.gui.logHelpText` (empty) and `rtx.gui.reportFile` (empty, not saved), the last two config- or host-set text without a menu control. Removed `rtx.profile.frameTimingLogIntervalFrames` and its menu control. All preset-independent: diagnostics, a preference and menu text.
- Commits: 64e37efa2, 1cb7016f2, 66df809c1, c7757c453, a35de6cdd, 1b987222d, 735629a6e, 3a27f5689, c4ab03005, 6f2558a3a, 38be26576, e3558013d, 33bb79b47, e19882708, ff2a8deb6, 33cf9af7e, 5150ae76c, 5d7a94370, 2d573dea0, 8181eb15a, a8c59c8bb.

### Fix: image quality fixes backported from a game port branch
- Dark surfaces keep their indirect light outside ReSTIR GI: the opaque lobe zero thresholds (`rtx.opaque*LobeSamplingProbabilityZeroThreshold`, 0.01) now apply to each lobe's share of the summed lobe weights, so a surface darker than about sRGB 25/255 still samples its diffuse lobe in the Importance Sampled, NRC and SHaRC modes. Shaders change.
- DLSS-RR guides: the primary and secondary albedo and the specular albedo / base reflectivity buffers are `R16G16B16A16_SFLOAT` instead of 10-bit UNORM, which gave dark albedo only a few levels and posterized dark textures under RR; the RR guide writes are clamped to [0, 1]. Cost: 4 more bytes per render-resolution pixel in each of the four buffers (+16 MB at 1280x800, +66 MB at 2560x1600). Not measured.
- DLSS-RR gets the pre-exposed color with `InPreExposure` 1.
- The D3D9 swapchain presents without V-Sync from the first present when frame generation is on, so loading into the world no longer recreates the swapchain and the FSR frame generation proxy.
- Options: none added. The four opaque zero thresholds keep their 0.01 default but now mean a share of the total.
- Commits: c08829594, f96320b7f, 7272e5492, 06ebc0c34.

### Changed: render-thread and bridge client CPU work backported from a game port branch
Game-independent CPU savings from a game port branch. None of them is measured on this line.
- Scene: frames with materials but no surfaces skip the surface material upload (DXVK divided by zero creating a 0-byte buffer).
- Skinning: only the bones a dispatch uses are written into the constant slice (`SkinningArgs` gains `boneTransformCount`; a palette over 256 bones is clamped), and the skinning context is submitted only when it holds work. Shaders change (`gpu_skinning`).
- Bridge client: one lock per state setter, Remix API structs serialized in place in the data ring, state packets counted without timing them, and the redundant-state filter forgets stream 0 and the indices after `DrawPrimitiveUP` / `DrawIndexedPrimitiveUP` (a rebind after a UP draw was dropped).
- Not taken: answering an unchanged host-settings poll without a round trip, since the bridge on this line does not forward host settings.
- Options: none.
- Commits: 78120616f, a53775444, 372bde979, b230d9bc7, 087b2f23b, 242d56bc4, 3fe92de03.

### Fix: Vulkan validation fixes and the settings sweep, backported from a game port branch
A Vulkan validation run on that branch (the settings sweep below, through every integrator, ray tracing mode, feature toggle, upscaler, frame generation mode and preset) found invalid usage in Remix's own calls that NVIDIA tolerates and AMD or Intel may not. Shaders change.
- Barriers: the barrier before the TLAS builds also orders acceleration-structure writes, since the TLAS builds write the BVH scratch the BLAS builds just wrote (write-after-write). Remix render targets, the auto-exposure image and NUMOS textures list the transfer stage, so DXVK's barrier after a clear, copy or shader write covers the next copy or blit.
- Shaders: the release `-spirvopt` step runs spirv-opt's `-O` recipe without `combine-access-chains`, which dropped the `NonUniform` decoration from about 21,000 descriptor array accesses (AMD then reads one descriptor for the whole wave: tile-shaped wrong textures). The D3D9 vertex capture shader emits valid SPIR-V for selects and the normal store. RCAS binds its input as a combined image sampler, as the shader declares.
- Storage image formats: the albedo, specular albedo and base reflectivity buffers are `R16G16B16A16_SFLOAT` (see the image-quality entry) and their writable bindings declare `rgba16f`; the DLSS-RR disocclusion mask is declared `r32f` and the NIS output `rgba16f`, matching their views.
- Device features: the opacity micromap feature is enabled before micromaps are used; XeSS gets `VK_EXT_mutable_descriptor_type` and `shaderIntegerDotProduct` where the GPU has them, and reports itself unsupported without mutable descriptors.
- Presentation: per-image present semaphores and a larger acquire semaphore pool; DLSS frame generation signals every present semaphore exactly once; FSR frame generation leaves the proxy images in the layout FFX reads; render passes of one format get identical subpass dependencies; color attachment views keep the image's sampled usage; the acquire semaphore reuse messages are no longer filtered.
- Upscalers and denoisers: XeSS returns its inputs to their tracked layout after the dispatch; NRD barriers use the image's tracked stages as the source; NRC orders its reconfigure clears before `BeginFrame`'s own writes; the ImGui backend uploads draw lists above 64 KiB through a staging copy.
- Settings sweep (test mode): Developer tab > Settings Sweep > **Run Settings Sweep** steps through the main rendering paths, marks each step for the validation layer, writes the validation messages to `rtx-remix/logs/validation-sweep.log` and per-step performance to `rtx-remix/logs/sweep-perf.csv`. `scripts-common/validation_sweep_report.py` groups the messages by step. On this line the integrator steps have no slim/full shader toggle, since the slim variants are always on.
- Left as they are: messages from NGX (DLSS-RR), NRD and the FidelityFX SDK, and the D3D9 `s0_2d_shadow` depth-compare false positive.
- Licenses: the NIS shaders (NVIDIA, MIT) are now listed in `ThirdPartyLicenses.txt`.
- Options: added `rtx.sweep.stepSeconds` (10), `rtx.sweep.startDelaySeconds` (5), `rtx.sweep.steps` (empty: all), `rtx.sweep.loop` (off), all with controls in the Settings Sweep section. Preset-independent: a test mode that does nothing until started.
- Commits: 28aa6aee2, efc5764f9, 1470fd1c5, 73408b3b4, 941a25e50, 7c62d6079, 38524c9bc, 0fe92fdd6, f95fff371, 2a17c5f81, 481891cb5, 7cc824e47, 616df3dc2, 418f31a57, 801f9ceea, 802b6c08d, b35012f43, f40a1dd00, d986e6775, d7aca04c0, 22e64f68b, d3921e060, cb0a7a4f9.

### Changed: AMD, Intel and Linux behavior backported from a game port branch
Game-independent fixes from that branch for GPUs other than NVIDIA, and for Proton.
- Non-NVIDIA GPUs default to Ray Query for indirect lighting under `rtx.raytraceModePreset` Auto (Trace Ray faulted on AMD Windows and crashed RADV pipeline creation).
- The graphics presets select SHARC only on NVIDIA GPUs and ReSTIR GI everywhere else, since the SHARC update is always a ray tracing pipeline. **Temporary:** once the shader binding table alignment fix (crash fixes entry above) is confirmed on AMD, SHARC goes back on for AMD. The line before this selected SHARC on every GPU, Intel included.
- The saved upscaler is kept on GPUs without DLSS (FSR and XeSS no longer reset to TAA-U at startup), and the first-use guide's "Never Show This Again" is saved.
- `remix-dxvk.log` is written when `DXVK_LOG_LEVEL=none` (Proton sets it).
- Device-loss report on non-NVIDIA GPUs: with `VK_AMD_buffer_marker` and `VK_EXT_device_fault`, every GPU profiler zone writes begin and end markers, and a device loss logs `[DeviceFault]` lines (fault description and addresses, passes begun but not finished, last finished passes). NVIDIA devices are created as before.
- Shader prewarm: it runs on AMD too; Remix compute pipelines are created without specialization constants so the context and the prewarm share one instance; identical-SPIR-V variants each compile; NUMOS passes, the Halo Meter auto-exposure pair, the dedicated-sun direct-lighting kernels, the SHARC resolve and flush, the particle kernels, point instancer culling and OMM compaction are prewarmed; settings changed after startup queue their shaders before the first 3D frame, and a frame that needs still-compiling shaders skips ray tracing instead of waiting. A full-screen wait screen covers the startup compiles and holds back game input. Pipelines that compile after the prewarm are logged as `[ShaderCompile] after the startup prewarm`.
- Bridge: falls back to a runtime folder named `trex` when there is no `.trex` (Mod Organizer 2's Root Builder skips dot folders), and the client logs the error, shows a dialog and exits when the server cannot be launched.
- Options: added `rtx.shader.blockUntilPrewarmed` (default **on**: the wait screen is the point of the feature; turning it off lets the game run while shaders compile). Developer menu checkbox "Wait for Shader Compilation at Startup". Not a quality setting, so the presets do not set it.
- Commits: 574ab5e5e, 803958952, e036fd9e7, a2b7b6ed0, 13c4cc984, 764fc8273, 20dd8afd8, c02d51ba3, af698673d, df6c19dbe, 9e0a3ebbf.

### Fix: crash fixes backported from a game port branch (AMD, Intel, bridge, overlays)
Game-independent crash fixes from that branch, picked one commit each. Several of them are why ray tracing features crashed at startup on AMD and Intel GPUs.
- Descriptor pools hold 16384 storage images, 1024 storage texel buffers and 1024 acceleration structures, so ray tracing sets no longer exhaust a pool after two passes; a set a fresh pool refuses stops with an error naming the pass instead of handing a null set to the driver (Intel Arc B580 crash).
- Pipeline creation holds a shared lock on the pipeline cache, and the background save reads the cache data out under an exclusive lock (Intel crash in `vkGetPipelineCacheData` after a settings change).
- The shader binding table buffer is aligned to `shaderGroupBaseAlignment` (the AMD driver reports a 4-byte buffer alignment), and a misaligned table is logged. SER support is recorded before the startup prewarm, so SER pipelines never compile on GPUs without `VK_NV_ray_tracing_invocation_reorder`. Suspected cause of the AMD page fault on the first TraceRay; not yet confirmed by an AMD tester.
- Bridge: the client rejects texture, render target, depth stencil and offscreen surface creates in an unknown format with `D3DERR_INVALIDCALL` (server crash on the game's next `GetSurfaceLevel`).
- Bridge: large surface uploads no longer deadlock the data queue, and commands of any size stream through the data rings (new `Bridge_DataChunk` command; client and server must come from the same build). New offline test `test_bridge_stream`.
- A second, short-lived D3D9 device (an overlay's probe device) no longer destroys the common objects under the game's device; the last D3D9 device destroys them and retires the DXVK device.
- FSR frame generation configures the current proxy swapchain, never a destroyed one.
- An instance keeps its patched material alive until `preserveInstance` reads it.
- Options: none.
- Commits: a3b59a8dc, 9740f1490, 93d4dccf0, 1fcd81de3, 78f44f83e, ecaca7776, 08804f483, 98f66753f, 6c4b61bf0, 0e728e8cf.

### Fixed: particle systems stacked one copy per kept frame
The particle system draws its particles as new geometry every frame, so the draw-call tracker made a new instance every frame and kept each old one in the ray traced scene for `rtx.numFramesToKeepInstances` frames. With a game's value of 60, an emitter stacked up to 60 copies of its particles (about 500k triangles in the D3D9 emitter scenario) and frames took 1-3 s on the GPU until the scenario never finished. Instances of such draws are now collected the first frame they are not drawn, as with the default of 1.
- Measured: D3D9 emitter scenario with `rtx.numFramesToKeepInstances = 60`: from 1-3 s GPU frames (did not finish 720 frames in 10 min) to finishing in normal time.
- Commits: c010cd420.

### Changed: the D3D9 frontend talks to the backend through the scene interface (I4)
Interface step I4 moves the D3D9 frontend's remaining scene, camera, material and geometry calls behind the frontend scene interface, so it no longer names the scene manager, the retained scene, the camera manager or the backend's draw record. Behavior does not change: same images, same log counters, and the API path's records are unchanged. The backend still knows D3D9 (the draw-call record and the D3D9 SDK types leave in I6).
- `SceneInstanceDesc` carries what the D3D9 frontend describes (inline geometry, resolved material, alpha / legacy surface descriptions, asset keys, deforming, sort order); `rtx_frontend_draw_call.h` holds the calls that still take a `DrawCallState` until I6.
- New interface calls: `setSortOrder`, `setMergedPass` / `clearMergedPass`, `applyDrawCamera`, `createMesh` (copy or adopt a frontend's buffers), `freeCameraEnabled`.
- Build check: frontends may include backend headers only through the frontend door, with a shrinking list of pending exceptions.
- Commits: 7eafc90e9, 7ae064c91, 3c928a662.

### Changed: the D3D9 frontend's translator toolkit moved into `src/frontends/translator/` (I3)
Interface step I3 moves the frontend logic a later frontend (fixed-function OpenGL first) can reuse unchanged into the translator toolkit, on neutral records with no D3D9 SDK types; the D3D9 frontend converts its state into them. Behavior does not change: same images, same log counters. The backend still knows D3D9 (steps I4-I6).
- Sky rules (`sky_rules.h`): `skyDrawRasterizes`, `isSkyQuad` and `reprojectSkyToMain`, fed by the Main `CameraQuery`, which gains the double-precision matrices, near / far planes and last setup frame. `RtxContext::reprojectSkyToMain` is deleted.
- Camera classifier (`camera_classifier.h`): `CameraClassifier` and `CameraInputs`.
- Draw keys (`draw_key.h`): the draw record `DrawInputs` (resource ids and versions, range, shader and layout hashes, value hashes) with its object, coarse, inputs and reset keys; the D3D9 frontend fills it from bound state.
- Instance matcher (`instance_matcher.h`): `InstanceMatcher`, which tells apart the objects of one draw key by position, content signature and material (the frontend's position slots).
- Change test (`change_test.h`): `ChangeTest` (repeat / moved / changed from the draw keys and the derived state, re-preparation epochs, the rejection back-off), `ChangeRecord` and the early change test's `EarlyKey`. The early test's self-check stays in the D3D9 frontend, since it compares D3D9-derived state.
- Frame batch (`frame_batch.h`), fog order (`fog_order.h`), decal rank (`decal_rank.h`): what the frontend's draw thread hands its render thread per frame (`FrameBatch`, `Channel`), the frame's fog states in draw order (`FogRecord`, `FogOrder`) and the decal sort order (`DecalRank`).
- Lifetime (`lifetime.h`): `frontendLifetime` builds the lifetime frame from the camera query. The policy stays in the backend's `rtx_translator_lifetime.h`, which the backend's own aging shares, and that header no longer includes the frontend interface.
- Material translator: `MaterialTranslator::translate` takes the resolved render material instead of the scene manager and the draw; the frontend resolves it through the backend until materials are described by key (I4 / I6).
- Not moved: `light_table` (the light table is the backend's `GameLights` since I1) and `trace` (new work, after I4). The policies of `lifetime` and `material_derivation` stay in the backend, which ages and derives with them too.
- Commits: 153f0455d (sky rules), 4037ec387 (camera classifier), 540b6c339 (draw keys), 73af8591a (instance matcher), c19adc552 (change test), 8ded9514a (frame batch, fog order, decal rank), 666801bdb (lifetime), 278bebb42 (material translator), 58cd47a06 (includes).

### Changed: the sky matte / probe and the terrain bake are raster services of the frontend scene interface (I2)
Interface step I2 gives `rtx_frontend_interface.h` a raster service: `frontend::RasterService::replay` runs a frontend's own draw once per pass into targets the backend owns (sky matte, the six sky probe faces, every cascade of every terrain material channel), and returns what the instance needs (`RasterResult`: texture transform, baked material, cascade change). The backend keeps the targets, cascade layout, formats, clears and replacement lookups, and no longer touches D3D9 constant buffers or specialization constants for them; the frontend's callback applies each pass's matrices, jitter and textures to its draw. The rendered image does not change. The backend still knows D3D9 elsewhere (steps I3-I6).
- Sky: the D3D9 frontend prepares its draws itself (the old `RtxContext::prepareGeometryForRT` minus the old path) and replays sky draws through the service; the sky rules moved to the frontend.
- Terrain: the D3D9 frontend bakes terrain draws through the service and forwards the result with the new `SceneInterface::setTextureTransform` / `setResolvedMaterial`.
- Removed (Phase 6 B5): the old D3D9 path's backend code (`RtxContext::commitGeometryToRT*`, `prepareGeometryForRT*`, `tryHandleSky` and its delayed sky submit, `addLights` / `SceneManager::addLight`, the handed-over instance marking).
- Logs: `[D3D9v2] direct` gains `channelPasses=` (terrain bake passes of a channel other than albedo). `[PerfCpu]` loses `d3d9Commit` and the `d3d9.*` fields, and `[PerfD3D9]` loses `commits`, `preserved`, `dynamic` and `rej.*`: their code is gone.
- Scenarios (written, not run): `sky-numos`, `skybox3d`, `terrain-pbr` in `tools/remix_replay/d3d9v2_scenarios.sh`.
- Commits: 9d8b2a196 (raster service), 8c29b7777 (sky), d19af50ea (terrain), ebb92f954 (Phase 6 B5).

## 2026-10-21

### Changed: the D3D9 frontend reaches more of the backend through the frontend scene interface (I1)
Interface step I1 moves backend services the D3D9 frontend called directly behind `rtx_frontend_interface.h`, so the API path and later frontends get the same ones. The rendered image does not change, and the logs only gain `fogStates=`; the backend still knows D3D9 (steps I2-I6).
- Camera query: `CameraQuery` gains the cut, anti-culling and kept-cut state, and `SceneInterface::intersectsFrustum` tests boxes against a view's frustum. Object lifetime (`translator::LifetimeFrame`) is built from it in the frontend.
- Asset use: `SceneInterface::reportAssetUse` (meshes and materials) and `frontend::assetUseWanted()` feed the hash checker.
- Lights: game lights go through `SceneInterface::addGameLights` (GameMatched lifetime); their USD light replacements and aging moved from the D3D9 frontend into the backend (`rtx_game_lights.cpp`).
- Feedback: `SceneInterface::buildInstance` / `takeFeedback` (Accepted, Rejected, Released) and `takeSceneEvents` (scene cleared, mods changed, translation invalid) replace the D3D9 frontend's calls to `RetainedScene::describeAndBuild` / `entryState` and its epoch reads.
- Replacements: the D3D9 frontend describes only the original object with its asset keys; the scene's `buildNow` expands the USD mesh replacement and owns its lights and graph instances.
- Logs: `[D3D9v2] direct` gains `fogStates=` (the fog states of the last frame's `FrameInfo::fog`).
- Tools: `d3d9v2_scenarios.sh` gains the scenarios `fog`, `lights` and `replacement-reject` (written, not run yet).
- Fog: frontends pass the frame's fog list in `FrameInfo::fog` to `SceneInterface::endFrame` / `drawRetainedInstances`; the backend no longer discovers fog from submitted draws.
- Commits: 403a3d7a2 (camera query), 9909889db (asset use), a9cf047d9 (fog), c58c8f57d (lights), dab17038f (feedback), b2549bbd4 (replacements), 391df5418 (scenarios).

### Removed: implicit scene clears on camera cuts and invalid cameras
A camera cut now keeps the scene in every game and resets only temporal history; a frame without a valid camera or without ray tracing no longer clears the scene after `rtx.sceneKeepAliveFrames`. Objects the game stops drawing age out as before, and anti-culling never keeps an object last drawn before a cut, so a level change still frees the old level. A mod change still clears a D3D9 game's scene. D3D9 games already behaved this way by default, and API hosts always did.
- Options: removed `rtx.scene.d3d9CutAsEvent` (default on) and `rtx.sceneKeepAliveFrames` (its clear is gone).
- Logs: a cut logs "Camera cut detected on frame N (scene kept)".
- Commits: in the commit that adds this entry.

### Removed: the D3D9 v2 build flag, kill switch and memo-inline option
D3D9 v2 is the only D3D9 frontend: the `frontend_d3d9_v2` meson option and its old-path stubs are gone, and so is the kill switch `rtx.d3d9v2.direct`. The D3D9 Frontend dev panel now holds the input log and the early change test self-check. `rtx.geometryHashMemoInline` is deleted: it was never measured on its own, and its default (off) path stays.
- Options: removed `rtx.d3d9v2.direct` (default on), `rtx.geometryHashMemoInline` (default off). Kept `rtx.d3d9v2.log` and `rtx.d3d9v2.earlyChangeTestSelfCheckFrames` (the D3D9 scenario suite's R1 check uses it), both now with dev-menu controls.
- Build: removed the meson option `frontend_d3d9_v2`.
- Logs: `[D3D9v2] direct` `resets` loses the `off` count.
- Commits: in the commit that adds this entry.

### Removed: the old D3D9 draw path in the D3D9 frontend
D3D9 draws reach ray tracing only through D3D9 v2: every draw is handed to the scene, updated in place, replayed for a raster service, or dropped. A draw the scene rejects is dropped and counted under `rejected:` (it used to be drawn by the old path, with a fallback replay while the game thread caught up), and the object waits its back-off before the next handover. A rejected terrain object's draws are still baked into the terrain cascades. D3D9 lights always go through the frontend's light translator, and fog is always discovered in the frontend's draw order. The churn back-off (an object that changed within 8 frames of its handover) is gone: such a draw is an update now.
- Options: `rtx.d3d9v2.direct` off now means D3D9 draws are not ray traced (it is removed with the build flag next).
- Logs: `[D3D9v2] direct` loses `fallbackDraws=` and `cameraCheck=`, `terrain: fallbacks=` becomes `rejectedBakes=`; `[D3D9v2] inputs` loses `churnBackoffs=` and gains `dropped=`.
- Tools: `tools/remix_replay/d3d9v2_scenarios.sh` runs each scenario once; its instance-count checks compare with an earlier run's logs (`REF=`), since there is no old-path run any more.
- Commits: in the commit that adds this entry.

### Removed: the D3D9 identity diagnostics
The draw-call tracker's D3D9 identity classifier (`[D3d9Identity]`), the identity trace with its replay export and `remix_replay --identity-trace`, and the tracker creation log in `[D3d9Alpha]` are deleted. They diagnosed why the old D3D9 path re-matched instances, which D3D9 v2 replaces.
- Options: removed `rtx.d3d9Identity.log`, `rtx.d3d9Identity.logTopN`, `rtx.d3d9Identity.traceFrames`, `rtx.trackerCreationLogTopN` (diagnostics, default off or only read with the log).
- API: removed the named export `remixapi_fork_ReplayIdentityTrace` (see `documentation/RemixApiChangelog.md`).
- Logs: `[D3d9Identity]` lines and the `[D3d9Alpha]` `trackerCreated` fields and top-N line are gone.
- Commits: in the commit that adds this entry.

### Removed: the D3D9 v2 step switches
The D3D9 frontend's validation steps are now unconditional: every eligible object is handed to the scene at its first draw, changing draws are updated in place, and the camera, early change test, lights, fog, mesh replacements, material translator and the sky, 3D-skybox, terrain, render-target and unknown-camera services always run. The probation handover (N unchanged frames on the old path first) and the camera-only commits are gone. `rtx.d3d9v2.direct` stays as the kill switch (default on; off = the old D3D9 draw path) until the old path is deleted.
- Options: removed `rtx.d3d9v2.explicitCamera`, `earlyChangeTest`, `firstDrawHandover`, `dynamicGeometry`, `capturedGeometry`, `unordered`, `specialCategories`, `lights`, `frameEvents`, `directReplacements`, `materialTranslator`, `handoverFrames`, `skyService`, `terrain`, `skybox3d`, `renderTargets`, `unknownCamera` (all default on before, except `handoverFrames`). Preset-independent: the defaults were already the only tested set.
- Logs: `[D3D9v2] direct` loses `pending=` and `cameraOnly=`; `[D3D9v2] inputs` loses the `(direct N pending M)` split, `cameraOnly=` and `pendingRepeats=`; `[D3D9v2] notEligible` has the classes `inputs`, `backoff` and `camUnknown` left.
- Commits: in the commit that adds this entry.

### Removed: the switch for explicit API lights
Remix API lights are now always kept as explicit records: a host update is always applied, with no static-light sleep. In every game, D3D9 included, the light buffer upload writes only the changed slots while the light layout is unchanged for three uploads, and the whole buffer otherwise. D3D9 game lights keep the static-light sleep (`updateLightStaticSleep`).
- Options: removed `rtx.scene.explicitLights` (now always on; before, off by default).
- Commits: in the commit that adds this entry.

### Removed: the renderer and material switches measured as wins
The slim shader variants of the G-buffer, direct and indirect passes, compact PSR, the compact and legacy material records with the core-material direct forms, and the per-pass variant tables are code defaults since the P5 flip and are now unconditional. The full shaders stay as the per-frame fallback for frames that need a feature the slim ones leave out. `rtx.sharc.deferredFlush` stays an option until its re-measure.
- Options: removed `rtx.gbuffer.slimVariants`, `rtx.gbuffer.compactPsr`, `rtx.integrateDirect.slimVariants`, `rtx.integrateDirect.coreMaterial`, `rtx.coreMaterial.build`, `rtx.coreMaterial.legacyRecord`, `rtx.integrateIndirect.slimVariants`, `rtx.integrateIndirect.slimAssembly`, `rtx.integrateIndirect.slimNonSharc`, `rtx.shader.variantTables` (all default on before). Preset-independent: same image, pure performance paths. `rtx.shader.slimFallbackWhileCompiling` no longer needs another option.
- Logs: the variant-table mode keys lose their option bits (`slimOption`, `coreOption`); `[GBuffer]` reports `notRayQuery` instead of `optionOff`; `[FrameFeatures]` lines are always written on change.
- Measured: P5 replay gate R5 (code defaults against the explicit group R set) scene A 63.0 dB, scene B 58.5 dB.
- Commits: in the commit that adds this entry.

### Removed: the acceleration-structure switches measured as wins
Static merged-BLAS clusters, their shared opacity micromap buckets, fast-trace settled clusters, the fast-trace TLAS, compact opacity micromaps and the mover back-off are code defaults since the P5 flip and are now unconditional. The non-cluster merged-bucket fill that only ran with clusters off is deleted.
- Options: removed `rtx.accel.staticClusters`, `rtx.accel.clusterMergeOmm`, `rtx.accel.staticClusterQuality`, `rtx.accel.tlasFastTrace`, `rtx.accel.moverBackoff`, `rtx.alphaBake.compactMicromaps` (all default on before). Preset-independent: pure performance paths with the same image.
- Measured: P5 replay gate R5 (code defaults against the explicit group R set) scene A 63.0 dB, scene B 58.5 dB; static clusters were −3 to −4 ms in scene A in game.
- Commits: in the commit that adds this entry.

### Removed: the API-host scene policy switches
The four Remix API host policies validated in P5 are now always on. A camera cut or a frame without a valid camera no longer clears an API host's scene (only temporal history resets). A mod reload keeps an API host's scene and rebuilds only the replacement instances and the direct instances whose assets changed. When options such as texture tagging change, API instances the scene owns re-resolve their categories. `remixapi_AssetKeyEXT` keys are always used for replacement lookups and captures. D3D9 games are unchanged: they keep `rtx.scene.d3d9CutAsEvent`, a mod reload still clears their scene, and they have no API asset keys.
- Options: removed `rtx.scene.noImplicitClears`, `rtx.scene.selectiveModChanges`, `rtx.scene.resolveCategoriesOnOptionChange`, `rtx.scene.assetKeys` (all now always on for API hosts; before, off by default).
- API: the `remixapi_AssetKeyEXT` comment in `remix_c.h` and `docs/RemixApi.md` no longer names the option; see `documentation/RemixApiChangelog.md`.
- Commits: in the commit that adds this entry.

### Removed: the switch for the transient lane
Per-frame Remix API `DrawInstance` calls (skinned actors, effects, the view model) now always become scene-owned instances matched from frame to frame. Draws the lane declines (particles, USD mesh replacements, light conversion) keep the external-draw path. D3D9 games do not use this path.
- Options: removed `rtx.scene.directTransient` (now always on; before, off by default).
- Commits: in the commit that adds this entry.

### Removed: the switch for the lock-free retained command queue
Remix API retained creates, updates and destroys now always go through the scene's lock-free command queue, which the render thread empties once per frame. The path that took the API lock and queued a command-stream lambda per call is deleted.
- Options: removed `rtx.scene.commandQueue` (now always on; before, off by default).
- Commits: in the commit that adds this entry.

### Removed: the unordered and per-frame-service lane switches
The retained scene now always owns retained decals, emissive-blend and blended particle instances, and the instances that need per-frame work (light conversion, particle emitters, non-main cameras, the player model, ray portals, USD mesh replacements). Before, API hosts had this off by default and D3D9 games turned it on. The live re-decision of every entry when the options changed goes with them, and so do the D3D9-only defaults for the scene lanes.
- Options: removed `rtx.scene.directUnordered` and `rtx.scene.directServices` (now always on; before, off by default for API hosts and on by default in D3D9 games).
- Commits: in the commit that adds this entry.

### Removed: the switch for the scene's direct lane
The retained scene now owns every Remix API retained instance from the start, in every game, as P5 validated. Before, API hosts had it off by default and only D3D9 games turned it on. The live take-over and hand-back between the scene and the legacy lane is deleted with the option; it was the scene B live-switch crash path. The legacy lane stays for what the direct lane declines.
- Options: removed `rtx.scene.directRetained` (now always on; before, off by default for API hosts and on by default in D3D9 games).
- Logs: `[PerfCpu] retainedPerFrame` loses `impl:`.
- Commits: in the commit that adds this entry.

### Removed: retained instances v2
The second implementation of Remix API retained instances (`rtx_retained_v2.{h,cpp}`) was off everywhere and competed with the scene's direct lane, which replaces it. It is deleted with its API front end, draw-call tracker listener, instance tags and `[PerfCpu]` counters. The batched create path that every `remixapi_CreateRetainedInstances` call takes stays, renamed `createRetainedInstances`, with its handle counter.
- Options: removed `rtx.retained.useV2`, `rtx.retained.v2HoldSteadyEntries`, `rtx.retained.v2ParallelKeepAlive`, `rtx.retained.v2SelfCheckFrames`, `rtx.retained.v2SelfCheckSample`.
- Logs: `[PerfCpu] retainedPerFrame` loses `awake` and `released`; `impl:` no longer reports `v2`.
- Commits: in the commit that adds this entry.

### Scene: direct-lane instances keep updating until their opacity micromap request is registered
In the scene A replay with `rtx.scene.directInstancerSplit`, direct-lane point instancers almost never asked for a micromap (140 eligible, 2 requested and bound) while legacy-lane ones all did (171 of 171). Request registration reads the instance's update state, which the legacy lane refreshes every frame and the direct lane only for a frame or two after a build or move. `RetainedScene::settle` now stamps a direct-lane instance every frame while `OpacityMicromapManager::waitsForOmmRequest` says a request may still be registered for it, and stops once it is registered or the instance is ineligible.
- Options: none (a correctness fix). `rtx.scene.directInstancerSplit` stays for the re-measure.
- Diagnostics: the `[D3d9Alpha] pointInstancers` line gains `notCandidate` and per-lane `gates` counters (the step of `processOmmCandidates` each point-instancer candidate stopped at).
- Tests: `tools/remix_replay/d3d9v2_scenarios.sh` sets `rtx.shader.enableAsyncCompilation = False` for every scenario (a cold pipeline cache left the first `instancer` run without a ray traced frame), and `instancer` sets `rtx.enableReplacementAssets = True`. Built, not run.
- Numbers: before the fix, direct lane bound=2, requested=2 of users=140; legacy lane bound=171 of 171. After: not measured yet.
- Commits: in the commit that adds this entry.

### D3D9 v2: mesh replacements with point instancers are handed to the scene
D3D9 v2 no longer rejects USD mesh replacements that use point instancers (`rejected: replacement: point instancer`), so they no longer depend on the old D3D9 path, which is to be deleted. The frontend keeps each mesh prim's placements and the retained scene builds the submesh as one point-instanced instance, as `buildReplacementMeshDrawCallState` does. Remix API point instancers stay on the legacy lane until it is explained why they bind fewer opacity micromaps on the direct lane.
- Options: added `rtx.scene.directInstancerSplit` (default off, a diagnostic): builds the point-instanced API submeshes of every second mesh on the direct lane, so one run compares both lanes. `rtx.d3d9v2.directReplacements` (description updated) now covers point instancers.
- Diagnostics: the detailed performance log (`rtx.profile.detailedLogging`) gains a `[D3d9Alpha] pointInstancers` line that splits point-instancer micromap groups, binds, requests, built micromaps and footprint waits by lane (direct and legacy), plus the instances a bake unlinked because they were not updated. It is for measuring why direct-lane point instancers bind fewer micromaps.
- Tests: new testhost scenario `instancer` (alpha-tested crate replaced by a four-placement point instancer) in `tools/remix_replay/d3d9v2_scenarios.sh`. Not run yet.
- Commits: in the commit that adds this entry.

### Prism: selectable shoulder curve and a tone curve chart
Prism gains a second shoulder, Reinhard Piecewise Smooth (identity up to the anchor, then a Reinhard rolloff with a C-infinity join), as an alternative look to the C-Infinity shoulder. The Prism menu also gets a collapsible Tone Curve chart that plots the neutral curve reaching the screen, computed on the CPU by a mirror of the shader's tonal path, so grading and shoulder changes can be judged without a capture.
- Options: added `rtx.tonemap.prism.shoulderFunction` (0 = C-Infinity, the default and the previous look; 1 = Reinhard Piecewise Smooth, which ignores `rtx.tonemap.prism.compression`). A look option, so the graphics presets do not set it.
- Commits: in the commit that adds this entry.

## 2026-10-20

### Steadier VRAM: no level flapping, spare chunks kept, geometry and scene content in small chunks
An eighth heavy-mod test had bounded used memory but driver usage swinging between about 10 and 11 GB with stutters. The level flapped between 1 and 2 every few seconds (the High step from chunk slack was relaxed and raised again every `relaxFrames`), and every switch shrank or grew the micromap and texture budgets; chunks were freed and made again around it. The level now follows driver usage only and relaxes only when its target is lower; the slack rule is removed (draining already runs per chunk class). Periodic empty-chunk release keeps one empty chunk per class and frees at most two per 60 frames, and an emptied draining chunk becomes an ordinary spare. Below level 2, an allocation uses free space in a draining chunk before a new chunk is made. Scene geometry copies get their own chunk class, and scene content, scene geometry and micromaps use 32 MiB chunks, so one long-lived resource pins less memory. `[VramBudget]` counts chunks made and freed per interval.
- Options: `rtx.vramBudget.slackPercent` no longer raises the level; it only sets the per-class draining threshold.
- Commits: in the commit that adds this entry.

### Game textures the game released are let go; post-load baseline in the log
A seventh heavy-mod test showed up to 1077 MiB of images the game had already destroyed still held by Remix: host imports sample the game's image in place, and the import (and its materials) outlive the game's texture. When the game destroys a D3D11 texture Remix imported while other references keep its image alive, the import is now moved to a Remix-owned copy of its mips up to `rtx.vramBudget.releasedImportMaxSize` (256 px), at most 64 per frame, and the game's image is freed; the host's next import or replace brings the full texture back. After each world change (`rtx.skyProvider.worldChangeCount`) settles for 1800 frames, `[VramBaseline]` logs driver usage, allocation, chunk free space and the main categories, compared with the previous snapshot, and every `[VramBudget]` line compares the present with the last snapshot, so loading the same save again after running around shows whether memory came back.
- Options: added `rtx.vramBudget.releasedImportMaxSize` (256; 0 keeps the game's image).
- Commits: in the commit that adds this entry.

### App-texture counters, fewer dedicated allocations, gentler BLAS relocation
A sixth heavy-mod test stuttered near the limit: `[VramBudget]` showed 312-352 vkAllocateMemory calls per interval taking 144-341 ms, up to 35 ms each, from the 4 MiB dedicated threshold, and relocation moved 53-59 BLASes per interval. Dedicated allocations now start at 32 MiB, and relocation moves at most 4 BLASes or 8 MiB per frame. App textures grew from 1.4 to 4.0 GB in a small area, so the `[VramBudget]` line now counts live D3D11 textures (created, destroyed, alive, bytes), live host import tokens and those that hold the last reference on their texture, and images Remix keeps after the game released its texture.
- Commits: in the commit that adds this entry.

### BLASes move out of draining chunks, draining per pool, Elevated from 80%
A fifth heavy-mod test never reached the 25% global slack that started draining, while the acceleration-structure pool held 2.9 GB in 56 chunks with up to 1.95 GB free inside. Each chunk class now drains on its own free-space share (`rtx.vramBudget.slackPercent`) at any level. In-use BLASes whose memory lies in a draining chunk are cloned (`vkCmdCopyAccelerationStructureKHR`, CLONE) into new memory, at most 16 or 32 MiB per frame, and the TLAS instances and batches that held the old address are patched, the same way BLAS compaction swaps a BLAS. The per-mesh ray-tracing copies of vertex and index data (about 1 GB) get their own memory category, scene geometry, and live in the scene content class instead of the acceleration-structure class. Level 1 (Elevated) now starts at 80% of the budget. The `[VramBudget]` line counts relocated BLASes and the vkAllocateMemory calls and time per interval.
- Options: default changed `rtx.vramBudget.elevatedPercent` 90 → 80; `rtx.vramBudget.drainSparseChunks` and `slackPercent` now apply per chunk class at any level.
- OMM pool larger than the OMM budget: the budget counts the micromap bytes in use (1383 of 1536 MiB in that log), and the pool's chunks also hold 560 MiB of free space; draining now covers that pool too.
- API: `usedAccelerationStructureBytes` in the VRAM stats still includes the scene geometry copies.
- Commits: in the commit that adds this entry.

### Memory pools always split by lifetime, large resources dedicated, host level from live usage
A fourth heavy-mod test filled VRAM and most content stopped loading: the host parked about 4000 drawables at host level 2, which only added free space inside chunks (5.2 GB in 147 chunks, none empty). The game's `rtx.conf` still set `rtx.separateAccelStructureMemory = False`, so acceleration-structure data churned in the same chunks as render targets and Remix's buffers. The chunk classes are now always on: acceleration structures, micromaps, scene content (application resources, material textures, replacement geometry) and everything else. Resources of 4 MiB or more outside the acceleration-structure and micromap classes get device memory of their own, which is freed with them, while fewer than half of `maxMemoryAllocationCount` allocations are live. The level reported to the host follows usage minus the free space inside chunks again, so the host keeps its content while the runtime drains chunks.
- Options: removed `rtx.separateAccelStructureMemory` and `rtx.separateMemoryByLifetime` (their behavior is always on).
- API: `remixapi_GetMemoryPressure` `level`, `usageBytes`, `bytesToRelease` and `requestHostRelease` follow usage minus chunk free space, capped by the runtime's level.
- Not done: relocating live resources (upstream DXVK 2.5's defragmenter). It needs resources whose memory can be swapped under their views and descriptors, which DXVK 1.x resources here do not support.
- Commits: in the commit that adds this entry.

### Sparse memory chunks drain, high slack raises the level to High
A third heavy-mod test ran most of the map, then sat at 12.9 of 14.1 GB driver usage with 5.4 GB free inside 158 chunks, none empty, and the level stayed at 1, so the host never released content. When the free space inside chunks is at least 25% of the allocation and usage is above the Elevated threshold, the level is now at least High. At level 1 and above with that much slack, chunks used below 50% are marked draining, sparsest first, as long as the other chunks of their class can hold what they hold: they take no new allocations, so they empty and are freed, and micromaps unused for 600 frames are evicted every 300 frames to bake again elsewhere. A failed allocation now releases every empty chunk and retries before it moves to slower memory or fails. The `[AccelMem] heap` line prints chunks, draining chunks, MiB and free MiB per chunk pool (other, accel, OMM, app).
- Options: added `rtx.vramBudget.slackPercent` (25), `rtx.vramBudget.drainSparseChunks` (default on, against the default-off rule because it is the fix), `rtx.vramBudget.drainOccupancyPercent` (50).
- A crash in that test was in game code: a read through a corrupt pointer at [object+0xB8] (RSI = 0x000B1D4600000009, a non-canonical address), not a failed D3D11 allocation; the runtime log has no allocation failure.
- Commits: in the commit that adds this entry.

### Replaced host textures are released, memory pools by lifetime, host asked at High
A second heavy-mod test still grew allocated memory from 4.2 to 12.45 GB. App textures grew from 1.35 to 5.1 GB: the host replaced 7462 imported textures in place, and each host material kept its own reference to the replaced game image, so the game's released textures stayed alive until the material was destroyed, which the host rarely does. Host materials are now re-pointed at the new texture at the end of the frame, for in-place import replaces, copy-on-write copies and `CreateTexture` replaces. The game's textures and buffers and the micromap cache get their own memory chunks, and device-local chunks are 128 MiB instead of 320 MiB, so chunks empty and return to the driver. The level reported to the host now follows the driver's usage like the runtime's own level (the free space inside chunks is no longer subtracted), and the host is asked to release far content from level 2 (High).
- Options: added `rtx.separateMemoryByLifetime` (default on, against the default-off rule because it is the fix); default changed `rtx.vramBudget.hostSignalLevel` 3 → 2; default changed `dxvk.deviceLocalMemoryChunkSizeMB` 320 → 128.
- API: `remixapi_GetMemoryPressure` `level`, `usageBytes` and `bytesToRelease` follow the driver's usage.
- Log: `[VramBudget]` counts "material texture refs re-pointed".
- Commits: in the commit that adds this entry.

### GPU memory is returned after scene changes and no longer piles up
In a heavily modded game world, DXVK's allocated device memory climbed from 3.5 to 12.2 GB while used memory stayed near 6.3 GB: 5.5 GB sat free inside 96 partly used chunks, none ever emptied, and the VRAM budget subtracted that free space from the driver's usage, so it stayed at level 0 while the driver usage reached 12.5 of 13.7 GB and a save load then failed to recreate the swap chain. Four changes. The allocator now places each allocation best-fit in the fullest chunk that fits and uses free space in chunks of a higher priority class before making a new chunk, so sparse chunks drain and are freed (it was worst-fit in the first chunk, per priority class). Acceleration-structure memory gets its own chunks by default, so BLASes freed at a load empty whole chunks. The budget level now follows the driver's usage; the level reported to the host (and its release request) still follows usage minus the free space inside chunks and never exceeds the runtime's level. A scene change (a `rtx.skyProvider.worldChangeCount` bump, or the instance count falling to 5% of a peak of at least 1000) frees idle pooled BLASes and oversized scratch, evicts micromaps unused for 30 frames, and returns empty chunks for 60 frames. The `[VramBudget]` and `[AccelMem] heap` lines now print app (game and staging) buffers and textures, which were the uncategorized ~4 GB, and a failed swap-chain recreation logs its VkResult and retries once after releasing empty chunks.
- Options: removed `rtx.vramBudget.discountChunkSlack`; default flipped `rtx.separateAccelStructureMemory` → true.
- API: `remixapi_GetMemoryPressure` level is now at most the runtime's own level; `usageBytes` is documented as usage minus free space inside runtime chunks (unchanged figure).
- Not ported: upstream DXVK 2.5's relocating allocator (defragmentation moves live resources). It needs relocatable buffers and images across all of DXVK; game textures can still pin chunks.
- Commits: in the commit that adds this entry.

## 2026-10-17

### Opacity micromap subdivision level from texel density
Every micromap was built at level 8 (16 KiB per 4-state triangle), so the 1536 MiB budget held only about 130k triangles while heavily modded ground scenes have about 3.7M unique alpha-tested triangles. Large meshes, which the bake queue serves last, never got a micromap and every ray hit on them was alpha-tested in the shader, including tree bark that is fully opaque. With the option on, each mesh gets the lowest level at which micro-triangles are at most one opacity texel across on 95% of its texel area (level 3 to `subdivisionLevel`). Unknown micro-triangles are still alpha-tested, so the image does not change. The `[AlphaBake] compact` line now counts micromaps per level, and `[SceneStats] ommTrisCoveragePct` now divides by the triangles of micromap users.
- Options: added `rtx.opacityMicromap.building.adaptiveSubdivision` (default on). It is preset-independent because it trades no quality.
- Measured: in game near the ground (an API host, with and without a heavy mod list), testing showed a large frame-rate gain with the option on; no timing numbers yet.
- Commits: 182ee0252, merged in ae4e9208c; default flipped on in the commit that edits this line.

### Distance haze gets its own world scale
With the haze on World Scale, a World Scale below 1 hazed the game's terrain as if it were 1 / World Scale times as far away, while the clouds over it kept their physical distances. In a game at World Scale 0.25, distant land turned strongly blue under crisp white clouds that looked pasted on. The aerial perspective (near and far field, height fog, lamp glow) now converts distances with its own Haze World Scale, and the clouds keep World Scale.
- Options: added `rtx.atmosphere.hazeWorldScale` (default 1, the game's measured size; Sky > Haze and Sky > Setup > Placement & scale). Set it equal to World Scale for the previous look.
- Commits: NUMOS 696cb24 (submodule bump), this commit.
- Docs: NUMOS `docs/DESIGN.md` "Units and scale", `docs/aerial-perspective-v2.md` 4.1.

### D3D9 v2 is the default D3D9 frontend path
D3D9 games now hand their draws to the scene through D3D9 v2 by default, since the D3D9 synthetic scenario suite passes (102/0) and an A/B in a D3D9 test game favors it. The old D3D9 path stays in the code, and `rtx.d3d9v2.direct = False` in a game's `rtx.conf` returns to it. The D3D9 v2 menu tree keeps only the master switch, and the steps are set in `rtx.conf`.
- Options: default flipped `rtx.d3d9v2.direct`, `materialTranslator`, `directReplacements`, `explicitCamera`, `earlyChangeTest`, `firstDrawHandover`, `dynamicGeometry`, `capturedGeometry`, `unordered`, `frameEvents`, `lights`, `skyService`, `terrain`, `skybox3d`, `renderTargets`, `unknownCamera`, `specialCategories` → true, and `rtx.scene.d3d9CutAsEvent` → true. `rtx.scene.directRetained`, `rtx.scene.directUnordered` and `rtx.scene.directServices` → true in D3D9 games only: a D3D9 device whose draws are ray traced sets them in the default layer. They stay off by default for Remix API hosts. An explicit True or False in `rtx.conf` or the menu wins for both kinds of game. `rtx.d3d9v2.log`, `handoverFrames` (8) and `earlyChangeTestSelfCheckFrames` (0) are unchanged.
- Measured: a D3D9 test game, unpaused A/B, D3D9 v2 116.6 fps against the old path's 107.5.
- Graphics presets: unchanged. These options are a frontend path, not a quality setting.
- Commits: the commit that adds this entry.

### Measured performance wins are the defaults, and the Remix menu is cleaned up
The measured renderer, acceleration and material options (P5 group R) are now code defaults, and their rollout controls left the menu. Diagnostics, self-checks and the not-yet-default paths (D3D9 v2, the scene interface lanes, retained v2, software OMM) moved into collapsed headers under Dev Settings > Developer Options, and game names left the runtime menu. No option was removed: rtx.conf can still set every one.
- Options: default flipped → true: `rtx.accel.staticClusters`, `rtx.accel.clusterMergeOmm`, `rtx.accel.staticClusterQuality`, `rtx.accel.tlasFastTrace`, `rtx.accel.moverBackoff`, `rtx.alphaBake.compactMicromaps`, `rtx.integrateDirect.slimVariants`, `rtx.integrateDirect.coreMaterial`, `rtx.integrateIndirect.slimVariants`, `rtx.integrateIndirect.slimAssembly`, `rtx.integrateIndirect.slimNonSharc`, `rtx.gbuffer.slimVariants`, `rtx.gbuffer.compactPsr`, `rtx.sharc.deferredFlush`, `rtx.coreMaterial.build`, `rtx.coreMaterial.legacyRecord`, `rtx.shader.variantTables`. Preset-independent: none trades quality (same image, frame-feature gated).
- Measured (API-host replays, earlier entries): static clusters −3-4 ms in game; clusterMergeOmm −1.49, direct slim −1.0, LeanCore −0.32 / −0.40, indirect slim −0.32, compactPsr −0.46 / −0.11, staticClusterQuality −0.34, compactMicromaps −0.31, tlasFastTrace −0.29, slimNonSharc −0.29, slimAssembly −0.20, gbuffer slim −0.19, deferredFlush −0.12 ms.
- Not measured on D3D9 games, which get group R for the first time. `rtx.sharc.deferredFlush` still owes its re-measure after the SHaRC port.
- Removed from the menu: a game-named auto-exposure defaults preset button; game names in auto-exposure and tonemapper labels; "[Fork]" and "(Phase 4)" headers.
- Commits: merged in 49aafdd4e.

### Sky lights keep their physical brightness
The sun, moons and lightning from the sky provider lost their sky-light flag whenever the light manager copied them, so the host light calibration (`rtx.hostCalibration.lightsEv`, −9 in one game's config) scaled them as well, and direct sunlight arrived 512× too dark. Since 2026-10-11 (0ce60ca64) the sun only lit the sky and indirect light. `RtLight::copyFrom` now copies the flag.
- Options: none.
- Commits: da5eaef2c.

### Split billboard geometry for an instance that picks up a built micromap
A billboard instance (an unordered blended surface) gets its geometry split into one micromap geometry per quad only when the accel manager routes it as an opacity micromap user. An instance that became a user from a micromap another instance had already built sat in a clean cached bucket and was never routed again, so its geometry stayed whole; a D3D9 v2 scene object that took over such a draw lost the split the old path had. Eligibility now reports such an instance's hash as newly bindable, which rebuilds its bucket once.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: a second pass merges into the first draw's object as on the old path
A second draw of an object in one frame that differs from the first only in its blend or alpha state (an overlay pass, or a blended pass followed by an opaque one) now becomes the scene entry's merged pass: every build updates the entry's instances with it after the first draw, as the old path's second update in the frame does, so the alpha state, instance flags and mask match the old path in either order. Before, a blend-only second pass was skipped, and an opaque pass after a blended one became a second object.
- Options: none.
- Commits: the commit that adds this entry.

### Ray portals stay in the ray traced scene on the preserve path
A portal instance that the preserve path registered a second time in one frame was hidden as a duplicate of itself and stayed hidden, so rays could no longer hit the portal surface. A registration by the instance that already holds the portal index is now ignored.
- Options: none.
- Commits: 3136d4da2.

### D3D9 v2: synthetic scenario fixes
Fixes from the D3D9 v2 synthetic scenario suite (`tools/remix_replay/d3d9v2_scenarios.sh`). Two props drawn from two ranges of one dynamic buffer are no longer merged into one object, so the second one is no longer lost. A second pass of an object that differs from the first only in its blend or alpha state, such as an additive overlay, now merges into the first object as the old path merges it, instead of adding a second instance.
- Options: none.
- Commits: 5d2e5af98 and the commit that adds this entry.

### SCCR shell: no re-frame that would start light rays behind the hit face
A shell HIT in another triangle than the mesh hit keeps the hit's position, and every light ray leaves it along the re-framed normal. The result face's normal now takes the march's orientation instead of being flipped towards the viewer, and the re-frame is refused, so the pixel shades plain SCCR at the hit, when that face points away from the viewer or lies more than 60 degrees from the hit's flat face (`kSccrShellReframeMinCos`). This removes light leaking through one-sided walls along creases, and sky-colored slivers on thin stitch triangles at hard edges. Ported from a game port branch.
- Options: none.

### Option descriptions are user-facing, and RtxOptions.md is generated from the source
The 481 option descriptions the fork added or changed now say what each option does and when to change it, without plan tags, branch names, measurements or history, since tooltips now show them in every build. `RtxOptions.md` is generated by `scripts/gen_rtx_options_md.py` from the `RTX_OPTION` declarations and the NUMOS settings table instead of by running a game, which brings it up to date (removed `rtx.weather.*` preset rows dropped, d3d9v2 and other current options added).
- Options: none added, removed or flipped. Stale descriptions fixed, including `rtx.sharc.allowSpecularPaths` (no roughness test), `rtx.hostImport.shareDefaultTextures` (said default off) and the slim-variant and core-material options. The dev-menu section "Materials (Phase 4)" is now "Core Material Records".
- Commits: a7952462c, 58349632d, 05686caf9, e08b6cff7, d821372fc, and the commit that adds this entry.

### Release builds are the default
`release_build` now defaults to true and `build_tag` to `dev`. Every build keeps local paths out of the binary, installs no PDB, EXP or LIB, and runs the extra SPIR-V optimization pass. Option descriptions stay in every build, so dev-menu tooltips work in release builds too. A release names itself with `-Dbuild_tag="<label>"` (e.g. `Release 1.0.0`), which the log prints at startup. A development build passes `-Drelease_build=false`. Configured build directories keep their stored value: pass `-MesonArgs '-Drelease_build=true'` to `scripts/build.ps1` once to switch one.
- Options: `release_build` default false -> true; `build_tag` default empty -> `dev`.
- Commits: the commit that adds this entry.

### SHaRC and the light BVH are the defaults, and the graphics presets select SHaRC
SHaRC (indirect light) and light BVH sampling are now the code defaults, next to SCCR displacement, which already was; they are the fork's measured choices. Every graphics preset other than Custom selects SHaRC instead of NRC, since SHaRC needs ray queries and 64-bit buffer atomics rather than NVIDIA hardware. NRC stays selectable with the Custom preset.
- Options: default flipped `rtx.integrateIndirectMode` 2 (NRC) → 3 (SHaRC) and `rtx.lightSampling.mode` 0 (RTXDI) → 1 (LightBVH).
- Fallback: at startup, a device without SHaRC's features (64-bit buffer atomics, 16-bit storage, ray queries) switches the indirect mode to ReSTIR GI before the first frame, as an unsupported NRC already did; SHaRC's activation keeps its own fallback.
- Presets: `rtx.integrateIndirectMode` = 3 where SHaRC is supported, otherwise 1 (ReSTIR GI), in Ultra, High, Medium and Low; before, 2 on NVIDIA and 1 elsewhere, unless the mode was already SHaRC. SHaRC tier Ultra / High / Medium / Medium and the NRC tier (where NRC is supported) are unchanged. The light sampling and displacement modes are not preset-driven: they are plain options, so a game's `rtx.conf` sets them.
- Layers unchanged (upstream's rule): preset writes go to the Quality layer for user settings and to the Derived layer otherwise, both above `rtx.conf`, so a preset overrides config values of the settings it drives unless the preset is Custom.
- Measured: light BVH against RTXDI about −3 ms at about 220 lights (scene A), a tie at 90-100 lights (scene B). SHaRC against NRC not measured on this trunk.
- Not in the presets: the measured same-image wins (static clusters, slim variants, compacted PSR and the rest of P5 group R) are preset-independent and become code defaults when the old D3D9 path is removed.
- Commits: a85ec2966, 796f600be, and the commit that adds this entry text.

### FSR frame generation runs on the DLSS-G frame interpolation path
FSR frame generation now takes its per-frame inputs the way DLSS-G does: RtxContext::dispatchFrameInterpolation fills one DxvkFrameInterpolationInfo for either backend, the submission queue hands it to the presenter with that frame's present, and the motion vector and depth queues keep the inputs alive until then. The FSR presenter records the prepare pass on the graphics queue with the DLSS-G command list helper right before the proxy present, so the CS-thread wait, the present counters in the device and the submission queue, and the hand-off state are gone. Behavior is the same; DLSS-G is unchanged.
- Options: none.
- Log: `[FSRFG]` no longer prints `lostPrepares`, `waitTimeouts`, `waitMsAvg` and `waitMsMax`, which can no longer happen; the dev menu drops the same counters.
- Commits: the commit that adds this entry.

### DLSS frame generation resets on camera cuts
DLSS-G was always evaluated with reset off. It now gets the same reset as the upscalers and FSR frame generation.
- Options: none.
- Commits: the commit that adds this entry.

### XeSS: real jitter, exposure and responsive mask
XeSS was told a damped jitter (85 % above 2.5x scaling, 60 % above 6x) while the camera applied the full jitter, and got only 1/P as exposure while its exposure texture was ignored. It now gets the applied jitter, the exposure divided by the pre-exposure, inverted depth when the projection is reversed, and NUMOS's bias mask as its responsive mask, as DLSS and FSR already did. The `[XeSS]` log line (every 600 dispatches) prints the inputs.
- Options: removed `rtx.xess.jitterScale`, `rtx.xess.useOptimizedJitter` and `rtx.xess.scalingJitterDamping` (no menu controls).
- Commits: the commit that adds this entry.

### One texture mip bias for every temporal upscaler
FSR and XeSS added `-log2(ratio)` and `-log2(factor)`, which cancel, so their textures got no negative mip bias and looked blurrier than with DLSS. All temporal upscalers now use DLSS's `log2(render / output) + rtx.upscalingMipBias`.
- Options: none (`rtx.upscalingMipBias` now applies to FSR and XeSS too).
- Commits: the commit that adds this entry.

### FSR frame generation: frames in present order, resets, HUD-less image
FSR frame generation was configured on the CS thread, so the proxy often interpolated with the next frame's inputs and its frame ID, and the present thread switched generation off and on whenever it raced the CS thread (each switch waits for presents, restarts the pacing thread and resets). Camera cuts never reached FFX, view-model frames zeroed the motion vectors, the depth was read as reversed and infinite through an invalid view, the HUD-less image was an fp16 copy that FFX compared against the 8-bit back buffer (dark areas counted as HUD), and the context claimed an HDR, fp16 back buffer. Now each frame is prepared after the previous present and configured right before its own present, resets and gaps reach the interpolation dispatch, and the HUD-less image is a per-frame copy in the back buffer format. The `[FSRFG]` log line (every 600 presents) and the frame generation panel show present, interpolated, repeated and skipped counts, resets, waits and inputs.
- Options: added `rtx.fsrfg.interpolateHud` (default off; for games whose image changes after Remix draws it) and `rtx.fsrfg.debugOverlay` (default off; FFX tear, pacing and reset markers). Both have menu checkboxes under Frame Generation.
- Commits: the commit that adds this entry.

### FSR upscaling: correct depth, HDR and exposure inputs
FSR read Remix's depth as reversed and infinite, through an invalid D32 view of a color image, treated the linear HDR input as LDR, and saw physical radiance with exposure 1. It now gets the depth convention of the game's projection as a color texture, the HDR flag, and the exposure through its pre-exposure value; its inputs also stay in their real layout. The `[FSR]` log line (every 600 dispatches) prints the inputs.
- Options: removed `rtx.fsr.enableHDR` and `rtx.fsr.useAutoExposure` (neither had a menu control; HDR is always on and the exposure comes from Remix).
- Commits: the commit that adds this entry.

## 2026-10-16

### Release build option
A meson option `release_build` (default off) for binaries handed to testers. Option descriptions are compiled out, so the dev-menu tooltips show only the option name and its layers. Option names are unchanged, so every `rtx.conf` still works.
- Paths: `__FILE__` is trimmed to source-relative paths (`/d1trimfile`), the debug directory names only the PDB file (`/PDBALTPATH:%_PDB%`), and the install copies only `d3d9.dll`, not its PDB, EXP and LIB.
- Shaders: every embedded Slang shader gets an extra `spirv-opt -O` pass that also strips debug names (bindings and spec constants preserved), then `spirv-val`. The embedded SPIR-V shrinks from 324 MB to 211 MB. GPU cost not measured yet.
- Build ID: meson option `build_tag` (string, default empty) is printed once at startup as `Build: <id>`, so a tester's log names the build. It works in any build.
- Options: added meson options `release_build` (default false) and `build_tag` (default empty). Normal builds are unchanged.
- Not covered: the NUMOS settings descriptions (a table compiled from the submodule; blank in the menu, but the text stays in the binary), debug view descriptions, ImGui tooltip text, log messages, and the glslang-built upstream DXVK shaders.
- Build: `scripts/build.ps1` takes `-BuildDir` and `-MesonArgs`, so a release build in `_Comp64Rel` sits next to the normal `_Comp64Release`.
- Commits: `f0120317f` (build.ps1), `f4a75dba8` (option, descriptions), `a1e5bd5fa` (paths), `cdb8f2013` (spirv-opt), `40ee8d078` (build tag).

### SCCR displacement mode with shell tracing
A fourth displacement mode, SCCR (Silhouette Curvature-Corrected Cone Relief), ported from a game port branch. It marches relaxed cone maps generated from the height maps at load time, lays the relief on the smooth surface of the vertex normals, keeps its depth in world units and writes depth and motion vectors at the relief point. Shell tracing marches primary and PSR hits through per-triangle prisms across triangle edges, so deep relief stops sliding. Outlines are not carved. `SharedTextureCoord` is now RGBA32F (8 more bytes per render-resolution pixel), so self-shadows reuse the primary march's frame. SCCR is the default mode, with shell tracing on.
- Options: added `rtx.displacement.mode` value 3 (SCCR, now the default); `rtx.displacement.coneSteps`, `binarySteps`, `coneShadowSteps`, `enableStepLod`, `stepLodScale`, `enableStableFrame`, `enableCurvatureCorrection`, `curvatureScale`, `enableWorldUnitDepth`, `referenceWorldUnitsPerUv`, `zeroPlane`, `maxWorldUnitDepthScale`, `indirectShadowSteps`, `indirectShadowFootprintScale`, `enableDepthOffset`; `rtx.displacement.coneMap.*` (enable, quality, maxResolution, generateTexelsPerFrame, bakeNow, bakeTexelsPerFrame, nearRadius, rayStepsPerCandidate, enableDiskCache, cachePath, cacheMaxMB); `rtx.displacement.shell.*` (enable (default on), maxDistance, maxPrisms, maxSteps, foldGuard, shadows, maxShadowPrisms, weldEpsilon, maxMB, buildTrianglesPerFrame). All of them act in SCCR mode only.
- Presets: an SCCR quality level sets the march budgets. Ultra and High: High (the code defaults: shell 128 steps, 32 prisms, 4 shadow prisms, hand-off 2000; cone steps 16, binary steps 5, shadow cone steps 8, indirect shadow steps 2, step LOD scale 1). Medium: 96, 24, 3, 1500; 12, 4, 6, 1, 0.75. Low: 64, 16, 2, 1000; 8, 3, 4, 1, 0.5. Medium and Low are not measured.
- Measured (on that branch, RTX 5080 Laptop): shell tracing about +1.9 ms over plain SCCR in a boulder-heavy view; SCCR with shell tracing about +4 ms over QuadtreePOM. Not measured on this trunk.
- Not ported: SCCR for blended terrain layers (needs that branch's terrain-layers material), real geometry for smooth meshes, and the SCCR cost and A/B test harness of the perf log. Carving in traversal and baking were already removed or parked on that branch.
- Commits: `e272c70e3` (shaders and runtime), `4cb6895c8` (menu, debug view names, presets), `d17e400ac` (docs).
- Docs: [SccrDisplacement.md](../documentation/SccrDisplacement.md)

### D3D9 v2: NPCs that share a mesh no longer swap objects
In a D3D9 test game, NPCs with one mesh and different skins kept taking over each other's scene objects: a draw took the nearest free object slot within `rtx.uniqueObjectDistance`, including the slot of another NPC that had just left the view, and the material only broke exact ties. Each swap rebuilt the object with the other material and gave it the other NPC's history (smear and flicker). Slots now remember their material: a slot of another material is taken only by the same object drawn last frame at nearly the same place, and skinned draws take a slot not drawn last frame only within their bone extent. The `[D3D9v2] inputs` line counts `matchMaterialRejects=` and `skinSwaps=`, and the log has `skin swapped` events.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: rejected baked terrain is no longer missing for a frame or two
When the scene rejected a baked terrain object, nothing drew it until the D3D9 thread heard of the rejection, since its baker material cannot be replayed. Its draws in those frames now go through the old path, bake included.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: skinned draws are decomposed with their own camera
The render thread decomposes fixed-function skinned matrices with the last camera set. Since skipped draws set no camera, for a scene-owned object that could be another camera type's (the view model's), placing the mesh in the wrong space when the cameras' views differ. The frontend now passes the draw's own camera type; the old path is unchanged.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: the player-model backward offset no longer accumulates on scene-owned player models
`rtx.playerModel.backwardOffset` moves every player-model instance back each frame, which is right after the old path re-sets the instance from the draw, but a scene-owned player model that was only stamped kept last frame's offset, so it drifted backwards by the offset every frame. Such an instance is put back at its object's transform before the offset now.
- Options: none (the offset defaults to 0).
- Commits: the commit that adds this entry.

### D3D9 v2: view-space texgen follows the free camera on scene-owned objects
With the free camera on, the old path corrects the texture transform of view-space texgen draws every frame, but objects the scene owns kept the correction of their last handover. Such draws are now updated every frame while the free camera is on, and once after it is switched off.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: mesh replacements with Remix graphs are handed over
Replacements with graphs stayed on the old path, so their objects would vanish once it is removed. A graph instance can now be owned by a scene-owned object instead of a replacement instance: it resolves its mesh and light prims through the retained scene by handle and submesh, so rebuilds are followed, and the frontend creates, keeps and removes the graphs with the object. The old path is unchanged.
- Options: none (`rtx.d3d9v2.directReplacements` now covers graphs).
- Commits: the commit that adds this entry.

### D3D9 v2: stricter pairing of new skinned characters, and a lifecycle log
In a D3D9 test game, skinned meshes still flickered or smeared, mainly when an NPC first appeared. A new skinned draw could take over another scene-owned character of the same material that was drawn in the last two frames anywhere within `rtx.uniqueObjectDistance`, so it could inherit another NPC's history. It now pairs only with one drawn in the previous frame and within the larger bone extent of the two (at least a twentieth of `rtx.uniqueObjectDistance`), the nearest first, and is a new object at once otherwise. With `rtx.d3d9v2.log`, `[D3D9v2] skin` lines (at most 40 per interval) record each skinned object's creation, hold-back, pairing, cancellation, changes and release.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: games with fused world-view or pre-combined matrices are handed over
Draws whose world matrix the render thread rebuilds (`rtx.fusedWorldViewMode`, `rtx.resolvePreCombinedMatrices` with an identity view) always stayed on the old path, so such games would render nothing once it is removed. The frontend now applies the fused modes' fix-up and classifies and sends the camera as for other games, and a pre-combined draw compares its reference camera, so it is updated when the camera moves instead of freezing in the world. The `fusedWorldView` and `preCombined` classes of `[D3D9v2] notEligible` are gone.
- Options: none. Pre-combined draws classify as an unknown camera, so they also need `rtx.d3d9v2.unknownCamera`.
- Commits: the commit that adds this entry.

### D3D9 v2: a full buffer table rejects new objects cleanly
The old path drops a draw when the bindless buffer table is full; D3D9 v2 built scene objects without that check. A D3D9 object the scene would build into a full table is now rejected the same way, with the same one-time log line.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: a replaced fog stays discovered when the game's fog changes often
D3D9 v2 keeps one draw per fog state to build fog replacement materials and cleared all of them once 256 states were kept, so in a game whose fog animates, a replaced fog drawn only by objects the scene owns (whose draws are skipped) could lose its medium, and the underwater medium flickered off. Only fog draws no scene-owned object uses are dropped now.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: draws with an ignored replacement material are owned by the scene
A draw whose replacement material is ignored by a mod was rejected by the scene and handed back to the old path every few dozen frames, which drew nothing for it anyway. The scene now owns such a draw with no instance, so it is skipped like any other unchanged draw and no longer shows in the `rejected:` counts.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: terrain textures with terrain baking off are plain draws
Draws with terrain textures were always treated as terrain-bake draws, also with terrain baking off (as some games have it): without `rtx.d3d9v2.terrain` they stayed on the old path, and with it they were replayed every frame for a bake that never ran and were never skipped. With baking off they are now handed over and skipped like any other draw, as the old path draws them as plain draws.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: objects updated while moving are not frozen by anti-culling
An object the scene owns that was updated in place while it moved (an animated or rolling object whose geometry also changed) did not count as moving, so when it left the view, anti-culling could keep it frozen mid-motion in reflections and shadows. Such an update now counts as a move, as on the old path.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: the 3D skybox is handed over as soon as there is a main camera
With `rtx.d3d9v2.skybox3d`, a 3D-skybox draw seen before the first main camera (at game start, or after the camera was invalid) was rejected and backed off for 64 frames or more, during which only the old path could draw it. It is now tried again at its next draw, so the scene owns it from the first frame with a main camera. The `[D3D9v2] direct` line counts `skyboxRetries=`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: vertex shaders that sample textures are captured every frame
A vertex-captured draw whose shader samples a texture can change shape while every input D3D9 v2 compares stays the same (a render target the GPU writes keeps its image and hash), so the scene's copy could freeze while the camera stood still. Such draws are now prepared, captured and updated every frame, as on the old path.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: fused and pre-combined matrix draws are counted by name
Draws that stay on the old path because the render thread rebuilds their world matrix from the camera (`rtx.fusedWorldViewMode`, `rtx.resolvePreCombinedMatrices` with an identity view) were counted under the generic `inputs` class of the `[D3D9v2] notEligible` line, and not at all in fused modes. They now have their own classes, `fusedWorldView` and `preCombined`. Handing them over is planned (E3).
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: mesh replacements of captured draws and with particle systems are owned by the scene
With `rtx.d3d9v2.directReplacements`, replacements of vertex-captured draws, and replacement prims with particle systems, particle materials or portal materials, stayed on the old path, so a captured character with a replacement model would have been dropped once the old path is gone. Replacements of captured draws are now handed to the scene (with `rtx.d3d9v2.capturedGeometry`), and with `rtx.d3d9v2.specialCategories` the scene spawns a replacement prim's particle system and stamps its portals, as it does for plain draws. Replacements with graphs or point instancers still stay on the old path.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: a device Reset no longer rebuilds the scene
After a D3D9 Reset (a fullscreen alt-tab, a resolution change) a game creates its default-pool buffers again, so every object the scene owned looked new: a mass rebuild, and the old copies stayed for a while, doubling blended objects. With `rtx.d3d9v2.dynamicGeometry`, a draw after a Reset that matches a scene object's draw apart from its buffers now takes that object over, and the scene keeps its copy when the geometry and world matrix are the same. The `[D3D9v2] inputs` line counts `resetPairs=`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: no anti-culling in games without a view matrix
Objects the scene owned were kept by anti-culling whenever the main camera was valid, also in games that never set a view matrix, where the frustum test means nothing and unseen objects stayed forever. The scene's D3D9 objects and lights now follow the same rule as the old path: anti-culling only while the game sets a view matrix.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: skinned characters keep their identity through ties and draw changes
Skinned characters could still flicker and smear: several characters of one model whose first bone sat at the same place were told apart only by draw order, and a character whose draw moved to other buffers or another key (as a ragdoll switch can do) became a new object, with its history reset and the old copy left for a frame. Characters are now placed by the centroid of the bones they use, ties go by content, and a new skinned draw that matches a nearby character of the same material that was not drawn this frame takes that character over after one frame, keeping its scene object and history. The `[D3D9v2] inputs` line counts `skinPairs=` (taken over / held back).
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: draws are matched only to nearby objects, and ties go by content
With `rtx.d3d9v2.direct`, a draw that found no object of its mesh nearby took any free one, however far away, and was refit with that object's history for a frame, and draws at the same place (identity world matrices, particle batches, characters whose first bone is at the origin) were told apart only by draw order. A draw now takes an object of its mesh only within `rtx.uniqueObjectDistance`, as the old path's spatial match does, otherwise a new one; draws at equal distance prefer the object with the same textures, material and counts; and an object that was not drawn for a few frames keeps its place, so it finds its own object again when it comes back into view.
- Options: none (the existing `rtx.uniqueObjectDistance` now also applies to D3D9 v2).
- Commits: the commit that adds this entry.

### D3D9 v2: a mesh drawn twice in a frame is one scene object
When a game drew the same mesh twice in one frame with the same inputs, world matrix and camera, D3D9 v2 made a second scene object at the same place, which doubled its blending, any-hit and micromap work. The repeated draw is now the first draw's object, as the old path merges it into one instance. The `[D3D9v2] inputs` line counts these as `duplicates=`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: object picking finds scene-owned objects
Objects the scene owns kept the draw-call ID of the frame they were built in as their object-picking value, so objects built in different frames, and this frame's old-path draws, could share a value: a click in the dev menu picked the wrong object or none, and the wrong texture hash could be tagged. Each scene-owned D3D9 object now has its own picking value for its lifetime, kept apart from the old path's per-frame draw IDs.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: option edits and texture tagging reach the scene's objects
Objects the scene owns kept their translation when a texture was tagged in the dev menu or an option that affects instances changed, so tagging did nothing until the object changed for another reason. Options read while such an object is translated and built are now tagged as invalidating draw-call translation, as on the old path, and a change of one updates every scene-owned object in place at its next draw instead of handing them all back to the old path. Tagged textures change the draw's categories, which the repeat test now compares. The `[D3D9v2] direct` line counts `reprepares=`, the `[D3D9v2] inputs` line `reprepared=`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: objects reclassified as sky, world or view model are rebuilt
A draw of an object the scene owns was a repeat when its D3D9 inputs were unchanged, even when sky auto-detection, the draw-call-ID sky rule or camera classification now put it in another category or camera, so a world object detected as sky (or the reverse) kept its old classification. The categories and camera type are now part of the repeat test, and the early change test also checks the camera type and the sky heuristic before it skips a draw, so such a draw is updated in place. The `[D3D9v2] inputs` line counts these as `derivedChanges`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: identical props that change draw order keep their own objects
With `rtx.d3d9v2.direct`, draws of one mesh with a world matrix (several identical barrels, crates or other props) were told apart only by draw order, so when the game drew them in another order, as it does when a prop rolls or the camera moves, each took another prop's scene object: both were moved across to the other's place, with motion vectors spanning the distance, which made rolling physics props flicker and smear. Each such draw, in the early change test and in the full comparison, now takes last frame's object of that mesh nearest to its world position, as skinned and dynamic draws already do.
### Bridge: no garbage frame after alt-tab back into a fullscreen game
A game that keeps drawing without presenting while it is alt-tabbed out piled every unpresented frame into one Remix frame, up to 1.4 million draws over 39 seconds, which the first present after the return then path-traced as a frame of white and black blocks. While the window is inactive or minimized, the D3D9 thread now ends each unpresented frame at the first scene past the last presented frame's scene count, until the first present after the window is active again, so the return frame holds one frame of draws.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: skinned characters that change draw order keep their own history
With `rtx.d3d9v2.dynamicGeometry`, fixed-function skinned draws of one model (two characters of the same mesh) were told apart only by draw order, so when they swapped order they swapped scene objects and were refit with each other's history, which gave wrong motion vectors and flicker. Each skinned draw now takes last frame's object of that mesh whose first bone was nearest to its own, as dynamic draws already do.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: a skinned draw changes only when its own bones change
With `rtx.d3d9v2.dynamicGeometry`, a fixed-function skinned draw was compared by every bone matrix set so far in the session, so a character standing still was updated in place whenever another model's bones moved. Only the bones the draw's blend indices use are compared now.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: in-place updates that change nothing are not rebuilt
With `rtx.d3d9v2.dynamicGeometry`, an object updated in place was snapshotted and built again even when its geometry, bones, materials, transforms, categories, camera and fog were the same as the scene's copy. Such an update now leaves the scene's copy as it is and only counts the object as seen. The `[D3D9v2] direct` log line counts these as `unchangedUpdates`.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: unchanged draws from refilled index rings are skipped
With `rtx.d3d9v2.dynamicGeometry`, draws whose index buffer is dynamic or refilled every frame (some games rebuild their world batches this way) were compared by the buffer's version, which changes at every refill, so about 385 draws a frame were updated in place although their geometry had not changed, roughly doubling the CS thread's time. Such draws are now compared by the content of the index range they draw, so an unchanged batch is a repeat and the early change test can skip it, and a batch whose indices or count change is still updated in place under its object.
- Options: none.
- Commits: the commit that adds this entry.

### Bridge: alt-tab no longer ends the frame from the window thread
Under the bridge, minimizing or deactivating the game window ended the Remix frame on the bridge's message-channel thread while the D3D9 thread could still be inside a draw, so both threads changed the D3D9 v2 frontend's per-frame maps at once, a cause of crashes after alt-tab. The window message now only requests the end of the frame, and the D3D9 thread carries it out at the next present, `BeginScene` or `Reset`, once the frame has a draw.
- Options: none.
- Commits: the commit that adds this entry.

### Freed instances leave the view-model and player-model lists
An instance updated as a view-model or player-model instance and then collected in the same frame stayed in the instance manager's candidate lists, which are read after garbage collection, so the view-model pass wrote to freed memory. This can happen when a retained scene build fails after updating some of its instances, for example under D3D9 v2, and is a candidate cause of the heap corruption seen after repeated alt-tabs. Freed instances are now removed from both lists.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: dynamic objects that change draw order keep their own history
With `rtx.d3d9v2.dynamicGeometry`, dynamic draws of one coarse key (same shaders, layout and material) were told apart only by draw order, so two such objects that swapped order swapped scene objects and were refit with each other's history, which gave wrong motion vectors. Each draw now takes last frame's object of that key whose world position is nearest to its own, and draw order decides only between equal distances, for example when the draws have identity world matrices.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: draws from dynamic index buffers and refilled rings keep their object
With `rtx.d3d9v2.dynamicGeometry`, only `D3DUSAGE_DYNAMIC` vertex buffers marked a draw as a dynamic source, so draws from a dynamic index buffer, or from a buffer refilled with `D3DLOCK_DISCARD`, got a new identity whenever their range moved: in one D3D9 game about 13 objects were created and 13 aged out per frame, with TLAS and BLAS churn to match. Dynamic index buffers and buffers discarded more than once now count as dynamic sources, so their draws keep one object and are updated in place. The `[D3D9v2] inputs` `newObject` / `repeat` counts now use the same key as the handover decision.
- Options: none.
- Commits: the commit that adds this entry.

### D3D9 v2: updated objects keep their geometry and motion history
With `rtx.d3d9v2.dynamicGeometry`, an object updated in place (CPU-written vertices, flexed faces, skinned or vertex-captured meshes) was keyed by its full vertex-data hash, so every update built a new geometry and BLAS with no previous positions, and such meshes flickered and had unstable motion vectors. Their geometry is now keyed by the vertex layout under the owning object, so an update refits it with history, and a topology change rebuilds it in place.
- Options: none.
- Commits: the commit that adds this entry.

### Retained scene: no duplicate services or settle entries
With `rtx.scene.directServices`, every rebuild of a direct entry pushed new per-frame services for the instances it reuses, so objects updated every frame (view models, light-converted and particle objects under D3D9 v2) ran their effect light, particle spawn and stamp once more each frame and the CS thread slowed down over time (14 to 26 ms in a D3D9 test game). Only the services of an entry's latest build run now, and the settle list drops duplicate instances.
- Options: none.
- Commits: the commit that adds this entry.

### Frontend scene interface (I0): the API path goes through it
New `rtx_frontend_interface.h` is the API-neutral door to the scene: `SceneInstanceDesc`, `PreparedInstance` (made on the calling thread by `prepareInstance`), and `SceneInterface`, whose instance, retained-instance, camera and frame commands and camera / frame-index queries forward to the existing internals. The Remix API's `DrawInstance`, retained create / update / destroy / draw (all three transports) and `SetupCamera` now call through it, and `toDrawCallState` is the one place an interface description becomes a `DrawCallState`. No behavior or performance change is intended: the same records are built on the same threads. The redundant `SceneManager::retainedV2Describe / SetTransform / SetVisible / Destroy` routers are deleted.
- Options: none.
- Commits: the commit that adds this entry.

### Direct lighting: the shadow / shade split is unconditional for the Lean levels
The Lean, LeanCore and LeanLegacy levels of the direct pass now always run as a shade kernel and a trace kernel over a per-pixel record, slimmed from 92 B to 48 B (three uint4 planes with fp16 radiance), which turned the scene A loss into a gain. The six single-kernel Lean variants are deleted; Full, NoSss, deferred NRC setup and validate keep the single kernel. The record buffer (about 83 MiB at 1707x1067) is allocated while a Lean level is in use. A pure performance change, so it is preset-independent.
- Options: removed `rtx.integrateDirect.splitShadow` (now always on for the Lean levels).
- Measured: direct pass, on − off, in-run A/B at a 1500 MHz lock: scene A −0.61 / −0.30 ms, scene B −1.71 / −2.13 ms (the 92 B record: scene A +0.32, scene B −0.78). Image 56.9 dB (scene A) / 52.9 dB (scene B); scene B's own run-to-run floor is 53.7 dB, the mean luminance change is 0.004 %, and the difference is unstructured speckle.
- Commits: 3c9d4f6f6 and the commit that adds this entry.

### Tried and removed
Built, measured and deleted under the strip rule (Phase 6 group C). All were default off.
- G-buffer G3 write diet, `rtx.gbuffer.writeDiet`: +0.07 ms, no gain (image 55.0 dB). Its push field `writeDietFlags` and the `GBUFFER_WRITE_DIET_*` bits are gone; `AccelManager::isUnorderedTlasEmpty` stays for the frame feature mask (C1, the commit that adds this line).
- TLAS partial instance upload, `rtx.accel.partialInstanceUpload`: +0.06 ms, neutral. The instance buffer is written whole every frame (C2, the commit that adds this line).
- Merged-bucket compaction, `rtx.mergedBucketCompactionRatio` and its `[AccelCompact]` log: superseded by static clusters (`rtx.accel.staticClusters`), and the P5 R1 gate already ran it at 0. A config or `--set` that still sets it is ignored (C2, the commit that adds this line).
- Resolver opacity-first pass-through, `rtx.resolveOpacityFirst`, and particle zero-albedo lighting skip, `rtx.particleSkipZeroAlbedoLighting`: no gain in a D3D9 A/B. Their `RaytraceArgs` fields and `D3d9Alpha::setRaytraceArgs` are gone (C3, the commit that adds this line).

## 2026-10-15

### Explicit-lights incremental upload no longer flickers
With `rtx.scene.explicitLights`, a light that changed just before a frame that skipped light preparation was written to only one of the two light buffers, so it alternated between two states every frame and added noise to RTXDI, the NEE cache and the denoiser. Changed slots are now tracked per light upload instead of per frame, and the change check no longer sees uninitialized padding bytes as changes.
- Options: none.
- Commits: the commit that adds this entry.

### SceneCheck false positives fixed
The retained scene self-check (`rtx.scene.selfCheckFrames`) reported particle emitters hidden by their particle system's `hideEmitter` and USD-replaced entries as mismatches, and rebuilt and redrew them at every check. It now expects the emitter hide, resolved the same way the particle service resolves it, and skips replaced entries, whose prims are not the mesh's submeshes. This removes the needless rebuilds and clears the two open R4 testhost mismatches (`--particles`, `--usd-mod`).
- Options: none.
- Commits: the commit that adds this entry.

### Deferred unordered particle resolve always on (G6a)
Primary Rays now always skip their per-segment unordered particle walk where the deferred decal kernel can resolve the particles once per pixel instead. It won the G6 gate and is a pure performance win, so it is preset-independent.
- Options: removed `rtx.gbuffer.deferUnorderedParticles` (its path is unconditional). It still acts only at a slim G-buffer level (`rtx.gbuffer.slimVariants`), with RayQuery, WBOIT and PSR Prepare.
- Measured: scene A −1.12 ms, scene B −0.46 ms. Image 54.5 / 52.3 dB.
- Commits: the commit that adds this entry.

### OMM touch for per-geometry BLASes deleted
The per-geometry OMM touch lost the P5 R2b gate, so it is deleted under the strip rule. The merged-bucket touch (`rtx.opacityMicromap.cache.keepMergedBlasMicromapsInUse`) stays.
- Options: removed `rtx.opacityMicromap.cache.touchBoundPerGeometry` (default was off).
- Measured: no image gain (51.8 / 45.4 dB), scene B +2.50 ms.
- Commits: the commit that adds this entry.

### Reduced froxel cache while volumetrics are off
With `rtx.volumetrics.enable` off the froxel radiance cache was skipped, which left its surface consumers (opacity-lit particles, the decal/PSR diffuse approximation, the stochastic alpha blend fallback and dust) without cache light. A reduced cache now keeps them lit in every indirect mode at a fraction of the full cost.
- Options: added `rtx.volumetrics.consumerCacheQuality` (0 Off, 1 Low, 2 Medium, 3 High, 4 Full; default Medium). Low divides the grid by 4 in x/y and 2 in depth, Medium by 2 and 2, High by 2 and 1. Removed `rtx.volumetrics.keepRadianceCacheWhenDisabled`; its behavior is the Full entry.
- Behavior change: with volumetrics off the cache now costs a reduced pass by default instead of nothing. Set the option to Off for the old zero-cost behavior.
- Presets: Ultra sets High, High sets Medium, Medium sets Low, Low sets Low. Custom keeps the user's value (default Medium).
- UI: the froxel cache quality control shows the quality level buttons while volumetrics are on and this dropdown while they are off (Froxel Radiance Cache in the developer menu, RTX Volumetrics Settings in the user menu).
- Performance: not measured yet.
- Commits: the commit that adds this entry, ported from `7107fce05`, `1ef6c8d57` and `1a3fa43dd` (`7f4718f60`, `ef0c88c78`, `13a57492e` on `rebased-9-19`).

### View model stale previous positions gate
View model instances are never static, so on a frame where their skinned geometry was not updated they computed motion vectors from positions two updates old. The new option drops the previous-position buffer on such frames.
- Options: added `rtx.viewModel.gatePreviousPositions` (default off), with a "Gate Stale Previous Positions" checkbox in the View Model section of the setup menu.
- Presets: preset-independent. It is a correctness fix for motion vectors, not a quality or performance trade-off.
- Commits: the commit that adds this entry, ported from a test branch.

### Render Alpha Tested / Blended toggles work for Remix API hosts
`rtx.enableAlphaTest` and `rtx.enableAlphaBlend` only skipped D3D9 draws, so they did nothing for API hosts. Instances that are alpha tested or blended are now hidden while the matching option is off, on every API lane (full submit, preserve, retained scene, retained v2, transient).
- Options: none added or removed. Both options now invalidate draw-call translation for a frame when they change. Defaults unchanged (on).
- Presets: not preset-driven. These are debug toggles, not quality settings.
- Commits: the commit that adds this entry, ported from a test branch.

### build.ps1: job cap, VS 18 first, toolchain mismatch check
`scripts/build.ps1` caps ninja at 4 jobs, because an uncapped build on a many-core machine runs `cl.exe` out of PCH memory (C3859 / C1076) or crashes `slangc` silently. It now prefers VS 18 (Build Tools included) over VS 2019 / 2022 and stops with a request for `-Clean` when the build dir was configured with another toolchain, instead of failing with C1853 and leaving a stale `d3d9.dll`. It also finds a `pip install --user` meson that is not on `PATH`, and warns when `d3d9.dll` was not relinked.
- Options: added `-Jobs` (default 4).
- Commits: the commit that adds this entry (`git log -1 -- scripts/build.ps1`).

### Repository rules: touchpoints retired, AGENTS.md is the rules file
The fork-touchpoint system is retired, because a hard fork that never rebases gains nothing from it. `AGENTS.md` holds every rule: upstream's comment and style rules, an entry in this file per major change, graphics-preset wiring for new quality options, game-neutral ImGui labels and a monthly upstream review.
- Removed: `scripts/audit-fork-touchpoints.sh` and the duplicate `.agents/skills/build-remix` skill. `fork-touchpoints.md` is retired with it.
- Commits: 724e5e97a.
- Docs: [AGENTS.md](../AGENTS.md), [upstream-sync.md](upstream-sync.md)

### SHaRC SDK consumed as an unmodified submodule
The vendored, modified SHaRC 1.8.3 headers are replaced by the `submodules/sharc` git submodule at NVIDIA's own pin (v1.8.3), as upstream dxvk-remix does it, so the SDK files stay byte-for-byte NVIDIA's and the fork follows the SDK's license. Ray portal space moves out of the SDK: each portal space gets its own band of 128 levels through the SDK's `levelBias` parameter.
- Every existing checkout needs `git submodule update --init submodules/sharc` once.
- ThirdPartyLicenses.txt gains a SHARC section with the SDK's license.
- Commits: 90da7c67f.

### New trunk branch
A new trunk branch succeeds the previous one, and each game port gets a long-lived line of its own.
- Commits: 394633322.
- Docs: [BRANCHING.md](BRANCHING.md)

### NUMOS: no air column under water, aureole and interior fixes
With the camera under water, the composite no longer lays the above-water aerial perspective over the dark underwater view. NUMOS bumps (to 903e46d): the sun and moon aureole comes from the cloud march (no outline at the cloud's exit contour or in backlit cumulus), and froxels entering the view no longer draw a bright veil along the screen edge in dark interiors.
- Commits: 2775d53c3, d9a550a4c, 66b984c61 (merged in b8535bd01).

## 2026-10-14

### Fix: retained scene crashed on freed instances
`RetainedScene::onInstanceFreed` removed a freed instance from its settle, OMM-pending and billboard lists only when it belonged to a live retained entry, so `settle()` could run on freed memory (scene A replay crashed in 2 of 3 runs). All four lists, the service list included, are now scrubbed first. Built; the 3x scene A rerun that confirms it is still owed.
- Also: `tools/dbgrun/dbgrun.py`, a minimal crash catcher that writes a minidump and prints symbolized stacks (d9ffb375b).
- Commits: d3f66af84.

### Branch naming standard
New branches are named `<type>/<YYYYMMDD>-<topic>`; the type states the lifetime, and merged branches are deleted. Parking and deployed state use tags.
- Commits: 7329c0a63.
- Docs: [BRANCHING.md](BRANCHING.md)

## 2026-10-13

### SHaRC: upstream fixes and cache resampling kept, options removed
From the comparison with upstream's SHaRC integration: the launch roughness is now set at path start (upstream's fix), every continuation lobe sets the diffuse-arrival flag (our own bug), and update paths stop at a cell with data and take its radiance (SDK cache resampling). All three are unconditional. This changes the image of every SHaRC game, D3D9 games included.
- Options: added and then removed `rtx.sharc.launchRoughnessFix`, `rtx.sharc.arrivalLobeFix`, `rtx.sharc.cacheResampling` (now always on).
- Measured: launch roughness fix scene A −1.15 ms, scene B −0.48 ms, image 55.4 / 50.5 dB (visually identical). Cache resampling scene A −0.50 ms, scene B −0.15 ms. Arrival-lobe fix perf-neutral (kept as a correctness fix).
- Commits: bd59552f1, 1dcd70c78.

### SHaRC: upstream query eligibility
SHaRC queries use upstream's eligibility rules: looser material eligibility, roughness floor and minimum sample count, and path-accumulated roughness for the footprint test. Changes the image of every SHaRC game.
- Options: added and then removed `rtx.sharc.relaxMaterialEligibility`, `relaxRoughnessFloor`, `relaxMinSampleCount`, `pathRoughnessFootprint` (now always on); removed `rtx.sharc.minRoughness` (dead; its `rtx.conf` line is ignored).
- Measured: all four together, scene A −2.46 ms (indirect −1.64 ms); the scene B combined run was disturbed by outside GPU load (indirect −0.92 ms) and its re-check is not extracted yet. Images 54.4 / 51.6 dB.
- Commits: bd59552f1, 9edf8fcf1.

### SHaRC update via TraceRay + SER by default
Where its preconditions hold (SER available, `rtx.sharc.deferredFlush` on, no portals, no OMM 2-state), the SHaRC cache update traces with TraceRay and shader execution reordering instead of inline ray queries; the update rays are the least coherent in the frame. The ray-query update stays as the fallback.
- Options: added and then removed `rtx.sharc.updateSer` (now the default where it applies).
- Measured: scene A −0.45 ms, scene B −0.17 ms.
- Commits: d7291ce41, 1dcd70c78.

### Fix: SHaRC primary-vertex deposit built the cache up too bright
With `rtx.sharc.updatePrimaryVertex` (default on), the primary vertex deposited its specular lobe and the continuation of specular / opacity lobes into view-independent cells. Since cache resampling became unconditional, update paths read those cells back and the cache built up past the correct brightness. The deposit now carries diffuse direct light only. Built, not yet measured.
- Commits: 6b576579a.

### Light BVH select: root reuse and slim select variants
The select pass skips the distant-light loop when the dedicated sun sample excludes distant lights and evaluates the root's two children once per pixel (bit-identical). Slim select variants compile out light types the frame doesn't use and the subsurface receiver, chosen from the frame features.
- Options: added and then removed `rtx.lightSampling.bvhSelectReuse` (now always on) and `rtx.lightSampling.bvhSelectSlim` (now the default).
- Measured: reuse scene A −0.17 ms, scene B −0.05 ms, bit-identical. Slim select: LightBVHSelect −0.14 ms scene A / −0.21 ms scene B, image 53.7 / 52.3 dB (floating-point level).
- Commits: 3e0780fb1, 06b65fdbd.

### Direct lighting shadow/shade split (default off, awaiting decision)
On Lean-level frames the direct pass can run as two compute kernels: shade writes a per-pixel record (92 B/pixel, allocated only while on), trace casts the visibility rays and accumulates in the original order.
- Options: added `rtx.integrateDirect.splitShadow` (default off, awaiting a decision: scene-dependent).
- Measured: scene B −0.77 ms; scene A about +0.25-0.3 ms (clean rerun). Image 56.5 / 53.0 dB.
- Commits: a2e426ebb.

### G-buffer: deferred unordered particles (measured win, not yet the default)
The primary kernel skips its per-segment particle walk; the deferred decal kernel walks the particles once per pixel and patches radiance, attenuation, bias mask and atmosphere foreground before decal blending. Acts only on non-Full slim levels (`rtx.gbuffer.slimVariants`).
- Options: added `rtx.gbuffer.deferUnorderedParticles` (default off). It passed the G6 gate and is to become the default with the option removed; not done yet.
- Measured: scene A −1.12 ms (GBufferPrimaryRays −1.04, GBufferDecals +0.45), scene B −0.46 ms. Image 54.5 / 52.3 dB.
- Commits: 928f64351.

### OMM touch for per-geometry BLASes (lost, to be deleted)
Also touches the OMMs held by per-geometry BLASes so that LRU eviction stops depending on rebuild timing (a suspected cause of the P5 image gap).
- Options: added `rtx.opacityMicromap.cache.touchBoundPerGeometry` (default off; lost, to be deleted under the strip rule).
- Measured (P5 gate R2b, 2026-10-14): no image gain (51.8 / 45.4 dB), scene B +2.50 ms.
- Commits: 724847b16.

### Fix: static clusters built every copy of a shared mesh at one transform
With `rtx.accel.staticClusters`, each instance wrote its transform into build data that all instances of the geometry share, so every copy of a small shared mesh was built at one instance's transform: misplaced or invisible props, corrupted normals and black triangles (seen in a D3D9 game). Each instance now patches only its own copies.
- Measured: replay images 52-56 dB after the fix; the A/B numbers of those runs are not extracted yet.
- Commits: f967931c3.

### D3D9 v2 V4: draws with USD mesh replacements handed over (built, not validated)
A repeated, unchanged draw with a mesh replacement goes to the scene's direct lane as its expanded replacement (one submesh per mesh prim). The frontend owns its replacement lights, so only one set of lights exists. Needed for any CPU gain in remastered mods; the accept/release churn fix (R0) is still to do.
- Options: added `rtx.d3d9v2.directReplacements` (default off).
- Commits: 47095e14e.

### D3D9 v2 replacement steps R1-R10 (built, not validated in a game)
D3D9 v2 is to replace the old D3D9 path completely. Each step is a default-off option; all are compiled into a test build but none has run in a game yet.
- R2 camera from the frontend; R1 unchanged draws skip preparation on the D3D9 thread; R4 hand over at the first draw (includes R3, moving objects stay direct); R5 changed objects updated in place (skinned, dynamic and user-pointer draws); R6 vertex-captured draws; R7 decals and blended draws with explicit draw order; R8 special categories (view model, portals, water, hair, world UI, ...) plus `[D3D9v2] notEligible` counters; R9 frontend light table; R10 fog in draw order.
- Scene interface additions usable by any host: `ExternalDrawState::deforming`, `ExternalDrawState::sortOrder` and `RetainedScene::setSortOrder`.
- Fix: with `rtx.d3d9v2.direct` on, a skipped draw no longer drops the user clip plane for later draws (453256562).
- Options: added `rtx.d3d9v2.explicitCamera`, `earlyChangeTest`, `earlyChangeTestSelfCheckFrames` (0), `firstDrawHandover`, `dynamicGeometry`, `capturedGeometry`, `unordered`, `specialCategories`, `lights`, `frameEvents` (all default off); removed `rtx.d3d9Identity.stableGraceFrames`, `rtx.d3d9Identity.dynamicTopologyKey`, `rtx.d3d9Identity.dynamicTopologyKeyMergedBlas` (superseded by R5 / R7).
- Commits: 33e328ef2, 16ecac4e3, a28d89cdf, 03f3d6a42, 0a52dd52c, ad6442bd2, 252647f9d, db8cdee1a, 34caf5842, 453256562.

### D3D9 v2 R8b: sky, 3D skybox, terrain, render targets, unknown cameras (built, not validated)
Services that let the classes the old path still owns go to the direct lane: the sky raster service (matte and probe replay), the reprojected 3D skybox, the terrain bake service, raytraced render targets and unknown cameras. New scene commands for any host: `RetainedScene::setTextureTransform` and `setResolvedMaterial`. Structural for Phase 6, no CPU/GPU gain expected.
- Options: added `rtx.d3d9v2.skyService`, `renderTargets`, `unknownCamera`, `skybox3d`, `terrain` (all default off).
- Commits: 7aa98f441, 501c5c088, e4aa1e589, a176968b6.

### Remix Bridge: counters, Present semaphore fix, spin-then-block, async creates
The Present semaphore was created with count 0, so the game and the bridge server ran in lock-step whatever `presentSemaphoreMaxFrames` said; both sides now create it with the configured count. Bridge queues spin briefly, then block on an event instead of busy-waiting. Source games create resources without waiting for the server's answer. Protocol change: deploy the client `d3d9.dll` and `NvRemixBridge.exe` together.
- Options (bridge.conf): added `perfLogIntervalFrames` (default 0, `[PerfBridge]` counters), `ipcSpinMicroseconds` (100); `presentSemaphoreMaxFrames` default 3 → 1 (0 = lock-step); removed `commandBatchingEnabled`, `useShadowMemoryForDynamicBuffers` and the blocking queue.
- Measured (a D3D9 test game through the bridge, same map): server spin 3.7-4.3 → 1.6-1.9 ms/frame; frame time unchanged (lock-step moved to the query `GetData`, fixed by A4).
- Commits: 996e196b0.

### Remix Bridge A4: queries answered without blocking round trips
Event queries are answered on the client from a counter the server publishes; other small queries become non-blocking requests with the result in a shared slot. Also fixes a server crash on a query whose create failed. Protocol change.
- Options (bridge.conf): added `client.asyncQueries` (default on).
- Measured (a D3D9 test game through the bridge): 13.9-15.2 → 9.9-10.4 ms per frame; the game thread is now the limit.
- Commits: eb88c80c1.

### Remix Bridge A3: redundant state setters dropped, setters batched
The client no longer sends a state setter whose value the server's device already holds, and consecutive setters travel as one state packet. Protocol change.
- Options (bridge.conf): added `client.dropRedundantState` (default on, replaces `eliminateRedundantSetterCalls`, removed) and `client.batchState` (default on).
- Measured (a D3D9 test game through the bridge): ~10 → 7.9-8.6 ms per frame; commands per frame ~28,000 → ~4,000-4,400; server work ~4.5 ms.
- Commits: 18068931a, c90848607.

### Fix: bridge RemixApi_CreateTexture and data desync
`RemixApi_CreateTexture` through the bridge misread every field since it was added, which later stopped the server with a misleading "larger than clientChannelMemSize" error (a game through a comp proxy, after about 2 minutes). Client and server now agree on the layout. A server data position that differs from the command's end now stops the bridge with a named error.
- Commits: d22b38e53.

### Software OMM: per-pass resolve skip and traversal loop (parked)
The software OMM resolve skip is split per pass, with the indirect passes behind their own option, and a candidate loop inside ray-query traversal (S3b) is added. On NVIDIA software OMM cannot beat hardware OMM or no OMM; the options stay, default off, for an AMD/Intel test.
- Options: added `rtx.alphaBake.softwareOmmResolveSkipIndirect` (default off) and `rtx.alphaBake.softwareOmmTraversal` (bitmask, default 0).
- Measured (NVIDIA, `softwareOmm=2`): moving the indirect skip behind its own option took scene A from +2.29 to +0.08 ms (the indirect re-trace cost 1.6-1.9 ms against a 0.4 ms G-buffer gain). S3b scene A +0.8 ms, scene B +2.7 ms.
- Commits: 8ba2d5095, 0ca927f3e.

### Measured winners made unconditional
Options whose measured winning setting was already the default are removed and their behavior is unconditional.
- Options: removed `rtx.lockFreeOptionReads`, `rtx.textureCategoryCache`, `rtx.enableGeometryHashMemoization`, `rtx.trackHashUsageOnlyWhenNeeded`, `rtx.cacheShaderBytecodeHash` (all were default on).
- Commits: f34cc3382.

### Tried and removed
Built, measured and deleted (strip rule: git history keeps them).
- Indirect S8 deferred first-bounce NEE shadow rays, `rtx.sharc.deferredNeeShadows`: scene A +0.48 ms, scene B +0.27 ms (f34cc3382).
- Indirect S7 SHaRC query probe-first, `rtx.sharc.queryProbeFirst`: indirect scene A +0.33 ms, scene B +0.54 ms (2d4d5d8b4, deleted in 1dcd70c78).
- SHaRC update as a compute dispatch, `rtx.sharc.updateCompute`: IndirectSharcUpdate +0.65 ms, then +0.08 ms with the deferred flush (2ce3960e3, deleted in d7291ce41).
- SHaRC `rtx.sharc.relaxEmissiveCutoff`: −0.08 / +0.04 ms, neutral; `rtx.sharc.updateRecordTarget` / `updateRecordTargetCount`: net scene A −0.17 ms with an unstable controller (0645f0113).
- Light sampling mode 2 (RTXDI with BVH candidates): +0.45 ms. A config that still sets `rtx.lightSampling.mode = 2` runs as RTXDI (3e0780fb1).
- Dominant-light fast path, `rtx.lightSampling.dominantLightFastPath` / `dominantLightThreshold` / `dominantLightProbe`: no gain, and its compiled-in cost was +5 % direct integrator, +14 % light BVH select (c26070df2).
- Direct S4/S5 trim and fixed-sampler slim variants, `rtx.integrateDirect.slimTrim` / `slimSampler`: no consistent gain (scene A −0.52 / 0.00 ms, scene B +0.36 ms in a noisy batch) (091251702, 3f372df52, 2dd0e83f1; deleted in e6dfcf95f).
- P3.7 per-triangle alpha opacity classes, `rtx.alphaBake.opacityClasses` and its budget options, `classAllMips`, `classPointInstancers`: +0.03 ms with OMM, +0.06 ms without (noise); the exact all-mips form +1.08 ms in scene B (281871663, 28df4250e; deleted in f34cc3382).
- `rtx.alphaBake.debugForceOpaque`, the alpha-test ceiling probe: measured the most alpha testing can cost, 5.6 ms with OMM / 8.1 ms without (f6b302f83; deleted in e6dfcf95f).
- D3D9 S5 camera-invariant VS hash, `rtx.d3d9Identity.vsStableHash` and its tuning options, with D3D9 v2 V3 built on it: recognized 0 shaders in a D3D9 test game; R6 supersedes it (42bc89d9a, 0d6bf22df; deleted in f34cc3382).
- `rtx.accel.youngInstancesOwnBlas` / `youngInstanceFrames`: no net gain in a D3D9 test game (71c5fcc5c; deleted in f34cc3382).
- No gain, deleted: `rtx.preserveMoveDrawState`, `rtx.poolVertexCaptureBuffers`, `rtx.trackerMaterialFallback`, `rtx.splitBlasBucketsByRecentCreation` / `recentInstanceFrames`, `rtx.geometryHashMemoInline`, `rtx.geometryHashMemoSelfCheckFrames` (f34cc3382).

## 2026-10-12

### NUMOS replaces the in-tree atmosphere, clouds and weather
The in-tree atmosphere, clouds, weather and precipitation are removed; the standalone NUMOS library (`submodules/numos`) renders the sky, clouds, aerial perspective and night sky through an adapter. Its settings are Remix options under `rtx.atmosphere.*`, and deprecated keys migrate once by layer. The particle system stays. Visible changes include the sun and moon disks routed per kind of ray, NUMOS's clouds and air in the upscalers' bias mask (less ghosting of fog in front of terrain), World Scale and an automatic ground level, and a dev menu in the old panel's layout.
- Options: added the `rtx.atmosphere.*` set from NUMOS (for example `worldScale`, `cloudMarchRate`, `nightGainStops`, `moon<N>.phase`), `rtx.skyProvider.argsProbe`, `rtx.skyProvider.worldChangeCount`; removed the old in-tree atmosphere options that NUMOS doesn't carry.
- Commits: 6c1537513, 896cc3fa2, 18d4b3136, 25b824de0, 6b8512461, 11966a64c, 931b6ecd7, 88b9143be, 00faffa1e, 6c3f933f6, 3c9751946, fa9940665, plus the NUMOS submodule bumps; merged in 6c3ee0314 and 1f6ba8dfb.
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### Weather presets as files, bound to the game's weather
One preset system for every game: each preset is a `rtx-remix/weather/<name>.conf` file of `rtx.atmosphere.*` settings plus the game weather ids it stands for. Games report their weather through the Remix API's `SetConfigVariable`; this replaces the game-specific weather mapping. Sky > Weather has a preset editor.
- Options: added `rtx.weather.presetDirectory`, `preset`, `followGame` (default on), `transitionSeconds` (10), and the NoSave game inputs `gameWeather` (a comma list, most specific id first), `gameWeatherOutgoing`, `gameWeatherBlend`.
- Commits: ed9da15a7, be4635454, 439329e1d, 52ab0a00b (merged in 6c3ee0314).
- Docs: [RemixSkyAPI.md](RemixSkyAPI.md)

### Renderer-wide pre-exposure, on by default
Radiance is pre-exposed by a power-of-two factor that follows Remix's own exposure, so fp16 targets keep precision at night. Every radiance source is multiplied by it; meters, tonemappers and upscalers divide it out (DLSS-SR/RR through `InPreExposure`), and temporal histories are rescaled or reset on a step. RemixFX frame data gains `preExposure` and `preExposureHistoryRatio` in former padding.
- Options: added `rtx.preExposure.enable` (default on), `hysteresisStops` (1), `minLog2` (−16), `maxLog2` (20), `forceUnity` (debug).
- Commits: a18b4ef52, 77db1eba3, bce1d5aa7, fbd82037d, 75474dba7, 5dc5eae5b (merged in 6c3ee0314).

### Auto exposure: non-finite pixels, compensation curve, new defaults
One Inf pixel could pin the exposure at its floor for good; the meter now leaves non-finite pixels out, and the composite clamps its output to fp16 and drops NaN. An EV-dependent compensation curve lets a night sit a few stops under mid gray while the day is unchanged. A game's preset now sets the values validated in game.
- Options: added `rtx.autoExposure.halo.compensationNightStops` (0), `compensationNightEv`, `compensationDayEv`; defaults flipped `rtx.autoExposure.halo.meanFloorEv` −6 → −24, `compensationNightEv` / `compensationDayEv` −2 / 6 → 0 / 12 (inert while the curve's stops are 0).
- Commits: 69309fe5c, db148049b, e8d4c9544 (merged in 6c3ee0314).

### Host light calibration and photometer
One documented conversion from a game's light units to physical: game, API and converted lights are scaled by `2^lightsEv`, emissive surfaces by `2^(lightsEv + emissiveOffsetEv)`; the sky provider's own lights stay physical. The photometer reads luminance, illuminance and EV at the screen center (Sky > Setup > Diagnostics).
- Options: added `rtx.hostCalibration.lightsEv` (0), `rtx.hostCalibration.emissiveOffsetEv` (0), `rtx.photometer.enable` (off, not saved).
- Commits: 0ce60ca64, f70fe6d86 (merged in 6c3ee0314).

### Dedicated sun sample whenever a sky provider lights the scene
Inside the light BVH a moon competing with lamps got only the 5 % distant floor and moonlit geometry boiled. The dedicated distant-light sample is now used whenever NUMOS rendered, even with `rtx.lightSampling.bvhDedicatedSunSample` off.
- Options: added `rtx.lightSampling.bvhDedicatedSunSampleWithSkyProvider` (default on).
- Commits: 18dfd3cdc (merged in 6c3ee0314).

### Persistent pipeline cache
The runtime's `VkPipelineCache` is saved next to the DXVK state cache and loaded at start, so Remix pipelines no longer compile again each launch when the driver's shared disk cache is full. A file from another driver, device or runtime build is discarded. Slow pipeline creations are logged by name, and the "Compiling shaders" HUD counts only real compiles.
- Options: added `rtx.pipelineCache.persist` (default on), `rtx.pipelineCache.maxSizeMB` (2048). Neither has an ImGui control yet.
- Commits: f8299458d, e6075c502, e0930d8b9 (merged in 6c3ee0314).

### Core material record (Phase 4)
A 64 B per-surface core material record and a 64 B side table for subsurface / POM / thin-film / tangent data are built next to the old 256 B record, with class bits in the frame feature mask. CPU and GPU self-checks compare both records; a census logs the material mix. Texture ops have their own tail bit (D7). The core and legacy records are on in a game's `rtx.conf`; code defaults stay off until the P5 flip.
- Options: added `rtx.coreMaterial.build`, `rtx.coreMaterial.selfCheck`, `rtx.coreMaterial.gpuCheck`, `rtx.coreMaterial.census` (all default off).
- Measured: 0 record mismatches in the scene A and scene B replays.
- Commits: 8bd42407e, f5d2fb15d, 9df317635, 4681c64a1.

### Legacy surface record and D3D9 MaterialTranslator
An 80 B legacy surface record holds the fixed-function state (texture transforms, texgen, spritesheet, clip plane, texture-stage ops), allocated only for surfaces that have it, with a `LegacySurface` Slang module. The D3D9 v2 handover can derive material, alpha state and legacy state through the frontend's `MaterialTranslator`; hashes and mod keys are unchanged.
- Options: added `rtx.coreMaterial.legacyRecord`, `rtx.d3d9v2.materialTranslator` (both default off).
- Measured: `[MaterialTranslator] parity` 0 mismatches in a D3D9 test game (2026-10-13).
- Commits: 9df317635, c92031de5.

### Direct lighting Lean reads the core material record
New direct-integrator variants read only the core record (or the legacy record) for NEE cutout candidates instead of the full surface material. The D6 decision (inverted blend in core) is still open.
- Options: added `rtx.integrateDirect.coreMaterial` (default off; on in a game's `rtx.conf`).
- Measured: DirectIntegrationLightBVH scene A −0.32 ms, scene B −0.40 ms; images 55.4 / 52.5 dB.
- Commits: d8f0d730b.

### Frame feature mask (Phase 5 F0)
One per-frame feature mask, computed after the constant-buffer update, drives the G-buffer, direct and indirect slim selectors instead of scene-manager flags and live options. Optional live material counts replace the sticky "ever created" flags; a validate mode forces the Full kernels and reports any feature a slim level would have missed.
- Options: added `rtx.frameFeatures.liveMaterialCounts`, `rtx.frameFeatures.validate` (both default off).
- Commits: 8bd42407e, a25de181b.

### Variant tables and fallback while compiling (Phase 5 F1)
One static table per pass lists its slim variants, slimmest first, and the first matching entry is bound; the old selectors run alongside as a check. Startup prewarms the table entries of the configured key. A compute pass can bind the next matching variant while the chosen one still compiles.
- Options: added `rtx.shader.variantTables`, `rtx.shader.slimFallbackWhileCompiling` (both default off).
- Commits: 3d86aa384.

### Register report as a build check (Phase 5 F2)
`tools/regprobe` reports registers, spills and occupancy per shader variant against a baseline and fails on a lost occupancy tier; `scripts/build.ps1 -RegCheck` runs it. `--amd` adds an offline RDNA2/3/4 report through RGA.
- Commits: 3382c9866, 84e9aaa7d.

### Software opacity micromaps (parked)
Emulated OMMs for GPUs without `VK_EXT_opacity_micromap`: OMM arrays are baked as before and packed into a bindless store; visibility rays and the resolve loops look up micro-triangle states in the shader. Kept default off for an AMD/Intel test; on NVIDIA it loses (see 2026-10-13).
- Options: added `rtx.alphaBake.censusMicroStates`, `softwareOmm` (0 off / 1 without the extension / 2 force), `softwareOmmSimulateNoExtension`, `softwareOmmVisibility`, `softwareOmmCounters`, `softwareOmmSelfTest`, `softwareOmmResolveSkip` (all default off).
- Measured: 78-84 % of mixed-triangle micro-triangles resolvable (S0); the visibility lookup is image-exact and resolves 61-69 % of hits (S2); resolve skip 57.1 / 52.6 dB against hardware OMM (S3a).
- Commits: c9baa39fc, e52146d94, 48f244119, 42fff172c.

### DXVK_FILTER_DEVICE_NAME can select an integrated GPU
The adapter list dropped every integrated GPU when a discrete GPU was present, so a device-name filter could never pick one. With the variable unset nothing changes.
- Commits: 5fc8560e4.

## 2026-10-10

### D3D9 frontend facade and src/frontends/
Every committed D3D9 draw reaches the render thread through `frontends::d3d9::D3D9Frontend`; frontend code lives under `src/frontends/`, and a configure-time check stops any backend file from including it. No behavior change.
- Options: added meson option `frontend_d3d9_v2` (default true).
- Commits: a3d27a1a1.

### D3D9 v2: stable D3D9 objects owned by the scene (V1, V2)
D3D9 resources get never-reused ids and version counters, and each draw is described by an input record. An object drawn unchanged for a few frames is handed to the scene's direct lane once; its unchanged draws are then not queued at all, and a move becomes one transform update. Validated for correctness in a D3D9 test game on 2026-10-13 (identical image, clean level change), but no CPU gain there: nearly every prop in that game is a mesh replacement, which V2 doesn't hand over (V4 does).
- Options: added `rtx.d3d9v2.log`, `rtx.d3d9v2.direct`, `rtx.d3d9v2.handoverFrames` (8) (`direct` default off; needs `rtx.scene.directRetained`).
- Commits: 6df391956, 70e765094.

## 2026-10-06

### D3D9 camera cut as an event (default off)
With the option, a D3D9 camera cut resets temporal history but no longer clears the scene; objects last drawn before the cut are still collected, so a level change frees the old level. It becomes the default at the D3D9 v2 switch.
- Options: added `rtx.scene.d3d9CutAsEvent` (default off).
- Commits: 380aff915.

### D3D9 identity diagnostics
`[D3d9Identity]` counters classify why D3D9 instances fail to re-match across frames, with a category breakdown of new instances. An identity trace records every draw-call tracker lookup, and `remix_replay --identity-trace` replays it offline (fork export `remixapi_fork_ReplayIdentityTrace`).
- Options: added `rtx.d3d9Identity.log` (off), `rtx.d3d9Identity.logTopN` (8), `rtx.d3d9Identity.traceFrames` (0).
- Commits: 31131d5dc, 5aaebe2fb, 4408886d5.

## 2026-10-05

### SHaRC update deferred flush
The SHaRC update keeps only its open vertex in registers and writes each vertex to a per-tile buffer; a small flush kernel then runs the old deposit logic. Same arithmetic in the same order.
- Options: added `rtx.sharc.deferredFlush` (default off; on in a game's `rtx.conf`). It is a precondition of the SER update; a re-measure after the SHaRC upstream port is owed.
- Measured: scene A −0.12 ms; image 53.9 dB.
- Commits: aafbcfe5b.

### G-buffer slim variants
RayQuery G-buffer kernels without the POM, thin-film, portal and subsurface code the frame can't use, including the stochastic-alpha PSR prepare set an API host runs. The `[GBuffer]` log line names why a frame stays Full.
- Options: added `rtx.gbuffer.slimVariants` (default off; on in a game's `rtx.conf`).
- Measured: GBufferPrimaryRays −0.19 ms (scene A, stochastic-alpha slim); Lean engaged, image 55.0 dB.
- Commits: 6bf64034d, 4b702e7d4, 80d10ade0.

### Compacted PSR dispatch
PSR Prepare appends the pixels that need reflection or transmission to two lists, and the PSR passes dispatch indirectly over them instead of one thread per pixel. Same image per pixel.
- Options: added `rtx.gbuffer.compactPsr` (default off; on in a game's `rtx.conf`).
- Measured: scene A −0.46 ms (ReflectionPSR 0.67 → 0.40, TransmissionPSR 0.35 → 0.16), scene B −0.11 ms; images 53.9 / 52.2 dB.
- Commits: 09bf2d4ce, ddfe16e6a.

### G-buffer write diet (no gain, stays off)
Fewer G-buffer memory operations: one atmosphere-foreground store per pixel, DLSS-RR depth and motion reused from the primary output, and unordered queries skipped while the unordered TLAS is empty.
- Options: added `rtx.gbuffer.writeDiet` (default off; Phase 6 deletes it).
- Measured: scene A +0.07 ms, no gain; image 55.0 dB.
- Commits: bfe98f92d.

### Atmosphere fixes restored
Three 2026-09-27 atmosphere fixes missing from the overhaul line were cherry-picked: the AtmosphereForeground binding was never in the G-buffer or composite slot lists, so its writes were lost; PSR surfaces (water, glass) now get the full aerial-perspective in-scatter; front clouds and per-path haze on PSR pixels. They changed the image. The in-tree atmosphere was later replaced by NUMOS (2026-10-12).
- Commits: b5b6614d0, d2d6b4e3b, 88cc4f99b.

## 2026-10-04

### Deterministic static BLAS clusters
Partial merged-BLAS rebuilds fragmented the merged scene over a session (API-host replay: 968 merged BLASes against 158 after a full rebuild). With static clusters, a world cell's merged buckets are always rebuilt together, so their membership depends only on the cell's members; young and volatile instances get their own buckets and fold in later. `autoCellSize` derives the cell size from `rtx.sceneScale` (58.5 m) when none is set.
- Options: added `rtx.accel.staticClusters` (default off; on in a game's `rtx.conf`, the code default flips at P5), `rtx.accel.clusterYoungFrames` (30), `rtx.accel.clusterFoldsPerFrame` (2), `rtx.accel.autoCellSize` (default off).
- Measured: in game, scene A 3-4 ms faster (22.4 ms frame). Replay −1.4 to −1.77 ms against adjacent off runs.
- Commits: 4a1065ddf, 450ef8cae.

### Static clusters: OMM users merged into their cell
Drops the per-cell split between OMM and non-OMM buckets while keeping OMM rebinds partial. Buckets whose members stay volatile no longer fold.
- Options: added `rtx.accel.clusterMergeOmm` (default off; on in a game's `rtx.conf`).
- Measured: −1.49 ms (IndirectIntegration −0.38, GBuffer −0.35, FogVisibility −0.32, DirectIntegration −0.24); merged BLASes 158 vs 204.
- Commits: 2c36b19ef, 2fc2a2967.

### Static clusters: fast-trace builds for settled buckets
A cluster bucket that is neither young nor volatile is built with PREFER_FAST_TRACE and without ALLOW_UPDATE.
- Options: added `rtx.accel.staticClusterQuality` (default off; on in a game's `rtx.conf`).
- Measured: −0.34 ms.
- Commits: 6bf7ff656.

### TLAS fast trace, partial instance upload, mover back-off
TLAS builds can prefer fast trace; the TLAS instance buffer can upload only changed records; a geometry that keeps moving after rejoining its merged bucket stays on its own BLAS for longer each time.
- Options: added `rtx.accel.tlasFastTrace`, `rtx.accel.partialInstanceUpload`, `rtx.accel.moverBackoff` (all default off; fast trace and back-off on in a game's `rtx.conf`), `rtx.alphaBake.census` (diagnostic).
- Measured: fast trace −0.29 ms; partial upload +0.06 ms (neutral, not recommended); back-off (testhost) merged rebuilds while moving ~78 → 0 per 30 frames.
- Commits: f2fbd3602.

### Compact micromaps
Uniformly opaque or transparent triangles of a baked OMM array get special indices, the micromap is built from the mixed triangles only, and the unused OMM budget is released (66 % of OMM triangles in an API-host replay are uniform).
- Options: added `rtx.alphaBake.compactMicromaps` (default off; on in a game's `rtx.conf`).
- Measured: −0.31 ms (two full-run pairs); OMMs bound +40 %.
- Commits: d1018211e, 2fc2a2967.

### Origin shifts translate merged BLASes (default off, open)
With `rtx.scene.originShiftEvent`, an origin shift moves clean merged buckets through a TLAS translation instead of rebuilding them.
- Options: added `rtx.accel.originTranslation` (default off). Open: a 39 dB image mismatch on the testhost, not explained.
- Measured (testhost): 1 bucket rebuilt at the shift instead of 42 plus 13 refits.
- Commits: da06f1e34, 2bc71592a.

### Merged BLAS compaction ratio (superseded)
Rebuilds every merged bucket when partial rebuilds have grown the bucket count past a ratio. Superseded by static clusters; Phase 6 deletes it.
- Options: added `rtx.mergedBucketCompactionRatio` (default 0 = off).
- Measured (replay, separate runs): ratio 1.5 −1.24 ms; ratio 1.1 with `directRetained` −2.23 ms, with compaction frames up to 5-6 ms of CPU.
- Commits: da23cc564.

### SHaRC indirect slim variants and pipeline prewarm
SHaRC update and query variants without the POM, RIS and translucent-visibility code the frame can't use. The SHaRC pipelines are now prewarmed, which removes the hitch the first time SHaRC runs.
- Options: added `rtx.integrateIndirect.slimVariants` (default off; on in a game's `rtx.conf`).
- Measured: −0.32 ms (IndirectIntegration −0.29, SharcUpdate −0.09); image 55.5 dB.
- Commits: 5067cbd5f.

### Indirect assembly and non-SHaRC slim variants
Slim variants for the indirect assembly pass (all modes) and for the TraceRay integrator in plain, NRC and ReSTIR GI modes, plus a POM-kept slim level for games that use POM.
- Options: added `rtx.integrateIndirect.slimAssembly`, `rtx.integrateIndirect.slimNonSharc`, `rtx.integrateIndirect.slimKeepPom` (all default off; `slimAssembly` on in a game's `rtx.conf`).
- Measured: slimAssembly −0.20 ms, image 55.3 dB; slimNonSharc in NRC mode −0.29 ms (at least −0.14 after drift), image 54.6 dB.
- Commits: 89274a507, 3189b2462.

### Present-wait pre-gate split
With present-wait pacing on, the frame-start ray tracing work (scene prep and TLAS, optionally up to the G-buffer) is submitted ahead and runs in the present-wait idle gap. A guard skips the split on frames with many BLAS builds.
- Options: added `rtx.present.presentWaitPreGateFlush` (0 off, 1-4 stages), `presentWaitPreGateMaxBlasBuilds` (16), `presentWaitPreGateMaxOmmKTris` (0).
- Measured (in game, scene A): pacing on 21.4 ms → gap fill 2 20.6 ms, no judder.
- Commits: 86919fa58, 067c0d1c4.

### Scene interface: skinned retained instances direct
Skinned retained instances leave the legacy lane: their geometry is owned per entry and a new pose updates it in place. GPU-instanced (point instancer) entries were moved direct and then back to the legacy lane, because there they bound fewer OMMs.
- Commits: 4f2e1a158, 5f9a76910, ddd56d82c.

### Scene interface: decals and unordered retained instances direct
Decal, emissive-blend and blended-particle retained instances stay on the direct lane, with a stable decal draw order from the scene.
- Options: added `rtx.scene.directUnordered` (default off).
- Commits: c15cdf3fb.

### Scene interface: DrawInstance transient lane
Per-frame `DrawInstance` draws become scene-owned instances matched frame to frame; unchanged ones are kept, moves relocate, new poses update in place. View-model draws move in place instead of rebuilding.
- Options: added `rtx.scene.directTransient` (default off; not yet run in game).
- Measured (replay): CPU −0.7 ms in moving frames; image 55.6 dB; view-model rebuilds 20-34 → 2-3 per frame.
- Commits: ca766cfec, bfe99f825.

### Scene interface: per-frame services and USD replacements on the direct lane
Retained instances that needed the legacy lane only for per-frame work (light conversion, particle emitters, non-main cameras, player model, portals) stay direct and get that work from the scene each frame. USD mesh replacements of retained instances become scene-owned child instances (testhost only so far).
- Options: added `rtx.scene.directServices` (default off).
- Commits: 93449f3a4, 17a11fc9e, 1119c66f7, 38213581d.

### Scene interface: explicit lights, changed-only light upload
An update of an API light always takes effect in place (no static-light sleep), and once the light layout is stable only changed light slots are uploaded. Game-agnostic: this also acts on D3D9 games.
- Options: added `rtx.scene.explicitLights` (default off).
- Measured (replay): image 52 dB; light slots uploaded per held frame 225 → 0. Testhost, 10 light updates: 217 vs 1003 slots per frame.
- Commits: 21793b383, 38213581d, 1ed83e334.

### Scene interface: selective mod changes and asset keys (Remix API)
For API hosts, a mod reload no longer clears the scene: only entries whose mesh or material the change touched rebuild. Hosts can attach stable asset keys with legacy aliases to meshes and materials; mod lookups and captures use the key.
- Remix API: `remixapi_AssetKeyEXT` (key, aliases, asset name), chained on `remixapi_MeshInfo` or `remixapi_MaterialInfo`.
- Options: added `rtx.scene.selectiveModChanges`, `rtx.scene.assetKeys` (both default off).
- Measured (replay): image 55.6 dB.
- Commits: 0b31bedd5, 38213581d.

## 2026-10-03

### Scene interface and the direct lane for API retained instances (Phase 1)
A scene interface (`rtx_scene_interface.h`) and `RetainedScene`: host retained instances that need no per-frame work are built once and kept, with no replacement instance, draw-call cache or per-frame replay; everything else stays on the first implementation as the legacy lane under the same handles. Retained commands can travel through a lock-free queue, and categories of direct instances can re-resolve on option changes (live texture tagging). Replay-verified, not yet run in game.
- Options: added `rtx.scene.directRetained`, `rtx.scene.commandQueue`, `rtx.scene.resolveCategoriesOnOptionChange` (all default off), `rtx.scene.selfCheckFrames` (0).
- Measured (P5 gate R3, 2026-10-14): `directRetained` scene A −1.51 ms; scene B GPU within noise, CS thread CPU 10.1 → 7.7 ms/frame. Images vs off (separate runs): scene A 53.9 dB, scene B 47.0 dB; the scene B gap is mostly which cutouts hold an OMM at the screenshot frame.
- Commits: 3a0e952ae, 2a845e6e3, 1797e127f, f85bcc229, 5a9bfd9be, 5f9a76910.

### Camera frame events, no implicit clears, origin-shift event (Remix API)
Hosts can mark a camera cut, history invalidation or origin shift on the main camera's `SetupCamera`; a cut resets temporal history and never clears the scene. API hosts can turn off the implicit scene clears on detected cuts and invalid-camera frames, and an origin shift moves direct instances without demoting them to their own BLAS.
- Remix API: `remixapi_CameraInfoFrameEventsEXT` (sType 0x4E560001, the first of a fork range).
- Options: added `rtx.scene.noImplicitClears`, `rtx.scene.originShiftEvent` (both default off).
- Commits: e3e70114e.

### API recorder and replay harness (Phase 0)
Every `remixapi_*` call of an API host can be recorded with its payloads and replayed by `tools/remix_replay` without the game; `bench.py` reports per-pass GPU and CPU time and a PSNR check against a baseline. Later additions: scene markers, `--set-at` and `--set-hold` for in-run A/Bs.
- Remix API: `remixapi_TextureInfoHostImportEXT` lets `CreateTexture` carry an import's encoding and VkFormat; its REPLACE flag swaps a live texture's image in place.
- Options: added `rtx.apiRecord.enable`, `rtx.apiRecord.directory`, `rtx.apiRecord.markerHotkey` (Ctrl+Shift+M; no ImGui control yet), `rtx.apiRecord.autoMarkerFrames`.
- Commits: 2f2a32165, f8eb40b09, 1066c5580, 605b045b8, fda639670, a56ded6da.

### Direct lighting slim variants
Direct-integrator variants compile out diffusion-profile SSS (about 80 % of the kernel's machine code) and, at the Lean level, translucent and thin-opaque handling of the NEE visibility ray; the host picks the level per frame.
- Options: added `rtx.integrateDirect.slimVariants` (default off; on in a game's `rtx.conf`).
- Measured: about −1 ms, 255 → 128 registers, identical image.
- Commits: bc64b8aa1.

### Fast-trace static merged BLAS (awaiting A/B)
Non-volatile merged BLAS buckets can be built with PREFER_FAST_TRACE instead of fast build.
- Options: added `rtx.preferFastTraceForStaticMergedBlas` (default off; not yet measured).
- Commits: f624d7191.

### Performance readouts
A live TLAS / trace-stage readout in the dev menu (Phase 0: settled per-mesh vs clustered static BLAS, clustered won by 2-3 ms), per-pipeline driver shader statistics in the log, and the six SHaRC debug views (580-585) in the debug view list.
- Options: added `rtx.profile.liveTraceReadout`, `rtx.debug.logPipelineStats` (both default off).
- Measured (scene B, in game): merged clusters 23.58 ms GPU vs per-mesh BLAS 26.5 ms.
- Commits: 9c4cd282f, 279b9fce2, 39037857f.

### Upstream fixes taken
Cherry-picked from upstream dxvk-remix: reduced VRAM for unused RTXDI, frame-generation and PSR resources; eyes in virtual instances; the camera no longer turns when swapping Remix menus; a volumetric scale for the fallback light. The light BVH select pass now binds the RTXDI reservoir through `AliasedBuffer` and skips the temporal position binding when it is unallocated, which crashed an API host on the first ray-traced frame.
- Options: added `rtx.fallbackLightVolumetricRadianceScale` (default 1.0).
- Measured (upstream, 4K DLSS Auto): frame generation off −22 MB; SR 0.2 −38 MB textures, −85 MB buffers.
- Commits: 0b2886492, 697b56c25, 78a832ca1, 8526d7618, ccace60d0, 4dacdccbf.
- Docs: [upstream-sync.md](upstream-sync.md)
