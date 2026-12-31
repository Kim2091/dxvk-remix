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

// Checks the camera-relative reprojection of motion vectors (camera.slangh, copied below on the CPU, keep the copy in
// step with the shader) and of a surface's own motion (surface_interaction.slangh) far from the world origin:
// - a hit that moves with the camera keeps its pixel, also for a fast camera;
// - a static hit moves as a double-precision reprojection says, where the absolute form is visibly off;
// - the linear view Z of a hit does not depend on where the camera is, and gives the hit distance back;
// - an instance that rests has no motion, and a moving one has the motion of its transforms;
// - a shift of the render origin is no motion.

#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "../../../src/util/log/log.h"
#include "../../../src/util/util_matrix.h"

namespace dxvk {
  Logger Logger::s_instance("test_camera_reprojection.log");
}

using namespace dxvk;

namespace {
  using Vector2d = Vector2Base<double>;

  constexpr int kWidth = 1920;
  constexpr int kHeight = 1080;

  void require(bool condition, const std::string& message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  // The shader's functions.

  Vector3 sumError(const Vector3& a, const Vector3& b, const Vector3& sum) {
    const Vector3 sumMinusA = sum - a;
    return (a - (sum - sumMinusA)) + (b - sumMinusA);
  }

  Vector3 sumCancellingTerms(const Vector3& a, const Vector3& b, const Vector3& c) {
    const Vector3 ab = a + b;
    const Vector3 abc = ab + c;
    const Vector3 error = sumError(a, b, ab) + sumError(ab, c, abc);
    return abc + error;
  }

  struct ShaderCamera {
    Matrix4 translatedWorldToView;
    Matrix4 prevWorldToProjection;
    Matrix4 prevTranslatedWorldToProjection;
    Vector3 position;
    Vector3 previousCameraPositionDelta;
  };

  Vector2 toNDC(const Vector4& clip) {
    return Vector2(clip.x / clip.w, clip.y / clip.w);
  }

  Vector2 translatedWorldPosToPrevNDC(const ShaderCamera& camera, const Vector3& translatedPosition, const Vector3& motion) {
    const Vector3 previousPosition = sumCancellingTerms(translatedPosition, motion, -camera.previousCameraPositionDelta);
    return toNDC(camera.prevTranslatedWorldToProjection * Vector4(previousPosition, 1.0f));
  }

  // What the shader did before: every term is an absolute world position.
  Vector2 worldPosToPrevNDC(const ShaderCamera& camera, const Vector3& worldPosition) {
    return toNDC(camera.prevWorldToProjection * Vector4(worldPosition, 1.0f));
  }

  // The camera.

  Matrix4d perspective() {
    const double nearPlane = 0.05;
    const double farPlane = 1000.0;
    const double yScale = 1.0 / std::tan(35.0 * 3.14159265358979 / 180.0);
    Matrix4d m;
    m[0][0] = yScale * kHeight / kWidth;
    m[1][1] = yScale;
    m[2][2] = farPlane / (nearPlane - farPlane);
    m[2][3] = -1.0;
    m[3][2] = nearPlane * farPlane / (nearPlane - farPlane);
    m[3][3] = 0.0;
    return m;
  }

  // The view to world rotation of a camera turned about the vertical axis and tilted down.
  Matrix4d rotation(double yaw, double pitch) {
    Matrix4d y;
    y[0] = Vector4d(std::cos(yaw), 0.0, -std::sin(yaw), 0.0);
    y[2] = Vector4d(std::sin(yaw), 0.0, std::cos(yaw), 0.0);
    Matrix4d p;
    p[1] = Vector4d(0.0, std::cos(pitch), std::sin(pitch), 0.0);
    p[2] = Vector4d(0.0, -std::sin(pitch), std::cos(pitch), 0.0);
    return y * p;
  }

  struct TestCamera {
    ShaderCamera shader;
    // From this frame's translated world space to the previous frame's clip space, in double precision.
    Matrix4d reference;
    Matrix4d viewToTranslatedWorld;
  };

  // The camera as RtCamera::getShaderConstants makes it from two frames.
  TestCamera makeCamera(const Vector3d& previousPosition, const Vector3d& position, double turn = 0.0) {
    TestCamera camera;
    camera.viewToTranslatedWorld = rotation(0.6, -0.35);
    const Matrix4d previousViewToTranslatedWorld = rotation(0.6 - turn, -0.35);
    const Matrix4d previousTranslatedWorldToView = inverse(previousViewToTranslatedWorld);
    Matrix4d previousViewToWorld = previousViewToTranslatedWorld;
    previousViewToWorld[3] = Vector4d(previousPosition, 1.0);

    // The ray origins are fp32 positions.
    const Vector3 rayOrigin { position };
    const Vector3 previousRayOrigin { previousPosition };
    const Vector3d delta = Vector3d { previousRayOrigin } - Vector3d { rayOrigin };

    camera.shader.translatedWorldToView = inverse(camera.viewToTranslatedWorld);
    camera.shader.prevWorldToProjection = perspective() * inverse(previousViewToWorld);
    camera.shader.prevTranslatedWorldToProjection = perspective() * previousTranslatedWorldToView;
    camera.shader.position = rayOrigin;
    camera.shader.previousCameraPositionDelta = Vector3 { delta };
    camera.reference = perspective() * previousTranslatedWorldToView * Matrix4d { -delta };
    return camera;
  }

  Vector2d pixelNDC(int x, int y) {
    return Vector2d((x + 0.5) / kWidth * 2.0 - 1.0, 1.0 - (y + 0.5) / kHeight * 2.0);
  }

  Vector3 pixelDirection(const TestCamera& camera, int x, int y) {
    const Vector2d ndc = pixelNDC(x, y);
    const Vector4d view = inverse(perspective()) * Vector4d(ndc.x, ndc.y, 1.0, 1.0);
    const Vector3d direction = normalize((camera.viewToTranslatedWorld * Vector4d(view.x, view.y, view.z, 0.0)).xyz());
    return Vector3 { direction };
  }

  // The distance of two NDC positions in pixels.
  double pixelDistance(const Vector2d& a, const Vector2d& b) {
    return std::hypot((a.x - b.x) * 0.5 * kWidth, (a.y - b.y) * 0.5 * kHeight);
  }

  Vector2d widen(const Vector2& v) {
    return Vector2d(v.x, v.y);
  }

  const int kPixels[][2] = { { 1500, 200 }, { 100, 900 }, { 960, 540 }, { 1910, 10 } };
  const Vector3d kPositions[] = {
    Vector3d(0.25, 1.5, -0.75), Vector3d(2500.25, 157.5, 2499.75), Vector3d(-100000.3, 98000.7, 5000.1) };

  void testAttachedHitHasNoMotion() {
    const Vector3d steps[] = {
      Vector3d(1.0, 0.0, 0.0), Vector3d(256.0, 0.0, 0.0), Vector3d(-37.5, 12.25, 200.125), Vector3d(0.0, 0.0, -299.0) };
    double worst = 0.0;

    for (const Vector3d& position : kPositions) {
      for (const Vector3d& step : steps) {
        const TestCamera camera = makeCamera(position, position + step);

        for (const auto& pixel : kPixels) {
          for (const float distance : { 0.06f, 0.3f, 1.0f }) {
            const Vector3 hit = pixelDirection(camera, pixel[0], pixel[1]) * distance;
            const Vector2 ndc = translatedWorldPosToPrevNDC(camera.shader, hit, camera.shader.previousCameraPositionDelta);
            worst = std::max(worst, pixelDistance(widen(ndc), pixelNDC(pixel[0], pixel[1])));
          }
        }
      }
    }

    std::cout << "  a hit that moves with the camera: at most " << worst << " px of motion" << std::endl;
    require(worst < 1e-3, "A hit that moves with the camera left its pixel.");
  }

  void testStaticHitMatchesReference() {
    const Vector3d steps[] = { Vector3d(0.25, 0.0, 0.0), Vector3d(0.0, 0.125, -1.5) };
    double worst = 0.0;
    double worstAbsolute = 0.0;

    for (const Vector3d& position : kPositions) {
      for (const Vector3d& step : steps) {
        const TestCamera camera = makeCamera(position, position + step, 0.01);

        for (const auto& pixel : kPixels) {
          for (const float distance : { 2.0f, 40.0f }) {
            const Vector3 hit = pixelDirection(camera, pixel[0], pixel[1]) * distance;
            const Vector4d clip = camera.reference * Vector4d(Vector3d { hit }, 1.0);
            const Vector2d expected(clip.x / clip.w, clip.y / clip.w);

            worst = std::max(worst, pixelDistance(widen(translatedWorldPosToPrevNDC(camera.shader, hit, Vector3(0.0f))), expected));
            worstAbsolute = std::max(worstAbsolute,
              pixelDistance(widen(worldPosToPrevNDC(camera.shader, camera.shader.position + hit)), expected));
          }
        }
      }
    }

    std::cout << "  a static hit: at most " << worst << " px off, " << worstAbsolute << " px with absolute positions" << std::endl;
    require(worst < 1e-2, "A static hit is off from the double-precision reprojection.");
    require(worstAbsolute > 0.5, "The control with absolute positions should be visibly off.");
  }

  void testLinearViewZ() {
    for (const Vector3d& position : kPositions) {
      const TestCamera camera = makeCamera(position, position);

      for (const auto& pixel : kPixels) {
        for (const float distance : { 0.06f, 3.7f, 150.0f }) {
          const Vector3 direction = pixelDirection(camera, pixel[0], pixel[1]);
          const float linearViewZ = (camera.shader.translatedWorldToView * Vector4(direction * distance, 1.0f)).z;
          const float perDistance = (camera.shader.translatedWorldToView * Vector4(direction, 0.0f)).z;
          require(linearViewZ < 0.0f, "A right-handed camera looks along negative view Z.");
          require(std::abs(linearViewZ / perDistance - distance) <= 4e-6f * distance, "The linear view Z does not give the hit distance back.");
        }
      }
    }
  }

  // The surface's own motion as surface_interaction.slangh forms it.
  Vector3 surfaceMotion(const Matrix4& objectToWorld, const Matrix4& prevObjectToWorld, const Vector3& position, const Vector3& prevPosition) {
    const Vector4 translationDelta = prevObjectToWorld * Vector4(0.0f, 0.0f, 0.0f, 1.0f) - objectToWorld * Vector4(0.0f, 0.0f, 0.0f, 1.0f);
    const Vector4 rotatedDelta = prevObjectToWorld * Vector4(prevPosition, 0.0f) - objectToWorld * Vector4(position, 0.0f);
    return (translationDelta + rotatedDelta).xyz();
  }

  void testSurfaceMotion() {
    Matrix4 objectToWorld { rotation(1.1, 0.3) };
    objectToWorld[3] = Vector4(-100000.25f, 98000.5f, 5000.125f, 1.0f);
    const Vector3 position(0.37f, -1.21f, 2.03f);
    require(surfaceMotion(objectToWorld, objectToWorld, position, position) == Vector3(0.0f), "An instance that rests has a motion.");

    Matrix4 prevObjectToWorld = objectToWorld;
    prevObjectToWorld[3].x -= 0.5f;
    const Vector3 motion = surfaceMotion(objectToWorld, prevObjectToWorld, position, position);
    require(motion == Vector3(-0.5f, 0.0f, 0.0f), "A moved instance has another motion than its transform.");
  }

  void testRenderOriginShift() {
    // An origin on a grid that is no power of two. The shift moves both positions, in double precision.
    const Vector3d shift(4096.0 * 1.428571, -4096.0 * 1.428571, 0.0);
    const Vector3d previous(6000.3, -5900.2, 120.7);
    const Vector3d current(6000.9, -5900.1, 120.6);
    const Vector3 before = makeCamera(previous, current).shader.previousCameraPositionDelta;
    const Vector3 after = makeCamera(previous - shift, current - shift).shader.previousCameraPositionDelta;
    require(length(before - after) < 0.002f, "A shift of the render origin changed the camera's delta.");
  }
}

int main() {
  try {
    testAttachedHitHasNoMotion();
    testStaticHitMatchesReference();
    testLinearViewZ();
    testSurfaceMotion();
    testRenderOriginShift();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << std::endl;
    return 1;
  }
  std::cout << "Camera reprojection tests passed." << std::endl;
  return 0;
}
