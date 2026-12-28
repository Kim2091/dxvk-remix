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
#include "rtx_render_origin.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dxvk {

  namespace {

    // Two origins that round to the same float are one origin, so a host may send it as a float through one door
    // (DrawRetainedInstances) and as a decimal string through another (the game values).
    bool sameOrigin(const Vector3d& a, const Vector3d& b) {
      return float(a.x) == float(b.x) && float(a.y) == float(b.y) && float(a.z) == float(b.z);
    }

  } // namespace

  RenderOrigin::Result RenderOrigin::declare(const Vector3d& origin, Source source, uint32_t frame,
                                             bool frameMainCameraUpdated) {
    // A game value names the origin of the frame it is read in. Read after this frame's Main camera update, it is the
    // next frame's origin. The other doors carry the current frame's origin, so they apply now even when late.
    if (source == Source::GameValue && frameMainCameraUpdated) {
      if (sameOrigin(origin, m_origin)) {
        return Result::None;
      }
      hold(origin);
      return Result::Held;
    }
    if (m_declaredFrame == frame) {
      return sameOrigin(origin, m_origin) ? Result::None : Result::Conflict;
    }
    if (!m_valid) {
      // The first origin is where the host's coordinates have been relative to all along, so it moves nothing.
      m_valid = true;
      m_anchor = origin;
      m_origin = origin;
      m_frameStartOrigin = origin;
      m_declaredFrame = frame;
      m_pendingValid = false;
      return Result::None;
    }
    return apply(origin, frame, frameMainCameraUpdated);
  }

  RenderOrigin::Result RenderOrigin::declareShift(const Vector3d& renderDelta, uint32_t frame, bool frameMainCameraUpdated) {
    const Vector3d start = m_declaredFrame == frame ? m_frameStartOrigin : m_origin;
    const Vector3d origin = start - renderDelta;
    if (m_declaredFrame == frame) {
      return sameOrigin(origin, m_origin) ? Result::None : Result::Conflict;
    }
    return apply(origin, frame, frameMainCameraUpdated);
  }

  bool RenderOrigin::takePending(Vector3d& origin) {
    if (!m_pendingValid) {
      return false;
    }
    origin = m_pending;
    m_pendingValid = false;
    return true;
  }

  RenderOrigin::Result RenderOrigin::apply(const Vector3d& origin, uint32_t frame, bool late) {
    m_declaredFrame = frame;
    m_frameStartOrigin = m_origin;
    m_pendingValid = false;
    if (!m_valid) {
      // A first shift event moves the scene the host sent around origin zero.
      m_valid = true;
      m_anchor = m_origin;
    }
    if (sameOrigin(origin, m_origin)) {
      return Result::None;
    }
    m_lastShiftDelta = m_origin - origin;
    m_origin = origin;
    m_lastShiftFrame = frame;
    m_lastShiftLate = late;
    return Result::Shift;
  }

  namespace render_origin {

    Matrix4 rebase(const Matrix4& transform, const Vector3d& base, const Vector3d& origin) {
      Matrix4 result = transform;
      result[3].x = float(double(transform[3].x) + base.x - origin.x);
      result[3].y = float(double(transform[3].y) + base.y - origin.y);
      result[3].z = float(double(transform[3].z) + base.z - origin.z);
      return result;
    }

    Vector3 shift(const Vector3& position, const Vector3d& delta) {
      return Vector3(float(double(position.x) + delta.x), float(double(position.y) + delta.y),
                     float(double(position.z) + delta.z));
    }

    Matrix4 shift(const Matrix4& transform, const Vector3d& delta) {
      Matrix4 result = transform;
      result[3].x = float(double(transform[3].x) + delta.x);
      result[3].y = float(double(transform[3].y) + delta.y);
      result[3].z = float(double(transform[3].z) + delta.z);
      return result;
    }

    Vector3 ShiftSource::shift(const Vector3& position, const Vector3d& delta) {
      const Vector3 last = render_origin::shift(source, total);
      if (std::memcmp(&last, &position, sizeof(Vector3)) != 0) {
        source = position;
        total = Vector3d(0.0);
      }
      total = total + delta;
      return render_origin::shift(source, total);
    }

    Matrix4 ShiftSource::shift(const Matrix4& transform, const Vector3d& delta) {
      Matrix4 result = transform;
      const Vector3 translation = shift(Vector3(transform[3].x, transform[3].y, transform[3].z), delta);
      result[3].x = translation.x;
      result[3].y = translation.y;
      result[3].z = translation.z;
      return result;
    }

    Vector3d snap(const Vector3d& point, double grid) {
      if (!(grid > 0.0)) {
        return point;
      }
      return Vector3d(std::round(point.x / grid) * grid, std::round(point.y / grid) * grid,
                      std::round(point.z / grid) * grid);
    }

    bool nearlyEqual(const Matrix4& a, const Matrix4& b, uint32_t maxSteps) {
      for (uint32_t column = 0; column < 3; ++column) {
        if (std::memcmp(&a[column], &b[column], sizeof(Vector4)) != 0) {
          return false;
        }
      }
      if (a[3].w != b[3].w) {
        return false;
      }
      for (uint32_t axis = 0; axis < 3; ++axis) {
        const float x = a[3][axis];
        const float y = b[3][axis];
        const float magnitude = std::max(std::abs(x), std::abs(y));
        const float step = std::nextafter(magnitude, INFINITY) - magnitude;
        if (!(std::abs(x - y) <= step * float(maxSteps))) {
          return false;
        }
      }
      return true;
    }

  } // namespace render_origin
} // namespace dxvk
