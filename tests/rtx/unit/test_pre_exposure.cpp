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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

#include "../../../src/dxvk/rtx_render/rtx_pre_exposure_math.h"

namespace {
  using namespace dxvk;

  void expect(bool condition, const char* message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  void expectNear(double actual, double expected, double relative, const char* message) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > relative * std::max(1.0, std::abs(expected))) {
      std::cerr << message << ": expected " << expected << ", got " << actual << '\n';
      throw std::runtime_error(message);
    }
  }

  // The ratio between two pre-exposures is an exact power of two, composes, and inverts.
  void testRatio() {
    for (int32_t a = -30; a <= 30; ++a) {
      for (int32_t b = -30; b <= 30; ++b) {
        const float r = preExposureRatio(a, b);
        expect(r == std::ldexp(1.0f, b - a), "The ratio must be 2^(to - from)");
        expect(r * preExposureRatio(b, a) == 1.0f, "A ratio and its inverse must multiply to exactly 1");
        for (int32_t c = -30; c <= 30; c += 7) {
          expect(preExposureRatio(a, b) * preExposureRatio(b, c) == preExposureRatio(a, c), "Ratios must compose exactly");
        }
      }
    }
  }

  // A value stored at one pre-exposure and rescaled to another equals the value stored at the other, bit for bit.
  void testRescaleIsExact() {
    const float physical[] = { 1e-6f, 0.0137f, 0.5f, 1.0f, 3.14159f, 271.8f, 65000.0f };
    for (float value : physical) {
      for (int32_t from = -12; from <= 12; ++from) {
        for (int32_t to = -12; to <= 12; ++to) {
          const float stored = value * std::ldexp(1.0f, from);
          const float rescaled = stored * preExposureRatio(from, to);
          expect(rescaled == value * std::ldexp(1.0f, to), "A rescaled history must equal one written at the new pre-exposure");
        }
      }
    }
  }

  // P holds inside the hysteresis band, moves to the nearest power of two outside it, and is clamped.
  void testNextLog2() {
    const float hysteresis = 1.0f;
    expect(preExposureNextLog2(0, std::exp2(1.4f), hysteresis, -16, 20, true) == 0, "P must hold 1.4 stops away");
    expect(preExposureNextLog2(0, std::exp2(-1.4f), hysteresis, -16, 20, true) == 0, "P must hold -1.4 stops away");
    expect(preExposureNextLog2(0, std::exp2(1.6f), hysteresis, -16, 20, true) == 2, "P must step to the nearest power of two");
    expect(preExposureNextLog2(0, std::exp2(-3.2f), hysteresis, -16, 20, true) == -3, "P must step down to the nearest power of two");
    expect(preExposureNextLog2(5, std::exp2(5.2f), hysteresis, -16, 20, true) == 5, "P must hold near its own value");
    expect(preExposureNextLog2(0, std::exp2(40.0f), hysteresis, -16, 20, true) == 20, "P must be clamped to the maximum");
    expect(preExposureNextLog2(0, std::exp2(-40.0f), hysteresis, -16, 20, true) == -16, "P must be clamped to the minimum");
    expect(preExposureNextLog2(0, std::exp2(40.0f), hysteresis, 20, -16, true) == 20, "Swapped limits must still clamp");
    expect(preExposureNextLog2(7, std::exp2(9.0f), hysteresis, -16, 20, false) == 0, "P must be 1 while pre-exposure is off");
    expect(preExposureNextLog2(7, std::numeric_limits<float>::quiet_NaN(), hysteresis, -16, 20, true) == 7, "A NaN exposure must keep P");
    expect(preExposureNextLog2(7, 0.0f, hysteresis, -16, 20, true) == 7, "A zero exposure must keep P");
    expect(preExposureNextLog2(0, std::exp2(0.6f), -3.0f, -16, 20, true) == 1, "A negative hysteresis must act as zero");

    // A slow ramp steps P only a few times, each time by whole stops.
    int32_t k = 0;
    int steps = 0;
    for (float stops = 0.0f; stops <= 10.0f; stops += 0.01f) {
      const int32_t next = preExposureNextLog2(k, std::exp2(stops), hysteresis, -16, 20, true);
      steps += next != k;
      k = next;
    }
    expect(steps <= 5 && k >= 9, "A 10-stop ramp must take few steps and end near the exposure");
  }

  // The stamp gives the ratio since the history was last written, also over frames the pass skipped.
  void testStamp() {
    PreExposureStamp stamp;
    expect(stamp.advance(3) == 1.0f, "An unstamped history must not be rescaled");
    expect(stamp.advance(3) == 1.0f, "An unchanged P must not rescale");
    expect(stamp.advance(5) == 4.0f, "A step of two stops up must rescale by 4");
    // The pass skips frames at P = 2^7 and 2^-1, then runs at 2^-2.
    expect(stamp.advance(-2) == std::ldexp(1.0f, -7), "A skipped step must still be rescaled in full");
    stamp.restart(10);
    expect(stamp.advance(10) == 1.0f, "A restarted history is at the restart's pre-exposure");
  }

  // An exponential history of a constant physical radiance stays exact across steps of P when rescaled,
  // and drifts when not: the brightness jump the rescale prevents.
  void testHistoryAcrossSteps() {
    const float physical = 0.37f;
    const int32_t schedule[] = { 0, 0, 2, 2, 2, -1, -1, 4, 4, 4, 4, 0, 0, -3, -3, -3 };
    PreExposureStamp stamp;
    float rescaled = 0.0f;
    float unrescaled = 0.0f;
    bool first = true;
    double worstUnrescaled = 0.0;
    for (int32_t log2P : schedule) {
      const float p = std::ldexp(1.0f, log2P);
      const float input = physical * p;
      const float scale = stamp.advance(log2P);
      rescaled = first ? input : rescaled * scale * 0.9f + input * 0.1f;
      unrescaled = first ? input : unrescaled * 0.9f + input * 0.1f;
      first = false;
      expectNear(rescaled / p, physical, 1e-6, "A rescaled history must keep the physical radiance across a step");
      worstUnrescaled = std::max(worstUnrescaled, std::abs(double(unrescaled / p) - physical) / physical);
    }
    expect(worstUnrescaled > 0.5, "Without the rescale the history must visibly jump (the test must detect the bug)");
  }

  // A cache kept in a space of its own sees the same radiance whatever P is (the NRC and SHaRC contract).
  void testOwnSpace() {
    const float physical = 12.5f;
    const float expectedAverage = 2.5f;
    const int32_t baseLog2 = 3;
    const float seenAtBase = physical * std::ldexp(1.0f, baseLog2) / expectedAverage;
    for (int32_t log2P = -10; log2P <= 10; ++log2P) {
      const float frameRadiance = physical * std::ldexp(1.0f, log2P);
      const float seen = frameRadiance / (expectedAverage * preExposureRatio(baseLog2, log2P));
      expectNear(seen, seenAtBase, 1e-6, "The radiance a cache sees must not depend on P");
      const float output = seen * expectedAverage * preExposureRatio(baseLog2, log2P);
      expectNear(output, frameRadiance, 1e-6, "The cache's output must come back at this frame's P");
    }
  }

  // The froxel history stores YCoCg, a linear transform of RGB, so scaling every channel equals scaling the colour.
  void testYCoCgIsLinear() {
    const float rgb[3] = { 0.8f, 0.31f, 0.05f };
    const float scale = 0.125f;
    auto toYCoCg = [](const float c[3], float out[3]) {
      out[0] = 0.25f * c[0] + 0.5f * c[1] + 0.25f * c[2];
      out[1] = 0.5f * c[0] - 0.5f * c[2];
      out[2] = -0.25f * c[0] + 0.5f * c[1] - 0.25f * c[2];
    };
    float a[3];
    toYCoCg(rgb, a);
    const float scaledRgb[3] = { rgb[0] * scale, rgb[1] * scale, rgb[2] * scale };
    float b[3];
    toYCoCg(scaledRgb, b);
    for (int i = 0; i < 3; ++i) {
      expect(a[i] * scale == b[i], "Scaling YCoCg must equal scaling RGB");
    }
  }
}

int main() {
  try {
    testRatio();
    testRescaleIsExact();
    testNextLog2();
    testStamp();
    testHistoryAcrossSteps();
    testOwnSpace();
    testYCoCgIsLinear();
    std::cout << "PASS: pre-exposure ratios, exact rescale, step rule, stamps, histories across steps, own spaces, YCoCg\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
