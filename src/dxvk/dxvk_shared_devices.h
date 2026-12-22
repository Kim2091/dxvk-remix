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
#include <cstdint>
#include <vector>

namespace dxvk {

  /**
   * \brief The devices that frontends share, one per adapter
   *
   * A frontend is a D3D9 or D3D11 device. An entry lives as long as at least one frontend uses its device,
   * so a device whose last frontend went is never handed out again. The caller serializes all calls.
   */
  template<typename DeviceRef, typename AdapterPtr>
  class SharedDevices {
  public:
    struct Entry {
      AdapterPtr adapter;
      DeviceRef device;
      bool rtxInitialized;
      uint32_t frontendCount;
    };

    // Returns the adapter's entry, or nullptr when no frontend uses a device of the adapter.
    Entry* find(AdapterPtr adapter) {
      const auto entry = std::find_if(m_entries.begin(), m_entries.end(), [adapter](const Entry& candidate) {
        return candidate.adapter == adapter;
      });
      return entry != m_entries.end() ? &*entry : nullptr;
    }

    // Adds a device with its first frontend.
    void add(AdapterPtr adapter, const DeviceRef& device, bool rtxInitialized) {
      m_entries.push_back({ adapter, device, rtxInitialized, 1u });
    }

    // Takes one frontend away from the device.
    // Returns true when it was the last one, and then the entry and its reference on the device are gone.
    bool removeFrontend(const DeviceRef& device) {
      const auto entry = std::find_if(m_entries.begin(), m_entries.end(), [&device](const Entry& candidate) {
        return candidate.device == device;
      });
      if (entry == m_entries.end() || --entry->frontendCount > 0) {
        return false;
      }
      m_entries.erase(entry);
      return true;
    }

    size_t size() const {
      return m_entries.size();
    }

  private:
    std::vector<Entry> m_entries;
  };

}
