/*
* Copyright (c) 2026, Remix Plus contributors.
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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

// rtx.rasterParticles.hostPictureBlend: lays the layer of host particles over the picture as a game does that blends on the
// gamma scale of its picture. The layer holds the particles' color on that scale in RGB, already times their opacity, and in
// A the share of the picture they let through. The picture's exposure does not matter: a factor on both stays a factor.

#include "rtx/utility/shader_types.h"
#include "rtx/pass/particles/raster_particles_common.h"
#include "rtx/utility/color.slangh"

layout(binding = RASTER_PARTICLES_BINDING_HOST_LAYER)
Texture2D<float4> HostLayer;

layout(binding = RASTER_PARTICLES_BINDING_HOST_OUTPUT)
RWTexture2D<float4> HostOutput;

[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  const float4 layer = HostLayer[pixel];
  if (layer.a >= 1.0f && all(layer.rgb <= vec3(0.0f)))
  {
    return;
  }
  const float4 picture = HostOutput[pixel];
  const vec3 blended = linearToGamma(max(picture.rgb, vec3(0.0f))) * layer.a + layer.rgb;
  HostOutput[pixel] = float4(gammaToLinear(blended), picture.a);
}
