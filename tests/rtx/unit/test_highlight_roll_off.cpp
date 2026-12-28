#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../../../src/dxvk/rtx_render/rtx_highlight_roll_off.h"

namespace {
  int g_failures = 0;

  void check(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  float rolledOff(float brightest, float peak) {
    return brightest * dxvk::highlightRollOffScale(brightest, peak);
  }
}

int main() {
  // The peak of a dim, an ordinary and a very bright display relative to UI white.
  for (const float peak : { 0.8f, 1.5f, 5.0f, 20.0f }) {
    float last = 0.0f;
    for (float value = 0.01f; value < 40.0f * peak; value *= 1.01f) {
      const float result = rolledOff(value, peak);
      check(result <= peak * 1.0001f, "no highlight is brighter than the peak");
      check(result <= value * 1.0001f, "no pixel gets brighter");
      check(result >= last * 0.9999f, "a brighter pixel stays at least as bright");
      check(value > 0.5f * peak || result == value, "pixels up to half the peak keep their brightness");
      last = result;
    }
    check(last > 0.99f * peak, "very bright pixels reach the peak");
  }
  check(rolledOff(1.0f, 1.5f) == 1.0f, "UI white keeps its brightness when it is above half the peak");
  check(rolledOff(50.0f, 0.0f) == 50.0f, "a peak of 0 changes nothing");
  check(rolledOff(0.0f, 5.0f) == 0.0f, "black stays black");

  if (g_failures != 0) {
    std::printf("%d failures\n", g_failures);
    return EXIT_FAILURE;
  }
  std::printf("test_highlight_roll_off: all checks passed\n");
  return EXIT_SUCCESS;
}
