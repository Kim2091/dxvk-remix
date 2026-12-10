#pragma once

// The arithmetic of pre-exposure (rtx_pre_exposure.h), without dependencies, so unit tests can check it.

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>

namespace dxvk {

  // Returns the factor that converts a value stored at pre-exposure 2^fromLog2 to pre-exposure 2^toLog2.
  // Both are powers of two, so the factor and the rescaled value are exact.
  inline float preExposureRatio(int32_t fromLog2, int32_t toLog2) {
    return std::ldexp(1.0f, toLog2 - fromLog2);
  }

  // Returns this frame's log2 of P, given last frame's and the exposure the tonemapper applies.
  // P moves to the nearest power of two only once the exposure is more than hysteresisStops + 0.5 stops away from it.
  // Returns 0 while pre-exposure is off, and keeps the current value while the exposure is not a finite positive number.
  inline int32_t preExposureNextLog2(int32_t currentLog2, float trackedExposure, float hysteresisStops,
                                     int32_t minLog2, int32_t maxLog2, bool enabled) {
    if (!enabled) {
      return 0;
    }
    const int32_t lo = std::min(minLog2, maxLog2);
    const int32_t hi = std::max(minLog2, maxLog2);
    int32_t k = currentLog2;
    if (std::isfinite(trackedExposure) && trackedExposure > 0.0f) {
      const float target = std::log2(trackedExposure);
      if (std::fabs(target - float(k)) > 0.5f + std::max(hysteresisStops, 0.0f)) {
        k = int32_t(std::lround(target));
      }
    }
    return std::clamp(k, lo, hi);
  }

  // The pre-exposure a temporal history was written at.
  // A pass that keeps radiance across frames holds one and calls advance() on each frame it reads the history.
  // The returned factor rescales the history to this frame's P, also when the pass skipped the frames P stepped on.
  class PreExposureStamp {
  public:
    // Returns the factor that converts the history to pre-exposure 2^log2P, and records that the history is now at it.
    // Returns 1 for a history that has never been stamped.
    float advance(int32_t log2P) {
      const float ratio = m_log2P == kUnset ? 1.0f : preExposureRatio(m_log2P, log2P);
      m_log2P = log2P;
      return ratio;
    }

    // Records that the history restarted at pre-exposure 2^log2P.
    void restart(int32_t log2P) {
      m_log2P = log2P;
    }

  private:
    static constexpr int32_t kUnset = INT32_MIN;
    int32_t m_log2P = kUnset;
  };

}
