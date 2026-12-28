# Timing Tests: Sky and Haze, Frame Cost

Two one-button tests in the user menu (Alt+X, **General** tab, **Timing Tests**) that measure costs on the player's own machine for a fixed list of settings. Testers press a button, wait, and send `remix-dxvk.log`.

- **Sky and haze timing test**: what the NUMOS sky, clouds and haze cost. It shows only while NUMOS draws the sky.
- **Frame cost test**: what Frame Generation, shadow rays, indirect light through leaves, the light cache, and leaves and fences cost.

## Using them

1. Stand still. For the sky and haze test, stand outside with sky and some distance in view. For the frame cost test, pick a place that runs slowly, such as a forest or a town.
2. Press **Run sky and haze timing test (about 4 minutes)** or **Run frame cost test (about 6 minutes)**. The menu closes and a line at the top of the screen shows the step and the time left.
3. Do not touch anything until it says it is done. The game gets no keyboard or mouse input while it runs, so the view stays still. **Esc** cancels at any time.
4. When it is done, your settings are back as they were, the menu shows the average frame time of every step, and the log has the full figures. Send `remix-dxvk.log` from the game folder. If it says that the camera moved, run it again first.

The tests never write `user.conf` or `rtx.conf`. A step whose shaders are not compiled yet waits for them first (the first run on a new build can take a few minutes longer).

## Steps of the sky and haze test

| Step | Settings |
|---|---|
| 1 | Your settings |
| 2 | The planned haze settings: haze renderer v3, 6 px froxels, 160 depth slices, 8 m linear depth, at most 320 columns, sun shadow map (1024, 8 frames, 1 sample, no near rays), sky light cells 12 px / 96 slices, distant sun check every 2nd frame, no wisps in very thin fog, sun glow per pixel. The newer speed-ups below are off. |
| 3 | Step 2 + fog light table (`hazeFogLightTable`) |
| 4 | Step 3 + stored rolling fog pattern (`hazeRollNoiseTexture`) |
| 5 | Step 4 + smoothed sky light cells (`hazeSkyVisibilityCellFilter`) |
| 6 | Step 5 + cloud fog shortcut (`hazeCloudFogShortcut`) + sky fog lookup table (`hazeSkyFogLut`, 512). With the fog light table on, the shortcut is already part of the table, so this step measures the lookup table. |
| 7 | Step 2 + cloud fog shortcut + sky fog lookup table, without the fog light table: the shortcut's own gain |
| 8 | Step 5 + half-rate clouds (`cloudMarchRate` 4) |
| 9 | Step 5 + haze light every other frame (`hazeLitMediumInterval` 2) |
| 10 | Your settings again, to show drift between the start and the end |

Steps 2-9 keep the player's cloud rate, upscaler and everything else not listed.

Without shader compiling the ten steps take about 2 min 45 s. The order stays as it is, so a step has the same number in every log. The steps that matter most (1 to 6) come first and are over after about 1 min 40 s.

## Steps of the frame cost test

| Step | On screen | What it sets |
|---|---|---|
| 1 | Your settings | nothing |
| 2 | Frame Generation off (baseline) | the baseline below |
| 3 | Shadow rays stop at the first thing they hit | `rtx.shadowRays.firstHitPrimaryNee` on (only with DLSS Ray Reconstruction) |
| 4 | Baseline again | |
| 5 | Leaves and fences solid for indirect light | `rtx.ptPerformance.indirectAlphaAsOpaque` on (only in performance mode). The most that cheaper cutouts could save there, not a setting to ship. |
| 6 | Baseline again | |
| 7 | Light cache updated in 16 pixel blocks | `rtx.sharc.updateTileSize` 16 |
| 8 | Light cache updated in 8 pixel blocks | `rtx.sharc.updateTileSize` 8 |
| 9 | Baseline again | |
| 10 | Stored cutout maps not used | `rtx.opacityMicromap.enableBinding` off |
| 11 | Baseline again | |
| 12 | Leaves and fences hidden | `rtx.enableAlphaTest` off |
| 13 | Baseline again | |
| 14 | Your settings again | nothing |

The steps take about 5 min 30 s below 60 frames per second, and less above it.

The baseline is the player's settings with Frame Generation off, the four options the steps switch at their normal value, and four options held so that the steps differ in one thing only:

- `rtx.ptPerformance.cacheUpdateAdaptive` off and `rtx.ptPerformance.cacheUpdateInterval` 1, or the light cache could change its update rate between steps.
- `rtx.vramBudget.idleMicromapFrames` 0 and `rtx.vramBudget.drainSparseChunks` off. Stored cutout maps (opacity micromaps) that nothing uses for 600 to 1800 frames are deleted, and steps 10 and 12 stop using them for about that long. Baking them again takes minutes. Step 13 puts them back in use before these two go back to the player's values.

No step changes how the cutout maps are built, because that deletes them all, and none lowers a cloud or haze sample count.

A step whose change cannot do anything on the player's settings is still measured, so the numbers stay the same, and its lines say `NO EFFECT` and why.

## What each step does

Per step of the sky and haze test: apply its options, wait until nothing compiles and no NUMOS option is held back for its shaders (`RtxNumos::optionsHeldBack`), 3 s warm-up, 5 s of frame time with no GPU timestamps, then turn on `rtx.profile.serializeGpuStageTimestamps` and `rtx.profile.splitAtmosphereStages`, wait 10 frames, and take GPU stage timestamps on every frame for 8 s. The frame time and the stage times come from separate phases, because serialized timestamps slow the frames they are taken on. Only ray traced frames count, so a pause menu or loading screen does not use up a step. A step that is not ready within 120 s is skipped.

The frame cost test does the same with a longer warm-up: 600 frames (two 300 frame log windows), at least 3 s and at most 10 s. It also turns on `rtx.profile.splitGBufferStages` for the stage times.

## The camera has to stay still

The steps can only be compared while they see the same picture, so both tests watch the game's camera.

- **Before step 1** the test waits until the camera has been still for 2 s. If the camera keeps moving for a second while the game's input is held, the test gives the input back and asks the player to move the mouse a little and let go. After a minute it gives up and says so.
- **From the start of step 1** the camera's position and direction are compared every frame with those at that start. A step in which the camera was more than 5 cm (`0.05 * 100 * rtx.sceneScale` world units, 3.5 in Fallout 4) or 0.5 degrees away is marked, and the closing message and the menu ask for another run.

Why these limits: in 34 stretches of standing still from Fallout 4 logs, the camera moved by at most 0.1 unit and did not turn, so breathing and weapon sway do not reach it. The view matrix is compared, which the upscaler's jitter is not part of. The game's idle camera, which spoiled the first runs, jumps 300 units at once and then turns about 4.6 degrees per second.

While a test runs, the game value `__remix.timing_test.running` is `1` (`remixapi_GetGameValue`), and `0` afterwards. A game's plugin can read it and keep the game from moving the camera by itself. The Fallout 4 plugin holds the game's idle camera back with it.

## Log lines

All lines start with `[SkyHazeTest]` or `[SkyHazeTestCsv]`, and in the frame cost test with `[FrameCostTest]` or `[FrameCostTestCsv]`. The formats are the same:

- `[SkyHazeTest] start:` GPU name, driver, Remix build, game executable and version.
- `[SkyHazeTest] your settings:` Frame Generation, performance mode, light cache block size, cutout maps, and the world units per metre.
- `[SkyHazeTestCsv] step,name,...` the CSV header, then one `[SkyHazeTestCsv]` row per step. Strip the prefix and paste the rows into a spreadsheet. The columns after `weather_changed` were added on 2026-12-21: the median frame time, the G-buffer, direct light, indirect light and light cache times, the camera, and why a step had no effect.
- Per step, `[SkyHazeTest] step N/10 "name": ...` with the frame time (average, 95th percentile and median), the GPU time of the whole frame, the sums over the sky and haze stages, the cloud passes and the haze passes, the render and output resolution, the upscaler and its quality mode (ray reconstruction's DLSS mode when that is on), the game's weather and the weather preset, the time of day, the sun's elevation and rotation, the camera position and direction and the shader compile wait. The time is the sky's own clock while it runs (`rtx.atmosphere.timeCycleEnable`). A game that drives the sun itself, as Fallout 4 does, never sends its clock, so the hour then comes from the sun's rotation (0 = midnight, 180 = noon), which is exact for Fallout 4.
- `[SkyHazeTest] step N stages:` every NUMOS stage (the `Numos...` [PerfGpu] stages of `rtx.profile.splitAtmosphereStages`, for example `NumosCloudCellMarch`, `NumosCloudRebuild`, `NumosCloudFallback`, `NumosHazeV3LitMedium`, `NumosAPFroxelLighting`, the sky fog lookup table's `NumosHazeV3SkyFogLUT`), `CloudScreen`, `AtmosphereFinish` and `Composition`, in ms per frame, largest first. The frame cost test lists every stage of 0.05 ms or more instead.
- `[SkyHazeTest] step N options:` the options the step set.
- `[SkyHazeTest] The weather changed during step N` when the game's weather or its preset differs from the start of step 1. The test does not hold the weather. Every step that saw the other weather says `WEATHER CHANGED` on its line and has 1 in the CSV's `weather_changed` column, and the last log line and the menu say which steps can be compared.
- `[SkyHazeTest] The camera moved during step N` once, at the first movement. Every step in which the camera was away says `CAMERA MOVED` on its line with the largest distance and angle, and has 1 in the CSV's `camera_moved` column. `camera_moved_units` and `camera_turned_deg` hold the largest values of every step, also below the limits.
- `[FrameCostTest] result: step N "name": median frame +x ms, GPU +x ms against steps A and B, which differ by y ms` for every step that is not a baseline: the difference from the mean of the baselines right before and after it. If those two differ by more than 0.2 ms, the line says to repeat the run. The GPU figure comes from the phase with serialized timestamps.
- `[SkyHazeTest] step N could not set an option` when another option layer overrides one of the step's values. Not expected.
- `[SkyHazeTest] done:` the frame time of every measured step, or that the run was cancelled.
- `[SkyHazeTest] N option values still differed after 5 restore frames`, followed by one line per option with its layer, the value it should have and the value it has: an option the test set did not come back. Not expected.
- `[SkyHazeTest] Changed by the game or its weather during the test, left as it is:` an option the test never set that changed while it ran, for example the sun's angles.

## How it works

- `src/dxvk/rtx_render/rtx_sky_haze_timing_plan.h`: the two step lists, the step sequence as a state machine over frames, the camera check, the stage figures, the comparison with the baselines, the log lines and the option layer session. No device types, so `tests/rtx/unit/test_sky_haze_timing.cpp` checks them offline.
- `src/dxvk/rtx_render/rtx_sky_haze_timing.h`: `RtxSkyHazeTiming` runs the sequence from `RtxContext::endFrame`, collects GPU stage samples in `RtxContext::beginGpuStageTiming` and holds the game's input through `ImGUI::updateGameInputHold`.
- The step values live in a temporary option layer, "Automated Sky And Haze Timing", at the quality layer's priority and sorted before it, so they override the user and quality layers. The user and quality layers are copied at the start. At the end the layer is released, and on the following frames every option the test set whose value in those two layers differs from the copy is put back (option change callbacks can write them while the test runs). The frame cost test also puts back `rtx.reflexMode`, which the runtime changes when DLSS Frame Generation is selected again. Other options the test never set are not touched: the game keeps writing its sun and weather into the user layer, and putting those back would undo its latest values.
