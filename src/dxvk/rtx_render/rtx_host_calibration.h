#pragma once

// The host's light calibration.
//
// A game's lights and emissives come in the game's own units, while a physical sky provider (NUMOS) lights the
// scene in physical units (FrameOutputs::luxPerUnit: one Remix illuminance unit in lux). These options convert
// the game's units to the same physical scale, so a street lamp and the moon land at their real ratio.
//
//   lightsEv            every game / API / converted light (not the sky provider's own sun, moons and
//                       lightning), as a scale 2^lightsEv on their radiance;
//   emissiveOffsetEv    emissive surfaces relative to the lights: their scale is 2^(lightsEv + emissiveOffsetEv).
//                       Games usually author emissives and lights on different scales, hence a separate offset,
//                       stated relative to the lights so the two move together.
//
// Both default to 0, which takes the game's units as Remix's. rtx.emissiveIntensity and
// rtx.lightConversionIntensityFactor stay content factors at 1, and a game integration's own light gain should
// only match the engine's falloff. Measure with the photometer (dev menu, Diagnostics) and the handoff's procedure.

#include <algorithm>
#include <cmath>

#include "rtx_option.h"

namespace dxvk {

  class HostCalibration {
  public:
    RTX_OPTION("rtx.hostCalibration", float, lightsEv, 0.0f,
               "Converts the game's light units to physical units: the radiance of every game, API and converted light "
               "is scaled by 2^lightsEv (stops). The sky provider's own lights (the NUMOS sun, moons and lightning) are "
               "physical already and are not scaled. 0 = use the game's units as they are. Measure it with the "
               "photometer (Diagnostics).");
    RTX_OPTION("rtx.hostCalibration", float, emissiveOffsetEv, 0.0f,
               "The level of emissive surfaces relative to the lights, in stops: emissives are scaled by 2^(lightsEv + "
               "emissiveOffsetEv). Games author emissives and lights on different scales, and this sets the difference.");

    RTX_OPTION("rtx.hostCalibration", float, nearLightLimit, 0.0f,
               "The most a single small round light gives a surface right next to it, in the game's own light units (before "
               "lightsEv): radiance x pi x radius^2 / distance^2 never passes this value. A game's lamp shines from a point "
               "in the air and is at its brightest a fixed level, while a light at the tip of a flame burns out the candle, "
               "the hearth or the wall beside it. Light further away hardly changes: it falls by half at the distance where "
               "the light alone would give this value. Applies to sphere lights without a projected image. 0 = off, the "
               "physical falloff.");

    RTX_OPTION("rtx.hostCalibration", bool, exposureRelativeEmissiveBlends, false,
               "Caps the brightest colour channel of blended surfaces that emit (the alpha-blended, additive and "
               "screen-blended effects a game adds on top of its lit image: fire, explosions, muzzle flashes, sparks, "
               "glows) at emissiveBlendDisplayLevel for the current exposure, scaling the other channels with it. An "
               "over-driven coloured effect keeps its colour instead of the tone mapper turning it white; effects below "
               "the cap keep their physical emission.");
    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendDisplayLevel, 0.5f,
               "With exposureRelativeEmissiveBlends: the exposed level, before tone mapping, that a blended emitter's "
               "brightest channel may reach. Range 0 to 16; around 1 is display white.");
    RTX_OPTION("rtx.hostCalibration", bool, emissiveBlendsKeepShading, false,
               "With exposureRelativeEmissiveBlends: emissiveBlendDisplayLevel is the level of a pure white, fully opaque "
               "part of a blended emitter, and its darker and fainter parts stay below it in proportion. Without it every "
               "part that would be brighter than that level is cut off there, so in a dark place a faint beam of light or a "
               "glow turns into a flat patch.");
    RTX_OPTION("rtx.hostCalibration", bool, emissiveBlendsFadeInGamma, false,
               "With emissiveBlendsKeepShading: a see-through part of an effect that adds light is as faint as in a game that "
               "adds it to its finished, gamma encoded picture. Without it an effect with an opacity of 10 % looks about a "
               "third as bright as a solid one, so the soft glow around a muzzle flash or a lamp turns into a bright disc. "
               "Layers of a view model that add light then reach emissiveBlendDisplayLevel too, instead of following "
               "exposureRelativeViewModelEmissive.");
    RTX_OPTION("rtx.hostCalibration", bool, emissiveBlendsFollowExposure, false,
               "With emissiveBlendsKeepShading: blended emitters are also brightened to emissiveBlendDisplayLevel where the "
               "exposure is low, so a fire looks the same in daylight as at night, as a game draws it over its finished "
               "picture. Without it an effect emits a fixed amount of light, which is lost beside the sun. An effect with the "
               "intensity of rtx.emissiveBlendOverrideEmissiveIntensity or more reaches the level, and a weaker one stays "
               "below it in proportion.");
    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendWhiteIntensity, 0.0f,
               "With emissiveBlendsKeepShading: the material emissive intensity at which a blended emitter's white is at "
               "emissiveBlendDisplayLevel. A stronger emitter is brighter by the ratio, up to emissiveBlendStrongDisplayLevel, and "
               "keeps its colour. See-through parts gain less, so faint haze stays faint. Games draw neon signs with such "
               "strengths. Without it a sign is only as bright as one of strength 1. Set it to "
               "rtx.worldSpaceCapture.unlitColorIntensity where that is used. 0 = off.");
    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendStrongDisplayLevel, 4.0f,
               "With emissiveBlendWhiteIntensity: the exposed level, before tone mapping, that the white of the strongest blended "
               "emitters reaches. Not lower than emissiveBlendDisplayLevel.");

    RTX_OPTION("rtx.hostCalibration", bool, exposureRelativeViewModelEmissive, false,
               "View model surfaces that glow (a first-person weapon's lights, a wrist computer's screen and lamps) glow "
               "relative to the exposure: their emission is multiplied by viewModelEmissiveReferenceExposure / exposure, "
               "so they look the same on screen in a dark room as in daylight, as a game draws them. Without it, auto "
               "exposure lifting a dark scene lifts these too, and a lit screen turns into a flat, clipped colour. Applies "
               "to every hit on a view model surface, so the light such a screen casts on the hands follows too. Its blended "
               "layers (a lamp's glow, a muzzle flash) follow this instead of exposureRelativeEmissiveBlends, unless "
               "emissiveBlendsFadeInGamma is on.");
    RTX_OPTION("rtx.hostCalibration", float, viewModelEmissiveReferenceExposure, 1.0f,
               "With exposureRelativeViewModelEmissive: the exposure (linear, rtx.tonemap.exposureBias included) at which "
               "view model surfaces glow at their authored level. Higher values make them brighter. Range 0.01 to 1024.");

    RTX_OPTION("rtx.hostCalibration", float, seenEmissiveDisplayLevel, 0.0f,
               "The brightest a glowing surface looks when the camera sees it directly, through glass or in a mirror: the "
               "exposed level, before tone mapping, of a solid white emitter with a material emissive intensity of 1. All "
               "directly seen emitters are dimmed by the same factor, so they keep their colours and their brightness "
               "relative to each other, and the light they cast on their surroundings stays the same. Use it when lit "
               "signs, lamps and screens burn out to white in dark scenes. With a game whose emitters have an intensity "
               "of 64, 1/64 shows white at about display white. The colour of rtx.worldSpaceCapture.clearColorIntensity "
               "behind the windows of a room is dimmed in the same way. Blended effects follow emissiveBlendDisplayLevel, and view "
               "models follow viewModelEmissiveReferenceExposure where those are on. Range 0 to 16. 0 = off.");

    RTX_OPTION("rtx.hostCalibration", float, viewerLight, 0.0f,
               "A faint light from the viewer's side on people (instances with REMIXAPI_INSTANCE_CATEGORY_BIT_VIEWER_LIT, or "
               "rtx.viewerLitTextures). Many games light their characters like this so that faces stay readable, and without it "
               "they look too dark beside the room around them. The value is its strength as a multiple of the average light in "
               "the picture, as the auto exposure measures it, so it fades in dark places. It is only seen by the camera: it "
               "casts no shadows and lights nothing else. About 1 to 2 comes close to such games. Range 0 to 8; 0 = off. Needs "
               "rtx.preExposure.enable and the auto exposure.");

    RTX_OPTION("rtx", bool, emissiveFollowsAlphaBlend, false,
               "A surface with standard (or reverse) alpha blending emits in proportion to its opacity, as the game's "
               "blend (source x alpha) shows it. Off, its emission ignores the opacity, so a glowing particle card glows "
               "over its whole rectangle, transparent texels included. The additive blend modes already scale emission "
               "by alpha.");

    static float lightScale() { return std::exp2(lightsEv()); }

    // The distance that is added (as a square) to the distance from a sphere light so that its irradiance stays below
    // nearLightLimit. In the game's light units, before lightsEv and the pre-exposure. 0 = physical falloff.
    static float nearLightSoftening(const float radianceLuminance, const float radius, const float limit) {
      const float intensity = radianceLuminance * 3.14159265f * radius * radius;
      if (!(limit > 0.0f) || !std::isfinite(intensity) || !(intensity > 0.0f)) {
        return 0.0f;
      }
      // Half floats carry it to the shaders.
      return std::min(std::sqrt(intensity / limit), 65000.0f);
    }

    // rtx.hostCalibration.viewerLight as radiance on a white surface that faces the camera, without the pre-exposure.
    static float viewerLightRadiance(const float averageLight) {
      const float strength = viewerLight();
      if (!std::isfinite(strength) || !std::isfinite(averageLight) || !(averageLight > 0.0f)) {
        return 0.0f;
      }
      return std::clamp(strength, 0.0f, 8.0f) * averageLight;
    }

    static float emissiveScale() { return std::exp2(lightsEv() + emissiveOffsetEv()); }

    // The exposed level, before tone mapping, that a white, opaque blended emitter with a material intensity of 1 shows, as
    // opaqueSurfaceMaterialInteractionCreate works it out. emissiveIntensity: rtx.emissiveIntensity.
    // referenceIntensity: rtx.emissiveBlendOverrideEmissiveIntensity.
    static float emissiveBlendShown(const float emissiveIntensity, const float referenceIntensity, const float exposure) {
      const float shown = emissiveIntensity * emissiveScale() * exposure;
      if (!exposureRelativeEmissiveBlends()) {
        return shown;
      }
      const float level = std::max(emissiveBlendDisplayLevel(), 0.0f);
      return emissiveBlendsKeepShading() && emissiveBlendsFollowExposure() && referenceIntensity > 0.0f
        ? level / std::max(referenceIntensity, 1.0f) : std::min(shown, level);
    }
  };

}
