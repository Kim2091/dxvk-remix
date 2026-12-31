#pragma once

// Which gobo lights get a layer of the haze's light shaping atlas (RtxNumos::gatherLocalLights).
// Plain functions with no Remix types, so tests/rtx/unit/test_numos_gobo_slots.cpp checks them offline.
//
// A light without a layer lights the haze with its whole cone, so a light that wins or loses its layer changes the
// haze at once. Three things keep that rare: only lights whose glow reaches the view compete, a light keeps its
// layer until another one is clearly more important, and a light whose gobo texture is missing for a few frames
// keeps the pattern its layer already holds.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dxvk {
  namespace numos_gobo_slots {

    // How much more important a light must be to take the layer of one that has it.
    constexpr float kKeepFactor = 1.5f;
    // The frames a layer keeps its last pattern while the light's gobo cannot be drawn.
    constexpr uint32_t kHoldFrames = 30;

    struct Candidate {
      uint32_t identity = 0;    // stable from frame to frame, 0 = none
      float importance = 0.0f;
      bool ready = false;       // the gobo can be drawn this frame
    };

    struct Assignment {
      int32_t layer = -1;       // -1 = no layer
      bool bake = false;        // draw the gobo into the layer this frame. False: the layer keeps its pattern.
    };

    class Slots {
    public:
      explicit Slots(uint32_t layerCount) : m_slots(layerCount) { }

      void clear() {
        std::fill(m_slots.begin(), m_slots.end(), Slot());
      }

      // Gives the most important candidates a layer each. Returns one assignment per candidate.
      std::vector<Assignment> update(const std::vector<Candidate>& candidates) {
        std::vector<Assignment> result(candidates.size());
        struct Entry {
          float importance;
          size_t candidate;
          int32_t slot;
        };
        std::vector<Entry> entries;
        entries.reserve(candidates.size());
        std::vector<bool> claimed(m_slots.size(), false);
        for (size_t i = 0; i < candidates.size(); ++i) {
          const Candidate& c = candidates[i];
          int32_t slot = -1;
          for (size_t s = 0; c.identity != 0 && s < m_slots.size(); ++s) {
            if (m_slots[s].identity == c.identity && !claimed[s]) {
              slot = int32_t(s);
              break;
            }
          }
          // A gobo that cannot be drawn has nothing to put into a new layer.
          if (!c.ready && (slot < 0 || m_slots[slot].heldFrames >= kHoldFrames)) {
            continue;
          }
          if (slot >= 0) {
            claimed[slot] = true;
          }
          entries.push_back({ slot >= 0 ? c.importance * kKeepFactor : c.importance, i, slot });
        }
        std::stable_sort(entries.begin(), entries.end(),
                         [](const Entry& a, const Entry& b) { return a.importance > b.importance; });
        if (entries.size() > m_slots.size()) {
          entries.resize(m_slots.size());
        }

        // The kept layers first, so that the new lights only take layers nobody keeps.
        std::vector<Slot> next(m_slots.size());
        for (const Entry& e : entries) {
          if (e.slot >= 0) {
            const Candidate& c = candidates[e.candidate];
            next[e.slot].identity = c.identity;
            next[e.slot].used = true;
            next[e.slot].heldFrames = c.ready ? 0 : m_slots[e.slot].heldFrames + 1;
            result[e.candidate] = { e.slot, c.ready };
          }
        }
        size_t freeSlot = 0;
        for (const Entry& e : entries) {
          if (e.slot < 0) {
            while (next[freeSlot].used) {
              ++freeSlot;
            }
            next[freeSlot].identity = candidates[e.candidate].identity;
            next[freeSlot].used = true;
            result[e.candidate] = { int32_t(freeSlot), true };
          }
        }
        m_slots = std::move(next);
        return result;
      }

      // The layers up to and including the last one in use.
      uint32_t layerCount() const {
        for (size_t s = m_slots.size(); s > 0; --s) {
          if (m_slots[s - 1].used) {
            return uint32_t(s);
          }
        }
        return 0;
      }

    private:
      struct Slot {
        uint32_t identity = 0;
        uint32_t heldFrames = 0;
        bool used = false;
      };
      std::vector<Slot> m_slots;
    };

    // The distance at which a light's radiance in the haze falls to the cutoff, as NUMOS computes it
    // (Renderer::Impl::buildAerialPerspectiveLights), without NUMOS's limit to the range of its grid.
    inline float influenceRadius(float peakRadiance, float radius, float cutoff) {
      return radius * std::sqrt(3.14159265f * std::max(peakRadiance, 0.0f) / std::max(cutoff, 1e-6f));
    }

    // The four side planes of the view, through the camera, with normals that point inward.
    struct ViewPlanes {
      float normal[4][3] = {};

      // rays: the directions of the view's corners in order around it.
      static ViewPlanes fromCorners(const float rays[4][3]) {
        ViewPlanes planes;
        float center[3] = {};
        for (int i = 0; i < 4; ++i) {
          for (int k = 0; k < 3; ++k) {
            center[k] += rays[i][k];
          }
        }
        for (int i = 0; i < 4; ++i) {
          const float* a = rays[i];
          const float* b = rays[(i + 1) % 4];
          float n[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
          const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
          const float side = n[0] * center[0] + n[1] * center[1] + n[2] * center[2];
          const float scale = length > 1e-12f ? (side < 0.0f ? -1.0f : 1.0f) / length : 0.0f;
          for (int k = 0; k < 3; ++k) {
            planes.normal[i][k] = n[k] * scale;
          }
        }
        return planes;
      }

      // Whether a sphere around `relative` (from the camera) may touch the view.
      bool touches(const float relative[3], float radius) const {
        for (const float* n : normal) {
          if (relative[0] * n[0] + relative[1] * n[1] + relative[2] * n[2] < -radius) {
            return false;
          }
        }
        return true;
      }
    };

  }
}
