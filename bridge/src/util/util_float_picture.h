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

#include <d3d9.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace bridge_util {

  // The value of a 16-bit float, limited to 0..1. NaN gives 0.
  static inline float halfToUnit(const uint16_t half) {
    const uint32_t exponent = (half >> 10) & 0x1f;
    const uint32_t mantissa = half & 0x3ff;
    if ((half & 0x8000) != 0 || (exponent == 31 && mantissa != 0)) {
      return 0.0f;
    }
    // 1.0 has the exponent 15.
    if (exponent >= 15) {
      return 1.0f;
    }
    return exponent == 0 ? std::ldexp(float(mantissa), -24) : std::ldexp(float(mantissa | 0x400), int(exponent) - 25);
  }

  static inline bool canConvertFloatRowToUnorm8(const D3DFORMAT from, const D3DFORMAT to) {
    return from == D3DFMT_A16B16G16R16F &&
      (to == D3DFMT_A8R8G8B8 || to == D3DFMT_X8R8G8B8 || to == D3DFMT_A8B8G8R8 || to == D3DFMT_X8B8G8R8);
  }

  // Writes one row of an A16B16G16R16F picture as 8-bit colours. The float back buffer of HDR output is gamma encoded
  // like the 8-bit one, with 1.0 at white, so only the highlights above white are cut off.
  static inline void convertFloatRowToUnorm8(void* const pTo, const void* const pFrom, const uint32_t width, const D3DFORMAT to) {
    const bool redFirst = to == D3DFMT_A8B8G8R8 || to == D3DFMT_X8B8G8R8;
    const bool opaque = to == D3DFMT_X8R8G8B8 || to == D3DFMT_X8B8G8R8;
    const uint8_t* pSource = (const uint8_t*) pFrom;
    uint8_t* pOut = (uint8_t*) pTo;
    for (uint32_t x = 0; x < width; ++x, pSource += 8, pOut += 4) {
      uint16_t rgba[4];
      memcpy(rgba, pSource, sizeof(rgba));
      uint8_t value[4];
      for (uint32_t i = 0; i < 4; ++i) {
        value[i] = uint8_t(halfToUnit(rgba[i]) * 255.0f + 0.5f);
      }
      pOut[0] = redFirst ? value[0] : value[2];
      pOut[1] = value[1];
      pOut[2] = redFirst ? value[2] : value[0];
      pOut[3] = opaque ? 255 : value[3];
    }
  }

}
