#pragma once

#include <algorithm>
#include <cmath>

namespace dxvk {

  // The scale that keeps a pixel within the display's peak in HDR output, after a game's own effects have brightened it.
  // brightest is the pixel's largest colour channel and peak the display's peak, both with 1 at UI white.
  // Pixels up to half the peak keep their brightness, and so does UI white. A peak of 0 changes nothing.
  // dxvk_present_frag.frag and dxvk_present_frag_blit.frag hold the same formula.
  inline float highlightRollOffScale(float brightest, float peak) {
    const float knee = std::max(0.5f * peak, std::min(1.0f, 0.9f * peak));
    if (peak <= 0.0f || brightest <= knee) {
      return 1.0f;
    }
    const float room = peak - knee;
    return (knee + room * (1.0f - std::exp((knee - brightest) / room))) / brightest;
  }

}
