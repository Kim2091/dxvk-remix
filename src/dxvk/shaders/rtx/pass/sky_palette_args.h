/*
* Copyright (c) 2023, NVIDIA CORPORATION. All rights reserved.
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

#include "rtx/utility/shader_types.h"

// rtx.skyProvider.palette*: the colours a host gives the visible sky, its clouds and the haze (sky_display_limit.slangh). Linear
// light, each with a strongest channel of 1: how bright they are, the sky itself says. The rows are 16 bytes for the constant
// buffers it is part of.
struct SkyPaletteArgs {
  vec3 zenith;
  float amount;       // 0 = the sky keeps its own colours

  vec3 middle;        // 18 degrees above the horizon
  float cloudLimit;   // the limit of closed clouds, next to the sky's (rtx.skyProvider.displayLimit)

  vec3 horizon;
  float cloudCover;   // the share of the sky the clouds cover, for what sees the sky and its clouds as one (reflections)

  vec3 clouds;
  float limitRise;    // how the brightness still rises above rtx.skyProvider.displayLimit (displayLimitContrast), with or without the palette

  vec3 haze;
  float limitBend;    // where that begins, next to the limit
};

#ifdef __cplusplus
static_assert(sizeof(SkyPaletteArgs) == 80);
#endif
