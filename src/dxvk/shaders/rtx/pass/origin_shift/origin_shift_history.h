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

// The history pass of a render origin shift (rtx_origin_shift_history.cpp). It adds the shift to the render-space
// positions that the resources it is run on keep from the last frame.

#include "rtx/utility/shader_types.h"

#define ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS 0

// The passes over a buffer dispatch rows of this many thread groups. Vulkan guarantees 65535 groups on an axis, which
// the reservoirs of a 4K frame pass.
#define ORIGIN_SHIFT_HISTORY_GROUPS_PER_ROW 4096
#define ORIGIN_SHIFT_HISTORY_GROUP_SIZE 256
#define ORIGIN_SHIFT_HISTORY_THREADS_PER_ROW (ORIGIN_SHIFT_HISTORY_GROUPS_PER_ROW * ORIGIN_SHIFT_HISTORY_GROUP_SIZE)

struct OriginShiftHistoryArgs {
  // Previous origin - new origin. Adding it to an old render position gives the new one.
  vec3 delta;
  // The number of elements: buffer entries, or texels in a row for the position texture.
  uint count;
  // The rows of the position texture. 1 for buffers.
  uint rows;
  // The size of a particle, in units of 16 bytes. Unused by the other passes.
  uint stride;
  uint pad1;
  uint pad2;
};
