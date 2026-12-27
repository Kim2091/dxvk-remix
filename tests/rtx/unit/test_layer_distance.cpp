// The distance that stands for all see-through layers of a pixel in the air (layer_distance.h): fog must take from their sum
// what it takes from each of them where it is.

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "../../../src/dxvk/shaders/rtx/utility/layer_distance.h"

namespace {
  int g_failures = 0;

  void expect(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  bool near(float a, float b, float tolerance) {
    return std::fabs(a - b) <= tolerance;
  }

  struct Layer { float distance, weight; };

  template<size_t N>
  float together(const Layer (&layers)[N], float fog) {
    LayerDistance sum = layerDistanceNone();
    for (const Layer& l : layers) sum = layerDistanceAdd(sum, l.distance, l.weight, fog);
    return layerDistanceGet(sum, fog);
  }

  void testSingle() {
    expect(layerDistanceGet(layerDistanceNone(), 0.01f) == 0.0f, "no layer has no distance");
    const Layer one[] = { { 123.0f, 0.4f } };
    expect(together(one, 0.01f) == 123.0f, "one layer keeps its own distance");
    const Layer nothing[] = { { 5.0f, 0.0f }, { 700.0f, 0.2f } };
    expect(together(nothing, 0.01f) == 700.0f, "a layer that shows nothing does not count");
  }

  // Fog takes from the sum what it takes from each.
  void testFogOfTheSum() {
    const Layer layers[] = { { 10.0f, 0.02f }, { 5000.0f, 0.5f }, { 900.0f, 0.1f } };
    for (const float fog : { 1.0f / 230.0f, 1.0f / 2000.0f, 1.0f / 30000.0f }) {
      float all = 0.0f, through = 0.0f;
      for (const Layer& l : layers) {
        all += l.weight;
        through += l.weight * std::exp(-l.distance * fog);
      }
      expect(near(std::exp(-together(layers, fog) * fog), through / all, 1e-4f), "the sum loses what its layers lose");
    }
  }

  // Thin mist close by before clouds on the mountains, fog with a visibility of 890 m.
  void testMistBeforeFarClouds() {
    const float fog = 3.912f / 890.0f;
    const Layer layers[] = { { 12.0f, 0.004f }, { 9000.0f, 0.45f } };
    expect(std::exp(-together(layers, fog) * fog) < 0.02f, "clouds far behind thin mist vanish in the fog");
    const Layer smoke[] = { { 12.0f, 0.45f }, { 9000.0f, 0.004f } };
    expect(together(smoke, fog) < 15.0f, "a flame nearby keeps its distance before a faint cloud far away");
  }

  void testOrderAndRange() {
    const Layer a[] = { { 40.0f, 0.3f }, { 8.0f, 0.1f }, { 3000.0f, 0.2f } };
    const Layer b[] = { { 3000.0f, 0.2f }, { 40.0f, 0.3f }, { 8.0f, 0.1f } };
    expect(near(together(a, 0.004f), together(b, 0.004f), 0.05f), "the order of the layers does not matter");
    // Thousands of times thicker than the way to them: no sum of zeros, and never nearer than the nearest.
    const Layer far[] = { { 90000.0f, 0.2f }, { 80000.0f, 0.2f } };
    const float d = together(far, 1.0f);
    expect(std::isfinite(d) && d >= 80000.0f && d < 80001.0f, "layers behind very thick fog");
    // Hardly any fog: the mean.
    const Layer clear[] = { { 100.0f, 0.1f }, { 300.0f, 0.1f } };
    expect(near(together(clear, 1e-5f), 200.0f, 2.0f), "clear air gives the mean");
  }

  // Layers seen through others count for less, and one that nothing gets through to does not count.
  void testBehindOthers() {
    const float fog = 0.001f;
    const LayerDistance behind = layerDistanceAdd(layerDistanceNone(), 5000.0f, 0.4f, fog);
    const LayerDistance quarter = layerDistanceAdd(layerDistanceScale(behind, 0.25f), 10.0f, 0.1f, fog);
    const Layer same[] = { { 5000.0f, 0.1f }, { 10.0f, 0.1f } };
    expect(near(layerDistanceGet(quarter, fog), together(same, fog), 0.01f), "a quarter of the light has a quarter of the weight");
    const LayerDistance hidden = layerDistanceAdd(layerDistanceScale(behind, 0.0f), 10.0f, 0.1f, fog);
    expect(layerDistanceGet(hidden, fog) == 10.0f, "a hidden layer does not count");
  }

  void testWeight() {
    expect(layerDistanceWeight(0.0f, 0.0f) == 0.0f, "nothing to see");
    expect(layerDistanceWeight(0.0f, 0.5f) > 0.0f, "dark smoke counts by what it hides");
    expect(layerDistanceWeight(0.3f, 0.0f) > layerDistanceWeight(0.0f, 1.0f), "light counts more than darkness");
  }
}

int main() {
  testSingle();
  testFogOfTheSum();
  testMistBeforeFarClouds();
  testOrderAndRange();
  testBehindOthers();
  testWeight();
  if (g_failures == 0) std::printf("All tests passed\n");
  return g_failures == 0 ? 0 : 1;
}
