/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/
// The particles of one buffer: a runtime particle system (GpuParticle), the dust (GpuDustParticle) or the raster
// particles (RasterParticle). Each keeps its position at the start.

#include "rtx/pass/origin_shift/origin_shift_history.h"

layout(push_constant)
ConstantBuffer<OriginShiftHistoryArgs> cb;

[[vk::binding(ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS)]]
RWStructuredBuffer<uint4> Particles;

[shader("compute")]
[numthreads(ORIGIN_SHIFT_HISTORY_GROUP_SIZE, 1, 1)]
void main(uint2 thread : SV_DispatchThreadID)
{
  const uint particle = thread.y * ORIGIN_SHIFT_HISTORY_THREADS_PER_ROW + thread.x;
  if (particle >= cb.count)
  {
    return;
  }

  // The position is in the xyz of the first uint4. A dead particle moves too, which it never reads.
  const uint first = particle * cb.stride;
  uint4 packed = Particles[first];
  packed.xyz = asuint(asfloat(packed.xyz) + cb.delta);
  Particles[first] = packed;
}
