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

// Stage 2 of the energy-conserving BSDF: the per-material opt-in and OpenPBR inputs
// (remixapi_MaterialInfoOpenPbrEXT, documentation/EnergyConservingBsdf.md).
namespace dxvk {
  Logger Logger::s_instance("test_bsdf_material_params.log");

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    // Materials that do not use the new inputs keep their content hash (material keys): the inputs fold in only when
    // they differ from the defaults.
    void testKeyNeutralDefaults() {
      require(isKeyNeutralAtDefault("BsdfModel") && isKeyNeutralAtDefault("SpecularWeight") &&
              isKeyNeutralAtDefault("SpecularColor") && isKeyNeutralAtDefault("SpecularIor") &&
              isKeyNeutralAtDefault("DiffuseRoughness"),
              "Every OpenPBR input must be key-neutral at its default.");

      OpaqueMaterialData material;
      require(material.getBsdfModel() == 0 && material.getSpecularWeight() == 1.f &&
              material.getSpecularColor() == Vector3(1.f) && material.getSpecularIor() == 1.5f &&
              material.getDiffuseRoughness() == 0.f,
              "The OpenPBR defaults are the legacy look: no opt-in, F0 0.04, Lambert.");
      // A default-constructed material has not hashed yet; an unrelated setter computes its key.
      material.setAnisotropyConstant(material.getAnisotropyConstant());
      const XXH64_hash_t base = material.getHash();

      // Setting a default explicitly (as the Remix API conversion does for a material without the struct) keeps the key.
      material.setBsdfModel(0);
      material.setSpecularWeight(1.f);
      material.setSpecularColor(Vector3(1.f));
      material.setSpecularIor(1.5f);
      material.setDiffuseRoughness(0.f);
      require(material.getHash() == base, "Explicit defaults must not change a material's key.");

      material.setBsdfModel(1);
      require(material.getHash() != base, "Opting in must change the key.");
      material.setBsdfModel(0);
      require(material.getHash() == base, "Going back to the default must restore the key.");

      material.setSpecularIor(1.8f);
      require(material.getHash() != base, "A non-default IOR must change the key.");
      material.setSpecularIor(1.5f);
      material.setDiffuseRoughness(0.5f);
      require(material.getHash() != base, "A non-default diffuse roughness must change the key.");
      material.setDiffuseRoughness(0.f);
      require(material.getHash() == base, "Back at the defaults the key is the original one.");

      // The inputs are sanitized into their ranges.
      material.setSpecularIor(0.5f);
      require(material.getSpecularIor() == 1.f, "The IOR is clamped to at least 1.");
      material.setBsdfModel(7);
      require(material.getBsdfModel() == 1, "bsdf_model is clamped to 0 or 1.");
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

    // The extension entry carries the opt-in (flag bit 8) and the diffuse roughness (low byte of word 31), and an
    // entry without them is unchanged.
    void testExtensionEntry() {
      const RtSubsurfaceMaterial plain = makeEntry();
      RtSubsurfaceMaterial openPbr = makeEntry();
      openPbr.setOpenPbr(0.5f);

      const auto plainBytes = gpuBytes(plain);
      const auto openPbrBytes = gpuBytes(openPbr);
      require((word(plainBytes, 0) & SURFACE_MATERIAL_EXTENSION_FLAG_OPEN_PBR) == 0, "A plain entry has no OpenPBR flag.");
      require(word(plainBytes, 31) == 0, "A plain entry leaves word 31 at 0.");
      require((word(openPbrBytes, 0) ^ word(plainBytes, 0)) == SURFACE_MATERIAL_EXTENSION_FLAG_OPEN_PBR,
              "The OpenPBR entry differs from the plain one in the flag only (word 0).");
      require(word(openPbrBytes, 31) == 128, "Diffuse roughness 0.5 is stored as 128 in the low byte of word 31.");
      require(std::memcmp(plainBytes.data() + 2, openPbrBytes.data() + 2, 31 * 2 - 2) == 0,
              "Words 1 to 30 do not change.");
      require(plain.getHash() != openPbr.getHash(), "The entry cache must keep OpenPBR entries apart.");

      RtSubsurfaceMaterial lambert = makeEntry();
      lambert.setOpenPbr(0.f);
      require(lambert.getHash() != plain.getHash() && lambert.getHash() != openPbr.getHash(),
              "An opt-in with diffuse roughness 0 is still an opt-in.");

      static_assert(SURFACE_MATERIAL_EXTENSION_FLAG_OPEN_PBR == (1 << 8), "Bits 0 to 7 of the entry flags are taken.");
    }

    // The interaction flag survives the G-buffer and does not collide with the other interaction flags.
    void testInteractionFlag() {
      static_assert((OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR & OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_MASK) ==
                    OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR, "The opt-in must survive the G-buffer flag mask.");
      static_assert((OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR &
                     (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_HAS_HEIGHT_TEXTURE |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_THIN_FILM_LAYER |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_LEGACY_DEFAULTS |
                      OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_DIRECT_ONLY_SPECULAR)) == 0,
                    "The opt-in bit must be free.");
    }

    // The Remix API struct: flat, same body on x86 and x64, read at revision 1.
    void testApiStruct() {
      static_assert(offsetof(remixapi_MaterialInfoOpenPbrEXT, coatWeightTexture) - offsetof(remixapi_MaterialInfoOpenPbrEXT, bodySize) == 88,
                    "The revision 1 body is 88 bytes (revision 4 appends after it).");
      static_assert(REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPEN_PBR_EXT == 0x4E56100A, "The next flat sType after 0x4E561009.");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_CREATE_MATERIAL,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPEN_PBR_EXT) >= 2,
              "QueryStructSupport must report revision 2 (coat) or later on CreateMaterial.");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_CREATE_MESH,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_OPEN_PBR_EXT) == 0,
              "The struct is read on CreateMaterial only.");
    }

    // The F0 fold of rtx_scene_manager.cpp: weight * colour * ((ior - 1) / (ior + 1))^2.
    void testSpecularFold() {
      const auto f0 = [](float ior) { const float r = (ior - 1.f) / (ior + 1.f); return r * r; };
      require(std::abs(f0(1.5f) - 0.04f) < 1e-6f, "IOR 1.5 gives the standard F0 of 0.04.");
      require(std::abs(f0(1.f)) < 1e-9f, "IOR 1 reflects nothing.");
      require(f0(3.f) == 0.25f, "IOR 3 gives F0 0.25.");
    }
  }
}

int main() {
  try {
    dxvk::testKeyNeutralDefaults();
    dxvk::testExtensionEntry();
    dxvk::testInteractionFlag();
    dxvk::testApiStruct();
    dxvk::testSpecularFold();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
