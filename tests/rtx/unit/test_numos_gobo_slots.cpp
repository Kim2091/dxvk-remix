// Checks which gobo lights get a layer of the haze's light shaping atlas (src/dxvk/rtx_render/rtx_numos_gobo_slots.h):
// - the most important lights get the layers, and a light keeps its layer from frame to frame;
// - a light that is only a little brighter for a frame takes no layer from another one;
// - a gobo that is missing for a few frames keeps its layer without a new bake, and loses it after that;
// - the view test keeps lights whose glow reaches the view and drops the others.

#include <cstdio>

#include "../../../src/dxvk/rtx_render/rtx_numos_gobo_slots.h"

namespace {
  using namespace dxvk::numos_gobo_slots;

  int g_failures = 0;

  void check(bool ok, const char* what) {
    if (!ok) {
      std::printf("FAIL: %s\n", what);
      ++g_failures;
    }
  }

  void layers() {
    Slots slots(2);
    auto a = slots.update({ { 1, 1.0f, true }, { 2, 3.0f, true }, { 3, 2.0f, true } });
    check(a[0].layer == -1 && !a[0].bake, "the least important light gets no layer");
    check(a[1].layer >= 0 && a[2].layer >= 0 && a[1].layer != a[2].layer, "the others get a layer each");
    check(a[1].bake && a[2].bake, "new layers are baked");
    check(slots.layerCount() == 2, "two layers in use");
    const int32_t layer2 = a[1].layer;
    const int32_t layer3 = a[2].layer;

    // The order of the list changes, and light 1 flickers a little brighter than light 3.
    a = slots.update({ { 3, 2.0f, true }, { 1, 2.5f, true }, { 2, 3.0f, true } });
    check(a[0].layer == layer3 && a[2].layer == layer2 && a[1].layer == -1, "a small flicker moves no layer");

    // Light 1 is clearly more important now.
    a = slots.update({ { 1, 9.0f, true }, { 2, 3.0f, true }, { 3, 2.0f, true } });
    check(a[0].layer == layer3 && a[1].layer == layer2 && a[2].layer == -1, "a clearly more important light takes the weakest layer");

    // Lights leave: the kept light stays in its layer.
    a = slots.update({ { 2, 3.0f, true } });
    check(a[0].layer == layer2, "a light keeps its layer when others leave");
    check(slots.update({}).empty() && slots.layerCount() == 0, "no lights, no layers");
  }

  void missingGobo() {
    Slots slots(2);
    auto a = slots.update({ { 7, 1.0f, false } });
    check(a[0].layer == -1, "a gobo that was never ready gets no layer");
    slots.update({ { 7, 1.0f, true } });
    a = slots.update({ { 7, 1.0f, false } });
    check(a[0].layer == 0 && !a[0].bake, "a missing gobo keeps its layer without a bake");
    a = slots.update({ { 7, 1.0f, true } });
    check(a[0].layer == 0 && a[0].bake, "it is baked again once it is back");
    for (uint32_t i = 0; i < kHoldFrames; ++i) {
      a = slots.update({ { 7, 1.0f, false } });
    }
    check(a[0].layer == 0, "the layer is held for kHoldFrames frames");
    a = slots.update({ { 7, 1.0f, false } });
    check(a[0].layer == -1 && slots.layerCount() == 0, "then it is given up");
  }

  void sameIdentity() {
    // Copies of a light may share an identity, and lights may have none: every one still gets a layer of its own.
    Slots slots(4);
    for (int frame = 0; frame < 2; ++frame) {
      const auto a = slots.update({ { 5, 1.0f, true }, { 5, 1.0f, true }, { 0, 1.0f, true }, { 0, 1.0f, true } });
      bool distinct = true;
      for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < i; ++j) {
          distinct &= a[i].layer != a[j].layer;
        }
        distinct &= a[i].layer >= 0;
      }
      check(distinct, "no two lights share a layer");
    }
  }

  void view() {
    // Looking along +z with a 90 degree view.
    const float rays[4][3] = { { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
    const float mirrored[4][3] = { { 1, -1, 1 }, { -1, -1, 1 }, { -1, 1, 1 }, { 1, 1, 1 } };
    for (const auto& corners : { rays, mirrored }) {
      const ViewPlanes planes = ViewPlanes::fromCorners(corners);
      const float ahead[3] = { 0, 0, 10 };
      const float behind[3] = { 0, 0, -10 };
      const float side[3] = { 10, 0, 0 };
      check(planes.touches(ahead, 0.1f), "a light ahead is in view");
      check(!planes.touches(behind, 5.0f), "a light far behind is not");
      check(planes.touches(behind, 11.0f), "a light behind whose glow reaches the camera is");
      check(!planes.touches(side, 7.0f) && planes.touches(side, 7.2f), "a light at the side counts from its distance to the view on");
    }
    check(std::fabs(influenceRadius(0.002f / 3.14159265f, 2.0f, 0.002f) - 2.0f) < 1e-4f, "the reach ends at the cutoff");
  }
}

int main() {
  layers();
  missingGobo();
  sameIdentity();
  view();
  std::printf(g_failures == 0 ? "test_numos_gobo_slots passed\n" : "test_numos_gobo_slots failed\n");
  return g_failures == 0 ? 0 : 1;
}
