// The light that falls on level, open ground around the camera, clouds and fog included: __sky.openExposure holds the
// exposure to it (docs/RemixSkyAPI.md). One thread, one value: the mean of the three channels of the irradiance, in
// physical units. It reads the sky exactly as the path tracer's light samples and sky rays do, so it follows every
// weather, and does not depend on what is in view.

#include "rtx/pass/common_bindings.slangh"
#include "rtx/utility/common.slangh"
#include "rtx/utility/color.slangh"
#include "rtx/algorithm/sky_provider.slangh"
#include "rtx/concept/camera/camera.slangh"
#include "rtx/pass/tonemap/tonemapping.h"

layout(r32f, binding = AUTO_EXPOSURE_OPEN_LIGHT_OUTPUT)
RWTexture1D<float> OutOpenLight;

layout(push_constant)
ConstantBuffer<ToneMappingOpenLightArgs> args;

static const uint kSkyDirections = 48u;
static const uint kSunPlaces = 32u;
// The clouds' shadows are averaged over this many meters around the camera, so one that passes does not dim the picture.
static const float kSunPlacesRadius = 1500.0f;
static const float kGoldenAngle = 2.39996323f;

[shader("compute")]
[numthreads(1, 1, 1)]
void main()
{
  const vec3 camera = cameraGetWorldPosition(cb.camera);
  const bool isZUp = cb.isZUp != 0;
  const bool flipUp = skyArgs.flipUpAxis != 0u;

  // Directions spread by the cosine of their angle to the vertical, so the irradiance is pi times their plain mean.
  vec3 sky = vec3(0.0f);
  for (uint i = 0u; i < kSkyDirections; ++i)
  {
    const float s = (float(i) + 0.5f) / float(kSkyDirections);
    const float r = sqrt(s);
    const float angle = float(i) * kGoldenAngle;
    const vec3 direction = atmosphereYUpToWorld(vec3(r * cos(angle), sqrt(1.0f - s), r * sin(angle)), isZUp, flipUp);
    sky += skyProviderHazeSky(skyProviderAmbient(direction), camera, direction, 1u, cb.indirectHazeWeight);
  }
  float light = dot(sky, vec3(1.0f / 3.0f)) * (3.14159265f / float(kSkyDirections));

  if (args.sunIrradiance > 0.0f)
  {
    float share = 0.0f;
    for (uint j = 0u; j < kSunPlaces; ++j)
    {
      const float r = kSunPlacesRadius * args.unitsPerMeter * sqrt((float(j) + 0.5f) / float(kSunPlaces));
      const float angle = float(j) * kGoldenAngle;
      const vec3 place = camera + atmosphereYUpToWorld(vec3(r * cos(angle), 0.0f, r * sin(angle)), isZUp, flipUp);
      share += skyProviderCloudShadow(place, args.toSun);
    }
    light += args.sunIrradiance * share / float(kSunPlaces);
  }

  OutOpenLight[0] = isfinite(light) ? max(light, 0.0f) : 0.0f;
}
