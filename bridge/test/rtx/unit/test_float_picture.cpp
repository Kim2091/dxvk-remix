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

// Checks how a float back buffer row becomes the 8-bit row of the game's own surface.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "util_float_picture.h"

static int s_failures = 0;

static void expect(const char* what, const uint32_t got, const uint32_t wanted) {
  if (got != wanted) {
    printf("FAILED: %s is %08x and should be %08x\n", what, got, wanted);
    ++s_failures;
  }
}

static uint32_t convert(const uint16_t r, const uint16_t g, const uint16_t b, const uint16_t a, const D3DFORMAT to) {
  const uint16_t source[4] = { r, g, b, a };
  uint32_t result = 0;
  bridge_util::convertFloatRowToUnorm8(&result, source, 1, to);
  return result;
}

int main() {
  using namespace bridge_util;
  constexpr uint16_t kZero = 0x0000, kQuarter = 0x3400, kHalf = 0x3800, kOne = 0x3c00, kFour = 0x4400;
  constexpr uint16_t kMinusOne = 0xbc00, kInfinity = 0x7c00, kNaN = 0x7e00, kSmallest = 0x0001;

  expect("red", convert(kOne, kZero, kZero, kOne, D3DFMT_A8R8G8B8), 0xffff0000);
  expect("red, red first", convert(kOne, kZero, kZero, kOne, D3DFMT_A8B8G8R8), 0xff0000ff);
  expect("grades", convert(kQuarter, kHalf, kOne, kHalf, D3DFMT_A8R8G8B8), 0x804080ff);
  expect("no alpha", convert(kZero, kZero, kZero, kZero, D3DFMT_X8R8G8B8), 0xff000000);
  expect("highlights", convert(kFour, kInfinity, kOne, kOne, D3DFMT_X8R8G8B8), 0xffffffff);
  expect("not a colour", convert(kMinusOne, kNaN, kSmallest, kOne, D3DFMT_X8R8G8B8), 0xff000000);

  expect("8-bit target", canConvertFloatRowToUnorm8(D3DFMT_A16B16G16R16F, D3DFMT_X8R8G8B8), 1);
  expect("same format", canConvertFloatRowToUnorm8(D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8), 0);
  expect("16-bit target", canConvertFloatRowToUnorm8(D3DFMT_A16B16G16R16F, D3DFMT_R5G6B5), 0);

  // A row takes 4 bytes per pixel in the game's surface and nothing after it is written.
  constexpr uint32_t kWidth = 1920;
  std::vector<uint16_t> row(kWidth * 4, kOne);
  std::vector<uint32_t> out(kWidth + 1, 0x12345678);
  convertFloatRowToUnorm8(out.data(), row.data(), kWidth, D3DFMT_X8R8G8B8);
  expect("last pixel", out[kWidth - 1], 0xffffffff);
  expect("after the row", out[kWidth], 0x12345678);

  if (s_failures == 0) {
    printf("All float picture checks passed\n");
  }
  return s_failures == 0 ? 0 : 1;
}
