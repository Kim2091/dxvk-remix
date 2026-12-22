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
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Texture streaming by sampled pixels (rtx.texturemanager.dropLeastUsefulMips), without device dependencies.
// Shared with its unit test (tests/rtx/unit/test_texture_mip_selection.cpp).
//
// Every mip of every texture has a cost: its bytes per pixel that needs it. The cheapest mips fill the budget.
// A texture holds its n smallest mips, so "mip count n" names both a number of mips and the largest one of them.
// Costs are in quarters of a factor of two, so 4 steps double the cost, and one mip level is 8 steps of bytes.

namespace dxvk::mip_selection {

  constexpr uint32_t kMaxMips = 16;  // Up to 32768 pixels per side.

  // The sampler feedback counters of a texture, as SAMPLER_FEEDBACK_LEVEL_COUNT in common_binding_indices.h.
  constexpr uint32_t kFeedbackLevels = 16;
  constexpr uint32_t kFeedbackReferenceSizeLog2 = 13;
  using LevelCounts = std::array<uint32_t, kFeedbackLevels>;

  // Mips up to 256 pixels are loaded for every texture in the scene while there is room,
  // because rays other than primary ones report no feedback.
  constexpr uint32_t kLoadAheadSizeLog2 = 8;

  constexpr uint32_t kFramesBetweenSelections = 8;

  // Returns the position of the highest set bit. Returns 0 for 0.
  constexpr uint32_t floorLog2(uint64_t value) {
    uint32_t result = 0;
    for (uint32_t shift = 32; shift != 0; shift /= 2) {
      if (value >> shift) {
        value >>= shift;
        result += shift;
      }
    }
    return result;
  }

  // Returns about 4 * log2(value). Returns 0 for 0 and 1.
  constexpr uint32_t log2Quarters(uint64_t value) {
    const uint32_t exponent = floorLog2(value);
    const uint64_t fraction = exponent >= 2 ? value >> (exponent - 2) : value << (2 - exponent);
    return exponent * 4 + (value < 2 ? 0 : uint32_t(fraction & 3));
  }

  struct Asset {
    uint8_t mipCount = 0;    // At most kMaxMips.
    uint8_t minMips = 0;     // The loader never uploads fewer.
    uint8_t sizeLog2 = 0;    // Of the longer side, rounded down.
    std::array<uint64_t, kMaxMips + 1> bytes {};  // bytes[n] is the size of the n smallest mips.
  };

  // Returns how many mips a pixel needs that was counted at a feedback level.
  constexpr uint8_t neededMips(uint32_t level, uint32_t mipCount, uint32_t sizeLog2) {
    // Level 0 also holds the pixels that need more than the reference size.
    const int largestMip = level == 0 ? 0 : std::max(int(level + sizeLog2) - int(kFeedbackReferenceSizeLog2), 0);
    return uint8_t(std::max(int(mipCount) - largestMip, 1));
  }

  // Returns how many mips the texture has up to a size.
  constexpr uint8_t mipsUpTo(uint32_t size, uint32_t mipCount, uint32_t sizeLog2) {
    return uint8_t(std::max(int(mipCount) - std::max(int(sizeLog2) - int(size), 0), 1));
  }


  // Pixels per texture and feedback level, summed over frames.
  struct SampleTable {
    struct Row {
      LevelCounts pixels {};
      uint8_t finest = kFeedbackLevels;     // The finest level a frame sampled. kFeedbackLevels when none did.
      uint8_t confirmed = kFeedbackLevels;  // The finest level that at least two frames reached.
    };
    std::vector<Row> rows;
    uint32_t frames = 0;

    void clear() {
      std::fill(rows.begin(), rows.end(), Row {});
      frames = 0;
    }

    // Adds one frame of the feedback buffer, kFeedbackLevels counters per texture.
    void addFrame(const uint32_t* counts, size_t textureCount) {
      if (rows.size() < textureCount) {
        rows.resize(textureCount);
      }
      frames++;
      for (size_t i = 0; i < textureCount; i++, counts += kFeedbackLevels) {
        uint32_t any = 0;
        for (uint32_t level = 0; level < kFeedbackLevels; level++) {
          any |= counts[level];
        }
        if (any == 0) {
          continue;
        }
        Row& row = rows[i];
        uint8_t finest = kFeedbackLevels;
        for (uint32_t level = kFeedbackLevels; level-- > 0;) {
          row.pixels[level] += counts[level];
          finest = counts[level] ? uint8_t(level) : finest;
        }
        row.confirmed = std::min(row.confirmed, std::max(row.finest, finest));
        row.finest = std::min(row.finest, finest);
      }
    }

    // Copies source and gives the pixels of each texture to its related textures too.
    // The feedback of a material is counted on one texture, and its others are sampled by the same pixels.
    void assignWithRelated(const SampleTable& source, const uint16_t* related, uint32_t relatedPerTexture, uint16_t noTexture) {
      rows = source.rows;
      frames = source.frames;
      for (size_t i = 0; i < source.rows.size(); i++) {
        const Row& from = source.rows[i];
        if (from.finest == kFeedbackLevels) {
          continue;
        }
        const uint16_t* list = related + i * relatedPerTexture;
        for (uint32_t r = 0; r < relatedPerTexture && list[r] != noTexture; r++) {
          if (list[r] >= rows.size()) {
            continue;
          }
          Row& to = rows[list[r]];
          for (uint32_t level = 0; level < kFeedbackLevels; level++) {
            to.pixels[level] += from.pixels[level];
          }
          to.finest = std::min(to.finest, from.finest);
          to.confirmed = std::min(to.confirmed, from.confirmed);
        }
      }
    }
  };


  // How far the loaded mips fall short of what the pixels of a frame needed. Works for any way of selecting them.
  struct Shortfall {
    uint32_t sampledTextures = 0;
    std::array<uint32_t, 3> texturesMissing {};  // Textures short of 1, of 2, and of 3 or more mips.
    uint32_t missingMips = 0;                    // Summed over the textures.
    uint64_t pixels = 0;                         // Each pixel counts once per texture it samples.
    uint64_t missingPixelMips = 0;               // Missing mips, summed over the pixels.

    void add(const LevelCounts& counts, uint32_t mipCount, uint32_t sizeLog2, uint32_t residentMips) {
      uint64_t total = 0;
      for (uint32_t count : counts) {
        total += count;
      }
      if (total == 0) {
        return;
      }
      sampledTextures++;
      pixels += total;

      uint64_t atOrFiner = 0;
      bool foundNeed = false;
      for (uint32_t level = 0; level < kFeedbackLevels; level++) {
        const uint32_t needed = neededMips(level, mipCount, sizeLog2);
        const uint32_t missing = needed > residentMips ? needed - residentMips : 0;
        missingPixelMips += uint64_t(counts[level]) * missing;
        atOrFiner += counts[level];
        // A texture counts as short of the mips that at least 1/64 of its pixels need, not of those a stray pixel needs.
        if (!foundNeed && atOrFiner * 64 >= total) {
          foundNeed = true;
          missingMips += missing;
          if (missing != 0) {
            texturesMissing[std::min(missing, 3u) - 1]++;
          }
        }
      }
    }

    Shortfall& operator+=(const Shortfall& other) {
      sampledTextures += other.sampledTextures;
      for (size_t i = 0; i < texturesMissing.size(); i++) {
        texturesMissing[i] += other.texturesMissing[i];
      }
      missingMips += other.missingMips;
      pixels += other.pixels;
      missingPixelMips += other.missingPixelMips;
      return *this;
    }

    uint32_t texturesBelowNeed() const {
      return texturesMissing[0] + texturesMissing[1] + texturesMissing[2];
    }

    double missingMipsPerPixel() const {
      return pixels ? double(missingPixelMips) / double(pixels) : 0.0;
    }
  };


  // The budget the selection works with. It follows a drop at once, and a rise only after it lasted a whole window,
  // so a budget that swings does not load and drop the same mips again and again.
  class SteadyBudget {
  public:
    uint64_t update(uint64_t budgetBytes, uint32_t frame) {
      if (m_bytes == 0) {
        m_bytes = m_lowest = m_lowestBefore = budgetBytes;
        m_windowFrame = frame;
      }
      if (frame - m_windowFrame >= kWindowFrames) {
        m_windowFrame = frame;
        m_lowestBefore = m_lowest;
        m_lowest = budgetBytes;
      }
      m_lowest = std::min(m_lowest, budgetBytes);

      const uint64_t lasting = std::min(m_lowest, m_lowestBefore);
      if (lasting < m_bytes || lasting > m_bytes + m_bytes / 32) {
        m_bytes = lasting;
      }
      return m_bytes;
    }

  private:
    static constexpr uint32_t kWindowFrames = 128;
    uint64_t m_bytes = 0;
    uint64_t m_lowest = 0;
    uint64_t m_lowestBefore = 0;
    uint32_t m_windowFrame = 0;
  };


  struct Texture {
    Asset asset;
    uint32_t assetRevision = 0;          // For the caller, to notice that an asset was replaced.

    // Written by the caller before every selection.
    uint8_t residentMips = 0;
    uint8_t loadingMips = 0;             // Of the load that is on its way. 0 when there is none.
    bool isFixed = false;                // The selection does not change it, but its bytes count.
    bool isInScene = false;
    bool isReadWithoutFeedback = false;  // Used by a pass that writes no sampler feedback.

    // Written by the selection.
    uint8_t targetMips = 0;

    // Kept between selections.
    uint8_t neededMips = 0;              // The most mips sampled, until nothing samples them for the idle time.
    uint8_t recentMips = 0;              // The most mips sampled since neededFrame.
    uint32_t neededFrame = 0;            // When neededMips was last confirmed or lowered.
    uint32_t sampledFrame = 0;
    uint32_t sceneFrame = 0;
    std::array<uint8_t, kMaxMips + 1> levelBytesLog {};   // log2Quarters of each mip's bytes.
    std::array<uint8_t, kMaxMips + 1> heldPixelsLog {};   // log2Quarters of the pixels per frame that need each mip.

    // Starts over with a new asset. The loaded mips count as needed until they go idle.
    void setAsset(const Asset& newAsset, uint32_t loadedMips, uint32_t frame) {
      *this = Texture {};
      asset = newAsset;
      residentMips = uint8_t(std::min<uint32_t>(loadedMips, asset.mipCount));
      neededMips = residentMips;
      neededFrame = sampledFrame = sceneFrame = frame;
      for (uint32_t n = 1; n <= asset.mipCount; n++) {
        levelBytesLog[n] = uint8_t(log2Quarters(asset.bytes[n] - asset.bytes[n - 1]));
      }
    }

    uint64_t levelBytes(uint32_t n) const {
      return asset.bytes[n] - asset.bytes[n - 1];
    }
  };

  struct Settings {
    uint64_t budgetBytes = 0;
    uint32_t frame = 0;
    uint32_t idleFrames = 0;       // rtx.vramBudget.idleMipFrames. 0 = mips never go idle.
    bool leaveOutTopMip = false;   // rtx.lowMemoryGpu.
  };

  struct Load {
    uint32_t texture;
    uint8_t mips;
  };

  struct Totals {
    uint64_t fixedBytes = 0;
    uint64_t minimumBytes = 0;   // Of the mips the loader always uploads.
    uint64_t targetBytes = 0;    // Everything once all loads are done.
                                 // At most the budget, unless fixedBytes and minimumBytes alone are above it.
    uint64_t heldBytes = 0;      // The larger of the loaded and the coming mips of every texture.
    uint32_t idleDrops = 0;      // Textures whose need fell because nothing sampled their largest mips.
    uint32_t changesWaiting = 0; // Textures whose loaded mips differ from the target.
  };


  class Selector {
  public:
    std::vector<Texture> textures;

    // Loads on their way at once. The loader takes its queue in no particular order,
    // so a short queue is what makes the most useful mips arrive first.
    static constexpr uint32_t kMaxLoads = 64;
    static constexpr uint64_t kMaxLoadBytes = uint64_t(192) << 20;

    // Sets the target of every texture and lists the loads to start now, in order.
    // The cost is a few steps per mip and texture. Only the changed textures are sorted, and of those only the first kMaxLoads.
    // samples is indexed like textures. It may be shorter.
    Totals select(const SampleTable& samples, const Settings& settings, std::vector<Load>& loads) {
      Totals totals;
      m_bytesByCost.fill(0);
      m_costs.clear();
      m_candidates.clear();
      m_fadesPixels = ++m_selections % kSelectionsPerFade == 0;

      for (uint32_t i = 0; i < textures.size(); i++) {
        Texture& texture = textures[i];
        if (texture.asset.mipCount == 0) {
          continue;
        }
        updateNeed(texture, i < samples.rows.size() ? &samples.rows[i] : nullptr, samples.frames, settings, totals);

        const uint8_t heldMips = std::max(texture.residentMips, texture.loadingMips);
        totals.heldBytes += texture.asset.bytes[heldMips];
        if (texture.isFixed) {
          totals.fixedBytes += texture.asset.bytes[heldMips];
          texture.targetMips = heldMips;
          continue;
        }
        if (texture.targetMips == 0) {
          texture.targetMips = heldMips;
        }

        const uint8_t minMips = std::max<uint8_t>(std::min(texture.asset.minMips, texture.asset.mipCount), 1);
        const uint8_t wanted = wantedMips(texture, minMips, settings);
        totals.minimumBytes += texture.asset.bytes[minMips];
        m_candidates.push_back({ i, minMips, wanted });

        const uint32_t penalty = texturePenalty(texture, settings.frame);
        for (uint32_t n = minMips + 1u; n <= wanted; n++) {
          const uint16_t cost = mipCost(texture, n, penalty);
          m_costs.push_back(cost);
          m_bytesByCost[cost] += texture.levelBytes(n);
        }
      }

      // The cheapest mips that fit. bytesLeft ends as the room for the mips whose cost is the limit.
      const uint64_t alwaysLoaded = totals.fixedBytes + totals.minimumBytes;
      uint64_t bytesLeft = settings.budgetBytes - std::min(settings.budgetBytes, alwaysLoaded);
      uint32_t costLimit = 0;
      while (costLimit < kCostSteps && m_bytesByCost[costLimit] <= bytesLeft) {
        bytesLeft -= m_bytesByCost[costLimit++];
      }

      totals.targetBytes = totals.fixedBytes;
      m_raises.clear();
      m_cuts.clear();
      const uint16_t* costs = m_costs.data();
      for (const Candidate& candidate : m_candidates) {
        Texture& texture = textures[candidate.texture];
        // A mip never costs less than a smaller one of the same texture, so the first that does not fit ends the texture.
        uint8_t mips = candidate.minMips;
        while (mips < candidate.wantedMips) {
          const uint32_t cost = costs[mips - candidate.minMips];
          if (cost > costLimit || (cost == costLimit && texture.levelBytes(mips + 1u) > bytesLeft)) {
            break;
          }
          if (cost == costLimit) {
            bytesLeft -= texture.levelBytes(mips + 1u);
          }
          mips++;
        }
        texture.targetMips = mips;
        totals.targetBytes += texture.asset.bytes[mips];

        const uint8_t resident = texture.residentMips;
        if (resident != mips) {
          totals.changesWaiting++;
        }
        if (resident != mips && texture.loadingMips == 0) {
          if (resident < mips) {
            m_raises.push_back({ resident < candidate.minMips ? uint16_t(0) : costs[resident - candidate.minMips], candidate.minMips, candidate.texture });
          } else {
            m_cuts.push_back({ resident > candidate.wantedMips ? uint16_t(kCostSteps) : costs[resident - candidate.minMips - 1], candidate.minMips, candidate.texture });
          }
        }
        costs += candidate.wantedMips - candidate.minMips;
      }

      planLoads(totals, settings.budgetBytes, loads);
      return totals;
    }

  private:
    struct Candidate {
      uint32_t texture;
      uint8_t minMips;
      uint8_t wantedMips;
    };
    struct Change {
      uint16_t cost;
      uint8_t minMips;
      uint32_t texture;
    };

    // Costs in quarters of a factor of two.
    static constexpr int kCostSteps = 384;
    static constexpr int kCostBase = 144;            // Keeps the cheapest mips above 0.
    static constexpr int kLoadedDiscount = 4;        // A mip replaces a loaded one only when it is worth twice as much.
    static constexpr int kLostMipDiscount = 4;       // Each mip a texture already lost makes its next one worth twice as much.
    static constexpr int kAwayPenaltyWeight = 2;     // Each doubling of the time out of view divides the worth by four.
    static constexpr int kMaxAwayPenalty = 48;
    static constexpr int kOutOfScenePenalty = 8;
    static constexpr int kLoadAheadPenalty = 48;     // Mips no primary ray needs go before all others.
    static constexpr uint8_t kAssumedPixelsLog = 64; // 65536 pixels, for textures read without feedback.

    static constexpr uint32_t kFreshFrames = 32;     // Out of view for this long, a texture is still worth as much.
    static constexpr uint32_t kRaiseFrames = 256;    // Out of view for longer, it gets no more mips.
    static constexpr uint32_t kOutOfSceneFrames = 600;
    static constexpr uint32_t kSelectionsPerFade = 4;

    void updateNeed(Texture& texture, const SampleTable::Row* row, uint32_t frames, const Settings& settings, Totals& totals) const {
      const Asset& asset = texture.asset;
      if (texture.isInScene || texture.isReadWithoutFeedback) {
        texture.sceneFrame = settings.frame;
      }

      uint8_t needed = 0;
      if (row != nullptr && row->finest < kFeedbackLevels) {
        texture.sampledFrame = settings.frame;
        needed = row->confirmed < kFeedbackLevels ? mip_selection::neededMips(row->confirmed, asset.mipCount, asset.sizeLog2) : uint8_t(0);
        updateHeldPixels(texture, row->pixels, frames);
      }
      if (texture.isReadWithoutFeedback) {
        texture.sampledFrame = settings.frame;
        needed = asset.mipCount;
        for (uint32_t n = 1; n <= asset.mipCount; n++) {
          texture.heldPixelsLog[n] = std::max(texture.heldPixelsLog[n], kAssumedPixelsLog);
        }
      }

      if (needed != 0 && needed >= texture.neededMips) {
        texture.neededMips = needed;
        texture.neededFrame = settings.frame;
        texture.recentMips = 0;
      } else {
        texture.recentMips = std::max(texture.recentMips, needed);
      }

      const uint8_t idleMips = mipsUpTo(kLoadAheadSizeLog2, asset.mipCount, asset.sizeLog2);
      if (settings.idleFrames != 0 && texture.neededMips > idleMips && settings.frame - texture.neededFrame > settings.idleFrames) {
        texture.neededMips = std::max(texture.recentMips, idleMips);
        texture.neededFrame = settings.frame;
        texture.recentMips = 0;
        totals.idleDrops++;
      }
    }

    // Holds the highest pixel count of each mip and lets it fade, so noise in the counts does not change the order.
    void updateHeldPixels(Texture& texture, const LevelCounts& pixels, uint32_t frames) const {
      const Asset& asset = texture.asset;
      const uint8_t fade = m_fadesPixels ? 1 : 0;
      uint64_t sum = 0;
      uint32_t level = 0;
      for (uint32_t n = asset.mipCount; n > 0; n--) {
        while (level < kFeedbackLevels && mip_selection::neededMips(level, asset.mipCount, asset.sizeLog2) >= n) {
          sum += pixels[level++];
        }
        const uint8_t now = uint8_t(log2Quarters(sum / std::max(frames, 1u)));
        const uint8_t held = texture.heldPixelsLog[n];
        texture.heldPixelsLog[n] = std::max(now, uint8_t(held - std::min(held, fade)));
      }
    }

    static uint8_t wantedMips(const Texture& texture, uint8_t minMips, const Settings& settings) {
      const Asset& asset = texture.asset;
      const uint8_t mostMips = std::max<uint8_t>(asset.mipCount - (settings.leaveOutTopMip ? 1 : 0), minMips);
      const uint8_t loadAheadMips = mipsUpTo(kLoadAheadSizeLog2, asset.mipCount, asset.sizeLog2);
      const uint8_t heldMips = std::max(texture.residentMips, texture.loadingMips);

      uint8_t wanted = std::max(texture.neededMips, loadAheadMips);
      if (settings.frame - texture.sceneFrame > kOutOfSceneFrames) {
        wanted = 0;
      } else if (texture.sceneFrame != settings.frame) {
        wanted = std::min(wanted, heldMips);
      } else if (settings.frame - texture.sampledFrame > kRaiseFrames) {
        wanted = std::min(wanted, std::max(heldMips, loadAheadMips));
      }
      return std::clamp(wanted, minMips, mostMips);
    }

    static uint32_t texturePenalty(const Texture& texture, uint32_t frame) {
      const uint32_t away = std::max(frame - texture.sampledFrame, kFreshFrames);
      const int awayPenalty = std::min(kAwayPenaltyWeight * int(log2Quarters(away) - log2Quarters(kFreshFrames)), kMaxAwayPenalty);
      return uint32_t(awayPenalty + (texture.sceneFrame != frame ? kOutOfScenePenalty : 0));
    }

    // Never less than the cost of the texture's next smaller mip.
    static uint16_t mipCost(const Texture& texture, uint32_t n, uint32_t penalty) {
      int cost = kCostBase + int(texture.levelBytesLog[n]) + int(penalty);
      if (n <= texture.neededMips) {
        cost -= int(texture.heldPixelsLog[n]) + kLostMipDiscount * int(texture.neededMips - n);
      } else {
        cost += kLoadAheadPenalty;
      }
      if (n <= texture.targetMips) {
        cost -= kLoadedDiscount;
      }
      return uint16_t(std::clamp(cost, 0, kCostSteps - 1));
    }

    void planLoads(const Totals& totals, uint64_t budgetBytes, std::vector<Load>& loads) {
      loads.clear();
      uint32_t loadCount = 0;
      uint64_t loadBytes = 0;
      uint64_t bytesAfterLoads = totals.fixedBytes;
      for (const Candidate& candidate : m_candidates) {
        const Texture& texture = textures[candidate.texture];
        if (texture.loadingMips != 0) {
          loadCount++;
          loadBytes += texture.asset.bytes[texture.loadingMips];
        }
        bytesAfterLoads += texture.asset.bytes[texture.loadingMips != 0 ? texture.loadingMips : texture.residentMips];
      }

      const auto start = [&](uint32_t index, uint8_t mips) {
        const uint64_t bytes = textures[index].asset.bytes[mips];
        if (loadCount >= kMaxLoads || (loadBytes != 0 && loadBytes + bytes > kMaxLoadBytes)) {
          return false;
        }
        loadCount++;
        loadBytes += bytes;
        loads.push_back({ index, mips });
        return true;
      };

      const auto cheapestFirst = [](const Change& a, const Change& b) {
        return a.cost != b.cost ? a.cost < b.cost : a.texture < b.texture;
      };
      const auto costliestFirst = [](const Change& a, const Change& b) {
        return a.cost != b.cost ? a.cost > b.cost : a.texture < b.texture;
      };
      const size_t raiseCount = std::min<size_t>(m_raises.size(), kMaxLoads);
      const size_t cutCount = std::min<size_t>(m_cuts.size(), kMaxLoads);
      std::partial_sort(m_raises.begin(), m_raises.begin() + raiseCount, m_raises.end(), cheapestFirst);
      std::partial_sort(m_cuts.begin(), m_cuts.begin() + cutCount, m_cuts.end(), costliestFirst);

      // Over the budget, cuts go first.
      size_t nextCut = 0;
      const auto startNextCut = [&]() {
        const uint32_t index = m_cuts[nextCut].texture;
        return start(index, textures[index].targetMips);
      };
      while (bytesAfterLoads > budgetBytes && nextCut < cutCount && startNextCut()) {
        const Texture& texture = textures[m_cuts[nextCut++].texture];
        bytesAfterLoads -= texture.asset.bytes[texture.residentMips] - texture.asset.bytes[texture.targetMips];
      }

      // A raise starts once its memory is free. The mips the loader always uploads do not wait for it.
      uint64_t heldBytes = totals.heldBytes;
      for (size_t i = 0; i < raiseCount; i++) {
        const Texture& texture = textures[m_raises[i].texture];
        const uint64_t loadedBytes = texture.asset.bytes[texture.residentMips];
        uint8_t mips = texture.targetMips;
        if (heldBytes - loadedBytes + texture.asset.bytes[mips] > budgetBytes) {
          mips = m_raises[i].minMips;
          if (texture.residentMips >= mips) {
            continue;
          }
        }
        if (!start(m_raises[i].texture, mips)) {
          break;
        }
        heldBytes += texture.asset.bytes[mips] - loadedBytes;
      }

      while (nextCut < cutCount && startNextCut()) {
        nextCut++;
      }
    }

    std::array<uint64_t, kCostSteps> m_bytesByCost {};
    std::vector<uint16_t> m_costs;  // Of the mips above the minimum, texture after texture.
    std::vector<Candidate> m_candidates;
    std::vector<Change> m_raises;
    std::vector<Change> m_cuts;
    uint32_t m_selections = 0;
    bool m_fadesPixels = false;
  };

}
