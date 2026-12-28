// A raster particle's billboard: six vertices per pool entry, drawn at output resolution with the unjittered camera
// (documentation/RasterParticles.md, Drawing). Pool entries past their emitter's live count become degenerate.

#define RASTER_PARTICLES_DRAW
#include "rtx/pass/particles/raster_particles_bindings.slangh"
#include "rtx/pass/particles/raster_particles_draw.h"

[shader("vertex")]
RasterParticleVertex main(uint vertexIndex : SV_VertexID)
{
  RasterParticleVertex output;
  output.position = vec4(0.0f, 0.0f, -1.0f, 1.0f);
  output.color = vec4(0.0f);
  output.corner = vec2(0.0f);
  output.viewDepth = 0.0f;
  output.viewDistance = 0.0f;
  output.shape = uvec2(0, 0);
  output.softScale = 0.0f;
  output.picture = vec4(0.0f);
  output.lensLight = vec3(0.0f);
  output.lensTint = vec3(0.0f);
  output.lensRight = vec4(0.0f);
  output.fromCamera = vec3(0.0f);

  const uint index = vertexIndex / 6;
  const uint e = findEmitterByOffset(index);
  const RasterParticleEmitterGpu emitter = particleArgs.emitters[e];
  if (index < emitter.slice.x || index - emitter.slice.x >= min(ParticleCounts[emitter.misc.y], emitter.slice.y))
  {
    return output;
  }
  // Rain and snow are not seen from inside a medium (under water).
  if ((emitter.kind.z & RASTER_PARTICLES_FLAG_PRECIPITATION) != 0 && particleArgs.media.z != 0.0f)
  {
    return output;
  }

  const RasterParticle p = Particles[index];
  const float t = saturate(p.positionAge.w / max(p.velocityLifetime.w, 1.0e-6f));
  float size = lerp(emitter.size.x, emitter.size.y, t) * p.data.x;
  const vec4 c = lerp(emitter.colorStart, emitter.colorEnd, t);
  const vec3 radiance = c.rgb * unpackParticleLight(p.light) + emitter.emission.rgb;
  float alpha = c.a;
  vec3 centre = p.positionAge.xyz;
  if (wrapsAround(emitter))
  {
    alpha *= p.data.y * wrappedFaceFade(emitter, centre);
    if (alpha <= 0.0f)
    {
      return output;
    }
    centre += wrappedSwirl(emitter, uint(p.data.z));
    size *= wrappedSizeScale(emitter, uint(p.data.z));
  }

  const vec2 corners[6] = { vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1) };
  const vec2 q = corners[vertexIndex % 6];

  vec3 right = vec3(0.0f);
  vec3 up = vec3(0.0f);
  uint facing = emitter.kind.y;
  if (facing == RASTER_PARTICLES_FACING_VELOCITY)
  {
    const vec3 v = p.velocityLifetime.xyz;
    const vec3 toCamera = particleArgs.cameraPosition.xyz - centre;
    const float speed = length(v);
    const vec3 side = cross(v, toCamera);
    if (speed > 1.0e-6f && length(side) > 1.0e-3f * speed * length(toCamera))
    {
      const vec3 direction = v / speed;
      const float trail = speed * emitter.motion.w;
      centre -= direction * (trail * 0.5f);
      right = normalize(side) * (size * 0.5f);
      up = direction * ((size + trail) * 0.5f);
    }
    else
    {
      facing = RASTER_PARTICLES_FACING_CAMERA;
    }
  }
  if (facing == RASTER_PARTICLES_FACING_CAMERA)
  {
    right = particleArgs.cameraRight.xyz * (size * 0.5f);
    up = particleArgs.cameraUp.xyz * (size * 0.5f);
    if ((emitter.kind.z & RASTER_PARTICLES_FLAG_FLAKE) != 0)
    {
      // Turns up to twice a second either way, and shows itself more or less from the side.
      const uint h = rasterParticleHash(uint(p.data.z));
      const float phase = float(h & 0xffffu) * (6.28318531f / 65536.0f);
      const float turn = phase + (float(h >> 16) / 32768.0f - 1.0f) * 6.28318531f * p.positionAge.w;
      const float tilt = 1.0f + 0.25f * sin(3.0f * p.positionAge.w + phase);
      const vec3 r = right * cos(turn) + up * sin(turn);
      up = (up * cos(turn) - right * sin(turn)) * tilt;
      right = r;
    }
  }
  else if (facing == RASTER_PARTICLES_FACING_HORIZONTAL)
  {
    const vec3 n = particleArgs.worldUp.xyz;
    const vec3 a = abs(n.z) < 0.999f ? normalize(cross(n, vec3(0.0f, 0.0f, 1.0f))) : vec3(1.0f, 0.0f, 0.0f);
    right = a * (size * 0.5f);
    up = cross(n, a) * (size * 0.5f);
  }

  // A particle is at least the minimum width across. Thinner ones widen and fade in proportion,
  // so distant ones keep their coverage instead of flickering between pixels.
  const vec4 middle = rasterParticleProject(centre);
  const vec4 sideEdge = rasterParticleProject(centre + right);
  if (middle.w > 0.0f && sideEdge.w > 0.0f)
  {
    const vec2 viewport = vec2(particleArgs.resolution.xy) * 0.5f;
    const float halfWidth = length((sideEdge.xy / sideEdge.w - middle.xy / middle.w) * viewport);
    const float minHalfWidth = particleArgs.time.z * 0.5f;
    if (halfWidth > 0.0f && halfWidth < minHalfWidth)
    {
      const float widen = minHalfWidth / halfWidth;
      right *= widen;
      alpha /= widen;
      if (facing != RASTER_PARTICLES_FACING_VELOCITY)
      {
        up *= widen;
        alpha /= widen;
      }
    }
  }

  const vec3 world = centre + right * q.x + up * q.y;
  output.position = rasterParticleProject(world);
  output.viewDepth = abs(mul(cb.camera.worldToView, vec4(world, 1.0f)).z);
  output.viewDistance = length(world - particleArgs.cameraPosition.xyz);
  output.color = vec4(radiance, alpha);
  output.corner = q;
  output.shape = uvec2(facing | (uint(p.data.z) << 8), emitter.kind.z);
  output.softScale = emitter.size.w > 0.0f ? 1.0f / emitter.size.w : 0.0f;
  output.fromCamera = world - particleArgs.cameraPosition.xyz;
  if ((emitter.kind.z & RASTER_PARTICLES_FLAG_LENS) != 0)
  {
    output.lensLight = c.rgb * unpackParticleLensLight(p.light);
    output.lensTint = c.rgb * (emitter.state.z * particleArgs.time.w);
    const vec3 lensUp = cross(right, centre - particleArgs.cameraPosition.xyz);
    output.lensRight = vec4(normalize(right), dot(lensUp, up) < 0.0f ? -1.0f : 1.0f);
  }
  if ((emitter.kind.z & RASTER_PARTICLES_FLAG_PICTURE) != 0)
  {
    // One of the picture's parts, by the particle's seed.
    const uvec2 parts = max(uvec2(emitter.misc.w & 0xffu, (emitter.misc.w >> 8) & 0xffu), uvec2(1));
    const uint part = (rasterParticleHash(uint(p.data.z) + 7u) >> 8) % (parts.x * parts.y);
    const vec2 partSize = 1.0f / vec2(parts);
    output.picture = vec4(vec2(part % parts.x, part / parts.x) * partSize, partSize);
  }
  return output;
}
