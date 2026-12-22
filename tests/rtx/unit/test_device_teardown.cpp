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

// Creates and destroys the shared Vulkan device several times, without a window or a D3D frontend. After every one, the
// common device objects and the device memory must be gone, and no thread may stay behind.
// Arguments: the number of devices (default 10).

#include <chrono>
#include <optional>
#include <thread>

#include "../../test_utils.h"
#include "test_gpu.h"

#include "dxvk_adapter.h"
#include "dxvk_context.h"
#include "dxvk_device.h"
#include "dxvk_instance.h"
#include "rtx_render/rtx_common_object.h"

namespace dxvk {
  Logger Logger::s_instance("test_device_teardown.log");
}

using namespace dxvk;

namespace {
  constexpr VkDeviceSize kMiB = 1024 * 1024;

  // Threads that the driver and the vendor libraries may keep or start late, over all devices together.
  constexpr uint32_t kThreadTolerance = 4;
  // Memory that the driver may keep for later devices, over all devices together.
  constexpr VkDeviceSize kDriverMemoryTolerance = 64 * kMiB;

  // What the process holds while no device exists.
  struct Footprint {
    uint32_t objects = 0;
    uint32_t threads = 0;
    VkDeviceSize allocated = 0;
    VkDeviceSize driverUsage = 0;

    explicit Footprint(const DxvkAdapter& adapter)
      : objects(CommonDeviceObject::liveCount())
      , threads(test_gpu::threadCount()) {
      const DxvkAdapterMemoryInfo info = adapter.getMemoryHeapInfo();
      for (uint32_t i = 0; i < info.heapCount; ++i) {
        allocated += adapter.allocatedDeviceMemory(i);
        if ((info.heaps[i].heapFlags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
          driverUsage += info.heaps[i].memoryAllocated;
        }
      }
    }

    void print(const char* label) const {
      std::cout << label << ": " << objects << " objects, " << threads << " threads, " << allocated / kMiB
                << " MiB allocated, " << driverUsage / kMiB << " MiB in use by the process" << std::endl;
    }
  };

  void check(bool condition, std::string message) {
    if (!condition) {
      throw DxvkError(std::move(message));
    }
  }

  // Lets the GPU use a buffer, and leaves the work in flight.
  void submitWork(const Rc<DxvkDevice>& device) {
    DxvkBufferCreateInfo info;
    info.size = 16 * kMiB;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.stages = VK_PIPELINE_STAGE_TRANSFER_BIT;
    info.access = VK_ACCESS_TRANSFER_WRITE_BIT;
    const Rc<DxvkBuffer> buffer = device->createBuffer(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      DxvkMemoryStats::Category::RTXBuffer, "teardown test buffer");

    const Rc<DxvkContext> context = device->createContext();
    context->beginRecording(device->createCommandList());
    context->clearBuffer(buffer, 0, info.size, 0);
    context->flushCommandList();
  }

  void runDevice(const Rc<DxvkInstance>& instance, const Rc<DxvkAdapter>& adapter, uint32_t index) {
    const uint32_t objectsBefore = CommonDeviceObject::liveCount();

    Rc<DxvkDevice> device = adapter->createDevice(instance, adapter->features());
    DxvkDeviceFrontend frontend(device);
    const uint32_t objectsWithDevice = CommonDeviceObject::liveCount();
    check(objectsWithDevice > objectsBefore, "The device has no common objects.");

    // A second frontend shares the device, and giving it up leaves the device alone.
    {
      const Rc<DxvkDevice> shared = adapter->createDevice(instance, adapter->features());
      DxvkDeviceFrontend secondFrontend(shared);
      check(shared == device, "The second frontend got a device of its own.");
    }
    check(CommonDeviceObject::liveCount() >= objectsWithDevice, "The first of two frontends destroyed the device.");

    submitWork(device);

    // Every other device goes while its assets still load and its shaders compile.
    if (index % 2 == 1) {
      std::this_thread::sleep_for(std::chrono::seconds(3));
    }
  }

  void run(uint32_t deviceCount) {
    const Rc<DxvkInstance> instance = DxvkInstance::getSharedInstance();
    const Rc<DxvkAdapter> adapter = instance->enumAdapters(0);
    check(adapter != nullptr, "No Vulkan adapter.");

    const Footprint start(*adapter);
    start.print("Before the first device");

    // The first device starts what the process keeps, such as the driver's own threads.
    std::optional<Footprint> first;
    for (uint32_t i = 0; i < deviceCount; ++i) {
      const auto begin = std::chrono::steady_clock::now();
      runDevice(instance, adapter, i);
      const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - begin;

      const Footprint now(*adapter);
      now.print(str::format("After device ", i + 1, " (", elapsed.count(), " s)").c_str());

      check(now.objects == start.objects, str::format(now.objects - start.objects, " common device objects are left."));
      check(now.allocated == 0, str::format(now.allocated, " bytes of device memory are left."));

      if (!first) {
        first = now;
        continue;
      }
      check(now.threads <= first->threads + kThreadTolerance, "The number of threads grows with every device.");
      check(now.driverUsage <= first->driverUsage + kDriverMemoryTolerance, "The memory in use grows with every device.");
    }
  }
}

int main(int argc, char** argv) {
  if (!test_gpu::isEnabled()) {
    return test_gpu::skip();
  }

  try {
    run(test_gpu::argument(argc, argv, 1, 10));
  } catch (const DxvkError& e) {
    std::cerr << "FAILED: " << e.message() << std::endl;
    return -1;
  }

  std::cout << "All device teardown tests passed" << std::endl;
  return 0;
}
