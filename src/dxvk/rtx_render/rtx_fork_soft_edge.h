#pragma once
// The range of one particle's soft fade (remixapi_InstanceInfoSoftEdgeEXT) in 8 bits of its surface: steps of 4.4 %, from
// 1/16 to about 3,800 world units. 0 = no range of its own. The shader's half is particleSoftBlendFactor in resolve.slangh.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dxvk::soft_edge {
  inline uint8_t encode(float distance) {
    if (!(std::isfinite(distance) && distance > 0.0f)) {
      return 0;
    }
    return uint8_t(std::clamp(std::lround((std::log2(distance) + 4.0f) * 16.0f) + 1L, 1L, 255L));
  }

  inline float decode(uint8_t code) {
    return code == 0 ? 0.0f : std::exp2((float(code) - 1.0f) / 16.0f - 4.0f);
  }
}
