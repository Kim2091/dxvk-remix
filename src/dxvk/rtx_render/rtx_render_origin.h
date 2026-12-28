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

#include <cstdint>

#include "../util/util_matrix.h"
#include "../util/util_vector.h"

namespace dxvk {

  // The render origin of a host, in render units and double precision: render position + origin = absolute position.
  // The contract and its doors are described in docs/RemixApi-Performance.md, "Origin shifts".
  // The class only keeps the state. SceneManager::declareRenderOrigin re-expresses the scene when a shift starts.
  class RenderOrigin {
  public:
    // The door a declaration came through.
    // GameValue: the __mcrtx.world_origin.* game values, read at SetupCamera or written with SetGameValue.
    // RetainedDraw: the origin passed to DrawRetainedInstances.
    // ShiftEvent: the ORIGIN_SHIFT frame event, a delta instead of an origin.
    enum class Source : uint8_t { GameValue, RetainedDraw, ShiftEvent };

    enum class Result : uint8_t {
      // Nothing changed: the origin is the current one, or the declaration repeats this frame's.
      None,
      // The origin changed. The caller re-expresses what it keeps by lastShiftDelta().
      Shift,
      // A game value declared after the Main camera's update is kept for the next frame (takePending).
      Held,
      // A second, different origin in the same frame. It is ignored.
      Conflict,
    };

    // frameMainCameraUpdated is true when the Main camera was already updated in this frame. The first origin declared
    // is where the host's coordinates were relative to all along, so it starts no shift. Origins that round to the
    // same float are the same origin, and the one declared first stays.
    Result declare(const Vector3d& origin, Source source, uint32_t frame, bool frameMainCameraUpdated);
    // renderDelta moves every render position: new render position = old render position + renderDelta.
    Result declareShift(const Vector3d& renderDelta, uint32_t frame, bool frameMainCameraUpdated);
    // Keeps a game value for the next takePending. A later one replaces it.
    void hold(const Vector3d& origin) {
      m_pending = origin;
      m_pendingValid = true;
    }
    // Returns true and the held game value when one waits, and forgets it.
    bool takePending(Vector3d& origin);

    const Vector3d& origin() const { return m_origin; }
    // The first origin declared, or zero when a shift event came first. It never changes, so cache space (render
    // position + renderToCacheOffset) never moves.
    const Vector3d& cacheAnchor() const { return m_anchor; }
    Vector3 renderToCacheOffset() const { return Vector3(m_origin - m_anchor); }
    // True once any origin was declared.
    bool valid() const { return m_valid; }
    uint32_t lastShiftFrame() const { return m_lastShiftFrame; }
    // Returns previous origin - current origin. Adding it to an old render position gives the new one.
    const Vector3d& lastShiftDelta() const { return m_lastShiftDelta; }
    // True when the last shift was declared after the Main camera's update of its frame.
    bool lastShiftLate() const { return m_lastShiftLate; }

  private:
    Result apply(const Vector3d& origin, uint32_t frame, bool late);

    Vector3d m_origin { 0.0, 0.0, 0.0 };
    Vector3d m_anchor { 0.0, 0.0, 0.0 };
    // The origin before the first declaration of m_declaredFrame, so a delta and an origin of one frame compare.
    Vector3d m_frameStartOrigin { 0.0, 0.0, 0.0 };
    Vector3d m_pending { 0.0, 0.0, 0.0 };
    Vector3d m_lastShiftDelta { 0.0, 0.0, 0.0 };
    bool m_valid = false;
    bool m_pendingValid = false;
    bool m_lastShiftLate = false;
    uint32_t m_declaredFrame = ~0u;
    uint32_t m_lastShiftFrame = ~0u;
  };

  namespace render_origin {

    // Moves a kept render position on every origin shift from the position it was last set to, so each shift rounds
    // once and the error does not grow with the number of shifts.
    struct ShiftSource {
      // Returns position moved by delta. A position that is not the last one returned was set since, and becomes the
      // new source.
      Vector3 shift(const Vector3& position, const Vector3d& delta);
      // Returns a matrix whose translation moved by delta, kept the same way.
      Matrix4 shift(const Matrix4& transform, const Vector3d& delta);

      // The sum of the deltas since the source was set, in double.
      Vector3d total { 0.0, 0.0, 0.0 };
      Vector3 source { 0.f, 0.f, 0.f };
    };

    // Returns the render-space transform of an absolute one: the translation is float(double(absolute) + base - origin).
    // base is the origin the transform was sent relative to, zero for an absolute transform.
    Matrix4 rebase(const Matrix4& transform, const Vector3d& base, const Vector3d& origin);
    // Returns the render position moved by delta, rounded once.
    Vector3 shift(const Vector3& position, const Vector3d& delta);
    // Returns a matrix whose translation moved by delta, rounded once.
    Matrix4 shift(const Matrix4& transform, const Vector3d& delta);
    // Returns the point snapped to the nearest multiple of grid on each axis.
    Vector3d snap(const Vector3d& point, double grid);
    // Returns true when two transforms have the same linear part and their translations differ by at most
    // maxSteps float steps at their magnitude on every axis.
    bool nearlyEqual(const Matrix4& a, const Matrix4& b, uint32_t maxSteps);

  } // namespace render_origin
} // namespace dxvk
