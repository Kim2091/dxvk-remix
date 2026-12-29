/*
* Copyright (c) 2025, NVIDIA CORPORATION. All rights reserved.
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
#include "rtx_hudless_color.h"

#include "rtx_context.h"
#include "../dxvk_context.h"
#include "../dxvk_device.h"

namespace dxvk {

  bool HudLessColorRing::supportsFormat(VkFormat format) {
    switch (format) {
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
    case VK_FORMAT_R16G16B16A16_SFLOAT:
      return true;
    default:
      return false;
    }
  }

  void HudLessColorRing::configure(VkFormat format, VkExtent2D extent) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_format = format;
    m_extent = extent;
  }

  void HudLessColorRing::reset() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_format = VK_FORMAT_UNDEFINED;
    m_ring = {};
  }

  Rc<DxvkImageView> HudLessColorRing::copy(DxvkDevice* device, const Rc<DxvkContext>& ctx, const Rc<DxvkImage>& source) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_format == VK_FORMAT_UNDEFINED || source == nullptr) {
      return nullptr;
    }

    Rc<DxvkImageView>& slot = m_ring[m_index];
    m_index = (m_index + 1) % kRingSize;
    const VkExtent3D extent = { m_extent.width, m_extent.height, 1 };

    if (slot == nullptr || slot->imageInfo().extent != extent || slot->imageInfo().format != m_format) {
      DxvkImageCreateInfo desc;
      desc.type = VK_IMAGE_TYPE_2D;
      desc.format = m_format;
      desc.flags = 0;
      desc.sampleCount = VK_SAMPLE_COUNT_1_BIT;
      desc.extent = extent;
      desc.numLayers = 1;
      desc.mipLevels = 1;
      // FFX copies the HUD-less image into its previous-frame source, so it is also a transfer source.
      desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
      desc.stages = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
      desc.access = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
      desc.tiling = VK_IMAGE_TILING_OPTIMAL;
      desc.layout = VK_IMAGE_LAYOUT_UNDEFINED;
      const Rc<DxvkImage> image = device->createImage(desc, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget, "frame generation hud-less color");
      ctx->changeImageLayout(image, VK_IMAGE_LAYOUT_GENERAL);

      DxvkImageViewCreateInfo viewInfo;
      viewInfo.type = VK_IMAGE_VIEW_TYPE_2D;
      viewInfo.format = m_format;
      viewInfo.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
      viewInfo.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
      viewInfo.minLevel = 0;
      viewInfo.numLevels = 1;
      viewInfo.minLayer = 0;
      viewInfo.numLayers = 1;
      slot = device->createImageView(image, viewInfo);
    }

    // The present blit draws the game's back buffer 1:1 in the common case, so a nearest blit reproduces it exactly.
    const VkExtent3D sourceExtent = source->info().extent;
    const bool sameSize = sourceExtent.width == extent.width && sourceExtent.height == extent.height;
    RtxContext::blitImageHelper(ctx, source, slot->image(), sameSize ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    return slot;
  }

} // namespace dxvk
