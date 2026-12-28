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

// The water coat of surface wetness (documentation/Wetness.md, "Wetness as a coat"), shared by the shaders and the unit
// test. Plain arithmetic only, so it compiles as C++ and Slang alike.

#ifdef __cplusplus
#define BSDF_WATER_COAT_INLINE inline
#define BSDF_WATER_COAT_UINT unsigned int
#else
#define BSDF_WATER_COAT_INLINE
#define BSDF_WATER_COAT_UINT uint
#endif

// RaytraceArgs::wetnessCoat. Bit 0: the water coat is active this frame (rtx.wetness.asCoat, a mode other than Legacy,
// the layer kernels bound and some wetness applied). Bits 8 to 15: rtx.wetness.coatWeight as unorm8.
#define WETNESS_COAT_FLAG_ACTIVE 1u
#define WETNESS_COAT_WEIGHT_SHIFT 8u

// The water coat's packed words where no material coat provides them. coatData0: colour R and G 1 in the top half, the
// pixel's weight and roughness in the bottom half. coatData1: colour B 1, IOR byte 42 (1 + 2 x 42 / 255 = 1.329),
// darkening 0 and fuzz roughness 0.
#define BSDF_WATER_COAT_DATA0_COLOR 0xFFFF0000u
#define BSDF_WATER_COAT_DATA1 0x00002AFFu
#define BSDF_WATER_COAT_IOR (1.0f + 2.0f * 42.0f / 255.0f)

// True when the material's own coat provides the coat words: an entry B (SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY)
// with SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT (bit 0 of its flags word).
BSDF_WATER_COAT_INLINE bool bsdfLayerHasMaterialCoat(bool hasBsdfEntry, BSDF_WATER_COAT_UINT entryFlags)
{
  return hasBsdfEntry && (entryFlags & 1u) != 0;
}

// The coat words of a surface with OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS, from entry B where the
// material has one (entryCoatData0, entryCoatData1, entryFuzzData: its data[0].yzw) and from the water coat otherwise.
// The first coat word keeps the material's weight and roughness bytes, or 0 for the water, and a G-buffer read replaces
// them with the layer image texel's (opaqueCoatDataFromLayerTexel). Reads without a layer image keep the material's.
BSDF_WATER_COAT_INLINE BSDF_WATER_COAT_UINT bsdfLayerCoatData0(
  bool hasBsdfEntry, BSDF_WATER_COAT_UINT entryFlags, BSDF_WATER_COAT_UINT entryCoatData0)
{
  return bsdfLayerHasMaterialCoat(hasBsdfEntry, entryFlags) ? entryCoatData0 : BSDF_WATER_COAT_DATA0_COLOR;
}

// The second coat word. Without a material coat it is the water's, with the fuzz roughness (top byte) of entry B's fuzz.
BSDF_WATER_COAT_INLINE BSDF_WATER_COAT_UINT bsdfLayerCoatData1(
  bool hasBsdfEntry, BSDF_WATER_COAT_UINT entryFlags, BSDF_WATER_COAT_UINT entryCoatData1)
{
  if (bsdfLayerHasMaterialCoat(hasBsdfEntry, entryFlags))
  {
    return entryCoatData1;
  }

  return (hasBsdfEntry ? (entryCoatData1 & 0xFF000000u) : 0u) | BSDF_WATER_COAT_DATA1;
}

// The fuzz word: entry B's, 0 without one.
BSDF_WATER_COAT_INLINE BSDF_WATER_COAT_UINT bsdfLayerFuzzData(bool hasBsdfEntry, BSDF_WATER_COAT_UINT entryFuzzData)
{
  return hasBsdfEntry ? entryFuzzData : 0u;
}

// The coat weight of a wet pixel: the larger of the material coat's (0 without one) and the water's
// (Revision 2, decision 16).
BSDF_WATER_COAT_INLINE float bsdfWaterCoatMergedWeight(float materialWeight, float waterWeight)
{
  return materialWeight > waterWeight ? materialWeight : waterWeight;
}

// The coat perceptual roughness of a wet pixel. Without a material coat it is the water's. Over a material coat it moves
// toward the water's by the water's share of the merged weight, and never gets rougher than the material coat.
BSDF_WATER_COAT_INLINE float bsdfWaterCoatMergedRoughness(
  bool materialCoat, float materialRoughness, float mergedWeight, float waterWeight, float waterRoughness)
{
  if (!materialCoat)
  {
    return waterRoughness;
  }

  float share = waterWeight / (mergedWeight > 1.0f / 255.0f ? mergedWeight : 1.0f / 255.0f);
  share = share > 1.0f ? 1.0f : share;
  const float target = waterRoughness < materialRoughness ? waterRoughness : materialRoughness;

  return materialRoughness + (target - materialRoughness) * share;
}

// The weight with which the water darkens the albedo: only the part of the water's weight above the material coat's,
// since the material coat already darkens by its own weight.
BSDF_WATER_COAT_INLINE float bsdfWaterCoatDarkeningWeight(float materialWeight, float waterWeight)
{
  return waterWeight > materialWeight ? waterWeight - materialWeight : 0.0f;
}

// The strength of the water coat's darkening from rtx.wetness.darkening, the legacy albedo multiplier: its default 0.65
// gives the full physical darkening, 1 none.
BSDF_WATER_COAT_INLINE float bsdfWaterCoatDarkeningStrength(float wetnessDarkening)
{
  const float strength = (1.0f - wetnessDarkening) / 0.35f;

  return strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength);
}

// The porosity of a surface (documentation/Wetness.md, "Shading"): perceptual roughness 0.1 to 0.6 mapped to 0 to 1,
// times 1 - metallic. The legacy path and the water coat share it.
BSDF_WATER_COAT_INLINE float bsdfWetnessPorosity(float perceptualRoughness, float metallic)
{
  float porosity = (perceptualRoughness - 0.1f) / 0.5f;
  porosity = porosity < 0.0f ? 0.0f : (porosity > 1.0f ? 1.0f : porosity);

  return porosity * (1.0f - metallic);
}

#undef BSDF_WATER_COAT_INLINE
#undef BSDF_WATER_COAT_UINT
