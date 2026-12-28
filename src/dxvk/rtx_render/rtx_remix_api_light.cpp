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
#include "rtx_remix_api_light.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "rtx_lights.h"

#include "../../util/util_remix_api_discovery.h"

namespace dxvk {
  namespace remix_light {
    static_assert(sizeof(remixapi_LightInfoIndirectEXT) - offsetof(remixapi_LightInfoIndirectEXT, bodySize) == 16,
                  "The body of a flat struct is the same on x86 and x64");

    static_assert(sizeof(remixapi_LightInfoFalloffEXT) - offsetof(remixapi_LightInfoFalloffEXT, bodySize) == 16,
                  "The body of a flat struct is the same on x86 and x64");

    // Returns the flat struct T with this sType in the chain, or nullptr when there is none that revision 1 can read.
    template<class T> const T* findFlat(const void* pNext, const remixapi_StructType sType) {
      struct Header { remixapi_StructType sType; void* pNext; };
      uint32_t walked = 0;
      for (const Header* h = static_cast<const Header*>(pNext); h != nullptr && walked < remixapi_discovery::kMaxChainLength;
           h = static_cast<const Header*>(h->pNext), ++walked) {
        if (h->sType == sType) {
          const auto* ext = reinterpret_cast<const T*>(h);
          constexpr uint32_t kBody = uint32_t(sizeof(T) - offsetof(T, bodySize));
          return ext->bodySize >= kBody && ext->revision >= 1 ? ext : nullptr;
        }
        if (h->sType == REMIXAPI_STRUCT_TYPE_NONE) {
          break;
        }
      }
      return nullptr;
    }

    const remixapi_LightInfoIndirectEXT* findIndirect(const void* pNext) {
      return findFlat<remixapi_LightInfoIndirectEXT>(pNext, REMIXAPI_STRUCT_TYPE_LIGHT_INFO_INDIRECT_EXT);
    }

    const remixapi_LightInfoFalloffEXT* findFalloff(const void* pNext) {
      return findFlat<remixapi_LightInfoFalloffEXT>(pNext, REMIXAPI_STRUCT_TYPE_LIGHT_INFO_FALLOFF_EXT);
    }

    bool applyFalloff(RtLight& light, const remixapi_LightInfoFalloffEXT& src) {
      if (!std::isfinite(src.nearLightLimit) || src.nearLightLimit < 0.0f || !std::isfinite(src.reach) || src.reach < 0.0f) {
        return false;
      }
      light.setFalloff(src.nearLightLimit, src.reach);
      return true;
    }

    bool applyIndirect(RtLight& light, const remixapi_LightInfoIndirectEXT& src) {
      if (!std::isfinite(src.indirectRadianceScale) || src.indirectRadianceScale < 0.0f) {
        return false;
      }
      light.indirectRadianceScale = std::min(src.indirectRadianceScale, RtLight::kMaxIndirectRadianceScale);
      return true;
    }
  }
}
