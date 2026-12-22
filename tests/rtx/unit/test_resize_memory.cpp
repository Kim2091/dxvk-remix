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

// A resolution change frees the old render targets before it allocates the new ones, so the two sets are never in
// video memory together. It covers the images that Resources owns. The passes are not created, so their own images are
// not covered.
// Creates a Vulkan device, so it is skipped unless the environment variable DXVK_GPU_TESTS is 1. A computer without a
// GPU driver would otherwise show the runtime's error dialog and wait for it.

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "../../test_utils.h"
#include "../../../src/util/util_env.h"
#include "../../../src/dxvk/dxvk_device.h"
#include "../../../src/dxvk/dxvk_instance.h"
#include "../../../src/dxvk/rtx_render/rtx_context.h"
#include "../../../src/dxvk/rtx_render/rtx_resources.h"

namespace dxvk {
  Logger Logger::s_instance("test_resize_memory.log");

  namespace {
    // The meson exit code of a skipped test.
    constexpr int kSkipped = 77;

    constexpr VkExtent3D kTargetExtent = { 1920, 1080, 1 };
    constexpr VkExtent3D kRenderExtent = { 960, 540, 1 };

    void require(bool condition, const std::string& message) {
      if (!condition) {
        throw DxvkError(std::string(message));
      }
    }

    struct MemoryUsage {
      VkDeviceSize renderTargetsUsed = 0;
      VkDeviceSize allocated = 0;
    };

    struct TestDevice {
      Rc<DxvkInstance> pInstance;
      Rc<DxvkDevice> pDevice;
      Rc<RtxContext> pContext;
      // The largest device-local heap, which holds the render targets.
      uint32_t videoMemoryHeap = 0;

      Resources& resources() {
        return pDevice->getCommon()->getResources();
      }

      VkDeviceSize chunkSize() const {
        return VkDeviceSize(pInstance->options().deviceLocalMemoryChunkSizeMB) << 20;
      }

      MemoryUsage measure() const {
        const DxvkMemoryStats& stats = pDevice->getCommon()->memoryManager().getMemoryStats(videoMemoryHeap);
        MemoryUsage usage;
        usage.renderTargetsUsed = stats.usedByCategory(DxvkMemoryStats::Category::RTXRenderTarget)
                                + stats.usedByCategory(DxvkMemoryStats::Category::RTXBuffer);
        usage.allocated = stats.totalAllocated();
        return usage;
      }

      void resize(const VkExtent3D& renderExtent, const VkExtent3D& targetExtent) {
        resources().onResize(pContext.ptr(), renderExtent, targetExtent);
      }

      // Frees everything that only a command list still holds, and returns the memory still in use.
      MemoryUsage settle() {
        pContext->flushCommandList();
        pDevice->waitForIdleAndReleaseResources();
        return measure();
      }
    };

    // Returns false when there is no GPU that can run the renderer.
    bool createTestDevice(TestDevice& testDevice) {
      testDevice.pInstance = new DxvkInstance;
      const Rc<DxvkAdapter> pAdapter = testDevice.pInstance->enumAdapters(0);
      if (pAdapter == nullptr || !pAdapter->features().khrAccelerationStructureFeatures.accelerationStructure) {
        return false;
      }

      const VkPhysicalDeviceMemoryProperties properties = pAdapter->memoryProperties();
      VkDeviceSize largestHeapSize = 0;
      for (uint32_t heap = 0; heap < properties.memoryHeapCount; heap++) {
        if ((properties.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && properties.memoryHeaps[heap].size > largestHeapSize) {
          largestHeapSize = properties.memoryHeaps[heap].size;
          testDevice.videoMemoryHeap = heap;
        }
      }

      // The test only allocates, so the shaders, presets and asset loading of the renderer are not started.
      const bool initRtx = false;
      testDevice.pDevice = pAdapter->createDevice(testDevice.pInstance, pAdapter->features(), initRtx);
      testDevice.pContext = testDevice.pDevice->createRtxContext();
      testDevice.pContext->beginRecording(testDevice.pDevice->createCommandList());
      return true;
    }

    // Records the highest memory use seen before each image or buffer is created on this thread.
    class PeakProbe {
    public:
      explicit PeakProbe(const TestDevice& testDevice)
        : m_testDevice(testDevice)
        , m_pVkd(testDevice.pDevice->vkd())
        , m_pCreateImage(m_pVkd->vkCreateImage)
        , m_pCreateBuffer(m_pVkd->vkCreateBuffer)
        , m_threadId(std::this_thread::get_id()) {
        s_pActiveProbe = this;
        m_pVkd->vkCreateImage = createImage;
        m_pVkd->vkCreateBuffer = createBuffer;
      }

      ~PeakProbe() {
        m_pVkd->vkCreateImage = m_pCreateImage;
        m_pVkd->vkCreateBuffer = m_pCreateBuffer;
        s_pActiveProbe = nullptr;
      }

      PeakProbe(const PeakProbe&) = delete;
      PeakProbe& operator=(const PeakProbe&) = delete;

      // Includes the memory in use when the peak is read, which covers the last allocation.
      MemoryUsage peak() {
        sample();
        return m_peak;
      }

    private:
      void sample() {
        if (std::this_thread::get_id() != m_threadId) {
          return;
        }
        const MemoryUsage usage = m_testDevice.measure();
        m_peak.renderTargetsUsed = std::max(m_peak.renderTargetsUsed, usage.renderTargetsUsed);
        m_peak.allocated = std::max(m_peak.allocated, usage.allocated);
      }

      static VKAPI_ATTR VkResult VKAPI_CALL createImage(VkDevice device, const VkImageCreateInfo* pInfo,
                                                        const VkAllocationCallbacks* pCallbacks, VkImage* pImage) {
        s_pActiveProbe->sample();
        return s_pActiveProbe->m_pCreateImage(device, pInfo, pCallbacks, pImage);
      }

      static VKAPI_ATTR VkResult VKAPI_CALL createBuffer(VkDevice device, const VkBufferCreateInfo* pInfo,
                                                         const VkAllocationCallbacks* pCallbacks, VkBuffer* pBuffer) {
        s_pActiveProbe->sample();
        return s_pActiveProbe->m_pCreateBuffer(device, pInfo, pCallbacks, pBuffer);
      }

      inline static PeakProbe* s_pActiveProbe = nullptr;
      const TestDevice& m_testDevice;
      Rc<vk::DeviceFn> m_pVkd;
      PFN_vkCreateImage m_pCreateImage;
      PFN_vkCreateBuffer m_pCreateBuffer;
      std::thread::id m_threadId;
      MemoryUsage m_peak;
    };

    std::string toMB(VkDeviceSize size) {
      return std::to_string(size >> 20) + " MB";
    }

    // Resizes, and checks that the old render targets were freed before the new ones were allocated.
    // Returns the memory in use after the resize.
    MemoryUsage resizeWithoutOverlap(TestDevice& testDevice, const VkExtent3D& renderExtent, const VkExtent3D& targetExtent, const std::string& label) {
      // The current command list holds the render targets, as the previous frame's list does in a game.
      const MemoryUsage before = testDevice.measure();
      MemoryUsage peak;
      {
        PeakProbe probe(testDevice);
        testDevice.resize(renderExtent, targetExtent);
        peak = probe.peak();
      }

      // Old render targets that a command list still held would be freed here, so they do not count as part of the new set.
      const MemoryUsage after = testDevice.settle();

      std::cout << label << ": render targets " << toMB(before.renderTargetsUsed) << " -> " << toMB(after.renderTargetsUsed)
                << " (peak " << toMB(peak.renderTargetsUsed) << "), allocated " << toMB(before.allocated) << " -> "
                << toMB(after.allocated) << " (peak " << toMB(peak.allocated) << ")" << std::endl;

      require(peak.renderTargetsUsed <= std::max(before.renderTargetsUsed, after.renderTargetsUsed),
              label + ": the old and new render targets were in memory at the same time");

      // Chunks are allocated whole, so the allocated peak may pass the larger set by part of one chunk.
      require(peak.allocated <= std::max(before.allocated, after.allocated) + testDevice.chunkSize(),
              label + ": the memory of the old render targets was not returned before the new ones were allocated");
      return after;
    }

    int testResizeFreesBeforeAllocating() {
      if (env::getEnvVar("DXVK_GPU_TESTS") != "1") {
        std::cout << "SKIPPED: needs a GPU. Set DXVK_GPU_TESTS=1 to run it." << std::endl;
        return kSkipped;
      }

      TestDevice testDevice;
      if (!createTestDevice(testDevice)) {
        std::cout << "SKIPPED: no Vulkan GPU with ray tracing." << std::endl;
        return kSkipped;
      }

      testDevice.resize(kRenderExtent, kTargetExtent);
      const MemoryUsage withoutObjectPicking = testDevice.settle();
      require(withoutObjectPicking.renderTargetsUsed != 0, "The first resize allocated no render targets");

      // An image that something created on demand is in use, so a resize has to create it again at the new size.
      Resources::RaytracingOutput& output = testDevice.resources().getRaytracingOutput();
      Rc<DxvkContext> pContext = testDevice.pContext.ptr();
      output.m_primaryObjectPicking = Resources::createImageResource(pContext, "primary object picking", kRenderExtent, VK_FORMAT_R32_UINT);
      const MemoryUsage initial = testDevice.settle();

      // An upscaler mode change only changes the render resolution.
      const VkExtent3D higherRenderExtent = { 1280, 720, 1 };
      resizeWithoutOverlap(testDevice, higherRenderExtent, kTargetExtent, "Render resolution change");
      require(output.m_primaryObjectPicking.isValid() && output.m_primaryObjectPicking.image->info().extent == higherRenderExtent,
              "The object picking image was not created again at the new render resolution");
      require(!output.m_primaryLayers.isValid(), "A resize created an on-demand image that nothing uses");

      // A window resize changes both resolutions.
      resizeWithoutOverlap(testDevice, { 1706, 960, 1 }, { 2560, 1440, 1 }, "Output resolution change");

      // A resize to the current resolutions keeps the render targets.
      const DxvkImage* const pKept = output.m_primaryLinearViewZ.image.ptr();
      testDevice.resize({ 1706, 960, 1 }, { 2560, 1440, 1 });
      require(output.m_primaryLinearViewZ.image.ptr() == pKept, "A resize to the current resolutions replaced the render targets");

      const MemoryUsage returned = resizeWithoutOverlap(testDevice, kRenderExtent, kTargetExtent, "Return to the first resolutions");
      require(returned.renderTargetsUsed == initial.renderTargetsUsed, "The render target memory did not return to its first level");
      require(returned.allocated <= initial.allocated + testDevice.chunkSize(), "The allocated memory did not return to its first level");
      return 0;
    }
  }
}

int main() {
  int result = -1;
  try {
    result = dxvk::testResizeFreesBeforeAllocating();
    if (result == 0) {
      std::cout << "All resize memory tests passed." << std::endl;
    }
  } catch (const dxvk::DxvkError& error) {
    std::cerr << "TEST FAILED: " << error.message() << std::endl;
  } catch (const std::exception& error) {
    std::cerr << "TEST FAILED with exception: " << error.what() << std::endl;
  }

  // The adapter keeps the device until the process ends, when the objects it needs may already be destroyed.
  std::cout.flush();
  std::cerr.flush();
  std::_Exit(result);
}
