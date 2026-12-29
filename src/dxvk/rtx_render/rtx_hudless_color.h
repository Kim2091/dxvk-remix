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
#pragma once

#include "rtx_dlfg.h"

#include "../dxvk_include.h"

#include <array>
#include <cstdint>
#include <mutex>

namespace dxvk {

  class DxvkContext;
  class DxvkDevice;

  /**
   * \brief Copies of the final image without the HUD, for frame generation
   *
   * One copy per frame in flight. The CS thread writes them, and the presenter reads them and sets their format and size.
   */
  class HudLessColorRing {
  public:
    // A copy is a blit of the Remix output into the back buffer format, so it matches the presented image bit for bit
    // wherever the game draws nothing on top. An sRGB back buffer would encode the already display-encoded output a second time.
    static bool supportsFormat(VkFormat format);

    // VK_FORMAT_UNDEFINED means that no copies are made.
    void configure(VkFormat format, VkExtent2D extent);
    // Turns the copies off and releases their memory.
    void reset();

    // Returns null when no copies are made. The copy stays in VK_IMAGE_LAYOUT_GENERAL.
    Rc<DxvkImageView> copy(DxvkDevice* device, const Rc<DxvkContext>& ctx, const Rc<DxvkImage>& source);

  private:
    static constexpr uint32_t kRingSize = kDLFGMaxGPUFramesInFlight + 1;
    std::mutex m_mutex;
    std::array<Rc<DxvkImageView>, kRingSize> m_ring;
    uint32_t m_index = 0;
    VkFormat m_format = VK_FORMAT_UNDEFINED;
    VkExtent2D m_extent = { 0, 0 };
  };

} // namespace dxvk
