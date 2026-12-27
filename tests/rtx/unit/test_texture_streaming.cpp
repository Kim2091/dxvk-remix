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
// The policy behind rtx.texturemanager.streamBySizeOnScreen: what fits gets the detail it is seen with, a short budget
// takes the detail that few pixels show, the choice settles, and what is only out of view stays while there is room.

#include <cstdio>
#include <vector>

#include "../../../src/dxvk/rtx_render/rtx_texture_streaming.cpp"

namespace {
  using dxvk::TexStreamTexture;
  using dxvk::TextureStreaming;

  int g_failures = 0;

  void expect(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  constexpr double kFrameSeconds = 1.0 / 60.0;
  constexpr uint64_t kMB = uint64_t(1) << 20;

  // Runs the policy like the texture manager does: a load arrives some frames after its request.
  struct Scene {
    static constexpr int kLoadFrames = 3;

    TextureStreaming streaming;
    std::vector<int> framesToLoad;
    double seconds = 0;
    uint32_t maxResolution = 0;
    uint32_t changes = 0;          // the requests that changed since it was last set to 0
    uint64_t highestResident = 0;  // the most bytes resident in a frame since it was last set to 0

    // A square BC7 texture with all its mips, 4096 texels wide with 13 of them.
    void add(uint8_t mipLevels = 13) {
      TexStreamTexture texture = {};
      texture.asset = this;
      texture.inScene = true;
      texture.canDemote = true;
      texture.mipLevels = mipLevels;
      texture.loaderMinMips = 3;
      texture.maxExtent = 1u << (mipLevels - 1);
      for (uint32_t mips = 1; mips <= mipLevels; mips++) {
        texture.bytesForMips[mips] = texture.bytesForMips[mips - 1] + std::max<uint64_t>(16, uint64_t(1) << (2 * (mips - 1)));
      }
      streaming.m_texturesByStamp.push_back(texture);
      framesToLoad.push_back(0);
    }

    TexStreamTexture& at(size_t i) {
      return streaming.m_texturesByStamp[i];
    }

    // The texture is seen with this many mips by this many pixels, until this is called again. 0 mips = not seen.
    void see(size_t i, uint8_t mips, uint32_t pixels) {
      TexStreamTexture& texture = at(i);
      texture.sampledNeedMips = pixels != 0 ? mips : 0;
      for (uint32_t level = 1; level <= dxvk::kTexStreamMaxMips; level++) {
        texture.samplesUsingLevel[level] = level <= mips ? pixels : 0;
      }
    }

    void run(double forSeconds, uint64_t budget) {
      for (double end = seconds + forSeconds; seconds < end; seconds += kFrameSeconds) {
        std::vector<uint8_t> before;
        for (const TexStreamTexture& texture : streaming.m_texturesByStamp) {
          before.push_back(texture.requestedMips);
        }
        streaming.update(budget, maxResolution, seconds);

        uint64_t resident = 0;
        for (size_t i = 0; i < framesToLoad.size(); i++) {
          TexStreamTexture& texture = at(i);
          changes += texture.requestedMips != before[i] ? 1 : 0;
          resident += texture.bytesForMips[texture.residentMips];
          if (texture.isKept || texture.requestedMips == texture.residentMips) {
            texture.isLoading = false;
          } else if (!texture.isLoading) {
            texture.isLoading = true;
            framesToLoad[i] = kLoadFrames;
          } else if (--framesToLoad[i] == 0) {
            texture.residentMips = texture.requestedMips;
            texture.isLoading = false;
          }
        }
        highestResident = std::max(highestResident, resident);
      }
    }
  };

  void testEverythingFits() {
    Scene scene;
    for (int i = 0; i < 30; i++) {
      scene.add();
      scene.see(i, uint8_t(12 + i % 2), 1000);
    }
    scene.run(5, 4096 * kMB);
    bool allReached = true;
    for (int i = 0; i < 30; i++) {
      allReached &= scene.at(i).residentMips >= 12 + i % 2;
    }
    expect(allReached, "with enough memory every texture gets the detail it is seen with");
    scene.changes = 0;
    scene.run(120, 4096 * kMB);
    expect(scene.changes == 0, "and nothing changes any more");
  }

  void testShortBudget() {
    // 40 textures of 21 MB each want 850 MB and get 250. The first eight fill the screen, the others are far away.
    constexpr uint64_t kBudget = 250 * kMB;
    Scene scene;
    for (int i = 0; i < 40; i++) {
      scene.add();
      scene.see(i, 13, i < 8 ? 500000 : 50);
    }
    scene.run(60, kBudget);
    uint8_t leastNear = 255, mostFar = 0, leastFar = 255;
    for (int i = 0; i < 40; i++) {
      const uint8_t mips = scene.at(i).residentMips;
      if (i < 8) {
        leastNear = std::min(leastNear, mips);
      } else {
        mostFar = std::max(mostFar, mips);
        leastFar = std::min(leastFar, mips);
      }
    }
    std::printf("short budget: near textures %u mips, far ones %u to %u\n", leastNear, leastFar, mostFar);
    expect(leastNear == 13, "the textures that fill the screen keep all their detail");
    expect(mostFar < 13 && leastFar >= 10, "the far ones share the rest, and none falls to its smallest mips");
    expect(scene.highestResident <= kBudget, "the budget holds in every frame");

    scene.changes = 0;
    scene.run(120, kBudget);
    expect(scene.changes == 0, "the choice settles, so no texture goes in and out");
  }

  void testNoisySamples() {
    // The number of pixels swings a lot from frame to frame, and one frame in ten sees one mip more.
    constexpr uint64_t kBudget = 250 * kMB;
    Scene scene;
    for (int i = 0; i < 40; i++) {
      scene.add();
    }
    uint32_t random = 1;
    const auto next = [&random](uint32_t limit) {
      random = random * 1664525u + 1013904223u;
      return (random >> 8) % limit;
    };
    const auto runNoisy = [&](int frames) {
      for (int frame = 0; frame < frames; frame++) {
        for (int i = 0; i < 40; i++) {
          scene.see(i, uint8_t(next(10) == 0 ? 13 : 12), 1000 + next(1000));
        }
        scene.run(kFrameSeconds * 0.5, kBudget);
      }
    };
    runNoisy(60 * 60);
    scene.changes = 0;
    runNoisy(60 * 60);
    std::printf("noisy samples: %u changed requests in a minute\n", scene.changes);
    expect(scene.changes <= 40, "noise does not send textures in and out");
  }

  void testOutOfView() {
    Scene scene;
    for (int i = 0; i < 20; i++) {
      scene.add();
      scene.see(i, 13, 10000);
    }
    scene.run(10, 1024 * kMB);
    for (int i = 0; i < 10; i++) {
      scene.see(i, 0, 0);
      scene.at(i).inScene = i >= 5; // five are culled by the game, five are only behind the camera
    }
    scene.run(300, 1024 * kMB);
    bool allStay = true;
    for (int i = 0; i < 10; i++) {
      allStay &= scene.at(i).residentMips == 13;
    }
    expect(allStay, "what is out of view keeps its detail while there is room, also when the game culled it");

    scene.run(30, 260 * kMB);
    uint64_t outOfView = 0, resident = 0;
    bool viewStays = true;
    for (int i = 0; i < 20; i++) {
      const TexStreamTexture& texture = scene.at(i);
      resident += texture.bytesForMips[texture.residentMips];
      outOfView += i < 10 ? texture.bytesForMips[texture.residentMips] : 0;
      viewStays &= i < 10 || texture.residentMips == 13;
    }
    expect(resident <= 260 * kMB, "a budget that shrinks is kept after a while");
    expect(viewStays && outOfView < 60 * kMB, "what is out of view goes first");
  }

  void testKeptAndDropped() {
    Scene scene;
    for (int i = 0; i < 4; i++) {
      scene.add();
      scene.see(i, 13, 10000);
    }
    scene.run(5, 1024 * kMB);

    // rtx.memory.keepOutOfView holds one and has dropped another
    for (int i = 0; i < 2; i++) {
      scene.see(i, 0, 0);
      scene.at(i).inScene = false;
    }
    scene.at(0).isKept = true;
    scene.at(1).isDropped = true;
    scene.run(200, 50 * kMB); // room for two
    expect(scene.at(0).residentMips == 13, "a kept texture stays as it is, whatever the budget");
    expect(scene.at(1).requestedMips == 0, "a dropped one asks for nothing");
    expect(scene.at(2).residentMips == 13 && scene.at(3).residentMips == 13, "and neither takes the budget of what is in view");

    // It comes back, and its first sample arrives a few frames later. It counts as in view, not as old.
    scene.at(0).isKept = false;
    scene.at(0).inScene = true;
    scene.run(0.5, 50 * kMB);
    expect(scene.at(0).residentMips == 13, "a kept texture that comes back has its detail at once");
  }

  void testLimits() {
    Scene scene;
    scene.add();
    scene.add(10);
    scene.add();
    scene.see(0, 13, 10000);
    scene.see(1, 10, 10000);
    scene.at(2).canDemote = false;
    scene.maxResolution = 2048;
    scene.run(5, 1024 * kMB);
    expect(scene.at(0).residentMips == 12, "the size limit leaves out the 4096 mip");
    expect(scene.at(1).residentMips == 10, "and does not touch a 512 texture");
    expect(scene.at(2).residentMips == 13, "a texture that must be complete always is");
    expect(scene.streaming.m_frameBudgetBytes == 1024 * kMB - scene.at(2).bytesForMips[13], "and is paid before the others");

    scene.run(30, 1);
    expect(scene.at(0).residentMips == 3 && scene.at(2).residentMips == 13, "without any budget the smallest mips stay");
  }
}

int main() {
  testEverythingFits();
  testShortBudget();
  testNoisySamples();
  testOutOfView();
  testKeptAndDropped();
  testLimits();
  std::printf(g_failures == 0 ? "All texture streaming tests passed.\n" : "%d texture streaming test(s) failed.\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
