/*
* Halo Meter auto exposure, pass 1 of 2: per-tile weighted log sums.
*
* Provenance: a Slang port of the `Meter` compute entry point in shaders/composite.hlsl
* of the "halocedlaart" Halo CE (MCC) path-tracer ReShade addon (archive
* halocedlaart5.rar, RenoDX-based) by TheGreatHmmmmm, who licensed it to this project under
* the MIT License (Copyright (c) 2026 TheGreatHmmmmm; the full notice is in ThirdPartyLicenses.txt).
* The addon builds on Prism, whose MIT notice is reproduced below.
*
*   MIT License
*
*   Copyright (c) 2026 Musa Haji
*   Copyright (c) 2026 OopyDoopy / KickFister / Jon
*
*   Permission is hereby granted, free of charge, to any person obtaining a copy
*   of this software and associated documentation files (the "Software"), to deal
*   in the Software without restriction, including without limitation the rights
*   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
*   copies of the Software, and to permit persons to whom the Software is
*   furnished to do so, subject to the following conditions:
*
*   The above copyright notice and this permission notice shall be included in all
*   copies or substantial portions of the Software.
*
*   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
*   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
*   SOFTWARE.
*
* The meter takes the channel average rather than luminance, so a scene lit by one hue meters
* like a neutral one. It takes the geometric mean, so a small bright object moves exposure only
* a little. It is center weighted with a circular falloff in units of half the frame height,
* around a point 10% of the frame height below the middle, so the sky at the top of the frame
* counts less.
* It meters lighting like an incident meter: each pixel is divided by its albedo and multiplied
* by an 18% card.
*
* Inputs: the post-upscale linear HDR output before exposure, PrimaryAlbedo at render
* resolution (sky counts as albedo 1), and the view-model bits of SharedFlags and PrimarySurfaceFlags as the mask.
* Each tile also writes its metered weight with the view model included, so the resolve can hold the exposure while
* the view model covers most of the frame.
*/
#include "rtx/pass/tonemap/tonemapping.h"
#include "rtx/utility/glow_fog.slangh"

[[vk::binding(AUTO_EXPOSURE_HALO_COLOR_INPUT)]]
RWTexture2D<float4> InColorBuffer;

[[vk::binding(AUTO_EXPOSURE_HALO_ALBEDO_INPUT)]]
Texture2D<float4> PrimaryAlbedo;

[[vk::binding(AUTO_EXPOSURE_HALO_LINEAR_VIEW_Z_INPUT)]]
Texture2D<float> PrimaryLinearViewZ;

layout(r16ui, binding = AUTO_EXPOSURE_HALO_SHARED_FLAGS_INPUT)
Texture2D<uint16_t> SharedFlags;

layout(r8ui, binding = AUTO_EXPOSURE_HALO_PRIMARY_SURFACE_FLAGS_INPUT)
Texture2D<uint> PrimarySurfaceFlags;
// What glows in front of a pixel's surface or sky (geometry_resolver.slangh), or the haze in front of a surface
// (storeHazeForMeter in composite.comp.slang, w < 0). The sky provider only.
layout(rgba16f, binding = AUTO_EXPOSURE_HALO_FOREGROUND_INPUT)
Texture2D<float4> AtmosphereForeground;

// Per tile: x = sum(w * log), y = sum(w), z = sum of centre weight over in-scene surface
// (non-sky, non-view-model) pixels, w = sum of centre weight over all pixels. z / w is the
// coverage the resolve uses to decide whether there is anything worth metering.
layout(rgba32f, binding = AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT)
RWTexture2D<float4> OutPartials;

// The last exposure (auto_exposure_halo_resolve): x = the exposure, y = 1 once anything was metered.
layout(rgba32f, binding = AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT)
RWTexture1D<float4> InState;

layout(push_constant)
ConstantBuffer<ToneMappingHaloMeterArgs> cb;

// Floor under the albedo divisor. It caps the gain on specular and emissive light at 20x.
static const float kMeterAlbedoFloor = 0.05f;
// The grey card the demodulated lighting is put back onto (incident-meter convention).
static const float kMeterReferenceAlbedo = 0.18f;

// rtx.autoExposure.halo.brightLimit: a pixel counts up to this exposed level, so a small flame or the sun's disc, which are
// white at any exposure, do not darken the picture.
static const float kBrightPixelLevel = 2.0f;

static const uint kMeterThreads = AUTO_EXPOSURE_HALO_TILE * AUTO_EXPOSURE_HALO_TILE;

// GeometryFlags::isViewModel is bit 2. It is read directly to avoid the headers
// rtx/utility/geometry_flags.slangh pulls in.
static const uint kGeometryFlagIsViewModel = 1u << 2;
// MotionBlurSurfaceFlags::isFirstPerson is bit 4 of PrimarySurfaceFlags: the surface is drawn with the view model
// camera, also when no view model copy is traced.
static const uint kSurfaceFlagIsFirstPerson = 1u << 4;
// GeometryFlags::performPSTR and performPSRR: such a pixel holds a direction in AtmosphereForeground.
static const uint kGeometryFlagsPsr = (1u << 7) | (1u << 8);

groupshared float g_meterLogSum[kMeterThreads];
groupshared float g_meterWeightSum[kMeterThreads];
groupshared float g_meterSurfaceSum[kMeterThreads];
groupshared float g_meterCentreSum[kMeterThreads];
// The metered weight with the view model included.
groupshared float g_meterAllWeightSum[kMeterThreads];
// The radiance as the picture shows it and the number of pixels in it, while brightLimit is above 0.
groupshared float2 g_meterBrightSum[kMeterThreads];

float meterWeight(uint2 pixel, uint2 size)
{
  const float2 uv = (float2(pixel) + 0.5f) / float2(size);
  // The weighting center sits 10% of the frame height below the middle, so the sky that fills
  // the top of the frame does not dominate the meter.
  float2 offset = (uv - float2(0.5f, 0.6f)) * 2.0f;
  // Units of half the frame height: a circle on screen, not an ellipse.
  offset.x *= float(size.x) / max(float(size.y), 1.0f);
  return 1.0f - saturate(cb.centreWeight) * smoothstep(0.0f, 1.0f, length(offset));
}

void meterReduce(uint index)
{
  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint stride = kMeterThreads / 2u; stride > 0u; stride >>= 1u)
  {
    if (index < stride)
    {
      g_meterLogSum[index] += g_meterLogSum[index + stride];
      g_meterWeightSum[index] += g_meterWeightSum[index + stride];
      g_meterSurfaceSum[index] += g_meterSurfaceSum[index + stride];
      g_meterCentreSum[index] += g_meterCentreSum[index + stride];
      g_meterAllWeightSum[index] += g_meterAllWeightSum[index + stride];
      g_meterBrightSum[index] += g_meterBrightSum[index + stride];
    }
    GroupMemoryBarrierWithGroupSync();
  }
}

[shader("compute")]
[numthreads(AUTO_EXPOSURE_HALO_TILE, AUTO_EXPOSURE_HALO_TILE, 1)]
void main(uint2 id : SV_DispatchThreadID, uint2 group : SV_GroupID, uint index : SV_GroupIndex)
{
  uint2 size;
  InColorBuffer.GetDimensions(size.x, size.y);

  float weight = 0.0f;
  float weightedLog = 0.0f;
  float surfaceWeight = 0.0f;
  float allWeight = 0.0f;
  float centreWeight = 0.0f;
  float2 bright = float2(0.0f);

  if (all(id < size))
  {
    uint2 gbufferSize;
    PrimaryAlbedo.GetDimensions(gbufferSize.x, gbufferSize.y);

    // The G-buffer is at render resolution, so it is read with a nearest lookup.
    // Filtering across a material edge would be worse.
    const float2 gbufferUv = (float2(id) + 0.5f) / float2(size);
    const uint2 gbufferPixel = min(uint2(gbufferUv * float2(gbufferSize)), gbufferSize - 1u);

    // Physical units, so the sky thresholds, mean floor and EV limits keep their meaning.
    const float3 rawRadiance = InColorBuffer[id].rgb * cb.invPreExposure;
    // A non-finite pixel would pin the exposure at its floor for good, so it is left out of the meter.
    // It still counts as scene coverage.
    const bool finitePixel = all(isfinite(rawRadiance));
    float3 radiance = finitePixel ? max(rawRadiance, float3(0.0f)) : float3(0.0f);

    const float primaryLinearViewZ = PrimaryLinearViewZ[gbufferPixel];
    const bool primaryMiss = primaryLinearViewZ == cb.primaryMissLinearViewZ;

    // Effects in front of the sky are left out. With rtx.hostCalibration.emissiveBlendsFollowExposure their glow follows
    // the exposure, so one that fills the view (an aurora, a sky made of effects) would drive the exposure to its floor.
    if (primaryMiss && cb.excludeGlowBeforeSky != 0 && (uint(SharedFlags[gbufferPixel]) & kGeometryFlagsPsr) == 0)
    {
      radiance = max(radiance - AtmosphereForeground[gbufferPixel].rgb * cb.invPreExposure, float3(0.0f));
    }

    // What lies in front of a surface comes off in the reverse order of the composite pass, which lays the haze over it, then
    // the fog that shines by itself, then the effects. The depth of a pixel seen in a mirror or through water is not that of
    // its fog, and its AtmosphereForeground holds a direction, so such a pixel stays as it is.
    const bool surfacePixel = !primaryMiss && (uint(SharedFlags[gbufferPixel]) & kGeometryFlagsPsr) == 0;
    const float2 view = (gbufferUv * 2.0f - 1.0f) * float2(cb.viewTangentX, cb.viewTangentY);
    const float surfaceDistance = abs(primaryLinearViewZ) * sqrt(1.0f + dot(view, view));
    const float4 foreground = surfacePixel && cb.glowUnitsPerKm > 0.0f ? AtmosphereForeground[gbufferPixel] : float4(0.0f);

    // Effects in front of a surface: a cloud on a mountain, a fire. Their glow follows the exposure as well, so the
    // pixel counts only for what the surface behind adds. AtmosphereForeground.w is the distance of the nearest effect,
    // or of the surface itself where only that one glows; such a surface stays in the meter.
    float surfaceShare = 1.0f;
    if (foreground.w > 0.0f && foreground.w * cb.glowUnitsPerKm < 0.99f * surfaceDistance)
    {
      const float glow = (foreground.r + foreground.g + foreground.b) * cb.invPreExposure;
      const float total = radiance.r + radiance.g + radiance.b;
      surfaceShare = total > 0.0f && isfinite(glow) ? saturate(1.0f - glow / total) : 1.0f;
      radiance *= surfaceShare;
    }

    // The fog that shines by itself: only the light of the surface behind it counts. The same as applyGlowFog in the
    // composite pass.
    if (surfacePixel && cb.glowFogMax > 0.0f)
    {
      const float share = glowFogShare(surfaceDistance, cb.glowFogStart, cb.glowFogInverseRange, cb.glowFogPower, cb.glowFogMax,
                                       cb.glowFogCutAtMax != 0);
      float2 weights = glowFogWeights(share, cb.glowFogDisplayBlend != 0);
      const float3 fogRadiance = glowFogRadianceAt(share, cb.glowFogNearRadiance, cb.glowFogRadiance);
      if (cb.glowFogDisplayBlend != 0 && cb.glowFogSurfaceLight > 0.0f)
      {
        const float3 albedo = PrimaryAlbedo[gbufferPixel].rgb;
        weights.y = glowFogSurfaceKept(share, max(albedo.r, max(albedo.g, albedo.b)) * cb.glowFogSurfaceLight,
                                       max(fogRadiance.r, max(fogRadiance.g, fogRadiance.b)));
      }
      radiance = max(radiance - fogRadiance * weights.x, float3(0.0f)) / max(weights.y, 0.05f);
    }

    // rtx.autoExposure.halo.excludeHaze: the air in front of the surface, as the composite pass stored it. Divided by a
    // dark surface's albedo below, haze counts as several times the light it is, and every misty view came out too dark.
    // Only the light of the surface itself counts, as it is without the air. The less of it is left, the less the pixel.
    const float3 seen = radiance;  // with the haze, for brightLimit
    if (foreground.w < 0.0f)
    {
      const float through = min(-foreground.w, 1.0f);
      const float haze = (foreground.r + foreground.g + foreground.b) * cb.invPreExposure;
      const float total = radiance.r + radiance.g + radiance.b;
      const float share = total > 0.0f && isfinite(haze) ? saturate(1.0f - haze / total) : 0.0f;
      radiance *= share / max(through, 0.02f);
      surfaceShare = through * smoothstep(0.0f, 0.1f, share);
    }

    float3 lighting = radiance;
    if (cb.demodulateAlbedo != 0)
    {
      // Sky (a primary miss) divides by one and meters as the light it is.
      const float3 albedo = primaryMiss
        ? float3(1.0f)
        : max(PrimaryAlbedo[gbufferPixel].rgb, float3(kMeterAlbedoFloor));
      lighting = radiance * (kMeterReferenceAlbedo / albedo);
    }

    // The view model gets zero weight, so it adds to neither the log sum nor the divisor.
    float inScene = 1.0f;
    // A pixel seen through a lens shows the world, and its primary surface is not first person.
    const bool isViewModel =
      (uint(SharedFlags[gbufferPixel]) & kGeometryFlagIsViewModel) != 0 ||
      (PrimarySurfaceFlags[gbufferPixel] & kSurfaceFlagIsFirstPerson) != 0;
    if (cb.excludeViewModel != 0 && isViewModel)
    {
      inScene = 0.0f;
    }

    const float channelAverage = (lighting.r + lighting.g + lighting.b) * (1.0f / 3.0f);
    // At weight 0 (the default) the plain channel average, exactly as before.
    const float average = cb.saturatedLightWeight > 0.0f
      ? lerp(channelAverage, max(lighting.r, max(lighting.g, lighting.b)), cb.saturatedLightWeight)
      : channelAverage;
    centreWeight = meterWeight(id, size);
    // A sky pixel's weight follows its own radiance, so a dark night sky cannot drag the mean
    // to the floor. skyLumHigh <= skyLumLow gives full weight.
    float skyFactor = 1.0f;
    if (primaryMiss)
    {
      const float skyLum = (radiance.r + radiance.g + radiance.b) * (1.0f / 3.0f);
      const float ramp = cb.skyLumHigh > cb.skyLumLow
        ? smoothstep(cb.skyLumLow, cb.skyLumHigh, skyLum)
        : 1.0f;
      skyFactor = saturate(cb.skyWeightMax) * ramp;
    }
    // The view model's share of the metered weight compares allWeight with weight, so both leave out effects and haze.
    allWeight = finitePixel ? centreWeight * skyFactor * surfaceShare : 0.0f;
    weight = allWeight * inScene;
    weightedLog = weight * log(max(average, cb.pixelFloor));
    surfaceWeight = primaryMiss ? 0.0f : centreWeight * inScene;

    if (cb.brightLimit > 0.0f && finitePixel && inScene > 0.0f)
    {
      const float4 state = InState[0];
      const float highest = state.y > 0.5f && state.x > 0.0f ? kBrightPixelLevel / state.x : 3.0e38f;
      bright = float2(min((seen.r + seen.g + seen.b) * (1.0f / 3.0f), highest), 1.0f);
    }
  }

  g_meterLogSum[index] = weightedLog;
  g_meterWeightSum[index] = weight;
  g_meterSurfaceSum[index] = surfaceWeight;
  g_meterCentreSum[index] = centreWeight;
  g_meterAllWeightSum[index] = allWeight;
  g_meterBrightSum[index] = bright;
  meterReduce(index);

  if (index == 0u)
  {
    OutPartials[uint2(group.x * 2u, group.y)] = float4(g_meterLogSum[0], g_meterWeightSum[0], g_meterSurfaceSum[0], g_meterCentreSum[0]);
    OutPartials[uint2(group.x * 2u + 1u, group.y)] = float4(g_meterBrightSum[0].x, g_meterAllWeightSum[0], g_meterBrightSum[0].y, 0.0f);
  }
}
