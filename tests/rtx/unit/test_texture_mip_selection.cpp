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
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_texture_mip_selection.h"

namespace dxvk {
  // Note: Logger needed by some shared code used in this Unit Test.
  Logger Logger::s_instance("test_texture_mip_selection.log");
}

namespace {
  using namespace dxvk::mip_selection;

  constexpr uint64_t kMiB = uint64_t(1) << 20;
  constexpr uint16_t kNoTexture = UINT16_MAX;
  constexpr uint32_t kIdleFrames = 3600;

  void check(bool condition, const char* message) {
    if (!condition) {
      throw dxvk::DxvkError(message);
    }
  }

  // A square texture with 1 byte per pixel in 16 byte blocks, like BC7. 4096 pixels are 21.3 MiB.
  Asset makeAsset(uint32_t sizeLog2) {
    Asset asset;
    asset.sizeLog2 = uint8_t(sizeLog2);
    asset.mipCount = uint8_t(sizeLog2 + 1);
    asset.minMips = uint8_t(std::min(sizeLog2 + 1, 5u));
    for (uint32_t n = 1; n <= asset.mipCount; n++) {
      const uint64_t size = std::max<uint64_t>(uint64_t(1) << (n - 1), 4);
      asset.bytes[n] = asset.bytes[n - 1] + size * size;
    }
    return asset;
  }

  // The feedback level of a pixel whose sharpest useful mip has 2^sizeLog2 pixels per side.
  uint32_t levelForSize(uint32_t sizeLog2) {
    return kFeedbackReferenceSizeLog2 - sizeLog2;
  }

  // Runs the selection as the texture manager does, with a loader that needs a while for each load.
  struct Scene {
    Selector selector;
    SampleTable samples;
    std::vector<LevelCounts> counts;  // What every frame samples.
    std::vector<uint32_t> loadDone;
    std::vector<Load> loads;
    Totals totals;
    Settings settings;
    double noise = 0.0;
    std::mt19937 rng { 5 };
    uint32_t loadSelections = 1;      // How many selections a load takes.
    uint32_t selections = 0;
    uint64_t raises = 0;
    uint64_t cuts = 0;
    uint64_t loadedBytes = 0;
    uint64_t heldPeak = 0;

    explicit Scene(uint64_t budgetBytes) {
      settings.budgetBytes = budgetBytes;
      settings.idleFrames = kIdleFrames;
      settings.frame = 1000;
    }

    uint32_t add(const Asset& asset, uint32_t level, uint32_t pixels) {
      Texture texture;
      texture.setAsset(asset, 0, settings.frame);
      texture.isInScene = true;
      selector.textures.push_back(texture);
      loadDone.push_back(0);
      counts.push_back({});
      if (pixels != 0) {
        counts.back()[level] = pixels;
      }
      return uint32_t(selector.textures.size() - 1);
    }

    Texture& operator[](uint32_t index) {
      return selector.textures[index];
    }

    void see(uint32_t index, uint32_t level, uint32_t pixels) {
      counts[index].fill(0);
      counts[index][level] = pixels;
    }

    void hide(uint32_t index) {
      counts[index].fill(0);
    }

    void step() {
      samples.clear();
      for (uint32_t frame = 0; frame < kFramesBetweenSelections; frame++) {
        settings.frame++;
        std::vector<LevelCounts> frameCounts = counts;
        if (noise > 0.0) {
          std::uniform_real_distribution<double> factor(1.0 - noise, 1.0 + noise);
          for (LevelCounts& levels : frameCounts) {
            for (uint32_t& count : levels) {
              count = uint32_t(count * factor(rng));
            }
          }
        }
        samples.addFrame(frameCounts.data()->data(), frameCounts.size());
      }

      selections++;
      for (uint32_t i = 0; i < selector.textures.size(); i++) {
        Texture& texture = selector.textures[i];
        if (texture.loadingMips != 0 && loadDone[i] <= selections) {
          texture.residentMips = texture.loadingMips;
          texture.loadingMips = 0;
        }
      }

      totals = selector.select(samples, settings, loads);

      uint64_t targets = 0;
      for (const Texture& texture : selector.textures) {
        targets += texture.asset.bytes[texture.targetMips];
        check(texture.isFixed || texture.targetMips >= texture.asset.minMips, "no texture may get fewer mips than the loader uploads");
        check(texture.targetMips <= texture.asset.mipCount, "no texture may get more mips than it has");
      }
      check(targets == totals.targetBytes, "the reported size must be the size of the targets");
      check(targets <= std::max(settings.budgetBytes, totals.fixedBytes + totals.minimumBytes), "the targets must never be above the budget");
      check(loads.size() <= Selector::kMaxLoads, "no more loads than the limit");

      for (const Load& load : loads) {
        Texture& texture = selector.textures[load.texture];
        check(texture.loadingMips == 0 && load.mips != texture.residentMips, "a load must change something, and a texture has one at a time");
        (load.mips > texture.residentMips ? raises : cuts)++;
        loadedBytes += texture.asset.bytes[load.mips];
        texture.loadingMips = load.mips;
        loadDone[load.texture] = selections + loadSelections;
      }

      uint64_t held = 0;
      for (const Texture& texture : selector.textures) {
        held += texture.asset.bytes[std::max(texture.residentMips, texture.loadingMips)];
      }
      heldPeak = std::max(heldPeak, held);
    }

    void run(uint32_t count) {
      for (uint32_t i = 0; i < count; i++) {
        step();
      }
    }

    // Returns how many selections it took until every texture had its target.
    uint32_t settle(uint32_t most = 2000) {
      for (uint32_t i = 1; i <= most; i++) {
        step();
        const bool isLoading = std::any_of(selector.textures.begin(), selector.textures.end(), [](const Texture& texture) {
          return texture.loadingMips != 0;
        });
        if (totals.changesWaiting == 0 && !isLoading) {
          return i;
        }
      }
      throw dxvk::DxvkError("the loads must come to an end");
    }

    uint64_t residentBytes() const {
      uint64_t bytes = 0;
      for (const Texture& texture : selector.textures) {
        bytes += texture.asset.bytes[texture.residentMips];
      }
      return bytes;
    }

    std::vector<uint8_t> targets() const {
      std::vector<uint8_t> result;
      for (const Texture& texture : selector.textures) {
        result.push_back(texture.targetMips);
      }
      return result;
    }
  };

  void testIntegerLogarithm() {
    check(floorLog2(0) == 0 && floorLog2(1) == 0 && floorLog2(2) == 1 && floorLog2(UINT64_MAX) == 63, "floorLog2 must find the highest bit");
    check(log2Quarters(0) == 0 && log2Quarters(1) == 0 && log2Quarters(2) == 4 && log2Quarters(1024) == 40, "powers of two are exact");
    uint32_t last = 0;
    for (uint64_t value = 0; value < 5000; value++) {
      const uint32_t now = log2Quarters(value);
      check(now >= last && now <= last + 4, "log2Quarters must rise with the value");
      last = now;
    }
    check(log2Quarters(3) == 6 && log2Quarters(5) == 9 && log2Quarters(7) == 11, "quarters follow the two bits below the highest");
  }

  void testNeededMips() {
    // Level 0 is 8192 pixels or more per side.
    check(neededMips(0, 14, 13) == 14, "an 8K texture seen at 8K needs all mips");
    check(neededMips(1, 14, 13) == 13, "an 8K texture seen at 4K needs all but one");
    check(neededMips(1, 13, 12) == 13, "a 4K texture seen at 4K needs all mips");
    check(neededMips(2, 13, 12) == 12, "a 4K texture seen at 2K needs all but one");
    check(neededMips(2, 12, 11) == 12, "a 2K texture seen at 2K needs all mips");
    check(neededMips(0, 15, 14) == 15, "a 16K texture seen at 8K or closer keeps its top mip");
    check(neededMips(1, 15, 14) == 13, "a 16K texture seen at 4K needs 4096 pixels");
    check(neededMips(15, 13, 12) == 1, "at least one mip is always needed");
    check(neededMips(0, 1, 11) == 1, "a texture without mips needs its only one");
    check(mipsUpTo(8, 13, 12) == 9 && mipsUpTo(8, 7, 6) == 7 && mipsUpTo(8, 1, 12) == 1, "mips up to 256 pixels");
  }

  void testSampleTable() {
    SampleTable table;
    std::vector<LevelCounts> frame(4);
    frame[0][3] = 10;
    frame[2][5] = 7;
    table.addFrame(frame.data()->data(), frame.size());
    check(table.rows[0].finest == 3 && table.rows[0].confirmed == kFeedbackLevels, "one frame confirms nothing");

    frame[0].fill(0);
    frame[0][1] = 1;  // A spike.
    frame[0][3] = 10;
    table.addFrame(frame.data()->data(), frame.size());
    check(table.rows[0].finest == 1 && table.rows[0].confirmed == 3, "a level only one frame saw is not confirmed");

    frame[0].fill(0);
    frame[0][2] = 4;
    table.addFrame(frame.data()->data(), frame.size());
    check(table.rows[0].confirmed == 2, "the second finest of all frames is confirmed");
    check(table.rows[0].pixels[3] == 20 && table.rows[0].pixels[2] == 4 && table.rows[1].finest == kFeedbackLevels, "pixels are summed over the frames");

    // Texture 0 is an albedo with a normal map (1). Texture 3 names a texture without a row.
    const uint16_t related[4 * 2] = { 1, kNoTexture, kNoTexture, kNoTexture, 1, kNoTexture, 9, kNoTexture };
    SampleTable merged;
    merged.assignWithRelated(table, related, 2, kNoTexture);
    check(merged.rows[1].confirmed == 2 && merged.rows[1].pixels[3] == 20 && merged.rows[1].pixels[5] == 21, "a related texture gets the pixels of all its materials");
    check(merged.rows[0].pixels == table.rows[0].pixels && merged.frames == 3, "the counted textures keep their own");

    table.clear();
    check(table.frames == 0 && table.rows[0].finest == kFeedbackLevels && table.rows[0].pixels[3] == 0, "clear must forget everything");
  }

  void testShortfall() {
    Shortfall shortfall;
    LevelCounts counts {};
    counts[1] = 1000;
    shortfall.add(counts, 13, 12, 13);
    check(shortfall.sampledTextures == 1 && shortfall.texturesBelowNeed() == 0 && shortfall.missingMipsPerPixel() == 0.0, "all mips loaded means nothing is missing");
    shortfall.add(counts, 13, 12, 11);
    check(shortfall.texturesMissing[1] == 1 && shortfall.missingMips == 2 && shortfall.missingMipsPerPixel() == 1.0, "2 of 13 mips are missing for half of the pixels");
    shortfall.add(counts, 13, 12, 5);
    check(shortfall.texturesMissing[2] == 1 && shortfall.missingMips == 10, "8 mips are missing");
    Shortfall twice = shortfall;
    twice += shortfall;
    check(twice.texturesBelowNeed() == 4 && twice.sampledTextures == 6 && twice.missingMipsPerPixel() == shortfall.missingMipsPerPixel(), "sums keep the average");

    Shortfall stray;
    counts.fill(0);
    counts[1] = 1;
    counts[4] = 1000;
    stray.add(counts, 13, 12, 10);
    check(stray.texturesBelowNeed() == 0 && stray.missingPixelMips == 3, "a stray pixel does not make a texture short of mips");
    stray.add(LevelCounts {}, 13, 12, 5);
    check(stray.sampledTextures == 1, "a texture nobody sampled is not counted");
  }

  void testSteadyBudget() {
    SteadyBudget budget;
    uint32_t frame = 100;
    check(budget.update(1000 * kMiB, frame) == 1000 * kMiB, "the first budget counts at once");
    check(budget.update(750 * kMiB, frame += 8) == 750 * kMiB, "a drop counts at once");

    // A swing of 64 frames never lasts long enough.
    for (uint32_t i = 0; i < 100; i++) {
      frame += 8;
      check(budget.update((i / 8) % 2 ? 750 * kMiB : 1000 * kMiB, frame) == 750 * kMiB, "a budget that swings must stay at its lower value");
    }

    uint32_t waited = 0;
    while (budget.update(1000 * kMiB, frame += 8) != 1000 * kMiB) {
      waited += 8;
      check(waited < 300, "a rise that lasts must count");
    }
    check(waited >= 100, "a rise must last first");
    for (uint32_t i = 0; i < 100; i++) {
      check(budget.update(1010 * kMiB, frame += 8) == 1000 * kMiB, "a tiny rise changes nothing");
    }
  }

  void testFitsEntirely() {
    Scene scene(1000 * kMiB);
    const uint32_t closeUp = scene.add(makeAsset(12), levelForSize(12), 200000);
    const uint32_t distant = scene.add(makeAsset(12), levelForSize(9), 500);
    const uint32_t stray = scene.add(makeAsset(12), levelForSize(12), 1);
    const uint32_t unseen = scene.add(makeAsset(12), 0, 0);
    const uint32_t unseenSmall = scene.add(makeAsset(6), 0, 0);
    const uint32_t tiny = scene.add(makeAsset(0), 0, 0);
    scene.settle();
    check(scene[closeUp].residentMips == 13, "with room, a near texture gets all mips");
    check(scene[distant].residentMips == 10, "a far texture gets the mips it needs and no more");
    check(scene[stray].residentMips == 13, "with room, a few pixels are enough");
    check(scene[unseen].residentMips == 9, "a texture nobody sees yet loads up to 256 pixels");
    check(scene[unseenSmall].residentMips == 7 && scene[tiny].residentMips == 1, "a small one loads entirely");
    check(scene.cuts == 0 && scene.raises == 6, "one load per texture is enough");

    scene.settings.leaveOutTopMip = true;
    scene.settle();
    check(scene[closeUp].residentMips == 12 && scene[distant].residentMips == 10, "low memory mode leaves out the top mip only");
  }

  void testSlightlyOver() {
    // Ten 4K textures need 213 MiB. Without 1 MiB of it, one texture loses one mip.
    Scene scene(1000 * kMiB);
    for (uint32_t i = 0; i < 10; i++) {
      scene.add(makeAsset(12), levelForSize(12), i == 6 ? 5000 : 100000);
    }
    scene.settle();
    const uint64_t all = scene.residentBytes();
    scene.settings.budgetBytes = all - kMiB;
    scene.settle();
    for (uint32_t i = 0; i < 10; i++) {
      check(scene[i].residentMips == (i == 6 ? 12 : 13), "only the texture with the fewest pixels loses a mip, and only one");
    }
    check(scene.cuts == 1 && scene.raises == 10, "one cut is all it takes");
  }

  void testFarOver() {
    // 200 textures of 4K need 4.2 GiB and get 512 MiB, which is 2.6 MiB each: between 1024 and 2048 pixels.
    Scene scene(512 * kMiB);
    for (uint32_t i = 0; i < 200; i++) {
      scene.add(makeAsset(12), levelForSize(12), 10000);
    }
    scene.settle();
    uint32_t fewest = 16, most = 0;
    for (uint32_t i = 0; i < 200; i++) {
      fewest = std::min<uint32_t>(fewest, scene[i].residentMips);
      most = std::max<uint32_t>(most, scene[i].residentMips);
    }
    check(fewest == 11 && most == 12, "equal textures share the loss, none falls to its smallest mips");
    check(scene.residentBytes() > 505 * kMiB, "the budget must be used");
    check(scene.heldPeak <= 512 * kMiB, "raises must wait for their memory");
  }

  void testPixelsDecide() {
    // A wall and a pebble need the same mip. The wall keeps it.
    Scene scene(30 * kMiB);
    const uint32_t pebble = scene.add(makeAsset(12), levelForSize(12), 60);
    const uint32_t wall = scene.add(makeAsset(12), levelForSize(12), 900000);
    scene.settle();
    check(scene[wall].residentMips == 13 && scene[pebble].residentMips == 12, "the texture with more pixels keeps its mip");

    // The loss is spread. There is room for one texture with all mips and one with two mips less.
    Scene pair(24 * kMiB);
    const uint32_t fewer = pair.add(makeAsset(12), levelForSize(12), 130000);
    const uint32_t more = pair.add(makeAsset(12), levelForSize(12), 800000);
    pair.settle();
    check(pair[fewer].residentMips == 12 && pair[more].residentMips == 12, "two textures lose one mip each before one loses two");
  }

  void testTinyBudget() {
    for (uint64_t budget : { uint64_t(0), uint64_t(1), uint64_t(50) << 10, 2 * kMiB }) {
      Scene scene(budget);
      for (uint32_t i = 0; i < 300; i++) {
        scene.add(makeAsset(12), levelForSize(12), 10000 + i);
      }
      scene.settle();
      for (uint32_t i = 0; i < 300; i++) {
        check(scene[i].residentMips >= 5, "every texture gets the loader's smallest mips, even without a budget");
      }
      check(scene.residentBytes() <= std::max(budget, scene.totals.minimumBytes), "nothing else is loaded without room for it");
    }
  }

  void testTies() {
    // Equal textures, room for half of the top mips. The choice must not move from one to the other.
    Scene scene(0);
    for (uint32_t i = 0; i < 40; i++) {
      scene.add(makeAsset(11), levelForSize(11), 5000);
    }
    const Asset asset = makeAsset(11);
    scene.settings.budgetBytes = 20 * asset.bytes[12] + 20 * asset.bytes[11];
    scene.settle();
    const std::vector<uint8_t> before = scene.targets();
    check(std::count(before.begin(), before.end(), uint8_t(12)) == 20, "half of the textures fit with all mips");
    const uint64_t loads = scene.raises + scene.cuts;
    scene.run(1000);
    check(scene.targets() == before && scene.raises + scene.cuts == loads, "equal textures must not take turns");
  }

  void testStableWithNoisyCounts() {
    // 400 textures at 60 % of what they need, with pixel counts that jump by half from frame to frame.
    Scene scene(0);
    scene.noise = 0.5;
    std::mt19937 rng(11);
    uint64_t wanted = 0;
    for (uint32_t i = 0; i < 400; i++) {
      const uint32_t size = 9 + rng() % 4;
      const uint32_t seen = size - rng() % 3;
      const Asset asset = makeAsset(size);
      scene.add(asset, levelForSize(seen), 20u << (rng() % 14));
      wanted += asset.bytes[seen + 1];
    }
    scene.settings.budgetBytes = wanted * 6 / 10;
    scene.settle();
    scene.run(100);
    const uint64_t loads = scene.raises + scene.cuts;
    scene.run(2000);
    const uint64_t moved = scene.raises + scene.cuts - loads;
    std::cout << "noisy counts: " << moved << " loads in 2000 selections of 400 textures over budget" << std::endl;
    check(moved <= 8, "noise in the counts must not move mips around");
  }

  void testSwingingCounts() {
    // A texture moves in and out of view, as with a swaying camera. There is room for one top mip.
    const Asset asset = makeAsset(12);
    Scene scene(asset.bytes[13] + asset.bytes[12] + kMiB);
    const uint32_t swinging = scene.add(asset, levelForSize(12), 40000);
    const uint32_t steady = scene.add(asset, levelForSize(12), 12000);
    scene.settle();
    check(scene[swinging].residentMips == 13 && scene[steady].residentMips == 12, "the texture with more pixels gets the top mip");
    const uint64_t loads = scene.raises + scene.cuts;
    for (uint32_t i = 0; i < 100; i++) {
      scene.see(swinging, levelForSize(12), i % 2 ? 40000 : 3000);
      scene.run(6);
    }
    check(scene.raises + scene.cuts == loads, "a swinging count must not swap mips back and forth");
  }

  void testOneFrameSpike() {
    Scene scene(1000 * kMiB);
    const uint32_t texture = scene.add(makeAsset(12), levelForSize(9), 5000);
    scene.settle();
    check(scene[texture].residentMips == 10, "the texture needs 512 pixels");

    // One frame of eight sees a few pixels at full detail.
    scene.samples.clear();
    for (uint32_t frame = 0; frame < kFramesBetweenSelections; frame++) {
      std::vector<LevelCounts> counts = scene.counts;
      counts[texture][levelForSize(12)] = frame == 3 ? 40 : 0;
      scene.samples.addFrame(counts.data()->data(), counts.size());
      scene.settings.frame++;
    }
    scene.selector.select(scene.samples, scene.settings, scene.loads);
    check(scene.loads.empty() && scene[texture].targetMips == 10, "one frame must not load a texture");

    scene.see(texture, levelForSize(12), 40);
    scene.settle();
    check(scene[texture].residentMips == 13, "a need that lasts must");
  }

  void testComesBackIntoView() {
    // Two rooms of ten 4K textures each. The budget holds one of them and some of the other.
    Scene scene(280 * kMiB);
    for (uint32_t i = 0; i < 20; i++) {
      scene.add(makeAsset(12), levelForSize(12), i < 10 ? 50000 : 0);
    }
    scene.settle();
    check(scene[0].residentMips == 13 && scene[19].residentMips == 9, "the room in view is loaded, the other up to 256 pixels");

    // A short look away and back.
    const uint64_t loads = scene.raises + scene.cuts;
    for (uint32_t i = 0; i < 10; i++) {
      scene.hide(i);
    }
    scene.run(12);
    check(scene[0].residentMips == 13, "with nothing to replace them, unseen mips stay");
    for (uint32_t i = 0; i < 10; i++) {
      scene.see(i, levelForSize(12), 50000);
    }
    scene.run(12);
    check(scene.raises + scene.cuts == loads, "looking away and back must cost no load");

    // Into the other room for a minute.
    for (uint32_t i = 0; i < 10; i++) {
      scene.hide(i);
      scene.see(i + 10, levelForSize(12), 50000);
    }
    scene.run(450);
    for (uint32_t i = 0; i < 10; i++) {
      check(scene[i + 10].residentMips == 13, "the room in view must win");
      check(scene[i].residentMips >= 9, "the other keeps at least 256 pixels");
    }

    // And back again.
    for (uint32_t i = 0; i < 10; i++) {
      scene.see(i, levelForSize(12), 50000);
      scene.hide(i + 10);
    }
    uint32_t waited = 0;
    while (scene[0].residentMips != 13 || scene[9].residentMips != 13) {
      scene.step();
      check(++waited < 200, "a texture that comes back must get its mips again");
    }
    std::cout << "back in view: full detail after " << waited << " selections" << std::endl;
  }

  void testIdleTextures() {
    Scene scene(1000 * kMiB);
    const uint32_t texture = scene.add(makeAsset(12), levelForSize(12), 50000);
    scene.settle();
    scene.hide(texture);
    scene.run(kIdleFrames / kFramesBetweenSelections - 10);
    check(scene[texture].residentMips == 13, "with room, an unseen texture keeps its mips for the idle time");
    scene.run(20);
    check(scene[texture].targetMips == 9, "after that it keeps 256 pixels");

    // It is seen again from further away.
    scene.see(texture, levelForSize(11), 50000);
    scene.settle();
    check(scene[texture].residentMips == 12, "and loads what it needs when it is seen again");

    scene.settings.idleFrames = 0;
    scene.hide(texture);
    scene.run(3 * kIdleFrames / kFramesBetweenSelections);
    check(scene[texture].residentMips == 12, "an idle time of 0 keeps the mips");
  }

  void testLeavesTheScene() {
    Scene scene(1000 * kMiB);
    const uint32_t texture = scene.add(makeAsset(12), levelForSize(12), 50000);
    scene.settle();
    scene.hide(texture);
    scene[texture].isInScene = false;
    scene.run(70);
    check(scene[texture].residentMips == 13, "a culled object keeps its texture for a while");
    scene.run(10);
    check(scene[texture].residentMips == 5, "then it keeps the smallest mips");
    scene[texture].isInScene = true;
    scene.run(3);
    check(scene[texture].residentMips == 9, "back in the scene, but not in view, it loads up to 256 pixels");
    scene.see(texture, levelForSize(12), 50000);
    scene.run(3);
    check(scene[texture].residentMips == 13, "in view it gets what it needs");
  }

  void testBudgetShrinksAndGrows() {
    Scene scene(2000 * kMiB);
    std::mt19937 rng(3);
    for (uint32_t i = 0; i < 300; i++) {
      const uint32_t size = 10 + rng() % 3;
      scene.add(makeAsset(size), levelForSize(size), 100u << (rng() % 12));
    }
    scene.settle();
    const std::vector<uint8_t> full = scene.targets();
    uint64_t lastBytes = scene.residentBytes();
    check(lastBytes < 2000 * kMiB, "the scene must fit at first");

    for (uint64_t budget : { 1500, 1000, 700, 400, 200, 100 }) {
      const uint64_t raises = scene.raises;
      scene.settings.budgetBytes = budget * kMiB;
      const std::vector<uint8_t> before = scene.targets();
      scene.settle();
      const std::vector<uint8_t> after = scene.targets();
      for (size_t i = 0; i < after.size(); i++) {
        check(after[i] <= before[i], "a smaller budget must not raise a texture");
      }
      check(scene.raises == raises && scene.residentBytes() <= budget * kMiB, "a smaller budget only cuts");
    }
    for (uint64_t budget : { 200, 700, 2000 }) {
      const uint64_t cuts = scene.cuts;
      scene.settings.budgetBytes = budget * kMiB;
      const std::vector<uint8_t> before = scene.targets();
      scene.heldPeak = 0;
      scene.settle();
      const std::vector<uint8_t> after = scene.targets();
      for (size_t i = 0; i < after.size(); i++) {
        check(after[i] >= before[i], "a larger budget must not cut a texture");
      }
      check(scene.cuts == cuts && scene.heldPeak <= budget * kMiB, "a larger budget only raises, and never above the budget");
    }
    check(scene.targets() == full, "with the first budget back, everything is loaded again");
  }

  void testReloadedAsset() {
    Scene scene(1000 * kMiB);
    const uint32_t texture = scene.add(makeAsset(12), 0, 0);
    // The mips another way of streaming loaded stay until they go idle.
    scene[texture].setAsset(makeAsset(12), 13, scene.settings.frame);
    scene.run(20);
    check(scene[texture].residentMips == 13 && scene.cuts == 0, "mips that are loaded already must not be dropped at once");
    // A hot reload brings a smaller file.
    scene[texture].setAsset(makeAsset(10), 13, scene.settings.frame);
    scene.run(20);
    check(scene[texture].residentMips == 11, "a smaller file has fewer mips");
  }

  void testFixedTextures() {
    // A sky texture that cannot stream takes its share first.
    Scene scene(40 * kMiB);
    const uint32_t sky = scene.add(makeAsset(12), 0, 0);
    scene[sky].isFixed = true;
    scene[sky].residentMips = 13;
    const uint32_t a = scene.add(makeAsset(12), levelForSize(12), 90000);
    const uint32_t b = scene.add(makeAsset(12), levelForSize(12), 90000);
    scene.settle();
    check(scene[sky].residentMips == 13 && scene.totals.fixedBytes == makeAsset(12).bytes[13], "a fixed texture is never touched");
    check(scene[a].residentMips == 12 && scene[b].residentMips == 12, "the others share what is left");

    scene.settings.budgetBytes = 10 * kMiB;
    scene.settle();
    check(scene[a].residentMips == 5 && scene[b].residentMips == 5, "without anything left they keep the smallest mips");
  }

  void testReadWithoutFeedback() {
    Scene scene(1000 * kMiB);
    const uint32_t terrain = scene.add(makeAsset(12), 0, 0);
    scene[terrain].isInScene = false;
    scene[terrain].isReadWithoutFeedback = true;
    scene.settle();
    scene.run(500);
    check(scene[terrain].residentMips == 13, "a texture other passes read needs all mips");
  }

  void testUrgentLoadsComeFirst() {
    // More to load than one queue holds: the wall must not wait behind a thousand pebbles.
    Scene scene(4000 * kMiB);
    for (uint32_t i = 0; i < 2000; i++) {
      scene.add(makeAsset(10), levelForSize(10), 50);
    }
    const uint32_t wall = scene.add(makeAsset(12), levelForSize(12), 2000000);
    scene.step();
    check(scene.loads.size() == Selector::kMaxLoads, "the queue must be filled");
    scene.settle();

    scene[wall].residentMips = 5;
    for (uint32_t i = 0; i < 2000; i++) {
      scene[i].residentMips = 8;
    }
    scene.step();
    const bool isFirst = std::any_of(scene.loads.begin(), scene.loads.end(), [&](const Load& load) { return load.texture == wall; });
    check(isFirst, "the most useful mips must be in the first loads");
  }

  void testNewTexturesWaitForMemory() {
    // The budget is full of textures that go out of view, and a new room with new textures comes in.
    Scene scene(110 * kMiB);
    for (uint32_t i = 0; i < 5; i++) {
      scene.add(makeAsset(12), levelForSize(12), 50000);
    }
    scene.settle();
    check(scene[4].residentMips == 13, "the first room fits");
    for (uint32_t i = 0; i < 5; i++) {
      scene.hide(i);
      scene.add(makeAsset(12), levelForSize(12), 50000);
    }
    scene.loadSelections = 3;
    scene.heldPeak = 0;
    scene.step();
    scene.run(4);
    check(scene[9].residentMips >= 5, "a new texture gets its smallest mips at once");
    scene.run(200);
    check(scene[5].residentMips == 13 && scene[9].residentMips == 13, "then it gets the rest");
    check(scene.heldPeak <= 110 * kMiB, "but not before the memory is free");
  }

  void testRandomScenes() {
    // Everything changes all the time. step() checks the limits after every selection.
    for (uint32_t seed = 1; seed <= 20; seed++) {
      std::mt19937 rng(seed);
      Scene scene((rng() % 800) * kMiB);
      scene.loadSelections = 1 + rng() % 4;
      for (uint32_t i = 0; i < 300; i++) {
        const uint32_t index = scene.add(makeAsset(rng() % 14), rng() % kFeedbackLevels, rng() % 3 ? 1u << (rng() % 20) : 0);
        if (rng() % 40 == 0) {
          scene[index].isFixed = true;
          scene[index].residentMips = scene[index].asset.mipCount;
        }
      }
      for (uint32_t round = 0; round < 40; round++) {
        scene.settings.budgetBytes = (rng() % 800) * kMiB;
        for (uint32_t change = 0; change < 60; change++) {
          const uint32_t index = rng() % 300;
          scene[index].isInScene = rng() % 4 != 0;
          rng() % 3 ? scene.see(index, rng() % kFeedbackLevels, 1u << (rng() % 20)) : scene.hide(index);
        }
        scene.run(rng() % 30);
      }
      scene.settle();
      check(scene.residentBytes() == scene.totals.targetBytes, "what is loaded must end as what was chosen");
    }
  }
}

int main() {
  try {
    testIntegerLogarithm();
    testNeededMips();
    testSampleTable();
    testShortfall();
    testSteadyBudget();
    testFitsEntirely();
    testSlightlyOver();
    testFarOver();
    testPixelsDecide();
    testTinyBudget();
    testTies();
    testStableWithNoisyCounts();
    testSwingingCounts();
    testOneFrameSpike();
    testComesBackIntoView();
    testIdleTextures();
    testLeavesTheScene();
    testBudgetShrinksAndGrows();
    testReloadedAsset();
    testFixedTextures();
    testReadWithoutFeedback();
    testUrgentLoadsComeFirst();
    testNewTexturesWaitForMemory();
    testRandomScenes();
    std::cout << "All passed\n";
  } catch (const dxvk::DxvkError& error) {
    std::cerr << error.message() << std::endl;
    return 1;
  }

  return 0;
}
