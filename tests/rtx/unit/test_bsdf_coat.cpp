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
#include <cstring>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_materials.h"
#include "../../../src/util/util_remix_api_discovery.h"
#include "../../../src/dxvk/shaders/rtx/pass/material_args.h"
#include "../../../src/dxvk/shaders/rtx/utility/bsdf_coat_ramp.h"

// Stage 3 of the energy-conserving BSDF: the OpenPBR coat (remixapi_MaterialInfoOpenPbrEXT revision 2,
// documentation/EnergyConservingBsdf.md, "Coat").
namespace dxvk {
  Logger Logger::s_instance("test_bsdf_coat.log");

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    // Materials without a coat keep their content hash (material keys).
    void testKeyNeutralDefaults() {
      require(isKeyNeutralAtDefault("CoatWeight") && isKeyNeutralAtDefault("CoatColor") &&
              isKeyNeutralAtDefault("CoatRoughness") && isKeyNeutralAtDefault("CoatIor") &&
              isKeyNeutralAtDefault("CoatDarkening"),
              "Every coat input must be key-neutral at its default.");

      OpaqueMaterialData material;
      require(material.getCoatWeight() == 0.f && material.getCoatColor() == Vector3(1.f) &&
              material.getCoatRoughness() == 0.f && material.getCoatIor() == 1.6f && material.getCoatDarkening() == 1.f,
              "The coat defaults are OpenPBR's: no coat, white, smooth, IOR 1.6, full darkening.");
      material.setAnisotropyConstant(material.getAnisotropyConstant());
      const XXH64_hash_t base = material.getHash();

      material.setCoatWeight(0.f);
      material.setCoatColor(Vector3(1.f));
      material.setCoatRoughness(0.f);
      material.setCoatIor(1.6f);
      material.setCoatDarkening(1.f);
      require(material.getHash() == base, "Explicit coat defaults must not change a material's key.");

      material.setCoatWeight(1.f);
      require(material.getHash() != base, "A coat must change the key.");
      material.setCoatWeight(0.f);
      require(material.getHash() == base, "Back at the defaults the key is the original one.");

      material.setCoatIor(5.f);
      require(material.getCoatIor() == 3.f, "The coat IOR is clamped to at most 3.");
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

    // Coat weight 0 leaves the entry as Stage 2 wrote it. A coat goes to the BSDF entry (entry B): the entry itself
    // differs in the BSDF_ENTRY flag only, and B holds the coat in words 2 to 5 (deploy/bsdf-plan/STORAGE-LAYOUT.md).
    void testExtensionEntry() {
      RtSubsurfaceMaterial openPbr = makeEntry();
      openPbr.setOpenPbr(0.25f);

      RtSubsurfaceMaterial noCoat = makeEntry();
      noCoat.setOpenPbr(0.25f);
      noCoat.setOpenPbrCoat(0.f, Vector3(1.f), 0.5f, 1.6f, 1.f);
      require(!noCoat.hasOpenPbrCoat() && !noCoat.hasBsdfEntry(), "Coat weight 0 sets no coat and no BSDF entry.");
      require(gpuBytes(noCoat) == gpuBytes(openPbr) && noCoat.getHash() == openPbr.getHash(),
              "Coat weight 0 must give the Stage 2 entry, bit for bit, with the same hash.");

      RtSubsurfaceMaterial coated = makeEntry();
      coated.setOpenPbr(0.25f);
      coated.setOpenPbrCoat(1.f, Vector3(1.f, 0.5f, 0.f), 0.5f, 1.6f, 1.f);
      require(coated.hasOpenPbrCoat() && coated.hasBsdfEntry(), "The entry reports its coat and its BSDF entry.");

      const auto plainBytes = gpuBytes(openPbr);
      const auto coatedBytes = gpuBytes(coated);
      require((word(coatedBytes, 0) ^ word(plainBytes, 0)) == SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY,
              "The coated entry differs in the BSDF entry flag only (word 0).");
      require(std::memcmp(plainBytes.data() + 2, coatedBytes.data() + 2, kSurfaceMaterialGPUSize - 2) == 0,
              "Words 1 to 31 of the entry do not change.");
      require(coated.getHash() != openPbr.getHash(), "The entry cache must keep coated entries apart.");

      const auto bBytes = gpuBytes(coated.bsdfEntry());
      require(word(bBytes, 0) == SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT, "B word 0: the coat flag.");
      require(word(bBytes, 2) == (255 | (128 << 8)), "B word 2: weight 1 and perceptual roughness 0.5.");
      require(word(bBytes, 3) == (255 | (128 << 8)), "B word 3: colour R 1 and G 0.5.");
      require(word(bBytes, 4) == (0 | (77 << 8)), "B word 4: colour B 0 and IOR 1.6 as (1.6 - 1) / 2.");
      require(word(bBytes, 5) == 255, "B word 5: darkening 1, high byte 0 (no fuzz).");
      for (size_t i = 6; i < kSurfaceMaterialGPUSize / 2; ++i) {
        require(word(bBytes, i) == 0, "The other B words are 0.");
      }

      static_assert(SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY == (1 << 13),
                    "Bit 13, as in the final layout; bits 9 to 12 stay free for dev's flags.");
      static_assert(SURFACE_MATERIAL_BSDF_ENTRY_COAT_WORD == 2, "The coat starts at B word 2 (data[0].y).");
    }

    // The coat-weight sources: the texture (index and channel) and the roughness ramp, in B words 1, 8 and 9 only.
    void testCoatWeightSources() {
      RtSubsurfaceMaterial coated = makeEntry();
      coated.setOpenPbr(0.f);
      coated.setOpenPbrCoat(0.5f, Vector3(1.f), 0.f, 1.6f, 1.f);
      const auto plainB = gpuBytes(coated.bsdfEntry());
      const XXH64_hash_t plainHash = coated.getHash();

      // Without a coat, the sources set nothing.
      RtSubsurfaceMaterial noCoat = makeEntry();
      noCoat.setOpenPbrCoatWeightTexture(7, 1);
      noCoat.setOpenPbrCoatRoughnessRamp(0.2f, 0.6f);
      require(!noCoat.hasBsdfEntry(), "The coat-weight sources need a coat.");

      // An invalid texture and an empty ramp set nothing.
      coated.setOpenPbrCoatWeightTexture(kSurfaceMaterialInvalidTextureIndex, 2);
      coated.setOpenPbrCoatRoughnessRamp(0.5f, 0.5f);
      coated.setOpenPbrCoatRoughnessRamp(0.6f, 0.2f);
      require(gpuBytes(coated.bsdfEntry()) == plainB && coated.getHash() == plainHash,
              "No texture and lower >= upper change nothing.");

      coated.setOpenPbrCoatWeightTexture(7, 9);
      coated.setOpenPbrCoatRoughnessRamp(0.2f, 0.6f);
      const auto b = gpuBytes(coated.bsdfEntry());
      require(word(b, 0) == (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT | SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT_WEIGHT_TEXTURE |
                             SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT_ROUGHNESS_RAMP), "B word 0: coat, texture and ramp flags.");
      require(word(b, SURFACE_MATERIAL_BSDF_ENTRY_WEIGHT_TEXTURE_WORD) == 7, "B word 1: the texture index.");
      require(word(b, SURFACE_MATERIAL_BSDF_ENTRY_WEIGHT_CHANNEL_WORD) == 3, "B word 9: the channel, clamped to 3 (alpha).");
      require(word(b, SURFACE_MATERIAL_BSDF_ENTRY_RAMP_WORD) == (51 | (153 << 8)), "B word 8: the ramp bounds 0.2 and 0.6.");
      require(std::memcmp(b.data() + 4, plainB.data() + 4, 6 * 2) == 0, "B words 2 to 7 (coat, fuzz) do not change.");
      require(coated.getHash() != plainHash, "The sources are part of the entry's hash.");

      // The texture is reported with the entry's textures (residency), and B reports none of its own.
      bool found = false;
      coated.forEachTextureIndex([&](uint32_t index) { found = found || index == 7; });
      require(found, "The coat-weight texture is one of the entry's textures.");
      bool bReports = false;
      coated.bsdfEntry().forEachTextureIndex([&](uint32_t) { bReports = true; });
      require(!bReports, "The BSDF entry reports no texture (its words are no texture indices).");
    }

    // The ramp (bsdf_coat_ramp.h, shared with the shaders): full below the lower bound, none above the upper bound, a
    // smoothstep in between, and no ramp for lower >= upper.
    void testRoughnessRamp() {
      require(bsdfCoatRoughnessRamp(0.1f, 0.2f, 0.6f) == 1.f && bsdfCoatRoughnessRamp(0.2f, 0.2f, 0.6f) == 1.f,
              "At and below the lower bound the coat is full.");
      require(bsdfCoatRoughnessRamp(0.6f, 0.2f, 0.6f) == 0.f && bsdfCoatRoughnessRamp(0.9f, 0.2f, 0.6f) == 0.f,
              "At and above the upper bound there is no coat.");
      require(std::abs(bsdfCoatRoughnessRamp(0.4f, 0.2f, 0.6f) - 0.5f) < 1e-6f, "The middle of the ramp is 0.5.");
      require(std::abs(bsdfCoatRoughnessRamp(0.3f, 0.2f, 0.6f) - (1.f - 0.15625f)) < 1e-6f,
              "A quarter into the ramp: 1 - smoothstep(0.25) = 1 - 0.15625.");
      float previous = 1.f;
      for (int i = 0; i <= 100; ++i) {
        const float value = bsdfCoatRoughnessRamp(float(i) / 100.f, 0.2f, 0.6f);
        require(value <= previous + 1e-7f && value >= 0.f && value <= 1.f, "The ramp falls monotonically within [0, 1].");
        previous = value;
      }
      for (float r : { 0.f, 0.3f, 1.f }) {
        require(bsdfCoatRoughnessRamp(r, 0.f, 0.f) == 1.f && bsdfCoatRoughnessRamp(r, 0.5f, 0.5f) == 1.f &&
                bsdfCoatRoughnessRamp(r, 0.7f, 0.2f) == 1.f, "lower >= upper (a zero-initialised pair) is no ramp.");
      }
      // The packed word as B word 8 holds it.
      require(bsdfCoatRoughnessRampFromWord(0.4f, 51u | (153u << 8)) == bsdfCoatRoughnessRamp(0.4f, 0.2f, 0.6f),
              "The packed word decodes to the same ramp.");
      require(bsdfCoatRoughnessRampFromWord(0.9f, 0u) == 1.f, "Word 0 is no ramp.");
    }

    // A layered material keeps its layer list (words 16 to 25) and now has a coat too, in its BSDF entry.
    void testLayerListKeepsItsWords() {
      RtSubsurfaceMaterial::LayerWords layerWords {};
      for (size_t i = kSurfaceMaterialGPUSize / 4; i < layerWords.size(); ++i) {
        layerWords[i] = uint16_t(0x1000 + i);
      }

      RtSubsurfaceMaterial layered = makeEntry();
      layered.setLayerList(layerWords);
      layered.setOpenPbr(0.f);
      layered.setOpenPbrCoat(1.f, Vector3(1.f), 0.f, 1.6f, 1.f);

      RtSubsurfaceMaterial coatedThenLayered = makeEntry();
      coatedThenLayered.setOpenPbr(0.f);
      coatedThenLayered.setOpenPbrCoat(1.f, Vector3(1.f), 0.f, 1.6f, 1.f);
      coatedThenLayered.setLayerList(layerWords);

      for (const RtSubsurfaceMaterial* entry : { &layered, &coatedThenLayered }) {
        require(entry->hasOpenPbrCoat(), "A layered material keeps its coat.");
        const auto bytes = gpuBytes(*entry);
        require((word(bytes, 0) & SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY) != 0, "The BSDF entry flag is set.");
        require((word(bytes, 0) & SURFACE_MATERIAL_EXTENSION_FLAG_LAYERS) != 0, "The layer flag stays.");
        require(word(bytes, 16) == 0x1010 && word(bytes, 19) == 0x1013, "The layer list's words stay.");
      }
    }

    // The interaction flag survives the G-buffer and does not collide with the other interaction flags.
    void testInteractionFlag() {
      static_assert((OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS & OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_MASK) ==
                    OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS, "The coat flag must survive the G-buffer flag mask.");
      static_assert((OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS &
                     (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_HAS_HEIGHT_TEXTURE |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_THIN_FILM_LAYER |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_LEGACY_DEFAULTS |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_DIRECT_ONLY_SPECULAR |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR)) == 0,
                    "The coat bit must be free.");
    }

    // The coat toggle defaults off (new options default off).
    void testOptionDefault() {
      require(!EnergyConservingBsdfOptions::enableCoat(), "rtx.opaqueMaterial.energyConservingBsdf.enableCoat defaults off.");
    }

    // Revision 2 reads the coat; revision 4 appends the coat-weight sources to the revision 1 body.
    void testApiRevision() {
      static_assert(offsetof(remixapi_MaterialInfoOpenPbrEXT, coatWeightTexture) - offsetof(remixapi_MaterialInfoOpenPbrEXT, bodySize) == 88,
                    "Revisions 1 to 3 keep the 88-byte body; revision 4 appends after it.");
      static_assert(offsetof(remixapi_MaterialInfoOpenPbrEXT, thinFilmIor) - offsetof(remixapi_MaterialInfoOpenPbrEXT, bodySize) == 112,
                    "The revision 4 body is 112 bytes (revision 5 appends after it).");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_CREATE_MATERIAL,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPEN_PBR_EXT) >= 2,
              "QueryStructSupport must report revision 2 or later (the coat stays read) on CreateMaterial.");
    }

    // The layering of the shader (opaqueCoatCalcEnergy), mirrored: a white coat over a white base reflects 1, and
    // coat darkening leaves a white base alone and darkens a coloured one.
    void testLayering() {
      const auto averageFresnel = [](float ior) { return (ior - 1.f) / (4.08567f + 1.00071f * ior); };
      require(std::abs(averageFresnel(1.5f) - 0.092f) < 0.005f, "The average Fresnel of glass is about 0.092.");
      require(averageFresnel(1.f) == 0.f, "IOR 1 reflects nothing.");

      const float ior = 1.6f;
      const float internalReflectance = 1.f - (1.f - averageFresnel(ior)) / (ior * ior);
      require(internalReflectance > 0.5f && internalReflectance < 0.7f, "The inside of a coat reflects about 60%.");
      const auto darkened = [&](float albedo) { return albedo * (1.f - internalReflectance) / (1.f - albedo * internalReflectance); };
      require(std::abs(darkened(1.f) - 1.f) < 1e-6f, "A white base is not darkened.");
      require(darkened(0.5f) < 0.5f && darkened(0.5f) > 0.2f, "A grey base is darkened.");

      for (float weight : { 0.f, 0.3f, 1.f }) {
        for (float coatAlbedo : { 0.04f, 0.1f, 0.5f }) {
          for (float baseAlbedo : { 0.f, 0.6f, 1.f }) {
            const float coatReflectance = weight * coatAlbedo;
            const float total = coatReflectance + (1.f - coatReflectance) * baseAlbedo;
            require(total <= 1.f + 1e-6f, "Albedo scaling never reflects more than it receives.");
            if (baseAlbedo == 1.f) {
              require(std::abs(total - 1.f) < 1e-6f, "A white coat over a white base reflects 1.");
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
    dxvk::testCoatWeightSources();
    dxvk::testRoughnessRamp();
    dxvk::testLayerListKeepsItsWords();
    dxvk::testInteractionFlag();
    dxvk::testApiRevision();
    dxvk::testOptionDefault();
    dxvk::testLayering();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
