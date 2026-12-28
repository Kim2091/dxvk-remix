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
// The arithmetic contract of the render origin (rtx_render_origin.h): declarations, shifts and rebasing, for origins
// on a 4096 grid and on a grid that is not a power of two (4096 * 1.428571).

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../../src/util/log/log.h"
#include "../../../src/dxvk/rtx_render/rtx_render_origin.h"

namespace dxvk {
  // Logger needed by shared code used in this unit test.
  Logger Logger::s_instance("test_render_origin.log");
}

namespace {
  using namespace dxvk;

  int g_failures = 0;

  void expect(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  bool same(const Vector3d& a, const Vector3d& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
  }

  bool sameBits(const Matrix4& a, const Matrix4& b) {
    return std::memcmp(&a, &b, sizeof(Matrix4)) == 0;
  }

  // The origins one grid step apart on each axis, around a far-world point.
  std::vector<Vector3d> origins(double grid) {
    std::vector<Vector3d> out;
    for (int k = -3; k <= 3; ++k) {
      const double x = std::round(-114688.0 / grid + k) * grid;
      const double y = std::round(126976.0 / grid - k) * grid;
      const double z = std::round(12288.0 / grid + k) * grid;
      out.emplace_back(double(float(x)), double(float(y)), double(float(z)));
    }
    return out;
  }

  void testDeclare(double grid) {
    const std::vector<Vector3d> list = origins(grid);
    RenderOrigin origin;
    uint32_t frame = 10;
    expect(origin.declare(list[0], RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::None,
           "the first origin starts no shift");
    expect(origin.valid() && same(origin.origin(), list[0]), "the first origin is the current one");
    expect(same(origin.cacheAnchor(), list[0]), "the cache anchor is the first origin");
    for (size_t i = 1; i < list.size(); ++i) {
      ++frame;
      const Vector3d previous = origin.origin();
      expect(origin.declare(list[i], RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::Shift,
             "a new origin starts a shift");
      expect(origin.declare(list[i], RenderOrigin::Source::RetainedDraw, frame, true) == RenderOrigin::Result::None,
             "declaring the same origin twice in a frame is one shift");
      expect(origin.declare(list[i], RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::None,
             "declaring the same origin a third time changes nothing");
      const Vector3d delta = origin.lastShiftDelta();
      expect(same(delta, previous - list[i]), "the delta is previous - current in double");
      expect(same(origin.cacheAnchor(), list[0]), "the cache anchor never moves");
      expect(origin.declare(list[0] + Vector3d(1.0), RenderOrigin::Source::RetainedDraw, frame, true) ==
               RenderOrigin::Result::Conflict, "a different origin in the same frame is a conflict");
      expect(same(origin.origin(), list[i]), "a conflict is ignored");
    }

    // A game value after the Main camera's update is the next frame's origin.
    ++frame;
    const Vector3d held = list[0];
    expect(origin.declare(held, RenderOrigin::Source::GameValue, frame, true) == RenderOrigin::Result::Held,
           "a late game value is held");
    expect(!same(origin.origin(), held), "a held game value does not shift");
    ++frame;
    Vector3d taken;
    expect(origin.takePending(taken) && same(taken, held), "the held game value is taken");
    expect(!origin.takePending(taken), "a held value is taken once");
    expect(origin.declare(taken, RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::Shift,
           "the held game value shifts in the next frame");
    // A retained draw carries the current frame's origin, so it applies even after the Main camera.
    ++frame;
    expect(origin.declare(list[1], RenderOrigin::Source::RetainedDraw, frame, true) == RenderOrigin::Result::Shift,
           "a late retained origin shifts now");
    expect(origin.lastShiftLate(), "a late retained origin is marked late");
  }

  void testShiftEvent(double grid) {
    const std::vector<Vector3d> list = origins(grid);
    RenderOrigin origin;
    uint32_t frame = 1;
    expect(origin.declareShift(Vector3d(4096.0, 0.0, 0.0), frame, false) == RenderOrigin::Result::Shift,
           "a first shift event shifts from origin zero");
    expect(same(origin.cacheAnchor(), Vector3d(0.0)), "a first shift event anchors the cache at zero");
    ++frame;
    origin.declare(list[0], RenderOrigin::Source::GameValue, frame, false);
    for (size_t i = 1; i < list.size(); ++i) {
      ++frame;
      // The event's shift moves render positions: new render = old render + shift, so the origin moves by -shift.
      const Vector3d renderShift = origin.origin() - list[i];
      expect(origin.declareShift(renderShift, frame, false) == RenderOrigin::Result::Shift, "a shift event shifts");
      expect(same(origin.origin(), list[i]), "a shift event moves the origin by -shift");
      expect(origin.declare(list[i], RenderOrigin::Source::GameValue, frame, false) == RenderOrigin::Result::None,
             "a shift event followed by the matching game value is one shift");
      expect(origin.declareShift(renderShift, frame, false) == RenderOrigin::Result::None,
             "a repeated shift event in the frame is the same shift");
    }
  }

  void testRebase(double grid) {
    const std::vector<Vector3d> list = origins(grid);
    Matrix4 absolute;
    absolute[0] = Vector4(0.8f, 0.6f, 0.f, 0.f);
    absolute[1] = Vector4(-0.6f, 0.8f, 0.f, 0.f);
    absolute[3] = Vector4(float(list[0].x + 1234.567), float(list[0].y - 987.25), float(list[0].z + 3.125), 1.f);
    for (size_t i = 1; i < list.size(); ++i) {
      const Matrix4 once = render_origin::rebase(absolute, Vector3d(0.0), list[i]);
      // A transform the host sent around the previous origin, re-expressed around this one. The sent transform was
      // already rounded to float, so it is within one float step of the absolute transform rebased once.
      const Matrix4 relative = render_origin::rebase(absolute, Vector3d(0.0), list[i - 1]);
      const Matrix4 twice = render_origin::rebase(relative, list[i - 1], list[i]);
      expect(render_origin::nearlyEqual(once, twice, 1),
             "re-expressing a relative transform is within one float step of rebasing the absolute one");
      // When the sent transform is exact in float, both round once and are the same bits.
      bool relativeExact = true;
      for (uint32_t axis = 0; axis < 3; ++axis) {
        relativeExact = relativeExact && double(relative[3][axis]) == double(absolute[3][axis]) - list[i - 1][axis];
      }
      expect(!relativeExact || sameBits(once, twice), "an exact relative transform re-expressed equals once");
      expect(grid != 4096.0 || relativeExact, "on a power-of-two grid the relative transform is exact");
      // The linear part never changes.
      expect(std::memcmp(&once[0], &absolute[0], 3 * sizeof(Vector4)) == 0, "rebasing keeps the linear part");
    }

    // A retained entry keeps the transform the host sent and its base, and every shift rebases from those, so the
    // error stays within one float step however many shifts there are.
    const Matrix4 sent = render_origin::rebase(absolute, Vector3d(0.0), list[0]);
    bool bounded = true;
    for (uint32_t step = 0; step < 1000; ++step) {
      const Vector3d& origin = list[(step * 3 + step / 7) % list.size()];
      const Matrix4 current = render_origin::rebase(sent, list[0], origin);
      bounded = bounded && render_origin::nearlyEqual(current, render_origin::rebase(absolute, Vector3d(0.0), origin), 1);
    }
    expect(bounded, "re-expressing a retained transform over many shifts stays within one float step");
    expect(sameBits(render_origin::rebase(sent, list[0], list[0]), sent),
           "back at the origin it was sent around, a retained transform is the one the host sent");
  }

  void testShiftSource(double grid) {
    // A kept render position and transform, sent around the first origin and moved by every later shift.
    const std::vector<Vector3d> list = origins(grid);
    const Vector3 sentPosition(123.456f, -987.654f, 3.3f);
    Matrix4 sentTransform;
    sentTransform[0] = Vector4(0.8f, 0.6f, 0.f, 0.f);
    sentTransform[1] = Vector4(-0.6f, 0.8f, 0.f, 0.f);
    sentTransform[3] = Vector4(sentPosition.x, sentPosition.y, sentPosition.z, 1.f);
    render_origin::ShiftSource positionSource;
    render_origin::ShiftSource transformSource;
    Vector3 position = sentPosition;
    Matrix4 transform = sentTransform;
    Vector3d previous = list[0];
    bool bounded = true;
    bool matches = true;
    for (uint32_t step = 0; step < 1000; ++step) {
      const Vector3d& origin = list[(step * 3 + step / 7 + 1) % list.size()];
      position = positionSource.shift(position, previous - origin);
      transform = transformSource.shift(transform, previous - origin);
      previous = origin;
      bounded = bounded && render_origin::nearlyEqual(transform, render_origin::rebase(sentTransform, list[0], origin), 1);
      matches = matches && position.x == transform[3].x && position.y == transform[3].y && position.z == transform[3].z;
    }
    expect(bounded, "a kept transform stays within one float step over many shifts");
    expect(matches, "a kept position moves like the translation of a kept transform");
    expect(std::memcmp(&transform[0], &sentTransform[0], 3 * sizeof(Vector4)) == 0, "a shift keeps the linear part");
    position = positionSource.shift(position, previous - list[0]);
    expect(std::memcmp(&position, &sentPosition, sizeof(Vector3)) == 0,
           "back at the origin it was sent around, a kept position is the one sent");

    // A position set again becomes the new source.
    const Vector3 reset(5.5f, 6.25f, -7.f);
    const Vector3d delta = list[0] - list[1];
    const Vector3 moved = positionSource.shift(reset, delta);
    const Vector3 expected = render_origin::shift(reset, delta);
    expect(std::memcmp(&moved, &expected, sizeof(Vector3)) == 0, "a position set again moves from its new value");
  }

  void testShiftExact() {
    // On a power-of-two grid the shift of a render position near the origin is exact.
    const Vector3 position(1234.5f, -77.25f, 3.0f);
    const Vector3d delta(4096.0, -8192.0, 4096.0);
    const Vector3 shifted = render_origin::shift(position, delta);
    expect(shifted.x == 5330.5f && shifted.y == -8269.25f && shifted.z == 4099.0f,
           "a grid shift of a small render position is exact");
    Matrix4 a;
    a[3] = Vector4(5000.f, 1.f, 2.f, 1.f);
    Matrix4 b = a;
    b[3].x = std::nextafter(b[3].x, 1e9f);
    expect(render_origin::nearlyEqual(a, b, 2), "one float step is nearly equal");
    b[3].x += 1.f;
    expect(!render_origin::nearlyEqual(a, b, 2), "a unit apart is not nearly equal");
    const Vector3d snapped = render_origin::snap(Vector3d(100.0, -31.0, 97.0), 64.0);
    expect(same(snapped, Vector3d(128.0, 0.0, 128.0)), "the anchor snap rounds to the grid");
  }
}

int main() {
  const double grids[] = { 4096.0, 4096.0 * 1.428571 };
  for (const double grid : grids) {
    testDeclare(grid);
    testShiftEvent(grid);
    testRebase(grid);
    testShiftSource(grid);
  }
  testShiftExact();
  if (g_failures != 0) {
    std::printf("test_render_origin: %d failures\n", g_failures);
    return 1;
  }
  std::printf("test_render_origin: passed\n");
  return 0;
}
