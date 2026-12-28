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
#include "rtx_remix_api_material.h"

#include <mutex>
#include <unordered_map>

// The layer store lives apart from the rest of the material code so that the scene manager can read it without
// linking the Remix API entry points.
namespace dxvk {
  namespace remix_material {
    namespace {
      // The layers of each layered material: by layers key, and the key of each material. The command stream fills
      // them, the scene manager reads them, and Shutdown clears them.
      std::mutex s_layersMutex;
      std::unordered_map<uint64_t, ResolvedLayers> s_layers;
      std::unordered_map<uint64_t, uint64_t> s_materialLayers;
    }

    void storeLayers(uint64_t material, uint64_t key, ResolvedLayers&& layers) {
      std::lock_guard lock { s_layersMutex };
      s_layers[key] = std::move(layers);
      s_materialLayers[material] = key;
    }

    void releaseLayers(uint64_t material) {
      std::lock_guard lock { s_layersMutex };
      const auto found = s_materialLayers.find(material);
      if (found != s_materialLayers.end()) {
        s_layers.erase(found->second);
        s_materialLayers.erase(found);
      }
    }

    bool findResolvedLayers(uint64_t key, ResolvedLayers& out) {
      std::lock_guard lock { s_layersMutex };
      const auto found = s_layers.find(key);
      if (found == s_layers.end()) {
        return false;
      }
      out = found->second;
      return true;
    }

    void clearLayers() {
      std::lock_guard lock { s_layersMutex };
      s_layers.clear();
      s_materialLayers.clear();
    }
  }
}
