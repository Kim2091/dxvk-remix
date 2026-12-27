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

// The water simulation's grid (rtx_water_sim_grid.h): it follows the camera in whole cells, stays with the world when a host
// moves its render origin, and runs at the same speed at any frame rate.

#include <cstdio>
#include <limits>
#include <set>
#include <utility>

#include "../../../src/util/log/log.h"
#include "../../../src/dxvk/rtx_render/rtx_render_origin.h"
#include "../../../src/dxvk/rtx_render/rtx_water_sim_grid.h"

namespace dxvk {
  // Logger needed by shared code used in this unit test.
  Logger Logger::s_instance("test_water_sim_grid.log");
}

namespace {
  using namespace dxvk;
  using namespace dxvk::water_sim_grid;

  constexpr uint32_t kGrid = 512;

  int g_failures = 0;

  void expect(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  void testFollowsCamera() {
    const double cell = 2.8;
    const GridWindow start = gridWindow(Vector3d { 0.0, 0.0, 50.0 }, cell, kGrid, true);
    expect(start.originX == -256 && start.originY == -256, "the window is centered on the camera");
    const GridWindow within = gridWindow(Vector3d { cell * 0.9, 0.0, 50.0 }, cell, kGrid, true);
    expect(within.originX == start.originX, "a move inside a cell keeps the window");
    const GridWindow next = gridWindow(Vector3d { cell * 1.1, -cell * 0.1, 50.0 }, cell, kGrid, true);
    expect(next.originX == start.originX + 1 && next.originY == start.originY - 1, "the window moves in whole cells, down from below zero");

    const GridWindow yUp = gridWindow(Vector3d { cell * 10.5, 999.0, cell * 20.5 }, cell, kGrid, false);
    expect(yUp.originX == 10 - 256 && yUp.originY == 20 - 256, "with Y up the water plane is XZ");
  }

  void testInvalidCamera() {
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const GridWindow none = gridWindow(Vector3d { nan, inf, 0.0 }, 1.0, kGrid, true);
    expect(none.originX == -256 && none.originY == -256, "a camera that is not finite gives a defined window");
    const GridWindow distant = gridWindow(Vector3d { 1e30, -1e30, 0.0 }, 1.0, kGrid, true);
    expect(distant.originX == 1000000000 - 256 && distant.originY == -1000000000 - 256, "a camera far outside keeps cells in range");
  }

  void testWrap() {
    expect(wrapCell(0, kGrid) == 0 && wrapCell(511, kGrid) == 511 && wrapCell(512, kGrid) == 0, "cells wrap at the grid size");
    expect(wrapCell(-1, kGrid) == 511 && wrapCell(-512, kGrid) == 0 && wrapCell(-513, kGrid) == 511, "cells below zero wrap too");

    // A cell keeps its texel while the window moves, so the waves stay where they are in the world.
    std::set<uint32_t> texels;
    const GridWindow window = gridWindow(Vector3d { -12345.6, 0.0, 0.0 }, 1.0, kGrid, true);
    for (uint32_t i = 0; i < kGrid; ++i) {
      texels.insert(wrapCell(window.originX + static_cast<int>(i), kGrid));
    }
    expect(texels.size() == kGrid, "every cell of a window has a texel of its own");
  }

  // The host moves its render origin while the camera and a splash stay where they are in the world.
  void testOriginShift(double cell, double originStep) {
    const Vector3d camera { 123456.7, -98765.4, 321.0 };
    const Vector3d splash { 123460.2, -98770.9, 300.0 };

    RenderOrigin origin;
    origin.declare(Vector3d { 0.0, 0.0, 0.0 }, RenderOrigin::Source::GameValue, 1, false);
    // Positions travel as floats in render space, as a host sends them.
    const auto cachePosition = [&](const Vector3d& world) {
      const Vector3 render = Vector3 { world - origin.origin() };
      return Vector3d { render } + origin.renderToCacheOffset();
    };
    // Floats near these positions are 1/128 apart.
    const double rounding = (1.0 / 128.0) / cell;
    const GridWindow before = gridWindow(cachePosition(camera), cell, kGrid, true);
    const CellPosition splashBefore = planeCell(cachePosition(splash), cell, true);

    for (uint32_t frame = 2; frame < 12; ++frame) {
      const Vector3d next { originStep * frame, -originStep * (frame - 1.0), originStep };
      expect(origin.declare(next, RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::Shift, "the origin moves");
      const GridWindow after = gridWindow(cachePosition(camera), cell, kGrid, true);
      expect(std::abs(after.originX - before.originX) <= 1 && std::abs(after.originY - before.originY) <= 1,
             "the window stays on the world when the origin moves");
      const CellPosition splashAfter = planeCell(cachePosition(splash), cell, true);
      expect(std::abs(splashAfter.x - splashBefore.x) <= rounding && std::abs(splashAfter.y - splashBefore.y) <= rounding,
             "a splash keeps its cell when the origin moves");
    }
  }

  uint32_t stepsInTenSeconds(float frameSeconds) {
    StepClock clock;
    uint32_t steps = 0;
    const int frames = static_cast<int>(10.f / frameSeconds + 0.5f);
    for (int i = 0; i < frames; ++i) {
      steps += clock.advance(frameSeconds);
    }
    return steps;
  }

  void testStepClock() {
    for (const float fps : { 20.f, 30.f, 48.f, 60.f, 97.f, 144.f, 240.f }) {
      const uint32_t steps = stepsInTenSeconds(1.f / fps);
      expect(steps >= 597 && steps <= 603, "about 600 steps in ten seconds at any frame rate");
    }

    StepClock clock;
    expect(clock.advance(0.f) == 0 && clock.advance(-1.f) == 0, "no time makes no step");
    expect(clock.advance(30.f) == StepClock::kMaxStepsPerFrame, "a long frame is capped");
    expect(clock.advance(0.001f) == 0, "a long frame leaves no steps to the next one");
    clock.advance(0.012f);
    clock.reset();
    expect(clock.advance(0.012f) == 0, "a reset drops the rest of the time");
  }
}

int main() {
  testFollowsCamera();
  testInvalidCamera();
  testWrap();
  // On a 4096 grid and on one that is not a power of two.
  testOriginShift(2.8, 4096.0);
  testOriginShift(0.04, 5851.426816);
  testStepClock();

  if (g_failures != 0) {
    std::printf("%d water simulation grid checks failed.\n", g_failures);
    return 1;
  }
  std::printf("Water simulation grid tests passed.\n");
  return 0;
}
