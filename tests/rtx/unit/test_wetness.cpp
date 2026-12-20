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

#include <cmath>
#include <cstddef>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_wetness.h"
#include "../../../src/dxvk/shaders/rtx/pass/raytrace_args.h"
#include "../../../src/dxvk/shaders/rtx/pass/wetness/wetness_cover_map.h"

// Surface wetness (documentation/Wetness.md): the wetting and drying over time, the option defaults and the layouts the
// CPU shares with the shaders.
namespace dxvk {
  Logger Logger::s_instance("test_wetness.log");

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    bool approxEqual(float a, float b, float tolerance = 1e-6f) {
      return std::abs(a - b) <= tolerance;
    }

    void testAdvance() {
      require(approxEqual(RtxWetness::advance(0.f, 1.f, 6.f, 60.f, 240.f), 0.1f), "Wetting takes wetSeconds for the full range.");
      require(approxEqual(RtxWetness::advance(1.f, 0.f, 24.f, 60.f, 240.f), 0.9f), "Drying takes drySeconds for the full range.");
      require(approxEqual(RtxWetness::advance(0.95f, 1.f, 6.f, 60.f, 240.f), 1.f), "Wetting stops at the target.");
      require(approxEqual(RtxWetness::advance(0.05f, 0.f, 24.f, 60.f, 240.f), 0.f), "Drying stops at the target.");
      require(approxEqual(RtxWetness::advance(0.f, 0.7f, 0.01f, 0.f, 240.f), 0.7f), "A wetting time of 0 jumps to the target.");
      require(approxEqual(RtxWetness::advance(0.7f, 0.2f, 0.01f, 60.f, 0.f), 0.2f), "A drying time of 0 jumps to the target.");
      require(approxEqual(RtxWetness::advance(0.4f, 1.f, 0.f, 60.f, 240.f), 0.4f), "A paused scene clock holds the wetness.");
    }

    void testDefaults() {
      require(!RtxWetness::enable(), "rtx.wetness.enable defaults off.");
      require(RtxWetness::amount() == 0.f, "rtx.wetness.amount defaults to 0, so games without weather stay dry.");
    }

    void testLayouts() {
      static_assert((WETNESS_MAP_SIZE & (WETNESS_MAP_SIZE - 1)) == 0, "Cells are stored modulo the map size, a power of two.");
      static_assert(sizeof(WetnessCoverArgs) % 16 == 0, "The push constants are whole 16-byte rows.");
      static_assert(offsetof(RaytraceArgs, wetnessPad) == offsetof(RaytraceArgs, wetnessAmount) + 15 * sizeof(float),
                    "The wetness constants are 64 packed bytes, as the shaders read them.");
      require(true, "");
    }
  }
}

int main() {
  try {
    dxvk::testAdvance();
    dxvk::testDefaults();
    dxvk::testLayouts();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
