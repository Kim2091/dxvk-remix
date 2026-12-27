/*
* Copyright (c) 2023, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/
#pragma once

#include "dxvk_format.h"
#include "dxvk_include.h"
#include "dxvk_context.h"
#include "rtx_resources.h"

#include "../spirv/spirv_code_buffer.h"
#include "../util/util_matrix.h"
#include "rtx_options.h"

namespace dxvk {

  class DxvkDevice;

  // Auto exposure: the incident-light meter of the halocedlaart Halo CE path tracer addon (composite.hlsl's
  // Meter / MeterResolve). Each pixel's lighting (albedo divided out) is metered as its channel average, the
  // center-weighted log mean of that drives the exposure, limited in EV and adapted at the same speed at any
  // frame rate. Remix adds sky weighting, a mean floor, a coverage hold and an EV compensation curve.
  class DxvkAutoExposure: public CommonDeviceObject {
  public:
    explicit DxvkAutoExposure(DxvkDevice* device);
    ~DxvkAutoExposure();

    void dispatch(
      Rc<DxvkContext> ctx,
      Rc<DxvkSampler> linearSampler,
      const Resources::RaytracingOutput& rtOutput,
      const float frameTimeMilliseconds,
      bool resetHistory = false);

    void showImguiSettings();

    // Whether the composite pass has to store the haze in front of the surfaces for the meter.
    static bool metersWithoutHaze() { return enabled() && excludeHaze() && excludeGlowBeforeSurfaces() && !addonFaithful(); }

    void createResources(Rc<DxvkContext> ctx);
    const Resources::Resource& getExposureTexture() const { return m_exposure; }

  private:

    // Measures the light on level, open ground into m_openLight (__sky.openExposure).
    void dispatchOpenLight(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput);

    void dispatchHaloMeter(
      Rc<DxvkContext> ctx,
      const Resources::RaytracingOutput& rtOutput,
      const float frameTimeMilliseconds);

    void createHaloPartials(Rc<DxvkContext> ctx, uint32_t groupsX, uint32_t groupsY);

    Rc<vk::DeviceFn> m_vkd;

    // The adapted exposure the tonemapper multiplies in (1x1 R32F).
    Resources::Resource m_exposure;

    // One float4 (sum w*log, sum w, surface center weight, total center weight) per 16x16 tile, and the
    // adapted exposure + "has metered" flag carried between frames (the addon's meterState).
    Resources::Resource m_haloPartials;
    Resources::Resource m_haloState;
    // The light on level, open ground (1x1 R32F).
    Resources::Resource m_openLight;
    uint32_t m_haloPartialsX = 0;
    uint32_t m_haloPartialsY = 0;

    bool m_resetState = true;
    bool m_haloResetState = true;
    // Frames the meter has run since the last pre-exposure step, saturating. The meter holds the exposure for the
    // first frames after a step, see dispatchHaloMeter.
    uint32_t m_framesSincePreExposureStep = ~0u;

    RTX_OPTION("rtx.autoExposure", bool, enabled, true,
               "Adjusts exposure automatically, so the image is neither too bright nor too dark. The meter is the "
               "incident-light meter of the Halo CE path tracer addon by halocedlaart (rtx.autoExposure.halo.*): a "
               "center-weighted mean of each pixel's lighting channel average, with albedo divided out and the view "
               "model excluded, limited in EV and adapted at the same speed at any frame rate. "
               "rtx.tonemap.exposureBias adds an EV offset on top.");

    // Meter parameters. Names, defaults and ranges are the addon's
    // (addon.cpp: AutoExposureTarget / Speed / Centre / MinEv / MaxEv).
    RTX_OPTION("rtx.autoExposure.halo", float, target, 0.2f,
               "Halo Meter: the brightness the metered frame is driven to, as how bright an 18% grey card in this light "
               "comes out. 0.18 is a photographic grey card. Lower values give a darker, more contrasted image. The "
               "addon allows 0.02 to 0.6.");
    RTX_OPTION("rtx.autoExposure.halo", float, speed, 2.0f,
               "Halo Meter: adaptation speed. Each frame moves exposure 1 - exp(-dt * speed) of the way to its target, "
               "with dt the frame time in seconds (at most 0.25), so it adapts the same at any frame rate. The addon "
               "allows 0.1 to 16.");
    RTX_OPTION("rtx.autoExposure.halo", float, centreWeight, 0.75f,
               "Halo Meter: how much more the middle of the frame counts than the edges. 0 meters the whole frame "
               "evenly, 1 ignores the edges entirely. The falloff is a circle in units of half the frame height, "
               "centered 10% of the frame height below the middle so the sky at the top counts less.");
    RTX_OPTION("rtx.autoExposure.halo", float, minEv, -16.0f,
               "Halo Meter: the lowest exposure, in stops. The addon allows -24 to 0.");
    RTX_OPTION("rtx.autoExposure.halo", float, maxEv, 4.0f,
               "Halo Meter: the highest exposure, in stops. 4 (16x) suits a game in its own light units and keeps dark "
               "interiors and nights from being lifted into noise. The addon uses 8 (256x). A game calibrated to "
               "physical units through a sky provider (NUMOS, where scene EV100 is about meter EV + 16) needs about 16, "
               "and keeps nights and interiors dark with the compensation curve (rtx.autoExposure.halo.compensation*). "
               "Range 0 to 24.");
    RTX_OPTION("rtx.autoExposure.halo", bool, demodulateAlbedo, true,
               "Halo Meter: meters the lighting rather than the image. Each pixel is divided by its albedo (at least "
               "0.05) and multiplied by 0.18, so dark and pale textures under the same light meter the same. Sky pixels "
               "count as albedo 1. This is the addon's behaviour. Turn it off only to compare.");
    RTX_OPTION("rtx.autoExposure.halo", bool, excludeViewModel, true,
               "Halo Meter: ignores view model pixels (the first-person weapon and hands), like the addon's "
               "first-person meter mask. Pixels drawn with the view model camera count as view model also when no "
               "view model copy is traced. Pixels seen through a lens are metered. While the view model's share of the "
               "metered frame spikes (rtx.autoExposure.halo.excludeViewModelSpikeMargin) or exceeds "
               "rtx.autoExposure.halo.excludeViewModelHoldThreshold, the exposure holds for up to half a second.");
    RTX_OPTION_ARGS("rtx.autoExposure.halo", float, excludeViewModelHoldThreshold, 1.0f,
                    "Halo Meter: the share of the metered frame, from 0 to 1, above which excluded view model pixels make "
                    "the exposure hold for up to half a second instead of adapting. 1 never holds this way. About 0.85 suits a game "
                    "whose weapon can fill most of the view.",
                    args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION_ARGS("rtx.autoExposure.halo", float, excludeViewModelSpikeMargin, 1.0f,
                    "Halo Meter: how far, from 0 to 1, the view model's share of the metered frame must rise above its "
                    "average over about the last second to hold the exposure for up to half a second, as when a sight "
                    "kicks back into the frame. The average resets on camera cuts. 1 never holds this way. About 0.15 catches "
                    "aiming and recoil.",
                    args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION("rtx.autoExposure.halo", float, skyWeightMax, 1.0f,
               "Halo Meter: the metering weight of a bright sky pixel relative to scene surfaces. The weight fades with "
               "the sky's own brightness between rtx.autoExposure.halo.skyLumLow and skyLumHigh, so a day sky counts, "
               "dusk less and a night sky barely at all. Otherwise a night sky meters as near-black and pushes exposure "
               "to its maximum. 0 = never meter the sky.");
    RTX_OPTION("rtx.autoExposure.halo", float, skyLumLow, 0.01f,
               "Halo Meter: sky radiance (the linear channel average, before exposure) at or below which a sky pixel "
               "has no metering weight.");
    RTX_OPTION("rtx.autoExposure.halo", float, skyLumHigh, 0.1f,
               "Halo Meter: sky radiance at or above which a sky pixel has the full rtx.autoExposure.halo.skyWeightMax "
               "weight. Set it at or below skyLumLow for full weight at any brightness.");
    RTX_OPTION("rtx.autoExposure.halo", float, meanFloorEv, -24.0f,
               "Halo Meter: the darkest scene the meter believes, in stops (log2 of the metered grey-card level). "
               "Exposure can then never exceed target / 2^meanFloorEv, however dark the frame, which acts as a second "
               "exposure limit in scene terms. -24 = off, so rtx.autoExposure.halo.maxEv is the only limit. With a "
               "physically calibrated sky (NUMOS), values above about -20 hold every night at a fixed exposure. In a "
               "game's own units it only matters if set above log2(target) - maxEv.");
    RTX_OPTION_ARGS("rtx.autoExposure.halo", float, pixelFloor, 1e-4f,
               "Halo Meter: the darkest light a pixel counts as, in linear scene units before exposure. A frame darker "
               "than this is shown darker, it gets no more exposure. The light of a physically calibrated sky (NUMOS) "
               "while the sun is 5 to 10 degrees under the horizon is far below the default, so a game plugin can lower "
               "it for dusk and dawn. Range 1e-8 to 1.",
               args.minValue = 1e-8f, args.maxValue = 1.0f);
    RTX_OPTION("rtx.autoExposure.halo", float, minCoverage, 0.05f,
               "Halo Meter: holds the current exposure while less than this fraction of the centre-weighted frame is "
               "scene surface (not sky or view model), for example when looking straight up at a night sky. 0 = never "
               "hold. Range 0 to 0.5.");
    RTX_OPTION("rtx.autoExposure.halo", float, holdMaxStops, 0.0f,
               "Halo Meter: how far, in stops, an exposure held by rtx.autoExposure.halo.minCoverage may be from the one "
               "a bright sky in view asks for. It adapts to within this range. Without a limit, looking up while a night "
               "turns into a day keeps the night's exposure and shows a white picture. A night sky sets no limit. "
               "0 = no limit, 2 suits a game with a day and a night. Range 0 to 16.");
    RTX_OPTION("rtx.autoExposure.halo", bool, excludeGlowBeforeSky, false,
               "Halo Meter: leaves out the glow of effects in front of the sky, such as auroras. Needs a sky provider "
               "(NUMOS). With rtx.hostCalibration.emissiveBlendsFollowExposure that glow follows the exposure, so an "
               "effect that fills the view would otherwise drive the exposure to its floor.");
    RTX_OPTION("rtx.autoExposure.halo", bool, excludeGlowBeforeSurfaces, false,
               "Halo Meter: leaves out the glow of effects in front of surfaces as well, such as clouds on a mountain or a "
               "fire. A pixel counts only for what the surface behind the effect adds. Turn it on for a game whose effects "
               "follow the exposure (rtx.hostCalibration.emissiveBlendsFollowExposure): bright clouds would otherwise "
               "darken the landscape around them. Needs a sky provider (NUMOS).");
    RTX_OPTION("rtx.autoExposure.halo", bool, excludeHaze, false,
               "Halo Meter: leaves out the haze and the clouds in front of surfaces, so the exposure goes by the light on the "
               "land and not by the air before it. The meter divides each pixel by the surface's albedo, so without this, haze "
               "in front of dark trees counts as several times the light it is, and misty views come out too dark, most of "
               "all with a low sun. Needs rtx.autoExposure.halo.excludeGlowBeforeSurfaces, a sky provider (NUMOS) and "
               "rtx.atmosphere.hazeMode v3.");
    RTX_OPTION("rtx.autoExposure.halo", float, brightLimit, 0.0f,
               "Halo Meter: the highest mean level the exposed picture may have (scene light times exposure, before the tone "
               "curve; a grey card sits at rtx.autoExposure.halo.target). The meter takes the mean of the stops, so from under a "
               "dark roof, in a doorway or a cave mouth it goes by the dark and the land outside turns white; the plain mean goes "
               "by the bright part. It only ever darkens the picture. A pixel counts up to a level of 2, so a flame or the sun's "
               "disc hardly matters. About 0.3. Range 0 to 4, 0 = no limit.");
    RTX_OPTION("rtx.autoExposure.halo", float, compensationNightStops, 0.0f,
               "Halo Meter compensation curve: the exposure bias, in stops, for scenes at or below "
               "rtx.autoExposure.halo.compensationNightEv (the EV100 of the metered grey card). It fades linearly to 0 "
               "at rtx.autoExposure.halo.compensationDayEv. Negative values keep nights darker than mid grey, as they "
               "look to the eye (about -2 to -4). 0 = no curve.");
    RTX_OPTION("rtx.autoExposure.halo", float, compensationNightEv, 0.0f,
               "Halo Meter compensation curve: the scene EV100 at and below which the full "
               "rtx.autoExposure.halo.compensationNightStops applies. A moonlit landscape is about -2 to -3, deep "
               "twilight or a street under lamps about 0 to 4. EV100 needs a calibrated sky provider (NUMOS). Without "
               "one it is measured in Remix units.");
    RTX_OPTION("rtx.autoExposure.halo", float, compensationDayEv, 12.0f,
               "Halo Meter compensation curve: the scene EV100 at and above which no compensation applies. An interior "
               "is about 5 to 7, an overcast day 12 and sunlight 15. With the night at EV 0 and the day at 12, a dim "
               "interior gets about half the night bias, so it stays darker than mid grey.");
    RTX_OPTION("rtx.autoExposure.halo", float, saturatedLightWeight, 0.0f,
               "Halo Meter: how much the strongest colour channel counts against the channel average when metering. "
               "0 meters the plain average, so a scene lit by one strong hue meters like a neutral one and that hue "
               "can be driven about 2x over the target and clip. 0.5 meters halfway towards the strongest channel, "
               "which keeps saturated lamp light out of clipping and leaves neutral scenes unchanged. Range 0 to 1.");
    RTX_OPTION("rtx.autoExposure.halo", bool, addonFaithful, false,
               "Halo Meter: uses the addon's exact sky handling: the sky metered at albedo 1 with full weight at any "
               "brightness, no mean floor and no hold. Overrides rtx.autoExposure.halo.skyWeightMax, skyLumLow, "
               "skyLumHigh, meanFloorEv, minCoverage, holdMaxStops, excludeGlowBeforeSky, excludeGlowBeforeSurfaces and "
               "excludeHaze. Use it with rtx.autoExposure.halo.maxEv = 8 for the addon's limit.");
  };

}
