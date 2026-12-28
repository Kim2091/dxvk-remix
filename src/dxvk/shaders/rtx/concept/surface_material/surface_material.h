/*
* Copyright (c) 2022-2026, NVIDIA CORPORATION. All rights reserved.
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
#include "rtx/utility/shader_types.h"

#include "../../utility/shared_constants.h"

static const uint8_t opaqueLobeTypeDiffuseReflection = uint8_t(0u);
static const uint8_t opaqueLobeTypeSpecularReflection = uint8_t(1u);
static const uint8_t opaqueLobeTypeOpacityTransmission = uint8_t(2u);
static const uint8_t opaqueLobeTypeDiffuseTransmission = uint8_t(3u);
// The OpenPBR coat (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS): a glossy lobe, so it counts as specular.
static const uint8_t opaqueLobeTypeCoatReflection = uint8_t(4u);
// The OpenPBR fuzz (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS): a broad lobe, so it counts as diffuse
// (opaqueLobeTypeIsDiffuseReflection).
static const uint8_t opaqueLobeTypeFuzzReflection = uint8_t(5u);

// True for the lobes that go to the diffuse signal and are treated as diffuse reflection by the integrators, and its
// negation. Without layers they are macros for the plain comparisons the integrators used before the fuzz, so those
// kernels compile exactly as before (a function call inside || makes the compiler keep a temporary).
#if OPAQUE_MATERIAL_LAYERS
bool opaqueLobeTypeIsDiffuseReflection(uint8_t lobe)
{
  return lobe == opaqueLobeTypeDiffuseReflection || lobe == opaqueLobeTypeFuzzReflection;
}

bool opaqueLobeTypeIsNotDiffuseReflection(uint8_t lobe)
{
  return lobe != opaqueLobeTypeDiffuseReflection && lobe != opaqueLobeTypeFuzzReflection;
}
#else
#define opaqueLobeTypeIsDiffuseReflection(lobe) ((lobe) == opaqueLobeTypeDiffuseReflection)
#define opaqueLobeTypeIsNotDiffuseReflection(lobe) ((lobe) != opaqueLobeTypeDiffuseReflection)
#endif

static const uint8_t translucentLobeTypeSpecularReflection = uint8_t(0u);
static const uint8_t translucentLobeTypeSpecularTransmission = uint8_t(1u);

struct MemoryPolymorphicSurfaceMaterial
{
  // Note: Currently aligned nicely to 64 bytes, avoid changing the size of this structure. Note however since this is smaller
  // than a L1 cacheline the actual size doesn't matter as much, so it is not heavily packed as the cache hitrate will be low
  // and the random access nature does not facilitate much memory coalescing. Since this structure can fit in 64 bytes however
  // it is best not to be too wasteful as this will align to L2's 32 byte cachelines better.

  // Note: Keeping these as uint4 ensures 16 byte memory alignment, which is important for aligned vector loading.
  uvec4 data[4];

  bool isOpaque()
  {
    // Note: First two bits of data are reserved for common polymorphic type
    return (data[0].x & surfaceMaterialTypeMask) == surfaceMaterialTypeOpaque;
  }

  bool hasValidDisplacement() {
    return isOpaque() && (data[0].x & OPAQUE_SURFACE_MATERIAL_FLAG_HAS_DISPLACEMENT);
  }
};

struct OpaqueSurfaceMaterial
{
  // 0 - 3
  // bitmask of OPAQUE_SURFACE_MATERIAL_FLAG_* bits
  uint16_t flags;
  uint16_t samplerIndex;
  uint16_t albedoOpacityTextureIndex;
  uint16_t secondaryTextureIndex;

  // 4-7
  f16vec4 albedoOpacityConstant;

  // 8-11
  float16_t displaceIn;
  float16_t displaceOut;
  uint16_t heightTextureIndex;
  // note: thinFilmThicknessConstant should be between 0 and 1 
  float16_t thinFilmThicknessConstant;

  // For performance, we want to keep fields used in the visibility check in the first 32 bytes.
  // The fields below here are overridden to constant values in that code, so should be left at the end
  // If we add a new field that is used for visibility, it should go above this.
  // If it isn't used for visibility, it should go below and be overridden in opaqueSurfaceMaterialCreate().

  // 12-15
  uint16_t emissiveColorTextureIndex;
  uint16_t roughnessTextureIndex;
  uint16_t metallicTextureIndex;
  uint16_t normalTextureIndex;

  // 16-19
  f16vec3 emissiveColorConstant;
  float16_t emissiveIntensity;

  // 20-23
  float16_t roughnessConstant;
  float16_t metallicConstant;
  float16_t anisotropy;
  uint16_t tangentTextureIndex;

  // 24-25
  uint subsurfaceMaterialIndex;

  // 26
  uint16_t samplerFeedbackStamp;
  // Lower bound for roughness decoded from a smoothness map
  // (OPAQUE_SURFACE_MATERIAL_FLAG_ROUGHNESS_FROM_SMOOTHNESS).
  float16_t roughnessFloor;

  // 28-29
  uint dlssControlMask;

  // Todo: Fixed function blend state info here in the future (Actually this should go on a Legacy Material, or some sort of non-PBR Legacy Surface)

  // 30-31
  // OPAQUE_SURFACE_MATERIAL_FLAG_METALLIC_FROM_SPECULAR parameters, 4 bits each
  // (value / 15): [0:3] spec low, [4:7] spec high, [8:11] albedo luminance max
  // (gamma; 15 = no albedo gate), [12:15] metal strength.
  uint16_t specularMetalParams;
  // Specular colour as RGB565 (gamma). 0 = keep the albedo on metal texels.
  uint16_t specularMetalTint;

  bool hasValidDisplacement() {
    return flags & OPAQUE_SURFACE_MATERIAL_FLAG_HAS_DISPLACEMENT;
  }
};

struct TranslucentSurfaceMaterial
{
  // bitmask of TRANSLUCENT_SURFACE_MATERIAL_FLAG_* bits
  uint16_t flags;
  float16_t baseReflectivity;
  f16vec3 transmittanceColor;
  uint16_t samplerIndex;
  uint16_t transmittanceOrDiffuseTextureIndex;
  // encodes either the thin-walled thickness or the transmittance measurement distance
  // thin-walled thickness is represented as a negative number
  float16_t thicknessOrMeasurementDistance;
  uint16_t normalTextureIndex;
  uint16_t emissiveColorTextureIndex;
  float16_t emissiveIntensity;
  float16_t refractiveIndex;

  // 12-13: Source surface material index (21 bits).  Placed here (byte offset 24)
  // so the uint32_t is naturally 4-byte aligned — avoids Slang inserting padding
  // that would break reinterpret<> from the 64-byte MemoryPolymorphicSurfaceMaterial.
  uint32_t sourceSurfaceMaterialIndex;

  // 14-16
  f16vec3 emissiveColorConstant;

  // 17
  uint16_t samplerFeedbackStamp;

  // 18-24: per-material normal and animated-water values (remixapi_MaterialInfoTranslucentAnimatedNormalEXT). Each is
  // read only while its TRANSLUCENT_ANIMATED_NORMAL_FLAG_* bit is set in animatedNormalFlags, and is 0 otherwise.
  // The core material record keeps only bytes 0-35, so these are read only from the full record.
  // Scalars, not f16vec2: word 19 is not 4-byte aligned, and a vector there would make Slang insert padding.
  float16_t animatedNormalIntensity;
  float16_t animatedPrimaryNormalMotionU;
  float16_t animatedPrimaryNormalMotionV;
  float16_t animatedSecondaryNormalMotionU;
  float16_t animatedSecondaryNormalMotionV;
  float16_t animatedSecondaryNormalScale;
  uint16_t animatedNormalFlags;

  // 25-29: the medium's look (revision 2), each read only while its TRANSLUCENT_ANIMATED_NORMAL_FLAG_* bit is set in
  // animatedNormalFlags, and 0 otherwise: in-scatter colour (25-27), reflection scale (28), shore fade depth (29).
  float16_t inScatterColorR;
  float16_t inScatterColorG;
  float16_t inScatterColorB;
  float16_t reflectionScale;
  float16_t shoreFadeDepth;

  // 30-31: the sparkle of the rippled surface (revision 3), only while TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE is set.
  // The record is full now (32 words, MemoryPolymorphicSurfaceMaterial).
  float16_t sparkleStrength;
  float16_t sparklePower;
};

struct RayPortalSurfaceMaterial
{
  uint16_t flags;
  uint16_t rayPortalIndex;

  uint16_t maskTextureIndex;
  uint16_t maskTextureIndex2;

  float16_t rotationSpeed;
  float16_t emissiveIntensity;

  uint16_t samplerIndex;
  uint16_t samplerIndex2;

  // padding (to keep size matching with MemoryPolymorphicSurfaceMaterial)
  uint16_t data[24];

};

struct SubsurfaceMaterial
{
  uint16_t flags;

  uint16_t subsurfaceTransmittanceTextureIndex;
  uint16_t subsurfaceThicknessTextureIndex;
  uint16_t subsurfaceSingleScatteringAlbedoTextureIndex;

  float16_t volumetricAnisotropy;
  f16vec3 volumetricAttenuationCoefficient;
  float16_t measurementDistance;
  f16vec3 singleScatteringAlbedo;

  float16_t maxSampleRadius;

  // 13-15: valid when flags has SURFACE_MATERIAL_EXTENSION_FLAG_ALBEDO_TINT
  f16vec3 albedoTint;

  // padding (to keep size matching with MemoryPolymorphicSurfaceMaterial)
  uint16_t data[16];
};

struct SubsurfaceMaterialInteraction
{
  uint32_t packedTransmittanceColor;
  float16_t measurementDistance;
  uint32_t packedSingleScatteringAlbedo;
  uint8_t volumetricAnisotropy;
  uint8_t maxSampleRadius;
};

struct OpaqueSurfaceMaterialInteraction
{
  vec3 shadingNormal;
  float opacity;
  vec3 albedo;
  float normalDetail; // 1.0 - dot(shadingNormal, interpolatedNormal)
  vec3 baseReflectivity;
  // Note: These roughness values are non-perceptual roughness.
  float isotropicRoughness;
  vec2 anisotropicRoughness;
  // Note: fp16 may not be sufficient here for high radiance values, potentially change if clamping
  vec3 emissiveRadiance;
  SubsurfaceMaterialInteraction subsurfaceMaterialInteraction;
  // Note: A value of 0 in the thin film thickness indicates the thin film is disabled.
  float thinFilmThickness;
  uint32_t dlssControlMask;
  uint8_t flags;
  // The OpenPBR base diffuse roughness (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR), 0 otherwise. 8-bit precision.
  float diffuseRoughness;
#if OPAQUE_MATERIAL_LAYERS
  // The OpenPBR coat (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS), 0 otherwise: words 2-3 and 4-5 of the
  // BSDF entry (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT), with the pixel's coat weight in the low byte. opaqueCoatCreate
  // decodes them.
  uint32_t coatData0;
  uint32_t coatData1;
  // The OpenPBR fuzz (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS), 0 otherwise: words 6-7 of the BSDF
  // entry as they are (weight, colour R, G, B; SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ). The fuzz roughness is the high
  // byte of coatData1. opaqueFuzzCreate decodes them.
  uint32_t fuzzData;
  // Words 10-11 of the BSDF entry as they are (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS), 0 otherwise:
  // the metal tint R, G, B (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_METAL_TINT) and the thin-film IOR byte
  // (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_THIN_FILM_IOR, 0 = the default).
  uint32_t metalTintData;
  // The pixel's metalness for the F82 metal tint (8-bit precision), 0 without a metal tint, which turns the tint off.
  float metalness;
#endif
};

struct DecalMaterialInteraction
{
  vec3 shadingNormal;
  vec3 albedo;
  vec3 baseReflectivity;
  vec3 emissiveRadiance;
  float opacity;
  float roughness;
  float anisotropy;
};

struct MemoryDecalMaterialInteraction
{
  uint4 packed;
  f16vec3 emissiveRadiance;
};

struct TranslucentSurfaceMaterialInteraction
{
  vec3 shadingNormal;
  float normalDetail; // 1.0 - dot(shadingNormal, interpolatedNormal)

  float baseReflectivity;
  // Multiplies the Fresnel reflectance seen from outside the medium (TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE,
  // times the shore fade). 1 for a material without it.
  float reflectionScale;
  float refractiveIndex;
  vec3 transmittanceColor;
  vec3 emissiveRadiance;

  // diffuse layer parameters, only valid if TRANSLUCENT_SURFACE_MATERIAL_FLAG_USE_ALBEDO_LAYER is set in flags
  vec3 diffuseColor;
  float diffuseOpacity;

  // Note: Source values only used for serialization purposes.
  // Note: Used as much of a translucent material is constant and typically reading from the material even
  // if it requires an indirection should be better than reading/writing more data to per-pixel buffers. Additionally the
  // lack of the original values such as the transmittance measurement distance and color make it hard to send this compactly
  // without otherwise having to upload those to the Translucent Surface Material (could be done if needed though).
  uint sourceSurfaceMaterialIndex;
  // Note: Raw (gamma encoded) emissive color packed in R5G6B5 needed for more tight packing, not ideal as this carries live state
  // across other code but this is an easy way to get the required info.
  uint16_t sourcePackedGammaEmissiveColor;

  // encodes either the thin-walled thickness or the transmittance measurement distance
  // thin-walled thickness is represented as a negative number
  float thicknessOrMeasurementDistance;

  uint8_t flags;

  bool isAnimatedWater;
};

struct RayPortalSurfaceMaterialInteraction
{
  vec4 mask;

  uint8_t rayPortalIndex;
  uint8_t isInsidePortal;
};

// Note: GBuffer-specific serialization data, not as tightly packed as it could be but done in this manner to share
// data with other passes (NRD, RTXDI, etc) and reuse that data for deserialization to not duplicate information. Some
// of these values may not be populated depending on the material and will instead be set to the desired special output
// value to indicate non-presence to subsequent passes. Additionally some of this data is assumed to be packed later
// by the gbuffer helper functions just to avoid code duplication (not ideal but we probably need a better way to do this).
struct GBufferMemoryPolymorphicSurfaceMaterialInteraction
{
  f16vec3 worldShadingNormal;
  float16_t perceptualRoughness;
  f16vec3 albedo;
  f16vec3 baseReflectivity;

  uint data0;
  uint data1;
};

struct PolymorphicSurfaceMaterialInteraction
{
  vec3 shadingNormal;
  vec3 emissiveRadiance;
  vec3 vdata0;
  vec3 vdata1;

  float fdata0;
  float fdata1;
  float fdata2;
  float fdata3;
  float fdata4;
  float fdata5;

  uint idata0;
  uint16_t idata1;

  uint32_t i32data0;
  uint32_t i32data1;
#if OPAQUE_MATERIAL_LAYERS
  // Opaque: the OpenPBR coat words (coatData0 is in idata0).
  uint32_t i32data2;
  // Opaque: the OpenPBR fuzz words (fuzzData).
  uint32_t i32data3;
  // Opaque: the metal tint and thin-film IOR words (metalTintData).
  uint32_t i32data4;
#endif
  uint32_t dlssControlMask;

  uint8_t bdata0;
  uint8_t bdata1;
  uint8_t bdata2;
#if OPAQUE_MATERIAL_LAYERS
  // Opaque: the metalness for the metal tint, unorm8 (metalness).
  uint8_t bdata3;
#endif

  uint8_t type;

  uint8_t isAnimatedWater;
};
