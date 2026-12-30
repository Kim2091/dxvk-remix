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

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../util/util_vector.h"

// The arithmetic of the water simulation that needs no graphics card, so that unit tests can run it.
// See documentation/WaterSimulation.md.
namespace dxvk::water_sim_grid {

  using CellPosition = Vector2Base<double>;

  // The simulated window covers cells origin to origin + gridSize - 1 along both axes of the water plane. The cells are
  // anchored to cache space (rtx_render_origin.h), which stays with the world when a host moves its render origin.
  struct GridWindow {
    int originX = 0;
    int originY = 0;
    // The camera in cells.
    Vector2 centerCell = Vector2(0.f);
  };

  // Returns the position of a cache space point on the water plane, in cells.
  inline CellPosition planeCell(const Vector3d& cachePosition, double cellSize, bool isZUp) {
    return isZUp ? CellPosition(cachePosition.x / cellSize, cachePosition.y / cellSize)
                 : CellPosition(cachePosition.x / cellSize, cachePosition.z / cellSize);
  }

  // Returns the window around the camera. It moves in whole cells.
  inline GridWindow gridWindow(const Vector3d& cameraCachePosition, double cellSize, uint32_t gridSize, bool isZUp) {
    // Cell indices are ints on the graphics card. A camera beyond this is not a position in a game's world.
    constexpr double kMaxCell = 1000000000.0;
    const CellPosition center = planeCell(cameraCachePosition, cellSize, isZUp);
    const double x = std::isfinite(center.x) ? std::clamp(center.x, -kMaxCell, kMaxCell) : 0.0;
    const double y = std::isfinite(center.y) ? std::clamp(center.y, -kMaxCell, kMaxCell) : 0.0;
    const int half = static_cast<int>(gridSize / 2);
    GridWindow window;
    window.originX = static_cast<int>(std::floor(x)) - half;
    window.originY = static_cast<int>(std::floor(y)) - half;
    window.centerCell = Vector2(static_cast<float>(x), static_cast<float>(y));
    return window;
  }

  // Returns the texel that holds a cell. The images are a torus: texel = cell modulo gridSize.
  inline uint32_t wrapCell(int cell, uint32_t gridSize) {
    const int size = static_cast<int>(gridSize);
    return static_cast<uint32_t>(((cell % size) + size) % size);
  }

  // Splits the time of a frame into fixed steps, so that the waves behave the same at any frame rate.
  class StepClock {
  public:
    static constexpr float kStepSeconds = 1.f / 60.f;
    static constexpr uint32_t kMaxStepsPerFrame = 4;
    // Largest time that one frame can add, which skips the time spent in loading screens.
    static constexpr float kMaxFrameSeconds = 0.25f;

    void reset() {
      m_accumulator = 0.f;
    }

    // Returns the number of steps that this frame takes.
    uint32_t advance(float deltaSeconds) {
      m_accumulator += std::min(std::max(deltaSeconds, 0.f), kMaxFrameSeconds);
      const uint32_t stepCount = static_cast<uint32_t>(m_accumulator / kStepSeconds);
      if (stepCount >= kMaxStepsPerFrame) {
        // A long frame does not leave a burst of steps to the frames after it.
        m_accumulator = 0.f;
        return kMaxStepsPerFrame;
      }
      m_accumulator -= stepCount * kStepSeconds;
      return stepCount;
    }

  private:
    float m_accumulator = 0.f;
  };

}
