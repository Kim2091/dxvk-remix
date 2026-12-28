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
#include "instance_matcher.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace dxvk {
  namespace translator {

    XXH64_hash_t InstanceMatcher::match(XXH64_hash_t groupKey, const Vector3& position, XXH64_hash_t signature,
                                        Query& query, uint32_t frame) {
      const uint32_t index = m_occurrence[groupKey]++;
      std::vector<PositionSlot>& known = m_slots[groupKey];
      const uint32_t count = uint32_t(known.size());
      const auto claimable = [&](uint32_t slot) { return known[slot].valid && known[slot].lastFrame != frame; };
      const auto sameMaterialAs = [&](uint32_t slot) {
        return query.material == 0 || known[slot].material == 0 || known[slot].material == query.material;
      };

      uint32_t chosen = ~0u;
      query.tier = Query::Tier::Occurrence;
      const uint64_t group[3] = { groupKey, query.content, signature };
      const XXH64_hash_t shapeGroup = XXH3_64bits(group, sizeof(group)) | 1;
      const XXH64_hash_t contentGroup = query.content != 0 ? shapeGroup : 0;
      XXH64_hash_t exactKey = 0;
      if (!query.positionUnknown) {
        const float place[3] = { position.x, position.y, position.z };
        exactKey = XXH3_64bits_withSeed(place, sizeof(place), shapeGroup) | 1;
        // A predicted slot in motion has left its last position, so another draw there does not continue it.
        const auto atPosition = [&](uint32_t slot) {
          return claimable(slot) && sameMaterialAs(slot) && !(query.predict && lengthSqr(known[slot].velocity) > 0.f);
        };

        // The same shape at the same position. Coincident copies keep their order among themselves.
        const uint32_t occurrence = m_exactOccurrence[exactKey]++;
        const auto exact = m_exactSlots.find(exactKey);
        if (exact != m_exactSlots.end()) {
          const std::vector<uint32_t>& slots = exact->second;
          if (occurrence < slots.size() && atPosition(slots[occurrence]) && sameAxes(known[slots[occurrence]], query)) {
            chosen = slots[occurrence];
          } else {
            for (const uint32_t slot : slots) {
              if (!atPosition(slot) || otherCopy(known[slot], query, frame)) {
                continue;
              }
              const bool same = sameAxes(known[slot], query);
              if (chosen == ~0u || same) {
                chosen = slot;
              }
              if (same) {
                break;
              }
            }
          }
        }
        if (chosen != ~0u) {
          query.tier = query.content != 0 ? Query::Tier::ContentExact : Query::Tier::Place;
        } else if (query.content != 0) {
          // The same bytes elsewhere: the nearest slot within the limits of the search below, lowest slot on a tie. A slot
          // drawn in the previous frame ranks above a stale one, which a look-alike can have left in the draw's path.
          bool bestRecent = false;
          const auto sameContent = m_contentSlots.find(contentGroup);
          if (sameContent != m_contentSlots.end() && sameContent->second.size() <= kContentNearLimit) {
            const float maxDistanceSqr = std::min(query.uniqueDistanceSqr, query.maxDistanceSqr);
            float best = std::numeric_limits<float>::infinity();
            for (const uint32_t slot : sameContent->second) {
              if (!claimable(slot) || !sameMaterialAs(slot) || otherCopy(known[slot], query, frame)) {
                continue;
              }
              const float distance = lengthSqr(known[slot].position - position);
              const bool recent = known[slot].lastFrame + 1 == frame;
              if (!(distance <= maxDistanceSqr) || (!recent && distance > query.staleDistanceSqr)) {
                continue;
              }
              if (chosen == ~0u || (recent != bestRecent ? recent : distance < best || (distance == best && slot < chosen))) {
                best = distance;
                bestRecent = recent;
                chosen = slot;
              }
            }
          }
          if (chosen != ~0u) {
            query.tier = Query::Tier::ContentNear;
          }
        }
      }

      const bool rests = query.restFrames != 0 && std::isfinite(query.reach) && !query.positionUnknown;
      bool standsHere = false;
      if (chosen == ~0u && rests) {
        const auto rank = [&](uint32_t slot) {
          return (sameAxes(known[slot], query) ? 2 : 0) + (sameMaterialAs(slot) ? 1 : 0);
        };
        constexpr int kBestRank = 3;
        int bestRank = -1;
        const auto searchPlace = [&](uint32_t first, uint32_t last) {
          for (uint32_t slot = first; slot < last && bestRank < kBestRank; ++slot) {
            if (claimable(slot) && stoodAt(known[slot], position, query, frame) && rank(slot) > bestRank) {
              bestRank = rank(slot);
              chosen = slot;
            }
          }
        };
        // Games draw the copies of a mesh in nearly the same order in each frame, so the slot is mostly near the occurrence index.
        const uint32_t first = std::min(index > kWindow ? index - kWindow : 0u, count);
        const uint32_t last = std::min(count, index + kWindow + 1);
        searchPlace(first, last);
        searchPlace(0, first);
        searchPlace(last, count);
        if (chosen != ~0u) {
          query.tier = Query::Tier::Place;
        } else {
          standsHere = standsUnderOtherKey(groupKey, position, query, frame);
        }
      }

      if (chosen != ~0u || standsHere) {
        // Found by position or content, or a new slot.
      } else if (query.positionUnknown) {
        uint32_t bestOffset = ~0u;
        const uint32_t first = index > kWindow ? index - kWindow : 0u;
        const uint32_t last = std::min(count, index + kWindow + 1);
        for (uint32_t slot = first; slot < last; ++slot) {
          const uint32_t offset = slot > index ? slot - index : index - slot;
          if (claimable(slot) && known[slot].lastFrame + 1 == frame && sameMaterialAs(slot) && offset < bestOffset) {
            bestOffset = offset;
            chosen = slot;
          }
        }
      } else if (count != 0) {
        const float maxDistanceSqr = std::min(query.uniqueDistanceSqr, query.maxDistanceSqr);
        float best = std::numeric_limits<float>::infinity();
        bool bestSameMaterial = false;
        bool bestSameSignature = false;
        uint32_t bestOffset = ~0u;
        const auto search = [&](uint32_t first, uint32_t last) {
          for (uint32_t slot = first; slot < last; ++slot) {
            if (!claimable(slot)) {
              continue;
            }
            const bool recent = known[slot].lastFrame + 1 == frame;
            const Vector3 expected = query.predict && recent ? known[slot].position + known[slot].velocity : known[slot].position;
            const float distance = lengthSqr(expected - position);
            // A non-finite position has a NaN distance, which never matches.
            if (!(distance <= maxDistanceSqr) || (!recent && distance > query.staleDistanceSqr)) {
              continue;
            }
            const bool sameMaterial = sameMaterialAs(slot);
            if (!sameMaterial && (!recent || distance > query.otherMaterialDistanceSqr)) {
              query.materialRejects++;
              continue;
            }
            const bool sameSignature = known[slot].signature == signature;
            if (query.shapeFirst && !sameSignature && !recent) {
              query.shapeRejects++;
              continue;
            }
            if ((known[slot].still || (rests && !recent)) && distance > query.reach * query.reach) {
              continue;
            }
            if (otherCopy(known[slot], query, frame)) {
              continue;
            }
            const uint32_t offset = slot > index ? slot - index : index - slot;
            const bool better = chosen == ~0u ||
              (sameMaterial != bestSameMaterial ? sameMaterial
               : query.shapeFirst && sameSignature != bestSameSignature ? sameSignature
               : distance != best ? distance < best
               : sameSignature != bestSameSignature ? sameSignature : offset < bestOffset);
            if (better) {
              best = distance;
              bestSameMaterial = sameMaterial;
              bestSameSignature = sameSignature;
              bestOffset = offset;
              chosen = slot;
            }
          }
        };
        const uint32_t first = index > kWindow ? index - kWindow : 0u;
        const uint32_t last = std::min(count, index + kWindow + 1);
        search(first, last);
        // Copies out of view keep their slots, so the slots of the draws in view can lie far from their occurrence index.
        if (chosen == ~0u && count <= kSearchLimit) {
          search(0, first);
          search(last, count);
        }
      }
      query.reused = false;
      if (chosen == ~0u) {
        for (uint32_t slot = 0; query.explain && slot < count; ++slot) {
          if (!known[slot].valid) {
            continue;
          }
          ++query.knownSlots;
          const float distance = length(known[slot].position - position);
          if (distance < query.nearestDistance) {
            query.nearestDistance = distance;
            query.nearestAge = frame - known[slot].lastFrame;
            query.nearestStill = known[slot].still;
            query.nearestKey = slotKey(groupKey, slot);
          }
        }
        uint32_t& cursor = m_slotCursors[groupKey];
        while (cursor < count && known[cursor].valid) {
          ++cursor;
        }
        chosen = cursor;
        if (query.mesh != 0) {
          std::vector<XXH64_hash_t>& groups = m_meshGroups[query.mesh];
          if (std::find(groups.begin(), groups.end(), groupKey) == groups.end()) {
            groups.push_back(groupKey);
          }
        }
      } else {
        standsHere = rests && stoodAt(known[chosen], position, query, frame);
        query.reused = true;
        query.previousPosition = known[chosen].position;
        query.previousMaterial = known[chosen].material;
      }
      if (chosen >= known.size()) {
        known.resize(chosen + 1);
      }
      PositionSlot& taken = known[chosen];
      if (!query.positionUnknown || !query.reused) {
        if (query.reused && taken.lastFrame + 1 == frame) {
          taken.velocity = position - taken.position;
          taken.still = lengthSqr(taken.velocity) == 0.f;
        } else {
          taken.velocity = Vector3(0.f);
          taken.still = taken.still && query.reused;
        }
        taken.still |= standsHere;
        taken.position = position;
      }
      taken.turning = query.reused && !sameAxes(taken, query);
      taken.drawnTwice = query.reused;
      std::copy(std::begin(query.axes), std::end(query.axes), std::begin(taken.axes));
      taken.signature = signature;
      if (query.material != 0 || !query.reused) {
        taken.material = query.material;
      }
      taken.lastFrame = frame;
      taken.valid = true;
      if (taken.contentGroup != contentGroup) {
        unlist(m_contentSlots, taken.contentGroup, chosen);
        if (contentGroup != 0) {
          m_contentSlots[contentGroup].push_back(chosen);
        }
        taken.contentGroup = contentGroup;
      }
      if (taken.exactKey != exactKey) {
        unlist(m_exactSlots, taken.exactKey, chosen);
        if (exactKey != 0) {
          m_exactSlots[exactKey].push_back(chosen);
        }
        taken.exactKey = exactKey;
      }
      return slotKey(groupKey, chosen);
    }

    namespace {
      // The largest difference between two sets of axes, as a share of the length of the second set's. Zero without axes.
      float axesDifference(const Vector3 (&a)[3], const Vector3 (&b)[3]) {
        float largest = 0.f;
        for (uint32_t i = 0; i < 3; ++i) {
          const float lengths = lengthSqr(b[i]);
          if (lengthSqr(a[i]) == 0.f || !(lengths > 0.f)) {
            return 0.f;
          }
          largest = std::max(largest, lengthSqr(a[i] - b[i]) / lengths);
        }
        return std::sqrt(largest);
      }
    }

    bool InstanceMatcher::sameAxes(const PositionSlot& slot, const Query& query) {
      constexpr float kRounding = 1e-3f;
      return query.restFrames == 0 || axesDifference(slot.axes, query.axes) <= kRounding;
    }

    bool InstanceMatcher::otherCopy(const PositionSlot& slot, const Query& query, uint32_t frame) {
      // In one frame, an object that starts to turn stays far below eleven degrees, and one that spins below forty.
      // The parts of a round thing are mostly an eighth of a turn or more apart.
      constexpr float kStartTurn = 0.2f;
      constexpr float kFastTurn = 0.7f;
      if (query.restFrames == 0) {
        return false;
      }
      // The game draws an object that turns in every frame.
      const bool mayTurn = slot.lastFrame + 1 == frame && (slot.turning || !slot.drawnTwice);
      return axesDifference(slot.axes, query.axes) > (mayTurn ? kFastTurn : kStartTurn);
    }

    bool InstanceMatcher::stoodAt(const PositionSlot& slot, const Vector3& position, const Query& query, uint32_t frame) {
      if (!slot.valid || frame - slot.lastFrame > query.restFrames) {
        return false;
      }
      // A place worked out from the game's camera matrices is off by a few float steps of the larger of its distances from
      // the origin and from the camera. The reach grows with the distance from the camera.
      const float rounding = 2e-5f * length(position) + 1e-3f * query.reach;
      return lengthSqr(slot.position - position) <= rounding * rounding && !otherCopy(slot, query, frame);
    }

    bool InstanceMatcher::standsUnderOtherKey(XXH64_hash_t groupKey, const Vector3& position, const Query& query, uint32_t frame) const {
      const auto groups = m_meshGroups.find(query.mesh);
      if (query.mesh == 0 || groups == m_meshGroups.end()) {
        return false;
      }
      for (const XXH64_hash_t group : groups->second) {
        const auto slots = m_slots.find(group);
        if (group == groupKey || slots == m_slots.end()) {
          continue;
        }
        for (const PositionSlot& slot : slots->second) {
          // A slot drawn in this frame is another pass of the object, which keeps its own key.
          if (slot.lastFrame != frame && stoodAt(slot, position, query, frame)) {
            return true;
          }
        }
      }
      return false;
    }

    void InstanceMatcher::unlist(fast_unordered_map<std::vector<uint32_t>>& lists, XXH64_hash_t key,
                                 uint32_t slot) {
      if (key == 0) {
        return;
      }
      const auto it = lists.find(key);
      if (it == lists.end()) {
        return;
      }
      std::vector<uint32_t>& slots = it->second;
      const auto found = std::find(slots.begin(), slots.end(), slot);
      if (found != slots.end()) {
        slots.erase(found);
      }
      if (slots.empty()) {
        lists.erase(it);
      }
    }

    XXH64_hash_t InstanceMatcher::slotKey(XXH64_hash_t groupKey, uint32_t slot) {
      return XXH3_64bits_withSeed(&slot, sizeof(slot), groupKey);
    }

    void InstanceMatcher::endFrame() {
      m_occurrence.clear();
      m_slotCursors.clear();
      m_exactOccurrence.clear();
    }

    void InstanceMatcher::freeSlots(uint32_t frame, const std::function<bool(XXH64_hash_t)>& known) {
      for (auto it = m_slots.begin(); it != m_slots.end();) {
        bool anyValid = false;
        for (uint32_t i = 0; i < uint32_t(it->second.size()); ++i) {
          PositionSlot& slot = it->second[i];
          if (slot.valid && slot.lastFrame + 120 < frame && !known(slotKey(it->first, i))) {
            slot.valid = false;
            unlist(m_contentSlots, slot.contentGroup, i);
            unlist(m_exactSlots, slot.exactKey, i);
            slot.contentGroup = 0;
            slot.exactKey = 0;
          }
          anyValid |= slot.valid;
        }
        it = anyValid ? std::next(it) : m_slots.erase(it);
      }
      for (auto it = m_meshGroups.begin(); it != m_meshGroups.end();) {
        std::vector<XXH64_hash_t>& groups = it->second;
        groups.erase(std::remove_if(groups.begin(), groups.end(), [this](XXH64_hash_t group) { return m_slots.find(group) == m_slots.end(); }),
                     groups.end());
        it = groups.empty() ? m_meshGroups.erase(it) : std::next(it);
      }
    }

  } // namespace translator
} // namespace dxvk
