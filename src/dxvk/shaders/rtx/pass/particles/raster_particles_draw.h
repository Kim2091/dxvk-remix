#pragma once

// The interface between the raster particle vertex and fragment shaders.

struct RasterParticleVertex
{
  float4 position : SV_Position;
  // Linear radiance, pre-exposed, and the alpha before the sprite's shape.
  float4 color : COLOR;
  // -1..1 across the billboard.
  float2 corner : TEXCOORD0;
  // Distance along the view axis, in world units.
  float viewDepth : TEXCOORD1;
  // Distance from the camera, in world units.
  float viewDistance : TEXCOORD4;
  // Facing (low byte) and the particle's seed above it, emitter flags.
  nointerpolation uint2 shape : TEXCOORD2;
  // 1 / soft fade distance, or 0 for a hard depth test.
  nointerpolation float softScale : TEXCOORD3;
  // The part of the game's picture it shows: xy: its corner, zw: its size, in texture coordinates.
  nointerpolation float4 picture : TEXCOORD5;
  // A lens (RASTER_PARTICLES_FLAG_LENS): the light that stands in where the scene is not on screen.
  nointerpolation float3 lensLight : TEXCOORD6;
  // What the scene it shows is multiplied with.
  nointerpolation float3 lensTint : TEXCOORD7;
  // xyz: the billboard's right in world space; w: 1 when its up is cross(right, view direction), -1 when it is the opposite.
  nointerpolation float4 lensRight : TEXCOORD8;
  // From the camera to the point, in world units.
  float3 fromCamera : TEXCOORD9;
};

// How much of a flake lies over a point of its billboard: five soft lumps, the first in the middle and the others around it, with
// edges pulled about like torn cotton, all by the particle's seed. On average it covers about as much as the round sprite. Stays
// inside the billboard.
float rasterParticleFlake(vec2 corner, uint seed)
{
  const vec4 phase = vec4(uvec4(seed, seed >> 6, seed >> 12, seed >> 18) & 63u) * (6.28318531f / 64.0f);
  vec2 p = corner;
  p += 0.13f * vec2(sin(5.0f * p.y + phase.x) * cos(3.5f * p.x + phase.y), sin(5.0f * p.x + phase.z) * cos(4.0f * p.y + phase.w));
  p += 0.07f * vec2(sin(11.0f * p.y + phase.w) * cos(7.7f * p.x + phase.x), sin(11.0f * p.x + phase.y) * cos(8.8f * p.y + phase.z));
  p += 0.04f * vec2(sin(23.0f * p.y + phase.z) * cos(16.0f * p.x + phase.w), sin(23.0f * p.x + phase.x) * cos(18.0f * p.y + phase.y));
  float open = 1.0f;
  uint state = seed;
  for (uint i = 0; i < 5; ++i)
  {
    state = rasterParticleHash(state + 1u);
    const vec3 u = vec3(uvec3(state, state >> 10, state >> 20) & 1023u) * (1.0f / 1023.0f);
    const float reach = i == 0 ? 0.0f : 0.46f * sqrt(u.y);
    const float radius = lerp(0.28f, 0.72f, u.z);
    const vec2 d = p - reach * vec2(cos(6.28318531f * u.x), sin(6.28318531f * u.x));
    const float e = saturate(1.0f - dot(d, d) / (radius * radius));
    open *= 1.0f - 0.8f * e;
  }
  // Lumps at the rim end before the billboard does.
  const vec2 rim = saturate((1.0f - abs(corner)) * 8.0f);
  return (1.0f - open) * rim.x * rim.y;
}

vec4 rasterParticleProject(vec3 world)
{
  vec4 clip = mul(cb.camera.viewToProjection, mul(cb.camera.worldToView, vec4(world, 1.0f)));
  clip.y = -clip.y;
  return clip;
}
