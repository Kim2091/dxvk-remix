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
    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendMinDisplayLevel, 0.0f,
               "The exposed level, before tone mapping, that a blended emitter (flames, sparks, mist, glows) of emissive "
               "intensity and colour 1 shows at least. A game draws these effects over its lit image at a fixed level, while "
               "their emission here follows lightsEv and emissiveOffsetEv, so a scale that suits glowing surfaces can leave "
               "the effects far too dark. Raises all blended emitters by the same factor, never lowers them. The cap of "
               "exposureRelativeEmissiveBlends applies afterwards. Range 0 to 16; 0 = off.");
    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendMaxDisplayLevel, 0.0f,
               "The exposed level, before tone mapping, that a blended emitter of emissive intensity and colour 1 shows at most. "
               "The emission of effects follows the exposure, and where the exposure goes by dark land alone (dusk under a "
               "bright sky), foam and mist come out several times brighter than the game draws them. Lowers all blended "
               "emitters by the same factor. Never below emissiveBlendMinDisplayLevel. Range 0 to 16; 0 = off.");

    RTX_OPTION("rtx.hostCalibration", float, glowingSurfaceMaxDisplayLevel, 0.0f,
               "The exposed level, before tone mapping, that the brightest channel of a solid glowing surface (coals, lamp glass, lit "
               "windows, lava) shows at most where the camera sees it, directly or in a mirror. The other channels keep their ratio to "
               "it, so orange coals stay orange in a dark room, where the exposure would turn them plain white. The light such a "
               "surface throws on others stays what it is. Around 1 is display white before the tone curve. Range 0 to 64; 0 = off.");

    RTX_OPTION("rtx.hostCalibration", float, emissiveBlendAddedOver, 0.0f,
               "Additive effects (shafts of light, glows, flames, sparks) look as if they were added to the finished picture, as a "
               "game does it, instead of adding light. The value is the display level (0 to 1) of what is taken to lie behind "
               "them. Added as light, a faint effect hardly shows in a dark room and its color is too strong. An effect of full "
               "brightness does not change. About 0.2 suits dark rooms, lower values lift faint effects less. Range 0 to 1, 0 = "
               "off. Best with emissiveBlendMinDisplayLevel.");

    RTX_OPTION("rtx.hostCalibration", float, viewerLight, 0.0f,
               "A faint light from the viewer's side on people (instances with REMIXAPI_INSTANCE_CATEGORY_BIT_VIEWER_LIT, or "
               "rtx.viewerLitTextures). Many games light their characters like this so that faces stay readable, and without it "
               "they look too dark beside the room around them. The value is its strength as a multiple of the average light in "
               "the picture, as the auto exposure's halo meter measures it, so it fades in dark places. It is only seen by the "
               "camera: it casts no shadows and lights nothing else. About 1 to 2 comes close to such games. Range 0 to 8; "
               "0 = off. Needs rtx.preExposure.enable.");

    RTX_OPTION("rtx.hostCalibration", bool, exposureRelativeViewModelEmissive, false,
               "View model surfaces that glow (a first-person weapon's lights, a wrist computer's screen and lamps) glow "
               "relative to the exposure: their emission is multiplied by viewModelEmissiveReferenceExposure / exposure, "
               "so they look the same on screen in a dark room as in daylight, as a game draws them. Without it, auto "
               "exposure lifting a dark scene lifts these too, and a lit screen turns into a flat, clipped colour. Applies "
               "to every hit on a view model surface, so the light such a screen casts on the hands follows too.");
    RTX_OPTION("rtx.hostCalibration", float, viewModelEmissiveReferenceExposure, 1.0f,
               "With exposureRelativeViewModelEmissive: the exposure (linear, rtx.tonemap.exposureBias included) at which "
               "view model surfaces glow at their authored level. Higher values make them brighter. Range 0.01 to 64.");

    RTX_OPTION("rtx.hostCalibration", bool, glowTextureFollowsSurface, false,
               "Glow textures work as in a game's own lighting shader: surface colour x glow colour x glow map. The material's "
               "emissive colour multiplies the emissive texture, which it otherwise only replaces when there is none, and an "
               "emissive texture other than the albedo texture is multiplied by the surface's colour too. For a host that "
               "sends a game's glow colour with every glow texture (white where the game has none). Opaque materials.");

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
    static float emissiveScale() { return std::exp2(lightsEv() + emissiveOffsetEv()); }

    // The factor that brings a blended emitter of intensity 1 between emissiveBlendMinDisplayLevel and
    // emissiveBlendMaxDisplayLevel at this exposure. 1 where it is between them already.
    static float emissiveBlendGain(const float exposure) {
      const float level = std::clamp(emissiveBlendMinDisplayLevel(), 0.0f, 16.0f);
      const float most = std::clamp(emissiveBlendMaxDisplayLevel(), 0.0f, 16.0f);
      if (!(level > 0.0f || most > 0.0f) || !std::isfinite(exposure) || !(exposure > 0.0f)) {
        return 1.0f;
      }
      const float shown = exposure * emissiveScale();
      if (most > 0.0f && shown > std::max(most, level)) {
        return std::max(most, level) / shown;
      }
      // 2^24: far beyond any real scene, and it keeps the product with the pre-exposure finite in half floats.
      return shown > 0.0f ? std::clamp(level / shown, 1.0f, 16777216.0f) : 1.0f;
    }

    // rtx.hostCalibration.viewerLight as radiance on a white surface that faces the camera, without the pre-exposure.
    static float viewerLightRadiance(const float averageLight) {
      const float strength = viewerLight();
      if (!std::isfinite(strength) || !std::isfinite(averageLight) || !(averageLight > 0.0f)) {
        return 0.0f;
      }
      return std::clamp(strength, 0.0f, 8.0f) * averageLight;
    }

    // glowingSurfaceMaxDisplayLevel as a radiance at this exposure, without the pre-exposure. 0 = no limit.
    static float glowingSurfaceMost(const float exposure) {
      const float level = glowingSurfaceMaxDisplayLevel();
      if (!std::isfinite(level) || !(level > 0.0f) || !std::isfinite(exposure) || !(exposure > 0.0f)) {
        return 0.0f;
      }
      return std::min(level, 64.0f) / exposure;
    }

    static float addedOver() {
      const float over = emissiveBlendAddedOver();
      return std::isfinite(over) ? std::clamp(over, 0.0f, 1.0f) : 0.0f;
    }

    // The radiance of a blended emitter of intensity and colour 1, without the pre-exposure.
    static float emissiveBlendOne(const float emissiveIntensity, const float exposure) {
      return emissiveIntensity * emissiveScale() * emissiveBlendGain(exposure);
    }

    // The radiance a blended emitter of this emissive colour x intensity shows, as the path tracer gives it to a blended
    // material (without the pre-exposure): the scales, the lowest level and the cap above.
    static Vector3 emissiveBlendRadiance(const Vector3& emission, const float emissiveIntensity, const float exposure) {
      Vector3 radiance = emission * emissiveBlendOne(emissiveIntensity, exposure);
      if (exposureRelativeEmissiveBlends() && std::isfinite(exposure) && exposure > 0.0f) {
        const float cap = std::max(emissiveBlendDisplayLevel(), 0.0f) / exposure;
        const float peak = std::max({ radiance.x, radiance.y, radiance.z });
        if (cap > 0.0f && peak > cap) {
          radiance *= cap / peak;
        }
      }
      return radiance;
    }
  };

}
