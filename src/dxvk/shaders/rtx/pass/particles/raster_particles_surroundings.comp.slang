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

// The frame before the particles, 1/RASTER_PARTICLES_SURROUNDINGS_SCALE as wide and high, for the drops that show it as a
// lens (raster_particles_fragment.frag.slang). A drop squeezes most of the frame into a few pixels, so it reads means of it.

#include "rtx/utility/shader_types.h"
#include "rtx/pass/particles/raster_particles_common.h"

layout(binding = RASTER_PARTICLES_BINDING_BACKGROUND)
Sampler2D<float4> Frame;

layout(binding = RASTER_PARTICLES_BINDING_SURROUNDINGS_OUTPUT)
RWTexture2D<float4> SurroundingsOutput;

[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  uvec2 size;
  SurroundingsOutput.GetDimensions(size.x, size.y);
  if (any(pixel >= size))
  {
    return;
  }
  // 4 x 4 bilinear taps, each the mean of 2 x 2 pixels of the frame.
  vec3 sum = vec3(0.0f);
  for (uint i = 0; i < 16; ++i)
  {
    const vec2 tap = (vec2(i & 3, i >> 2) + 0.5f) * 0.25f;
    const vec3 light = Frame.SampleLevel((vec2(pixel) + tap) / vec2(size), 0).rgb;
    // Not a number and infinity count as dark, so one bad pixel does not spread.
    sum += all(light < vec3(65000.0f)) ? max(light, vec3(0.0f)) : vec3(0.0f);
  }
  SurroundingsOutput[pixel] = float4(sum * (1.0f / 16.0f), 1.0f);
}
