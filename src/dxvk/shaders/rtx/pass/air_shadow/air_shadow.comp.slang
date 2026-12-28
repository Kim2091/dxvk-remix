// Finds how much of a game's light in the air reaches the air in front of each part of the picture (docs/RemixFx.md, "Light in the
// air"). One shadow ray per cell and slice toward the light, joined with the last frames' at the same place in the world.

#include "rtx/pass/common_bindings.slangh"
#include "rtx/pass/air_shadow/air_shadow.h"
#include "rtx/algorithm/precipitation_cover.slangh"
#include "rtx/utility/noise.slangh"

[[vk::binding(AIR_SHADOW_BINDING_HISTORY)]]
Sampler3D<float> History;

// How much of a slice's air is lit, 0..1.
layout(binding = AIR_SHADOW_BINDING_LIT_OUTPUT)
RWTexture3D<float> Lit;

// Layer i: the lit share of all the air before slice i, as a part of the whole. Layer 0 is 0.
layout(binding = AIR_SHADOW_BINDING_SUM_OUTPUT)
RWTexture3D<float> Sum;

layout(push_constant)
ConstantBuffer<AirShadowArgs> args;

// A leaf texture is read this wide, in texture coordinates: a ray stands for a whole cell.
static const float kCutoutFootprint = 1.0f / 16.0f;

float distanceOfShare(float share)
{
  return -args.reach / log(clamp(share, 1.0e-4f, 0.9999f));
}

// Where a cell's air is: xy = its place in the picture from the top left, z = the share of the light in front of it.
vec3 airPosition(vec3 at)
{
  const vec4 far = mul(cb.camera.projectionToView, vec4(at.x * 2.0f - 1.0f, 1.0f - at.y * 2.0f, 1.0f, 1.0f));
  const vec3 direction = far.xyz / far.w;
  return mul(cb.camera.viewToWorld, vec4(direction * (distanceOfShare(at.z) / max(abs(direction.z), 1.0e-6f)), 1.0f)).xyz;
}

// The same place in the last frame's grid. False when it was not in its picture.
bool lastFramePosition(vec3 position, out vec3 at)
{
  const vec4 projected = mul(cb.camera.prevWorldToProjection, vec4(position, 1.0f));
  const float depth = abs(mul(cb.camera.prevWorldToView, vec4(position, 1.0f)).z);
  at = vec3(projected.xy / projected.w * vec2(0.5f, -0.5f) + 0.5f, exp(-args.reach / max(depth, 1.0e-3f)));
  return projected.w > 0.0f && all(at.xy >= 0.0f) && all(at.xy <= 1.0f);
}

// Opaque surfaces and the solid part of alpha-tested ones stop the light. Glass and water let it through, as in the game's shadow maps.
bool reachesLight(vec3 origin)
{
  const Ray ray = precipitationCoverRay(origin, args.toLight, args.rayLength);
  RayQuery<RAY_FLAG_NONE> query;
  query.TraceRayInline(topLevelAS, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, OBJECT_MASK_OPAQUE, rayToRayDesc(ray));
  while (query.Proceed())
  {
    if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
    {
      continue;
    }
    RayHitInfo rayHitInfo;
    RAY_HIT_INFO_CREATE_RAY_QUERY_CANDIDATE(rayHitInfo, query)
    if (precipitationClassifyCandidate(ray, rayHitInfo, kCutoutFootprint) != kPrecipitationHole)
    {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return query.CommittedStatus() == COMMITTED_NOTHING;
}

[shader("compute")]
[numthreads(8, 4, 1)]
void main(uint2 cell : SV_DispatchThreadID)
{
  const vec3 grid = vec3(AIR_SHADOW_WIDTH, AIR_SHADOW_HEIGHT, AIR_SHADOW_SLICES);
  float sum = 0.0f;
  Sum[uint3(cell, 0)] = 0.0f;
  for (uint slice = 0; slice < AIR_SHADOW_SLICES; ++slice)
  {
    vec3 last;
    const bool known = args.historyValid != 0 && lastFramePosition(airPosition((vec3(cell, slice) + 0.5f) / grid), last);
    // A place that comes into the picture starts with more rays.
    const uint rays = known ? 1 : 4;
    RNG rng = createRNG(cell, cb.frameIdx, slice * 12);
    float lit = 0.0f;
    for (uint i = 0; i < rays; ++i)
    {
      const float x = getNextSampleBlueNoise(rng);
      const float y = getNextSampleBlueNoise(rng);
      const float z = getNextSampleBlueNoise(rng);
      lit += reachesLight(airPosition((vec3(cell, slice) + vec3(x, y, z)) / grid)) ? 1.0f : 0.0f;
    }
    lit /= float(rays);
    if (known)
    {
      lit = lerp(History.SampleLevel(last, 0.0f), lit, args.newShare);
    }
    sum += lit / float(AIR_SHADOW_SLICES);
    Lit[uint3(cell, slice)] = lit;
    Sum[uint3(cell, slice + 1)] = sum;
  }
}
