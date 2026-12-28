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

#include <cmath>
#include <cstddef>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_materials.h"
#include "../../../src/dxvk/rtx_render/rtx_wetness.h"
#include "../../../src/dxvk/shaders/rtx/pass/material_args.h"
#include "../../../src/dxvk/shaders/rtx/pass/raytrace_args.h"
#include "../../../src/dxvk/shaders/rtx/utility/bsdf_water_coat.h"

// Wetness as a coat (documentation/Wetness.md, "Wetness as a coat"): the coat words the G-buffer reads rebuild, the
// merge with a material coat, the darkening, and the CPU side of the constants and the kernel latch.
namespace dxvk {
  Logger Logger::s_instance("test_bsdf_water_coat.log");

  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    bool approxEqual(float a, float b, float tolerance = 1e-6f) {
      return std::abs(a - b) <= tolerance;
    }

    // The water constants decode to a white coat of water's IOR with no darkening and no fuzz roughness.
    void testWaterConstants() {
      const unsigned int data0 = BSDF_WATER_COAT_DATA0_COLOR;
      const unsigned int data1 = BSDF_WATER_COAT_DATA1;
      require((data0 & 0xFFFFu) == 0, "The water's first word leaves the weight and roughness bytes to the pixel.");
      require(((data0 >> 16) & 0xFFu) == 255 && (data0 >> 24) == 255 && (data1 & 0xFFu) == 255, "The water coat is white.");
      const float ior = 1.f + 2.f * float((data1 >> 8) & 0xFFu) / 255.f;
      require(approxEqual(ior, BSDF_WATER_COAT_IOR) && std::abs(ior - 1.33f) < 0.005f, "The water coat's IOR byte decodes to about 1.33.");
      require(((data1 >> 16) & 0xFFu) == 0 && (data1 >> 24) == 0, "The water coat has no darkening byte and no fuzz roughness.");
    }

    // The G-buffer reads: a material coat returns entry B's words, the water fills in where there is none, and a fuzz
    // keeps its roughness byte.
    void testLayerWordsFromGBuffer() {
      const unsigned int coatFlag = SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT;
      const unsigned int fuzzFlag = SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ;
      static_assert(SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT == 1, "bsdfLayerHasMaterialCoat tests bit 0 of entry B's flags.");

      const unsigned int entryData0 = 0x11223344u;
      const unsigned int entryData1 = 0x55667788u;
      const unsigned int entryFuzz = 0x99AABBCCu;

      require(bsdfLayerHasMaterialCoat(true, coatFlag) && !bsdfLayerHasMaterialCoat(true, fuzzFlag) && !bsdfLayerHasMaterialCoat(false, coatFlag),
              "Only an entry B with the coat flag is a material coat.");

      require(bsdfLayerCoatData0(true, coatFlag, entryData0) == entryData0, "A material coat keeps entry B's first coat word.");
      require(bsdfLayerCoatData1(true, coatFlag, entryData1) == entryData1, "A material coat keeps entry B's second coat word.");
      require(bsdfLayerFuzzData(true, entryFuzz) == entryFuzz, "A material with entry B keeps its fuzz word.");

      require(bsdfLayerCoatData0(true, fuzzFlag, 0u) == BSDF_WATER_COAT_DATA0_COLOR, "A fuzz-only material gets the water's first word.");
      require(bsdfLayerCoatData1(true, fuzzFlag, 0x7F000000u) == (0x7F000000u | BSDF_WATER_COAT_DATA1),
              "A fuzz-only material gets the water's second word with its own fuzz roughness byte.");

      require(bsdfLayerCoatData0(false, 0u, 0u) == BSDF_WATER_COAT_DATA0_COLOR &&
              bsdfLayerCoatData1(false, 0u, 0xFFFFFFFFu) == BSDF_WATER_COAT_DATA1 &&
              bsdfLayerFuzzData(false, 0xFFFFFFFFu) == 0u,
              "Without entry B the words are the water's and no fuzz, whatever the unread words hold.");
    }

    // The merge with a material coat: the larger weight, a roughness that moves toward the water's by its share and
    // never gets rougher, and the water's own roughness without a material coat.
    void testMerge() {
      require(approxEqual(bsdfWaterCoatMergedWeight(0.3f, 0.8f), 0.8f) && approxEqual(bsdfWaterCoatMergedWeight(0.9f, 0.4f), 0.9f) &&
              approxEqual(bsdfWaterCoatMergedWeight(0.f, 0.f), 0.f), "The merged weight is the larger of the two.");

      require(approxEqual(bsdfWaterCoatMergedRoughness(false, 0.7f, 0.5f, 0.5f, 0.1f), 0.1f), "Without a material coat the roughness is the water's.");
      require(approxEqual(bsdfWaterCoatMergedRoughness(true, 0.5f, 1.f, 1.f, 0.1f), 0.1f), "A fully wet coat at full weight takes the water's roughness.");
      require(approxEqual(bsdfWaterCoatMergedRoughness(true, 0.5f, 1.f, 0.5f, 0.1f), 0.3f), "Half the merged weight moves the roughness half way.");
      require(approxEqual(bsdfWaterCoatMergedRoughness(true, 0.05f, 1.f, 1.f, 0.1f), 0.05f), "Water never makes a smoother coat rougher.");
      require(approxEqual(bsdfWaterCoatMergedRoughness(true, 0.5f, 0.f, 0.f, 0.1f), 0.5f), "A dry pixel keeps the material coat's roughness.");
      require(approxEqual(bsdfWaterCoatMergedRoughness(true, 0.5f, 0.2f, 0.2f, 0.1f), 0.1f),
              "A material coat of weight 0 at the pixel takes the water's roughness where it is wet.");

      for (float materialWeight : { 0.f, 0.25f, 0.6f, 1.f }) {
        for (float water : { 0.f, 0.1f, 0.5f, 1.f }) {
          const float merged = bsdfWaterCoatMergedWeight(materialWeight, water);
          const float roughness = bsdfWaterCoatMergedRoughness(true, 0.4f, merged, water, 0.1f);
          require(roughness <= 0.4f + 1e-6f && roughness >= 0.1f - 1e-6f, "The merged roughness stays between the water's and the material's.");
        }
      }
    }

    // The darkening: only the water's weight above the material coat's, and the strength mapped from the legacy
    // multiplier.
    void testDarkening() {
      require(approxEqual(bsdfWaterCoatDarkeningWeight(0.f, 0.7f), 0.7f), "Without a material coat the water darkens by its weight.");
      require(approxEqual(bsdfWaterCoatDarkeningWeight(0.3f, 0.7f), 0.4f), "Over a material coat only the excess darkens.");
      require(approxEqual(bsdfWaterCoatDarkeningWeight(0.9f, 0.7f), 0.f), "A heavier material coat leaves the water nothing to darken.");

      require(approxEqual(bsdfWaterCoatDarkeningStrength(0.65f), 1.f, 1e-5f), "The default darkening gives the full strength.");
      require(approxEqual(bsdfWaterCoatDarkeningStrength(1.f), 0.f), "A darkening of 1 gives none.");
      require(approxEqual(bsdfWaterCoatDarkeningStrength(0.f), 1.f) && approxEqual(bsdfWaterCoatDarkeningStrength(0.825f), 0.5f, 1e-5f),
              "Darker settings clamp at full strength, and the mapping is linear in between.");

      require(approxEqual(bsdfWetnessPorosity(0.1f, 0.f), 0.f) && approxEqual(bsdfWetnessPorosity(0.6f, 0.f), 1.f) &&
              approxEqual(bsdfWetnessPorosity(0.35f, 0.f), 0.5f) && approxEqual(bsdfWetnessPorosity(0.9f, 1.f), 0.f),
              "Porosity maps perceptual roughness 0.1 to 0.6 onto 0 to 1, and metals have none.");
    }

    // The constants word and the latch: off unless active, the weight byte in bits 8 to 15, and Opt-in needs a material
    // with OpenPBR inputs.
    void testConstantsAndLatch() {
      static_assert(offsetof(RaytraceArgs, wetnessCoat) == offsetof(RaytraceArgs, wetnessUp) + sizeof(vec3),
                    "The coat word takes the slot after wetnessUp, so the struct layout does not move.");

      require(RtxWetness::coatConstantWord(false, 1.f) == 0u, "An inactive coat writes 0.");
      require(RtxWetness::coatConstantWord(true, 1.f) == (WETNESS_COAT_FLAG_ACTIVE | (255u << WETNESS_COAT_WEIGHT_SHIFT)),
              "An active full-weight coat sets bit 0 and weight byte 255.");
      require(RtxWetness::coatConstantWord(true, 0.5f) == (WETNESS_COAT_FLAG_ACTIVE | (128u << WETNESS_COAT_WEIGHT_SHIFT)),
              "The weight is rounded to a byte.");
      require(RtxWetness::coatConstantWord(true, 2.f) == RtxWetness::coatConstantWord(true, 1.f) &&
              RtxWetness::coatConstantWord(true, -1.f) == WETNESS_COAT_FLAG_ACTIVE, "The weight is clamped to 0..1.");

      using Mode = EnergyConservingBsdfMode;
      require(!RtxWetness::coatPossible(true, true, Mode::Legacy, true), "Legacy never uses the coat.");
      require(RtxWetness::coatPossible(true, true, Mode::All, false), "All shades every material, so the coat applies without OpenPBR materials.");
      require(!RtxWetness::coatPossible(true, true, Mode::OptIn, false), "Opt-in without an OpenPBR material never latches the layer kernels.");
      require(RtxWetness::coatPossible(true, true, Mode::OptIn, true), "Opt-in with an OpenPBR material uses the coat.");
      require(!RtxWetness::coatPossible(false, true, Mode::All, true) && !RtxWetness::coatPossible(true, false, Mode::All, true),
              "The coat needs rtx.wetness.enable and rtx.wetness.asCoat.");

      require(!RtxWetness::asCoat(), "rtx.wetness.asCoat defaults off.");
    }
  }
}

int main() {
  try {
    dxvk::testWaterConstants();
    dxvk::testLayerWordsFromGBuffer();
    dxvk::testMerge();
    dxvk::testDarkening();
    dxvk::testConstantsAndLatch();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
