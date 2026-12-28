// Checks how the GPU timestamps of one frame are cut into parts for the [FrameBalance] line (dxvk_frame_timeline.h in
// src/dxvk):
// - the parts always add up to the frame, whatever the marks are and in whatever order they come;
// - inside the ray tracing the open stage takes the time, without the command list changes and other lists in it;
// - the gaps around the present have names of their own, and the other gaps count as waiting for the processor;
// - work before the frame's start and after its end is left out;
// - the names tell idle and unexplained time apart from work.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../../../src/dxvk/dxvk_frame_timeline.h"

namespace {
  using namespace dxvk::perf;

  int g_failures = 0;

  void check(bool ok, const char* what) {
    if (!ok) {
      std::printf("FAIL: %s\n", what);
      ++g_failures;
    }
  }

  double ms(const GpuFrameParts& parts, const char* label) {
    for (const GpuFramePart& part : parts.sums) {
      if (std::strcmp(part.label, label) == 0) {
        return part.ms;
      }
    }
    return 0.0;
  }

  bool addsUp(const GpuFrameParts& parts) {
    double sums = 0.0;
    double order = 0.0;
    for (const GpuFramePart& part : parts.sums) {
      sums += part.ms;
    }
    for (const GpuFramePart& part : parts.order) {
      order += part.ms;
    }
    return std::abs(sums - parts.totalMs) < 1e-6 && std::abs(order - parts.totalMs) < 1e-6;
  }

  // One frame as the runtime records it: the present of the last frame, a list of the game's draws, the ray tracing with
  // a list change inside, and the end of the frame.
  void testWholeFrame() {
    const std::vector<GpuWorkMark> marks = {
      { 90, GpuWork::InitCopy },           // an init command of the list that was open at the frame's start
      { 110, GpuWork::WaitForCpu },        // the end of the list that ended the last frame
      // The marks of the init commands are recorded between those of the commands they run before.
      { 200, GpuWork::ListInit }, { 215, GpuWork::RasterScreen }, { 205, GpuWork::InitUpdate },
      { 260, GpuWork::GameCopies }, { 270, GpuWork::Stage },
      { 400, GpuWork::WaitForCpu }, { 410, GpuWork::ListInit }, { 415, GpuWork::Stage },
      { 600, GpuWork::FrameEnd },
    };
    const std::vector<GpuStageStamp> stamps = {
      { 270, "Begin" }, { 300, "ScenePreparation" }, { 500, "GBuffer" }, { 600, "OutputAndFrameGeneration" },
    };
    const std::vector<GpuListSpan> lists = {
      { 10, 20, GpuWork::Present },        // in an earlier frame
      { 150, 180, GpuWork::Present },
      { 402, 407, GpuWork::Skinning },
      { 900, 910, GpuWork::Present },      // in a later frame
    };
    const GpuFrameParts parts = splitGpuFrame(100, 620, GpuWork::FrameEnd, marks, stamps, lists, 1.0);
    check(std::abs(parts.totalMs - 520.0) < 1e-9 && addsUp(parts), "the parts add up to the frame");
    check(ms(parts, "BeforeInject.FrameEnd") == 10.0, "the kind at the start of the frame runs to the first mark");
    check(ms(parts, "Present.WaitForImage") == 40.0, "the gap before the present");
    check(ms(parts, "Present.Copy") == 30.0, "the present's command list");
    check(ms(parts, "Present.Gap") == 20.0, "the gap after the present");
    check(ms(parts, "BeforeInject.ListInit") == 5.0 && ms(parts, "BeforeInject.InitUpdate") == 10.0, "init commands sorted by time");
    check(ms(parts, "BeforeInject.RasterScreen") == 45.0 && ms(parts, "BeforeInject.GameCopies") == 10.0, "the game's own work");
    check(ms(parts, "ScenePreparation") == 30.0, "a stage");
    check(ms(parts, "GBuffer") == 185.0, "a stage without the list change and the other list inside it");
    check(ms(parts, "Inject.WaitForCpu") == 5.0 && ms(parts, "Inject.Skinning") == 5.0 && ms(parts, "Inject.ListInit") == 5.0,
          "a list change inside the ray tracing");
    check(ms(parts, "OutputAndFrameGeneration") == 100.0 && ms(parts, "AfterInject.FrameEnd") == 20.0, "the end of the frame");
    check(!parts.order.empty() && std::strcmp(parts.order.front().label, "BeforeInject.FrameEnd") == 0 &&
          std::strcmp(parts.order.back().label, "AfterInject.FrameEnd") == 0, "the order the GPU ran them in");
  }

  void testPresentGate() {
    const std::vector<GpuWorkMark> marks = {
      { 0, GpuWork::Stage }, { 20, GpuWork::WaitForCpu }, { 50, GpuWork::ListInit }, { 52, GpuWork::Stage },
    };
    const std::vector<GpuStageStamp> stamps = { { 0, "Begin" }, { 18, "TlasBuild" }, { 53, kPresentGateGapLabel }, { 90, "GBuffer" } };
    const GpuFrameParts parts = splitGpuFrame(0, 90, GpuWork::Other, marks, stamps, {}, 1.0);
    check(addsUp(parts), "the parts add up with a gap that has a stage of its own");
    check(ms(parts, kPresentGateGapLabel) == 33.0 && ms(parts, "Inject.WaitForCpu") == 0.0, "the present gate's gap keeps its name");
  }

  void testNoStages() {
    const GpuFrameParts parts = splitGpuFrame(5, 25, GpuWork::Other, {}, {}, {}, 0.5);
    check(parts.sums.size() == 1 && ms(parts, "BeforeInject.Other") == 10.0, "a frame without marks is unexplained");
    check(splitGpuFrame(25, 5, GpuWork::Other, {}, {}, {}, 1.0).sums.empty(), "a frame that ends before it starts has no parts");
  }

  void testRandomFrames() {
    std::srand(1);
    bool ok = true;
    for (int round = 0; round < 2000; ++round) {
      const uint64_t begin = 1000 + std::rand() % 100;
      const uint64_t end = begin + std::rand() % 5000;
      std::vector<GpuWorkMark> marks;
      for (int i = std::rand() % 40; i > 0; --i) {
        marks.push_back({ uint64_t(900 + std::rand() % 6000), GpuWork(std::rand() % kGpuWorkCount) });
      }
      std::vector<GpuStageStamp> stamps;
      uint64_t time = begin + std::rand() % 2000;
      for (int i = std::rand() % 20; i > 0; --i) {
        stamps.push_back({ time, i % 2 ? "A" : "B" });
        time += std::rand() % 300;
      }
      std::vector<GpuListSpan> lists;
      time = 900;
      for (int i = std::rand() % 10; i > 0; --i) {
        const uint64_t start = time + std::rand() % 500;
        time = start + std::rand() % 500;
        lists.push_back({ start, time, std::rand() % 2 ? GpuWork::Present : GpuWork::Skinning });
      }
      const GpuFrameParts parts = splitGpuFrame(begin, end, GpuWork::Other, marks, stamps, lists, 1e-3);
      ok &= addsUp(parts);
      for (const GpuFramePart& part : parts.sums) {
        ok &= part.ms > 0.0;
      }
    }
    check(ok, "the parts add up for any marks");
  }

  void testNames() {
    check(std::strcmp(gpuWorkLabel(FramePhase::BeforeInject, GpuWork::RasterScreen), "BeforeInject.RasterScreen") == 0, "a label");
    check(gpuWorkLabel(FramePhase::Inject, GpuWork::Other) == gpuWorkLabel(FramePhase::Inject, GpuWork::Other), "a label is one pointer");
    check(isIdlePart("Present.Gap") && isIdlePart("Inject.WaitForCpu") && isIdlePart("Present.WaitForImage") &&
          isIdlePart(kPresentGateGapLabel) && !isIdlePart("GBuffer") && !isIdlePart("Present.Copy"), "idle parts");
    check(isUnexplainedPart("BeforeInject.Other") && isUnexplainedPart("prep.other") && isUnexplainedPart(kStageLimitLabel) &&
          !isUnexplainedPart("NumosOther") && !isUnexplainedPart("BeforeInject.RasterScreen"), "unexplained parts");
    for (uint32_t i = 0; i < kGpuWorkCount; ++i) {
      check(kGpuWorkNames[i] != nullptr, "every kind has a name");
    }
  }
}

int main() {
  testWholeFrame();
  testPresentGate();
  testNoStages();
  testRandomFrames();
  testNames();
  std::printf(g_failures ? "%d checks failed\n" : "All frame timeline checks passed\n", g_failures);
  return g_failures ? 1 : 0;
}
