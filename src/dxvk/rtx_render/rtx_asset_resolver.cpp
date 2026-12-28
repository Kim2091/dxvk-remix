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
#include "rtx_asset_resolver.h"

#include "rtx_material_data.h"

namespace dxvk {

  // The default API material key is the material's runtime content hash: every texture and constant of the material
  // lists in rtx_material_data.h. Adding a field changes every API material key, so mods keyed on material hashes stop
  // matching. The lists are not visible here, so the guard is the size of each material struct: change it only together
  // with a bump of AssetResolver::kKeyDerivationVersion (and a note for mod authors).
  template<size_t Size, size_t Expected> struct CheckMaterialKeyFields {
    static_assert(Size == Expected, "a material struct changed: check whether its hashed fields (material keys) changed");
  };
  // 720: DielectricSpecular and DielectricSpecularDirectOnly are key-neutral at their defaults (isKeyNeutralAtDefault),
  // so existing keys are unchanged. 728: SpecularOcclusionConstant and SpecularOcclusionStrength, also key-neutral.
  // 752: the OpenPBR inputs BsdfModel, SpecularWeight, SpecularColor, SpecularIor and DiffuseRoughness, also key-neutral.
  // +8 on every material: the dirty bits grew from 64 to 128 (MaterialDirtyBits), which is not hashed.
  // 792: the OpenPBR coat inputs CoatWeight, CoatColor, CoatRoughness, CoatIor and CoatDarkening, also key-neutral.
  // 808: the OpenPBR fuzz inputs FuzzWeight, FuzzColor and FuzzRoughness, also key-neutral.
  // 864: CoatWeightTexture (an empty texture adds hash 0), CoatWeightTextureChannel, CoatRoughnessRampMin/Max, key-neutral.
  //   ThinFilmIor, also key-neutral, fills padding before the dirty bits, so the size stays 864.
  //   DielectricSpecularInNormalAlpha, also key-neutral, fills padding after DielectricSpecularDirectOnly.
  // Translucent 240: AnimatedNormalFlags and the six AnimatedNormal* values, key-neutral at their defaults.
  // Translucent 264: InScatterColor, ReflectionScale and ShoreFadeDepth (revision 2), also key-neutral.
  // Translucent 272: SparkleStrength and SparklePower (revision 3), also key-neutral.
  [[maybe_unused]] CheckMaterialKeyFields<sizeof(OpaqueMaterialData), 864> kOpaqueKeyFields;
  [[maybe_unused]] CheckMaterialKeyFields<sizeof(TranslucentMaterialData), 272> kTranslucentKeyFields;
  [[maybe_unused]] CheckMaterialKeyFields<sizeof(RayPortalMaterialData), 144> kPortalKeyFields;

} // namespace dxvk
