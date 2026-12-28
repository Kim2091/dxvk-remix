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

#include <array>
#include <cmath>
#include <cstddef>
#include <algorithm>
#include <cstring>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_materials.h"
#include "../../../src/util/util_remix_api_discovery.h"
#include "../../../src/dxvk/shaders/rtx/pass/material_args.h"

// Stage 4 of the energy-conserving BSDF: the OpenPBR fuzz (remixapi_MaterialInfoOpenPbrEXT revision 3,
// documentation/EnergyConservingBsdf.md, "Fuzz").
namespace dxvk {
  Logger Logger::s_instance("test_bsdf_fuzz.log");

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    // Materials without a fuzz keep their content hash (material keys).
    void testKeyNeutralDefaults() {
      require(isKeyNeutralAtDefault("FuzzWeight") && isKeyNeutralAtDefault("FuzzColor") &&
              isKeyNeutralAtDefault("FuzzRoughness"),
              "Every fuzz input must be key-neutral at its default.");

      OpaqueMaterialData material;
      require(material.getFuzzWeight() == 0.f && material.getFuzzColor() == Vector3(1.f) &&
              material.getFuzzRoughness() == 0.5f,
              "The fuzz defaults are OpenPBR's: no fuzz, white, roughness 0.5.");
      material.setAnisotropyConstant(material.getAnisotropyConstant());
      const XXH64_hash_t base = material.getHash();

      material.setFuzzWeight(0.f);
      material.setFuzzColor(Vector3(1.f));
      material.setFuzzRoughness(0.5f);
      require(material.getHash() == base, "Explicit fuzz defaults must not change a material's key.");

      material.setFuzzWeight(1.f);
      require(material.getHash() != base, "A fuzz must change the key.");
      material.setFuzzWeight(0.f);
      require(material.getHash() == base, "Back at the defaults the key is the original one.");

      material.setFuzzRoughness(2.f);
      require(material.getFuzzRoughness() == 1.f, "The fuzz roughness is clamped to at most 1.");
    }

    RtSubsurfaceMaterial makeEntry() {
      return RtSubsurfaceMaterial {
        kSurfaceMaterialInvalidTextureIndex, kSurfaceMaterialInvalidTextureIndex, kSurfaceMaterialInvalidTextureIndex,
        Vector3(0.f), 0.f, Vector3(0.f), 0.f, 0.f, 0.f,
        false, false, Vector3(1.f) };
    }

    std::array<unsigned char, kSurfaceMaterialGPUSize> gpuBytes(const RtSubsurfaceMaterial& entry) {
      std::array<unsigned char, kSurfaceMaterialGPUSize> bytes {};
      std::size_t offset = 0;
      entry.writeGPUData(bytes.data(), offset);
      require(offset == kSurfaceMaterialGPUSize, "The extension entry stays 64 bytes.");
      return bytes;
    }

    uint16_t word(const std::array<unsigned char, kSurfaceMaterialGPUSize>& bytes, std::size_t index) {
      uint16_t value = 0;
      std::memcpy(&value, bytes.data() + index * 2, sizeof(value));
      return value;
    }

    // Fuzz weight 0 (and the toggle off, which passes weight 0) leaves the entry as Stage 3 wrote it, with or without a
    // coat. A fuzz goes to the BSDF entry (entry B): the fuzz flag, word 5's high byte and words 6 and 7 only.
    void testExtensionEntry() {
      for (bool withCoat : { false, true }) {
        RtSubsurfaceMaterial stage3 = makeEntry();
        stage3.setOpenPbr(0.25f);
        if (withCoat) {
          stage3.setOpenPbrCoat(1.f, Vector3(1.f, 0.5f, 0.f), 0.5f, 1.6f, 1.f);
        }

        RtSubsurfaceMaterial noFuzz = makeEntry();
        noFuzz.setOpenPbr(0.25f);
        if (withCoat) {
          noFuzz.setOpenPbrCoat(1.f, Vector3(1.f, 0.5f, 0.f), 0.5f, 1.6f, 1.f);
        }
        noFuzz.setOpenPbrFuzz(0.f, Vector3(1.f), 0.5f);
        require(!noFuzz.hasOpenPbrFuzz(), "Fuzz weight 0 sets no fuzz.");
        require(gpuBytes(noFuzz) == gpuBytes(stage3) && noFuzz.getHash() == stage3.getHash(),
                "Fuzz weight 0 must give the Stage 3 entry, bit for bit, with the same hash.");

        RtSubsurfaceMaterial fuzzy = makeEntry();
        fuzzy.setOpenPbr(0.25f);
        if (withCoat) {
          fuzzy.setOpenPbrCoat(1.f, Vector3(1.f, 0.5f, 0.f), 0.5f, 1.6f, 1.f);
        }
        fuzzy.setOpenPbrFuzz(1.f, Vector3(0.f, 0.5f, 1.f), 0.25f);
        require(fuzzy.hasOpenPbrFuzz() && fuzzy.hasBsdfEntry(), "The entry reports its fuzz and its BSDF entry.");
        require(fuzzy.getHash() != stage3.getHash(), "The entry cache must keep fuzzy entries apart.");

        // The entry itself: only the BSDF entry flag can differ (it is already set with a coat).
        const auto plainBytes = gpuBytes(stage3);
        const auto fuzzyBytes = gpuBytes(fuzzy);
        require((word(fuzzyBytes, 0) ^ word(plainBytes, 0)) == (withCoat ? 0 : SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY),
                "The entry differs in the BSDF entry flag at most.");
        require(std::memcmp(plainBytes.data() + 2, fuzzyBytes.data() + 2, kSurfaceMaterialGPUSize - 2) == 0,
                "Words 1 to 31 of the entry do not change.");

        const auto plainB = gpuBytes(withCoat ? stage3.bsdfEntry() : RtSubsurfaceMaterial::layerEntry({}));
        const auto fuzzyB = gpuBytes(fuzzy.bsdfEntry());
        require((word(fuzzyB, 0) ^ word(plainB, 0)) == SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ, "B differs in the fuzz flag.");
        require(word(fuzzyB, 5) == (word(plainB, 5) | (64 << 8)),
                "B word 5: the coat's darkening (low byte) kept, fuzz roughness 0.25 in the high byte.");
        require((word(plainB, 5) >> 8) == 0, "Without a fuzz word 5's high byte is 0.");
        require(word(fuzzyB, 6) == (255 | (0 << 8)), "B word 6: weight 1 and colour R 0.");
        require(word(fuzzyB, 7) == (128 | (255 << 8)), "B word 7: colour G 0.5 and B 1.");
        require(std::memcmp(plainB.data() + 2, fuzzyB.data() + 2, 3 * 2) == 0 &&
                std::memcmp(plainB.data() + 16, fuzzyB.data() + 16, kSurfaceMaterialGPUSize - 16) == 0,
                "B words 1 to 4 and 8 to 31 do not change.");
      }

      static_assert(SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ == (1 << 1), "The fuzz is bit 1 of the BSDF entry's flags.");
      static_assert(SURFACE_MATERIAL_BSDF_ENTRY_FUZZ_WORD == 5, "The fuzz starts in the high byte of B word 5.");
    }

    // A layered material keeps its layer list (words 16 to 25) and now has a fuzz too, in its BSDF entry.
    void testLayerListKeepsItsWords() {
      RtSubsurfaceMaterial::LayerWords layerWords {};
      for (size_t i = kSurfaceMaterialGPUSize / 4; i < layerWords.size(); ++i) {
        layerWords[i] = uint16_t(0x1000 + i);
      }

      RtSubsurfaceMaterial layered = makeEntry();
      layered.setLayerList(layerWords);
      layered.setOpenPbr(0.f);
      layered.setOpenPbrFuzz(1.f, Vector3(1.f), 0.5f);
      require(layered.hasOpenPbrFuzz(), "A layered material keeps its fuzz.");

      const auto bytes = gpuBytes(layered);
      require((word(bytes, 0) & SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY) != 0, "The BSDF entry flag is set.");
      require(word(bytes, 19) == 0x1013 && word(bytes, 20) == 0x1014 && word(bytes, 21) == 0x1015,
              "The layer list's words stay.");
    }

    // Coat and fuzz share the last G-buffer flag bit; the fuzz lobe type is new and counts as diffuse in the shaders.
    void testInteractionFlag() {
      static_assert((OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS & OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_MASK) ==
                    OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS, "The layers flag must survive the G-buffer flag mask.");
      static_assert(OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_MASK == 0x3F, "No G-buffer flag bit was added for the fuzz.");
    }

    // The fuzz toggle defaults off (new options default off).
    void testOptionDefault() {
      require(!EnergyConservingBsdfOptions::enableFuzz(), "rtx.opaqueMaterial.energyConservingBsdf.enableFuzz defaults off.");
    }

    // Revision 3 reads the fuzz from the revision 1 body; revision 4 appends the coat-weight sources after it.
    void testApiRevision() {
      static_assert(offsetof(remixapi_MaterialInfoOpenPbrEXT, coatWeightTexture) - offsetof(remixapi_MaterialInfoOpenPbrEXT, bodySize) == 88,
                    "Revision 3 keeps the 88-byte body.");
      static_assert(REMIXAPI_OPEN_PBR_FLAG_FUZZ == 8u, "The fuzz flag is bit 3, reserved since revision 1.");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_CREATE_MATERIAL,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPEN_PBR_EXT) >= 3,
              "QueryStructSupport must report revision 3 or later (the fuzz stays read) on CreateMaterial.");
    }

    // The fuzz lobe of the shader (bsdf_fuzz.slangh), mirrored: the albedo fit stays in [0, 1], the LTC integrates to 1
    // (so the lobe reflects exactly its albedo), and the layering keeps a white fuzz over a white base at 1.
    float fuzzAlbedo(float x, float y) {
      x = std::clamp(x, 1e-4f, 1.f);
      y = std::clamp(y, 0.01f, 1.f);
      const float s = y * (0.0206607f + 1.58491f * y) / (0.0379424f + y * (1.32227f + y));
      const float m = y * (-0.193854f + y * (-1.14885f + y * (1.7932f - 0.95943f * y * y))) / (0.046391f + y);
      const float o = y * (0.000654023f + (-0.0207818f + 0.119681f * y) * y) / (1.26264f + y * (-1.92021f + y));
      return std::clamp(std::exp(-0.5f * ((x - m) / s) * ((x - m) / s)) / (s * std::sqrt(2.f * 3.14159265f)) + o, 0.f, 1.f);
    }

    double ltcIntegral(double x, double y) {
      const double aInv = (2.58126 * x + 0.813703 * y) * y / (1.0 + 0.310327 * x * x + 2.60994 * x * y);
      const double bInv = std::sqrt(1.0 - x) * (y - 1.0) * y * y * y / (0.0000254053 + 1.71228 * x - 1.71506 * x * y + 1.34174 * y * y);
      // Midpoint rule over the hemisphere in (cos theta, phi).
      const int n = 400;
      double sum = 0.0;
      for (int i = 0; i < n; ++i) {
        const double z = (i + 0.5) / n;
        const double r = std::sqrt(1.0 - z * z);
        for (int j = 0; j < n; ++j) {
          const double phi = 2.0 * 3.141592653589793 * (j + 0.5) / n;
          const double wx = r * std::cos(phi), wy = r * std::sin(phi);
          const double ox = aInv * wx + bInv * z, oy = aInv * wy;
          const double lengthSquared = ox * ox + oy * oy + z * z;
          sum += z / 3.141592653589793 * (aInv / lengthSquared) * (aInv / lengthSquared);
        }
      }
      return sum * 2.0 * 3.141592653589793 / (double(n) * n);
    }

    void testFuzzLobe() {
      for (float y = 0.f; y <= 1.f; y += 0.05f) {
        for (float x = 0.f; x <= 1.f; x += 0.05f) {
          const float albedo = fuzzAlbedo(x, y);
          require(albedo >= 0.f && albedo <= 0.8f && std::isfinite(albedo), "The fuzz albedo fit stays in [0, 0.8].");
        }
      }
      require(fuzzAlbedo(0.1f, 1.f) > fuzzAlbedo(1.f, 1.f), "Fuzz reflects more at grazing angles.");

      for (double x : { 0.2, 0.5, 0.9 }) {
        for (double y : { 0.25, 0.5, 1.0 }) {
          require(std::abs(ltcIntegral(x, y) - 1.0) < 0.01, "The fuzz LTC integrates to 1 over the hemisphere.");
        }
      }

      for (float weight : { 0.f, 0.4f, 1.f }) {
        for (float x : { 0.1f, 0.5f, 1.f }) {
          for (float baseAlbedo : { 0.f, 0.5f, 1.f }) {
            const float fuzzReflectance = weight * fuzzAlbedo(x, 0.5f);
            const float total = fuzzReflectance + (1.f - fuzzReflectance) * baseAlbedo;
            require(total <= 1.f + 1e-6f, "Albedo scaling never reflects more than it receives.");
            if (baseAlbedo == 1.f) {
              require(std::abs(total - 1.f) < 1e-6f, "A white fuzz over a white base reflects 1.");
            }
          }
        }
      }
    }
  }
}

int main() {
  try {
    dxvk::testKeyNeutralDefaults();
    dxvk::testExtensionEntry();
    dxvk::testLayerListKeepsItsWords();
    dxvk::testInteractionFlag();
    dxvk::testApiRevision();
    dxvk::testOptionDefault();
    dxvk::testFuzzLobe();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
