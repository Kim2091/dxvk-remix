#pragma once

// The GPU time of one whole frame, cut into parts that add up to it: rtx.profile.detailedLogging, on the frames that take
// GPU timestamps. A frame runs from the end of the frame before it to its own end, so the present of the frame before it,
// the game's own drawing, the ray tracing and the work after it are all inside.
// Free of device types, for the unit test.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace dxvk::perf {

  // The kinds the GPU work of a frame is split into. Each sampled frame stamps a timestamp where the kind changes
  // (RtxContext::setGpuWork). Without rtx.profile.serializeGpuStageTimestamps, work that overlaps a change is charged to
  // the kind that finishes it.
  enum class GpuWork : uint8_t {
    Other,            // not tagged
    RasterDepth,      // the game's own draws with only a depth target, such as shadow maps
    RasterOffscreen,  // the game's own draws into render targets of another size than the output
    RasterScreen,     // the game's own draws into targets of the output's size
    GameCompute,      // the game's own compute dispatches
    GameCopies,       // the game's own copies, clears, resolves, mipmaps and uploads
    SceneUpdate,      // draws and retained objects taken into the ray traced scene: mesh copies and buffer uploads
    TextureUpload,    // textures moved to video memory
    OverlayCopy,      // the host's overlay images copied for the screen overlay
    GroundBake,       // ground and terrain draws baked into the cascades
    Skinning,         // the command lists of the skinning dispatches
    NewResources,     // the command lists that fill new buffers and textures of the game
    FrameEnd,         // between the output of the ray traced image and the end of the frame
    Stage,            // inside injectRTX: the open [PerfGpu] stage takes the time
    ListInit,         // the start of a command list: barriers
    InitCopy,         // the start of a command list: small buffers replaced by a copy
    InitUpdate,       // the start of a command list: small buffers replaced by data in the command list
    WaitForCpu,       // between two command lists
    Present,          // the command list of the present: the copy to the swap chain image, the HUD and the developer menu
    PresentWait,      // between the frame's last command list and the present's, which waits for a swap chain image
    PresentGap,       // between the present's command list and the next one
    Untracked,        // after the limit of kind changes in one frame
    Count
  };
  inline constexpr uint32_t kGpuWorkCount = uint32_t(GpuWork::Count);

  inline constexpr const char* kGpuWorkNames[kGpuWorkCount] = {
    "Other", "RasterDepth", "RasterOffscreen", "RasterScreen", "GameCompute", "GameCopies", "SceneUpdate", "TextureUpload",
    "OverlayCopy", "GroundBake", "Skinning", "NewResources", "FrameEnd", "Stage", "ListInit", "InitCopy", "InitUpdate",
    "WaitForCpu", "Copy", "WaitForImage", "Gap", "Untracked"
  };

  // The init commands of one kind in a sampled frame.
  struct InitWorkCount {
    uint32_t calls = 0;
    uint64_t bytes = 0;
  };

  // Where in the frame the work lies, from the stage stamps around it.
  enum class FramePhase : uint32_t { BeforeInject, Inject, AfterInject, Count };

  // The log's name for a kind in a phase, such as BeforeInject.RasterScreen. The present's kinds are named Present.* in
  // every phase. The pointer stays valid and is the same for equal arguments.
  inline const char* gpuWorkLabel(FramePhase phase, GpuWork work) {
    using Labels = std::array<std::array<std::string, kGpuWorkCount>, uint32_t(FramePhase::Count)>;
    static const Labels labels = [] {
      constexpr const char* kPhases[uint32_t(FramePhase::Count)] = { "BeforeInject.", "Inject.", "AfterInject." };
      Labels result;
      for (uint32_t p = 0; p < result.size(); ++p) {
        for (uint32_t w = 0; w < kGpuWorkCount; ++w) {
          const GpuWork kind = GpuWork(w);
          const bool present = kind == GpuWork::Present || kind == GpuWork::PresentWait || kind == GpuWork::PresentGap;
          result[p][w] = std::string(present ? "Present." : kPhases[p]) + kGpuWorkNames[w];
        }
      }
      return result;
    }();
    return labels[uint32_t(phase)][uint32_t(work)].c_str();
  }

  inline bool endsWith(const char* text, const char* end) {
    const size_t length = std::strlen(text);
    const size_t endLength = std::strlen(end);
    return length >= endLength && std::strcmp(text + length - endLength, end) == 0;
  }

  // The stage that times the wait of rtx.present.presentWaitPreGateFlush.
  inline constexpr const char* kPresentGateGapLabel = "PresentGateGap";
  // The stage that closes a frame with more stages than the limit. It holds the time of all that got no stamp.
  inline constexpr const char* kStageLimitLabel = "StagesOverLimit";

  // Parts between command lists: the GPU waits for the next one or does work of the driver's own.
  inline bool isIdlePart(const char* label) {
    return endsWith(label, ".WaitForCpu") || endsWith(label, ".WaitForImage") || endsWith(label, ".Gap") ||
           std::strcmp(label, kPresentGateGapLabel) == 0;
  }

  // Parts that say where the time went but not to what.
  inline bool isUnexplainedPart(const char* label) {
    return endsWith(label, ".Other") || endsWith(label, ".other") || endsWith(label, ".Untracked") ||
           std::strcmp(label, kStageLimitLabel) == 0;
  }

  // Work of the kind starts at the time.
  struct GpuWorkMark {
    uint64_t time;
    GpuWork work;
  };

  // The stage with the label ends at the time. The first stamp opens the sequence.
  struct GpuStageStamp {
    uint64_t time;
    const char* label;
  };

  // A command list of another context on the same queue.
  struct GpuListSpan {
    uint64_t begin;
    uint64_t end;
    GpuWork work;
  };

  struct GpuFramePart {
    const char* label;
    double ms;
  };

  struct GpuFrameParts {
    double totalMs = 0.0;
    std::vector<GpuFramePart> sums;   // one entry per label, which add up to totalMs
    std::vector<GpuFramePart> order;  // the parts in the order the GPU ran them
  };

  // Cuts the time from `begin` to `end` at every mark, stage stamp and command list. `startWork` is the kind of the work
  // before the first mark. Marks may come in any order, because the init commands of a command list are recorded after
  // commands that run later. Those of the list that was open at `begin` ran before it and count for the frame before.
  inline GpuFrameParts splitGpuFrame(uint64_t begin, uint64_t end, GpuWork startWork, const std::vector<GpuWorkMark>& marks,
                                     const std::vector<GpuStageStamp>& stamps, const std::vector<GpuListSpan>& lists,
                                     double msPerTick) {
    struct Event {
      enum Type : uint8_t { Mark, Stamp, ListBegin, ListEnd } type;
      uint64_t time;
      GpuWork work;
    };
    std::vector<Event> events;
    events.reserve(marks.size() + stamps.size() + 2 * lists.size());
    for (const GpuWorkMark& mark : marks) {
      if (mark.time >= begin) {
        events.push_back({ Event::Mark, mark.time, mark.work });
      }
    }
    for (const GpuStageStamp& stamp : stamps) {
      events.push_back({ Event::Stamp, stamp.time, GpuWork::Stage });
    }
    for (const GpuListSpan& list : lists) {
      if (list.end > begin && list.begin < end && list.end >= list.begin) {
        events.push_back({ Event::ListBegin, list.begin, list.work });
        events.push_back({ Event::ListEnd, list.end, list.work });
      }
    }
    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.time < b.time; });

    GpuFrameParts parts;
    parts.totalMs = end > begin ? double(end - begin) * msPerTick : 0.0;
    size_t nextStamp = 0;
    uint64_t from = begin;
    GpuWork work = startWork;      // the kind of the frame's own command lists
    GpuWork listWork = startWork;  // the kind of the open command list of another context
    bool inList = false;

    const auto charge = [&](uint64_t to, bool presentFollows) {
      to = std::clamp(to, from, std::max(from, end));
      if (to == from) {
        return;
      }
      const FramePhase phase = nextStamp == 0 ? FramePhase::BeforeInject
                             : nextStamp < stamps.size() ? FramePhase::Inject : FramePhase::AfterInject;
      GpuWork kind = inList ? listWork : work;
      const char* label;
      if (phase == FramePhase::Inject && (kind == GpuWork::Stage ||
          (kind == GpuWork::WaitForCpu && std::strcmp(stamps[nextStamp].label, kPresentGateGapLabel) == 0))) {
        label = stamps[nextStamp].label;
      } else {
        if (kind == GpuWork::Stage) {
          kind = GpuWork::Other;
        } else if (kind == GpuWork::WaitForCpu && presentFollows) {
          kind = GpuWork::PresentWait;
        }
        label = gpuWorkLabel(phase, kind);
      }

      const double ms = double(to - from) * msPerTick;
      const auto sameLabel = [&](const GpuFramePart& part) { return part.label == label || std::strcmp(part.label, label) == 0; };
      const auto sum = std::find_if(parts.sums.begin(), parts.sums.end(), sameLabel);
      if (sum == parts.sums.end()) {
        parts.sums.push_back({ label, ms });
      } else {
        sum->ms += ms;
      }
      if (!parts.order.empty() && sameLabel(parts.order.back())) {
        parts.order.back().ms += ms;
      } else {
        parts.order.push_back({ label, ms });
      }
      from = to;
    };

    for (const Event& event : events) {
      charge(event.time, event.type == Event::ListBegin && event.work == GpuWork::Present);
      switch (event.type) {
      case Event::Mark:
        work = event.work;
        break;
      case Event::Stamp:
        ++nextStamp;
        break;
      case Event::ListBegin:
        listWork = event.work;
        inList = true;
        break;
      case Event::ListEnd:
        inList = false;
        if (event.work == GpuWork::Present && work == GpuWork::WaitForCpu) {
          work = GpuWork::PresentGap;
        }
        break;
      }
    }
    charge(end, false);
    return parts;
  }

}
