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
#include "../../../src/dxvk/rtx_render/rtx_options.h"
#include "../../../src/dxvk/shaders/rtx/pass/raytrace_args.h"
#include "../../../src/dxvk/shaders/rtx/utility/room_light.h"

struct remixapi_Interface;

// The room's own light (rtx.roomLight.*): how much of it arrives over a distance and how a direction blends the colours.
namespace dxvk {
  Logger Logger::s_instance("test_room_light.log");

  // MSVC's linker can take an option's inline definition from rtx_remix_api.cpp.obj in libdxvk, which references
  // this function. Its real definition is in the API frontend, which only the d3d9 DLL links, and this test never
  // calls it.
  namespace remix_api {
    void fillDeviceEntries(remixapi_Interface&) { }
  }

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    bool approxEqual(float a, float b, float tolerance = 1e-5f) {
      return std::abs(a - b) <= tolerance;
    }

    void testReach() {
      const float inverseReach = 1.f / 105.f;
      require(roomLightReachShare(0.f, inverseReach) == 0.f, "Nothing arrives where the surfaces touch.");
      require(approxEqual(roomLightReachShare(105.f, inverseReach), 0.6321206f), "63 % arrive over one reach.");
      require(roomLightReachShare(315.f, inverseReach) > 0.95f, "95 % arrive over three.");
      require(roomLightReachShare(1e6f, inverseReach) == 1.f, "All of it arrives from far away.");
    }

    void testDirections() {
      require(roomLightBlendAxes(1.f, 0.f, 0.f, 2.f, 3.f, 5.f) == 2.f, "Along an axis only its own colour counts.");
      require(roomLightBlendAxes(0.f, 0.f, -1.f, 2.f, 3.f, 5.f) == 5.f, "The sign picks the colour before the blend.");
      const float d = std::sqrt(1.f / 3.f);
      require(approxEqual(roomLightBlendAxes(d, -d, d, 3.f, 3.f, 3.f), 3.f), "An even light is the same from everywhere.");
      require(approxEqual(roomLightBlendAxes(d, d, d, 2.f, 3.f, 4.f), 3.f), "A diagonal gets the mean.");
    }

    void testDefaults() {
      require(RtxOptions::RoomLight::strength() == 0.f, "rtx.roomLight defaults off.");
      // The shader reads the constants without padding between them.
      require(offsetof(RaytraceArgs, roomLightNegZ) - offsetof(RaytraceArgs, roomLightPosX) == 5 * 12, "The colours are packed.");
    }
  }
}

int main() {
  try {
    dxvk::RtxOptionLayer::initializeSystemLayers();
    dxvk::RtxOptionImpl::setInitialized(true);
    dxvk::testReach();
    dxvk::testDirections();
    dxvk::testDefaults();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
