/*
* Copyright (c) 2022, NVIDIA CORPORATION. All rights reserved.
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
#include "rtx/pass/volumetrics/volume_history_rescale.h"

// Rescales the froxel radiance history to this frame's pre-exposure (rtx_pre_exposure.h).
// The history holds spherical harmonics of radiance in YCoCg, which are all linear in radiance, so every channel is scaled.

layout(binding = VOLUME_HISTORY_RESCALE_Y)
RWTexture3D<float4> RadianceY;

layout(binding = VOLUME_HISTORY_RESCALE_CO_CG)
RWTexture3D<float2> RadianceCoCg;

layout(push_constant)
ConstantBuffer<VolumeHistoryRescaleArgs> cb;

[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint3 threadIndex : SV_DispatchThreadID)
{
  if (any(threadIndex >= cb.extent))
  {
    return;
  }

  RadianceY[threadIndex] = RadianceY[threadIndex] * cb.scale;
  RadianceCoCg[threadIndex] = RadianceCoCg[threadIndex] * cb.scale;
}
