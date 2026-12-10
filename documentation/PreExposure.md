# Pre-exposure

Radiance is stored and transported multiplied by a pre-exposure P, a power of two that follows the exposure the tonemapper applies. It keeps radiance near display range whatever the scene's physical level, so a physical night does not underflow 16-bit buffers and a bright day does not overflow them. Every radiance source multiplies by P, and every meter, tonemapper and upscaler divides it out again, so the final image does not depend on P.

The code is in `src/dxvk/rtx_render/rtx_pre_exposure.{h,cpp}`. The arithmetic (the step rule, the ratio between two pre-exposures and the history stamp) is in `rtx_pre_exposure_math.h`, which the unit test `test_pre_exposure` covers.

## Choosing P

`PreExposure::beginFrame` decides P once per frame, before anything encodes radiance, from the auto exposure read back from the GPU a few frames earlier, times `2^rtx.tonemap.exposureBias`. P moves to the nearest power of two only when that exposure is more than `rtx.preExposure.hysteresisStops` + 0.5 stops away from it, so P steps rarely: on large changes of scene brightness, such as walking from a dark interior into daylight.

`rtx.preExposure.forceUnity` holds P at 1. It is a debug option for reading radiance in physical units.

## Histories across a step

A step of P must not change the image, and it must not restart any temporal history. Every buffer that keeps radiance from earlier frames does one of the following.

**Rescaled by the ratio of the two pre-exposures.** The ratio is a power of two, so the rescale is exact.

| History | Where |
|---|---|
| RTXDI reservoirs and previous-frame light samples | `rtxdi_application_bridge_ext.slangh` |
| RTXDI gradients (previous illuminance) | `RtxdiApplicationBridge.slangh`, `RAB_GetSurfaceIlluminance` |
| ReSTIR GI previous reservoirs and last composite | `rtxdi_application_bridge_ext.slangh`, `integrator_indirect.slangh` |
| NEE cache samples kept across a light reshuffle | `update_nee_cache.comp.slang` |
| Froxel radiance history (volumetrics) | `RtxGlobalVolumetrics::rescaleRadianceHistory`, `volume_history_rescale.comp.slang` |
| TAA feedback | `rtx_taa.cpp`, `temporal_aa.comp.slang` |
| Reference accumulation of the final output | `rtx_composite.cpp`, `accumulate.slangh` |
| RemixFx effect histories | `rtx_external_effects.cpp` (the effect receives the ratio) |

The froxel radiance, TAA and the reference accumulation hold a `PreExposureStamp`: the pre-exposure their history was written at. The ratio is taken from the stamp, so it is right even when the pass did not run on the frame P stepped. The other passes run every frame and use `PreExposure::historyRatio()`, the ratio to the previous frame.

**Independent of P by construction.** Volume ReSTIR stores the unbiased contribution weight of its sample, which does not depend on the scale of the target function, and recomputes the target function when it reuses a reservoir.

**Kept in a pre-exposure space of their own**, converted on every read and write, so a step of P does not touch them:

| History | Space |
|---|---|
| DLSS-SR and DLSS-RR | NGX is given the pre-exposure (`InPreExposure`) and divides the input by it, so its history and its auto exposure see a continuous scale. |
| FSR and XeSS | They are given P over the exposure. |
| SHaRC radiance cache | The pre-exposure of its last clear. It is cleared after a drift of more than 6 stops, before its 16-bit values lose range. |
| NRC | The pre-exposure of its last reset. Its expected average radiance is scaled by P over that pre-exposure, so the radiance the network sees does not change across a step. |
| NRD | A denoiser pre-exposure that moves to P on frames that restart history anyway (camera cuts and other resets). Only a drift of more than 4 stops without such a frame restarts NRD, because ReLAX stores squared radiance in 16 bits. |
| NUMOS sky, clouds and haze | NUMOS renders at its own radiance scale, derived from the sun and moon, and converts at the boundary (`rtx_numos.cpp`). |
| Auto exposure | The meter divides by P and keeps the physical exposure. |

**Restarted on a step:** only the debug view's accumulation, whose values are not all radiance.

## Adding a history

A new pass that keeps radiance across frames must handle a step of P. Rescale its history with a `PreExposureStamp`, keep it in a space of its own, or store it divided by P. It must not restart on a step.
