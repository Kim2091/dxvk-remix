/*
* Halo Meter auto exposure, pass 2 of 2: fold the tiles, turn them into an exposure and
* move the stored one towards it.
*
* Provenance: a Slang port of the `MeterResolve` compute entry point in
* shaders/composite.hlsl of the "halocedlaart" Halo CE (MCC) path-tracer ReShade addon
* (archive halocedlaart5.rar). See auto_exposure_halo_meter.comp.slang for the
* attribution note.
*
* The wanted exposure is clamp(target / geometricMean * compensation, 2^minEv, 2^maxEv).
* The blend is linear in the exposure multiplier, with the fraction computed on the CPU.
* The first reading after a reset snaps instead of fading up.
* The result goes to the shared 1x1 exposure texture that all downstream consumers read.
*/
#include "rtx/pass/tonemap/tonemapping.h"

// x = sum(w * log), y = sum(w), z = in-scene surface centre weight, w = total centre weight.
layout(rgba32f, binding = AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT)
RWTexture2D<float4> InPartials;

// x = adapted exposure, y = 1 once anything was metered, z = adapted average light (read back, PreExposure::averageLight),
// w = the picture's mean radiance, each pixel up to a level (rtx.autoExposure.halo.brightLimit), 0 without the limit.
layout(rgba32f, binding = AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT)
RWTexture1D<float4> InOutState;

layout(r32f, binding = AUTO_EXPOSURE_HALO_EXPOSURE_OUTPUT)
RWTexture1D<float> OutExposure;

// The light on open ground (auto_exposure_open_light), read while openLightShare is above 0.
layout(r32f, binding = AUTO_EXPOSURE_HALO_OPEN_LIGHT_INPUT)
RWTexture1D<float> InOpenLight;

layout(push_constant)
ConstantBuffer<ToneMappingHaloMeterArgs> cb;

static const uint kResolveThreads = 256u;
// The share of the centre-weighted frame a bright sky needs to limit a held exposure.
static const float kHoldSkyShare = 0.25f;

groupshared float g_meterLogSum[kResolveThreads];
groupshared float g_meterWeightSum[kResolveThreads];
groupshared float g_meterSurfaceSum[kResolveThreads];
groupshared float g_meterCentreSum[kResolveThreads];
groupshared float2 g_meterBrightSum[kResolveThreads];

[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint index : SV_GroupIndex)
{
  const uint groups = cb.groupsX * cb.groupsY;

  float4 sum = float4(0.0f);
  float2 bright = float2(0.0f);
  for (uint i = index; i < groups; i += kResolveThreads)
  {
    const uint2 tile = uint2(i % cb.groupsX, i / cb.groupsX);
    sum += InPartials[tile];
    if (cb.brightLimit > 0.0f)
    {
      bright += InPartials[tile + uint2(0u, cb.groupsY)].xy;
    }
  }

  g_meterLogSum[index] = sum.x;
  g_meterWeightSum[index] = sum.y;
  g_meterSurfaceSum[index] = sum.z;
  g_meterCentreSum[index] = sum.w;
  g_meterBrightSum[index] = bright;

  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint stride = kResolveThreads / 2u; stride > 0u; stride >>= 1u)
  {
    if (index < stride)
    {
      g_meterLogSum[index] += g_meterLogSum[index + stride];
      g_meterWeightSum[index] += g_meterWeightSum[index + stride];
      g_meterSurfaceSum[index] += g_meterSurfaceSum[index + stride];
      g_meterCentreSum[index] += g_meterCentreSum[index + stride];
      g_meterBrightSum[index] += g_meterBrightSum[index + stride];
    }
    GroupMemoryBarrierWithGroupSync();
  }

  if (index != 0u)
  {
    return;
  }

  // __sky.openExposure: the exposure that shows an 18 % grey card on open ground at the target, in stops.
  float openEv = 0.0f;
  bool byOpenLight = false;
  if (cb.openLightShare > 0.0f)
  {
    const float openLight = InOpenLight[0];
    byOpenLight = isfinite(openLight) && openLight > 0.0f;
    if (byOpenLight)
    {
      openEv = clamp(log2(cb.target * 3.14159265f / (0.18f * openLight)), -24.0f, 24.0f) + cb.openLightStops;
    }
  }

  // A non-finite or non-positive stored exposure would never recover through the blend,
  // so it counts as unmetered and the next reading snaps.
  float4 previous = InOutState[0];
  if (!isfinite(previous.x) || !(previous.x > 0.0f))
  {
    previous = float4(1.0f, 0.0f, 0.0f, 0.0f);
  }

  // Hold when there is no weight, or when scene surface covers less than minCoverage
  // of the centre-weighted frame.
  const float coverage = g_meterCentreSum[0] > 0.0f ? g_meterSurfaceSum[0] / g_meterCentreSum[0] : 0.0f;
  const bool hold = coverage < cb.minCoverage && !byOpenLight;
  // A bright sky still limits a held exposure. Without that, looking up while a night turns into a day kept the
  // night's exposure, and the whole picture was white. A night sky has no weight and limits nothing.
  const float skyShare = g_meterCentreSum[0] > 0.0f
    ? (g_meterWeightSum[0] - g_meterSurfaceSum[0]) / g_meterCentreSum[0]
    : 0.0f;
  const bool skyLimitsHold = cb.holdMaxStops > 0.0f && skyShare >= kHoldSkyShare;
  const bool nothingMetered = g_meterWeightSum[0] <= 1e-6f;
  if ((nothingMetered && !byOpenLight) || (hold && !skyLimitsHold))
  {
    if (previous.y > 0.5f)
    {
      OutExposure[0] = previous.x;  // Keep the adapted exposure; state unchanged.
    }
    else
    {
      // Nothing has been metered since the reset, so stay neutral and unmetered.
      OutExposure[0] = 1.0f;
    }
    return;
  }

  // The mean floor stops a near-black frame from running the exposure away.
  const float mean = max(exp(g_meterLogSum[0] / max(g_meterWeightSum[0], 1e-6f)), cb.meanFloor);
  if (!isfinite(mean))
  {
    // Nothing valid was metered this frame, so hold.
    OutExposure[0] = previous.y > 0.5f ? previous.x : 1.0f;
    InOutState[0] = previous;
    return;
  }
  // The scene's EV100 sets a compensation bias, so night can sit a few stops under mid grey.
  const float sceneEv = log2(max(mean, cb.pixelFloor)) + cb.evOffset;
  const float nightWeight = cb.compensationDayEv > cb.compensationNightEv
    ? saturate((cb.compensationDayEv - sceneEv) / (cb.compensationDayEv - cb.compensationNightEv))
    : (sceneEv <= cb.compensationNightEv ? 1.0f : 0.0f);
  const float compensation = exp2(cb.compensationNightStops * nightWeight);
  float wanted = clamp(cb.target / max(mean, cb.pixelFloor) * compensation,
                       exp2(cb.minEv), exp2(cb.maxEv));
  if (hold && previous.y > 0.5f)
  {
    const float range = exp2(cb.holdMaxStops);
    wanted = clamp(previous.x, wanted / range, wanted * range);
  }
  if (byOpenLight)
  {
    // The light on open ground sets the exposure, and the picture moves it by no more than the band. A view with
    // nothing to meter, as straight up into the sky, goes by that light alone.
    const float meterEv = log2(wanted);
    const float heldEv = nothingMetered ? openEv : clamp(meterEv, openEv - cb.openLightBand, openEv + cb.openLightBand);
    wanted = exp2(nothingMetered ? heldEv : lerp(meterEv, heldEv, cb.openLightShare));
  }

  // rtx.autoExposure.halo.brightLimit: the plain mean of the picture, not the mean of its stops, may not pass a level. From
  // under a dark roof the mean of the stops goes by the roof, and the snow outside it was white.
  float brightMean = 0.0f;
  if (cb.brightLimit > 0.0f && g_meterBrightSum[0].y > 0.0f)
  {
    brightMean = g_meterBrightSum[0].x / g_meterBrightSum[0].y;
    if (isfinite(brightMean) && brightMean > 0.0f)
    {
      wanted = min(wanted, max(cb.brightLimit / brightMean, exp2(cb.minEv)));
    }
    else
    {
      brightMean = 0.0f;
    }
  }

  // State .y is 1 once anything has been metered since the last reset. Until then the blend snaps.
  const float blend = previous.y > 0.5f ? saturate(cb.adaptation) : 1.0f;
  const float exposure = lerp(previous.x, wanted, blend);

  // A view with nothing to meter says nothing about the light.
  const float averageLight = nothingMetered ? previous.z : lerp(previous.z, mean, previous.z > 0.0f ? blend : 1.0f);

  InOutState[0] = float4(exposure, 1.0f, averageLight, brightMean);
  OutExposure[0] = exposure;
}
