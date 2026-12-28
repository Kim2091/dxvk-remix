#pragma once

// GPU timestamps at the start and the end of command lists that other contexts than the ray tracing one submit to the
// graphics queue: the present, the skinning dispatches and the game's new resources. rtx.profile.detailedLogging reads
// them to name the time between the ray tracing context's own command lists (RtxContext::readWholeGpuFrame).

#include <mutex>
#include <utility>
#include <vector>

#include "../util/thread.h"
#include "dxvk_frame_timeline.h"
#include "dxvk_gpu_query.h"

namespace dxvk {

  struct DxvkGpuListTime {
    Rc<DxvkGpuQuery> begin;
    Rc<DxvkGpuQuery> end;
    perf::GpuWork work = perf::GpuWork::Other;
    uint32_t frameId = 0;  // the device frame that recorded the list
  };

  // Any thread adds, the ray tracing context takes.
  class DxvkGpuListTimes {
  public:
    void add(DxvkGpuListTime&& time) {
      std::lock_guard<dxvk::mutex> lock(m_mutex);
      // Nothing takes the times while no frame is ray traced.
      if (m_times.size() >= kMaxTimes) {
        m_times.erase(m_times.begin(), m_times.begin() + kMaxTimes / 2);
      }
      m_times.push_back(std::move(time));
    }

    std::vector<DxvkGpuListTime> take() {
      std::lock_guard<dxvk::mutex> lock(m_mutex);
      return std::exchange(m_times, {});
    }

  private:
    static constexpr size_t kMaxTimes = 1024;

    dxvk::mutex m_mutex;
    std::vector<DxvkGpuListTime> m_times;
  };

}
