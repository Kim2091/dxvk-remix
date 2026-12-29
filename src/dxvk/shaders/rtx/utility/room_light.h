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
#pragma once

// The room's own light (rtx.roomLight.*), shared by the shaders and the unit test. Games light rooms with a light that has
// no source: a colour per direction that reaches everything. This is that light for a path tracer. It arrives over
// indirect rays, and only as far as the ray sees free space, so corners, undersides and gaps stay dark.

#ifdef __cplusplus
#include <cmath>
#define ROOM_LIGHT_INLINE inline
#define ROOM_LIGHT_EXP std::exp
#else
#define ROOM_LIGHT_INLINE
#define ROOM_LIGHT_EXP exp
#endif

// The share of the room's light that arrives along a ray that travels hitDistance to the first surface. inverseReach is
// 1 / rtx.roomLight.reach: 63 % arrive over one reach, 95 % over three.
ROOM_LIGHT_INLINE float roomLightReachShare(float hitDistance, float inverseReach)
{
  return 1.0f - ROOM_LIGHT_EXP(-hitDistance * inverseReach);
}

// One channel of the light from a unit direction, blended from the axis colours by the squared components, whose sum is 1.
// x, y and z are the colours of the axis ends the direction points to.
ROOM_LIGHT_INLINE float roomLightBlendAxes(float directionX, float directionY, float directionZ, float x, float y, float z)
{
  return directionX * directionX * x + directionY * directionY * y + directionZ * directionZ * z;
}
