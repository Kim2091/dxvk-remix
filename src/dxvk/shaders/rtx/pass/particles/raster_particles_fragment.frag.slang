// A raster particle's coverage: a soft round sprite, a snow flake's clump, or a streak across velocity-stretched billboards, tested against
// the scene's depth at render resolution (documentation/RasterParticles.md, Occlusion). The output is premultiplied.

#define RASTER_PARTICLES_DRAW
#include "rtx/pass/particles/raster_particles_bindings.slangh"
#include "rtx/pass/particles/raster_particles_draw.h"
#include "rtx/pass/particles/raster_particles_visibility.slangh"
#include "rtx/pass/particles/raster_particles_lens.slangh"
#include "rtx/utility/color.slangh"

[shader("fragment")]
float4 main(RasterParticleVertex input) : SV_Target
{
  float alpha = input.color.a;
  vec3 radiance = input.color.rgb;
  const vec2 pixelSize = fwidth(input.corner);
  if ((input.shape.y & RASTER_PARTICLES_FLAG_PICTURE) != 0)
  {
    // The gradients are those of the whole billboard, so the edge of a part keeps its own mip level.
    const vec2 across = vec2(input.corner.x, -input.corner.y) * 0.5f + 0.5f;
    vec4 texel = Picture.SampleGrad(input.picture.xy + across * input.picture.zw, ddx(across) * input.picture.zw, ddy(across) * input.picture.zw);
    if ((input.shape.y & RASTER_PARTICLES_FLAG_PICTURE_LINEAR) == 0)
    {
      texel.rgb = gammaToLinear(texel.rgb);
    }
    radiance *= texel.rgb;
    // Only a few pixels wide, a flake is the mean of its part of the picture: an even square. It is rounded off.
    const float inside = saturate(1.0f - dot(input.corner, input.corner));
    alpha *= texel.a * smoothstep(0.0f, 0.6f, inside);
  }
  else if ((input.shape.x & 0xffu) == RASTER_PARTICLES_FACING_VELOCITY)
  {
    alpha *= (1.0f - input.corner.x * input.corner.x) * (1.0f - pow(abs(input.corner.y), 4.0f));
  }
  else if ((input.shape.y & RASTER_PARTICLES_FLAG_FLAKE) != 0)
  {
    alpha *= rasterParticleFlake(input.corner, input.shape.x >> 8);
  }
  else
  {
    const float edge = saturate(1.0f - dot(input.corner, input.corner));
    alpha *= edge * edge;
  }

  alpha *= rasterParticleSceneVisibility(input.position.xy, input.viewDepth, input.viewDistance, input.softScale,
                                         particleArgs.resolution, particleArgs.jitter.xy, particleArgs.media.w, particleArgs.flags.y != 0, false);
  if (alpha <= 1.0f / 1024.0f)
  {
    discard;
  }

  if (particleArgs.flags.x == RASTER_PARTICLES_DEBUG_VIEW_OVERDRAW)
  {
    return float4(vec3(0.1f, 0.03f, 0.0f) * particleArgs.cameraUp.w, 0.0f);
  }

  if ((input.shape.y & RASTER_PARTICLES_FLAG_LENS) != 0)
  {
    radiance += rasterParticleLens(input, pixelSize);
  }

  const bool additive = (input.shape.y & RASTER_PARTICLES_FLAG_ADDITIVE) != 0;
  return float4(radiance * alpha, additive ? 0.0f : alpha);
}
