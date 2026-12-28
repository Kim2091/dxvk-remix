/*
* Copyright (c) 2021-2026, NVIDIA CORPORATION. All rights reserved.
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

#include <bitset>
#include <string_view>

#include "../../lssusd/mdl_helpers.h"

#include "../../lssusd/usd_include_begin.h"
#include <pxr/base/vt/value.h>
#include <pxr/usd/usd/tokens.h>
#include <pxr/usd/usd/prim.h>
#include "../../lssusd/usd_include_end.h"

// Note: These material ranges and defaults should be kept in sync with the MDL ranges to prevent mismatching between how data is clamped.

// clang-format off
#define LIST_OPAQUE_MATERIAL_TEXTURES(X) \
  /*Parameter Name,                          USD Token String,                     Type,       UNUSED...   Default Value */ \
  X(AlbedoOpacityTexture,                    diffuse_texture,                      TextureRef, void, void, {}) \
  X(NormalTexture,                           normalmap_texture,                    TextureRef, void, void, {}) \
  X(TangentTexture,                          tangent_texture,                      TextureRef, void, void, {}) \
  X(HeightTexture,                           height_texture,                       TextureRef, void, void, {}) \
  X(RoughnessTexture,                        reflectionroughness_texture,          TextureRef, void, void, {}) \
  X(MetallicTexture,                         metallic_texture,                     TextureRef, void, void, {}) \
  X(EmissiveColorTexture,                    emissive_mask_texture,                TextureRef, void, void, {}) \
  X(SubsurfaceTransmittanceTexture,          subsurface_transmittance_texture,     TextureRef, void, void, {}) \
  X(SubsurfaceThicknessTexture,              subsurface_thickness_texture,         TextureRef, void, void, {}) \
  X(SubsurfaceSingleScatteringAlbedoTexture, subsurface_single_scattering_texture, TextureRef, void, void, {}) \
  X(SubsurfaceRadiusTexture,                 subsurface_radius_texture,            TextureRef, void, void, {}) \
  X(SecondaryTexture,                        secondary_texture,                    TextureRef, void, void, {}) \
  /* OpenPBR coat_weight map: multiplies the coat weight (a channel of it, CoatWeightTextureChannel). */ \
  X(CoatWeightTexture,                       clear_coat_weight_texture,            TextureRef, void, void, {})


#define LIST_OPAQUE_MATERIAL_CONSTANTS(X) \
  /*Parameter Name,                   USD Token String,                       Type,           Min Value,                  Max Value,                 Default Value */ \
  X(AnisotropyConstant,               anisotropy,                             float,          0.f,                        1.f,                       0.f) \
  /* Note: Maximum clamped to float 16 max due to GPU encoding requirements. */ \
  X(EmissiveIntensity,                emissive_intensity,                     float,          0.f,                        65504.0f,                  40.f) \
  X(AlbedoConstant,                   diffuse_color_constant,                 Vector3,        Vector3(0.f),               Vector3(1.f),              Vector3(0.2f, 0.2f, 0.2f)) \
  X(OpacityConstant,                  opacity_constant,                       float,          0.f,                        1.f,                       1.f) \
  X(RoughnessConstant,                reflection_roughness_constant,          float,          0.f,                        1.f,                       .5f) \
  X(MetallicConstant,                 metallic_constant,                      float,          0.f,                        1.f,                       0.f) \
  X(EmissiveColorConstant,            emissive_color_constant,                Vector3,        Vector3(0.f),               Vector3(1.f),              Vector3(1.0f, 0.1f, 0.1f)) \
  X(EnableEmission,                   enable_emission,                        bool,           false,                      true,                      false) \
  /* Animates only the emissive texture with the sprite sheet; the other textures keep the whole UV range. */ \
  X(EnableEmissionAnimatedOnly,       enable_emission_animated_only,          bool,           false,                      true,                      false) \
  X(SkyLitParticle,                   sky_lit_particle,                       bool,           false,                      true,                      false) \
  X(SpriteSheetRows,                  sprite_sheet_rows,                      uint8_t,        0,                          255,                       0) \
  X(SpriteSheetCols,                  sprite_sheet_cols,                      uint8_t,        0,                          255,                       0) \
  X(SpriteSheetFPS,                   sprite_sheet_fps,                       uint8_t,        0,                          255,                       0) \
  X(EnableThinFilm,                   enable_thin_film,                       bool,           false,                      true,                      false) \
  X(AlphaIsThinFilmThickness,         thin_film_thickness_from_albedo_alpha,  bool,           false,                      true,                      false) \
  /* Note: Thickness cannot be 0 so should be kept above this minimum small value (though in practice it'll likely be   */ \
  /* quantized to 0 with values this small anyways, but it's good to be careful about it for potential future changes). */ \
  /* Note: Max thickness constant be less than the float 16 max due to float 16 usage on the GPU.                       */ \
  X(ThinFilmThicknessConstant,        thin_film_thickness_constant,           float,          .001f,                      OPAQUE_SURFACE_MATERIAL_THIN_FILM_MAX_THICKNESS, 200.f) \
  X(UseLegacyAlphaState,              use_legacy_alpha_state,                 bool,           false,                      true,                      true) \
  X(BlendEnabled,                     blend_enabled,                          bool,           false,                      true,                      false) \
  X(BlendType,                        blend_type,                             BlendType,      BlendType::kMinValue,       BlendType::kMaxValue,      BlendType::kAlpha) \
  X(InvertedBlend,                    inverted_blend,                         bool,           false,                      true,                      false) \
  X(AlphaTestType,                    alpha_test_type,                        AlphaTestType,  AlphaTestType::kMinValue,   AlphaTestType::kMaxValue,  AlphaTestType::kAlways) \
  X(AlphaTestReferenceValue,          alpha_test_reference_value,             uint8_t,        0,                          255,                       0) \
  /* Note: Maximum clamped to float 16 max due to GPU encoding requirements. */ \
  X(DisplaceIn,                       displace_in,                            float,          0.f,                        65504.0f,                  0.05f) \
  X(DisplaceOut,                      displace_out,                           float,          0.f,                        65504.0f,                  0.0f) \
  X(SubsurfaceTransmittanceColor,     subsurface_transmittance_color,         Vector3,        Vector3(0.f),               Vector3(1.f),              Vector3(0.5f, 0.5f, 0.5f)) \
  X(SubsurfaceMeasurementDistance,    subsurface_measurement_distance,        float,          0.f,                        65504.0f,                  0.f) \
  X(SubsurfaceSingleScatteringAlbedo, subsurface_single_scattering_albedo,    Vector3,        Vector3(0.f),               Vector3(1.f),              Vector3(0.5f, 0.5f, 0.5f)) \
  X(SubsurfaceVolumetricAnisotropy,   subsurface_volumetric_anisotropy,       float,          -1.f,                       1.f,                       0.f) \
  X(SubsurfaceDiffusionProfile,       subsurface_diffusion_profile,           bool,           false,                      true,                      false) \
  X(SubsurfaceRadius,                 subsurface_radius,                      Vector3,        Vector3(0.f),               Vector3(65504.f),          Vector3(0.5f, 0.5f, 0.5f)) \
  X(SubsurfaceRadiusScale,            subsurface_radius_scale,                float,          0.f,                        65504.0f,                  1.f) \
  X(SubsurfaceMaxSampleRadius,        subsurface_max_sample_radius,           float,          0.f,                        65504.0f,                  16.f) \
  /* Sampler State */ \
  X(FilterMode,                       filter_mode,                            uint8_t,        lss::Mdl::Filter::Nearest,  lss::Mdl::Filter::Linear,  lss::Mdl::Filter::Linear)  \
  X(WrapModeU,                        wrap_mode_u,                            uint8_t,        lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat) \
  X(WrapModeV,                        wrap_mode_v,                            uint8_t,        lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat) \
  X(EnableDLSSControlMask,            enable_dlss_control_mask,               bool,           false,                      true,                       true) \
  X(DLSSControlMaskIntensity,         dlss_control_mask_intensity,            float,          0.f,                        1.f,                        1.f) \
  X(DLSSControlMaskToneStrength,      dlss_control_mask_tone_strength,        float,          0.f,                        1.f,                        0.3f) \
  X(DLSSControlMaskStructuralStrength, dlss_control_mask_structural_strength, float,          0.f,                        1.f,                        0.7f) \
  /* Specular/gloss source maps (remixapi_MaterialInfoOpaqueSpecGlossEXT). RoughnessEncoding is a HostTextureEncoding       */ \
  /* used when the roughness texture carries none. SpecularMetalParams = (spec low, spec high, albedo luminance max).       */ \
  X(RoughnessEncoding,                roughness_encoding,                     uint8_t,        0,                          3,                          0) \
  X(SpecularMetalStrength,            specular_metal_strength,                float,          0.f,                        1.f,                        0.f) \
  X(SpecularMetalParams,              specular_metal_params,                  Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(0.35f, 0.65f, 1.f)) \
  X(SpecularMetalTint,                specular_metal_tint,                    Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(0.f)) \
  /* Gamma-space RGB multiplier on the sampled albedo texture (remixapi_MaterialInfoOpaqueAlbedoTintEXT). */ \
  X(AlbedoTint,                       albedo_tint,                            Vector3,        Vector3(0.f),               Vector3(16.f),              Vector3(1.f)) \
  /* Dielectric F0, linear RGB (remixapi_MaterialInfoDielectricSpecularEXT). 0 = the standard 0.04. */ \
  X(DielectricSpecular,               dielectric_specular,                    Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(0.f)) \
  /* The dielectric F0 lights highlights only (REMIXAPI_DIELECTRIC_SPECULAR_FLAG_DIRECT_ONLY). */ \
  X(DielectricSpecularDirectOnly,     dielectric_specular_direct_only,        bool,           false,                      true,                       false) \
  /* The dielectric F0 is multiplied by the normal texture's alpha (..._FLAG_LEVEL_IN_NORMAL_ALPHA). */ \
  X(DielectricSpecularInNormalAlpha,  dielectric_specular_in_normal_alpha,    bool,           false,                      true,                       false) \
  /* Specular occlusion (remixapi_MaterialInfoSpecularOcclusionEXT, rtx.specularOcclusion.enable): the share of open */ \
  /* directions above the surface (1 = none occluded) and how strongly it applies. 1 and 1 = no occlusion.            */ \
  X(SpecularOcclusionConstant,        specular_occlusion_constant,            float,          0.f,                        1.f,                        1.f) \
  X(SpecularOcclusionStrength,        specular_occlusion_strength,            float,          0.f,                        1.f,                        1.f) \
  /* OpenPBR inputs (remixapi_MaterialInfoOpenPbrEXT, rtx.opaqueMaterial.energyConservingBsdf.mode). BsdfModel 1 opts   */ \
  /* the material in to the energy-conserving BSDF. The others apply only where that BSDF shades the material: the     */ \
  /* dielectric F0 becomes specular_weight * specular_color * ((ior - 1) / (ior + 1))^2, and base_diffuse_roughness is */ \
  /* the EON diffuse roughness (0 = Lambert). The defaults are the legacy look (F0 0.04).                               */ \
  X(BsdfModel,                        bsdf_model,                             int,            0,                          1,                          0) \
  X(SpecularWeight,                   specular_weight,                        float,          0.f,                        1.f,                        1.f) \
  X(SpecularColor,                    specular_color,                         Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(1.f)) \
  X(SpecularIor,                      specular_ior,                           float,          1.f,                        3.f,                        1.5f) \
  X(DiffuseRoughness,                 base_diffuse_roughness,                 float,          0.f,                        1.f,                        0.f) \
  /* OpenPBR coat (documentation/EnergyConservingBsdf.md, "Coat"): a clear dielectric layer over the base, applied   */ \
  /* where the energy-conserving BSDF shades the material. coat_weight 0 (the default) is no coat. Roughness is       */ \
  /* perceptual; coat_color tints the base seen through the coat; coat_darkening scales the darkening of the base.    */ \
  X(CoatWeight,                       clear_coat_weight,                      float,          0.f,                        1.f,                        0.f) \
  X(CoatColor,                        clear_coat_color,                       Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(1.f)) \
  X(CoatRoughness,                    clear_coat_roughness,                   float,          0.f,                        1.f,                        0.f) \
  X(CoatIor,                          clear_coat_ior,                         float,          1.f,                        3.f,                        1.6f) \
  X(CoatDarkening,                    clear_coat_darkening,                   float,          0.f,                        1.f,                        1.f) \
  /* OpenPBR fuzz (documentation/EnergyConservingBsdf.md, "Fuzz"): a sheen layer of fibres over the coat and base,       */ \
  /* for cloth, velvet and dust, applied where the energy-conserving BSDF shades the material. fuzz_weight 0 (the        */ \
  /* default) is no fuzz. fuzz_color is linear.                                                                          */ \
  X(FuzzWeight,                       fuzz_weight,                            float,          0.f,                        1.f,                        0.f) \
  X(FuzzColor,                        fuzz_color,                             Vector3,        Vector3(0.f),               Vector3(1.f),               Vector3(1.f)) \
  X(FuzzRoughness,                    fuzz_roughness,                         float,          0.f,                        1.f,                        0.5f) \
  /* Coat weight sources (documentation/EnergyConservingBsdf.md, "Coat weight sources"): the channel (0-3, R G B A) of */ \
  /* CoatWeightTexture, and a base roughness ramp: the coat is full at and below the min, none at and above the max,     */ \
  /* smooth in between (perceptual roughness of the base texel). min >= max (the default 0, 0) is no ramp.               */ \
  X(CoatWeightTextureChannel,         clear_coat_weight_texture_channel,      uint8_t,        0,                          3,                          0) \
  X(CoatRoughnessRampMin,             clear_coat_roughness_ramp_min,          float,          0.f,                        1.f,                        0.f) \
  X(CoatRoughnessRampMax,             clear_coat_roughness_ramp_max,          float,          0.f,                        1.f,                        0.f) \
  /* The OpenPBR thin film's IOR (documentation/EnergyConservingBsdf.md, "Thin film"). */ \
  X(ThinFilmIor,                      thin_film_ior,                          float,          1.f,                        3.f,                        1.5f)

#define LIST_OPAQUE_MATERIAL_PARAMS(X)\
  LIST_OPAQUE_MATERIAL_TEXTURES(X) \
  LIST_OPAQUE_MATERIAL_CONSTANTS(X)


#define LIST_TRANSLUCENT_MATERIAL_TEXTURES(X) \
  /*Parameter Name,       USD Token String,       Type,       UNUSED...   Default Value */ \
  X(NormalTexture,        normalmap_texture,      TextureRef, void, void, {}) \
  X(TransmittanceTexture, transmittance_texture,  TextureRef, void, void, {}) \
  X(EmissiveColorTexture, emissive_mask_texture,  TextureRef, void, void, {})

#define LIST_TRANSLUCENT_MATERIAL_CONSTANTS(X) \
  /* Note: IoR values less than 1 are physically impossible for typical translucent materials. */ \
  /* Note: 3 chosen due to virtually no physical materials having an IoR greater to this, and because this */ \
  /* is currently the maximum IoR value the GPU supports encoding of as well.                              */ \
  /*Parameter Name,                   USD Token String,                   Type,     Min Value,                  Max Value,                 Default Value */ \
  X(RefractiveIndex,                  ior_constant,                       float,    1.f,                        3.f,                       1.3f) \
  X(TransmittanceColor,               transmittance_color,                Vector3,  Vector3(0.f),               Vector3(1.f),              Vector3(0.97f, 0.97f, 0.97f)) \
  X(TransmittanceMeasurementDistance, transmittance_measurement_distance, float,    .001f,                      65504.0f,                  1.f) \
  X(EnableEmission,                   enable_emission,                    bool,     false,                      true,                      false) \
  X(EnableEmissionAnimatedOnly,       enable_emission_animated_only,      bool,     false,                      true,                      false) \
  /* Note: Maximum clamped to float 16 max due to GPU encoding requirements. */ \
  X(EmissiveIntensity,                emissive_intensity,                 float,    0.f,                        65504.0f,                  40.f) \
  X(EmissiveColorConstant,            emissive_color_constant,            Vector3,  Vector3(0.f),               Vector3(1.f),              Vector3(1.0f, 0.1f, 0.1f)) \
  X(SpriteSheetRows,                  sprite_sheet_rows,                  uint8_t,  0,                          255,                       0) \
  X(SpriteSheetCols,                  sprite_sheet_cols,                  uint8_t,  0,                          255,                       0) \
  X(SpriteSheetFPS,                   sprite_sheet_fps,                   uint8_t,  0,                          255,                       0) \
  X(EnableThinWalled,                 thin_walled,                        bool,     false,                      true,                      false) \
  /* Note: 0.001 to be safe around the minimum of float16 values, as well as due to the fact that we cut off */ \
  /* 2 bits of the value in some cases.                                                                      */ \
  /* Note: Maximum clamped to float 16 max due to GPU encoding requirements. */ \
  X(ThinWallThickness,                thin_wall_thickness,                float,    .001f,                      65504.0f,                  .001f) \
  X(EnableDiffuseLayer,               use_diffuse_layer,                  bool,     false,                      true,                      false) \
  /* Sampler State */ \
  X(FilterMode,                       filter_mode,                        uint8_t,  lss::Mdl::Filter::Nearest,  lss::Mdl::Filter::Linear,  lss::Mdl::Filter::Linear)  \
  X(WrapModeU,                        wrap_mode_u,                        uint8_t,  lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat) \
  X(WrapModeV,                        wrap_mode_v,                        uint8_t,  lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat) \
  /* Per-material normal and animated-water values (remixapi_MaterialInfoTranslucentAnimatedNormalEXT). Each applies  */ \
  /* only while its TRANSLUCENT_ANIMATED_NORMAL_FLAG_* bit is set in AnimatedNormalFlags, and replaces the global       */ \
  /* rtx.translucentMaterial setting. With no bit set (the default) the material uses the global settings.            */ \
  X(AnimatedNormalFlags,              animated_normal_flags,              uint8_t,  0,                          127,                       0) \
  X(AnimatedNormalIntensity,          animated_normal_intensity,          float,    0.f,                        16.f,                      1.f) \
  X(AnimatedNormalPrimaryMotionU,     animated_normal_primary_motion_u,   float,    -16.f,                      16.f,                      0.f) \
  X(AnimatedNormalPrimaryMotionV,     animated_normal_primary_motion_v,   float,    -16.f,                      16.f,                      0.f) \
  X(AnimatedNormalSecondaryMotionU,   animated_normal_secondary_motion_u, float,    -16.f,                      16.f,                      0.f) \
  X(AnimatedNormalSecondaryMotionV,   animated_normal_secondary_motion_v, float,    -16.f,                      16.f,                      0.f) \
  X(AnimatedNormalSecondaryScale,     animated_normal_secondary_scale,    float,    1.f / 64.f,                 64.f,                      1.f) \
  /* Revision 2: the thick medium's look, each only while its AnimatedNormalFlags bit is set (IN_SCATTER,              */ \
  /* REFLECTION_SCALE, SHORE_FADE). No global setting is replaced; with the bit clear the material looks as before.    */ \
  X(InScatterColor,                   in_scatter_color,                   Vector3,  Vector3(0.f),               Vector3(64.f),             Vector3(0.f)) \
  X(ReflectionScale,                  reflection_scale,                   float,    0.f,                        64.f,                      1.f) \
  X(ShoreFadeDepth,                   shore_fade_depth,                   float,    0.f,                        65504.0f,                  0.f) \
  /* Revision 3: the sparkle of the rippled surface, only while the SPARKLE bit is set.                                */ \
  X(SparkleStrength,                  sparkle_strength,                   float,    0.f,                        64.f,                      0.f) \
  X(SparklePower,                     sparkle_power,                      float,    1.f,                        65504.0f,                  1.f)

#define LIST_TRANSLUCENT_MATERIAL_PARAMS(X)\
  LIST_TRANSLUCENT_MATERIAL_TEXTURES(X) \
  LIST_TRANSLUCENT_MATERIAL_CONSTANTS(X)


#define LIST_PORTAL_MATERIAL_TEXTURES(X) \
  /*Parameter Name, USD Token String,       Type,       UNUSED...   Default Value */ \
  X(MaskTexture,    emissive_mask_texture,  TextureRef, void, void, {}) \
  X(MaskTexture2,   unused_in_usd_so_dont,  TextureRef, void, void, {})

#define LIST_PORTAL_MATERIAL_CONSTANTS(X) \
  /*Parameter Name,     USD Token String,   Type,     Min Value,                  Max Value,                 Default Value */ \
  X(RayPortalIndex,     portal_index,       uint8_t,  0,                          255,                       0) \
  X(SpriteSheetRows,    sprite_sheet_rows,  uint8_t,  0,                          255,                       0) \
  X(SpriteSheetCols,    sprite_sheet_cols,  uint8_t,  0,                          255,                       0) \
  X(SpriteSheetFPS,     sprite_sheet_fps,   uint8_t,  0,                          255,                       0) \
  X(RotationSpeed,      rotation_speed,     float,    0.f,                        65504.0f,                  0.f) \
  X(EnableEmission,     enable_emission,    bool,     false,                      true,                      false) \
  X(EmissiveIntensity,  emissive_intensity, float,    0.f,                        65504.0f,                  40.f) \
    /* Sampler State */ \
  X(FilterMode,         filter_mode,        uint8_t,  lss::Mdl::Filter::Nearest,  lss::Mdl::Filter::Linear,  lss::Mdl::Filter::Linear) \
  X(WrapModeU,          wrap_mode_u,        uint8_t,  lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat) \
  X(WrapModeV,          wrap_mode_v,        uint8_t,  lss::Mdl::WrapMode::Clamp,  lss::Mdl::WrapMode::Clip,  lss::Mdl::WrapMode::Repeat)


#define LIST_PORTAL_MATERIAL_PARAMS(X)\
  LIST_PORTAL_MATERIAL_TEXTURES(X) \
  LIST_PORTAL_MATERIAL_CONSTANTS(X)
// clang-format on

#define WRITE_CTOR_ARGS(name, usd_attr, type, minVal, maxVal, defaultVal) \
      const type& name,

#define WRITE_CTOR_INIT(name, usd_attr, type, minVal, maxVal, defaultVal) \
      m_##name{name},

#define WRITE_CONSTANT_MEMBER_FUNC(name, usd_attr, type, minVal, maxVal, defaultVal) \
      type& get##name() { return m_##name; } \
      const type& get##name() const { return m_##name; } \
      void set##name(const type value) { m_##name = value; m_dirty.set(DirtyFlags::k_##name); sanitizeData(); updateCachedHash(); } \
      static pxr::TfToken get##name##Token() { return pxr::TfToken("inputs:"#usd_attr); }

#define WRITE_TEXTURE_MEMBER_FUNC(name, usd_attr, type, minVal, maxVal, defaultVal) \
      type& get##name() { return m_##name; } \
      const type& get##name() const { return m_##name; } \
      void set##name(const type value) { m_##name = value; m_dirty.set(DirtyFlags::k_##name); sanitizeData(); updateCachedHash(); } \
      static pxr::TfToken get##name##Token() { return pxr::TfToken("inputs:"#usd_attr); }

#define WRITE_CONSTANT_DESERIALIZER(name, usd_attr, type, minVal, maxVal, defaultVal) \
      if(shader.HasAttribute(get##name##Token())) { \
        static_assert(uint64_t(DirtyFlags::k_##name) < kMaxMaterialParameters); \
        target.m_dirty.set(DirtyFlags::k_##name); \
        pxr::VtValue val; \
        shader.GetAttribute(get##name##Token()).Get(&val); \
        if(!val.IsEmpty()) \
          target.m_##name = val.UncheckedGet<type>(); \
      }

#define WRITE_TEXTURE_DESERIALIZER(name, usd_attr, type, minVal, maxVal, defaultVal) \
      if(shader.HasAttribute(get##name##Token())) { \
        static_assert(uint64_t(DirtyFlags::k_##name) < kMaxMaterialParameters); \
        target.m_dirty.set(DirtyFlags::k_##name); \
        target.m_##name = TextureRef(getTexture(shader, get##name##Token())); \
      }

#define WRITE_PARAMETER_MERGE(name, usd_attr, type, minVal, maxVal, defaultVal) \
      if(!m_dirty.test(DirtyFlags::k_##name)) { \
        m_##name = input.m_##name; \
      }

#define WRITE_CONSTANT_RANGES(name, usd_attr, type, minVal, maxVal, defaultVal) \
      type Min##name = minVal; \
      type Max##name = maxVal;

#define WRITE_CONSTANT_SANITIZATION(name, usd_attr, type, minVal, maxVal, defaultVal) \
      m_##name = clamp(m_##name, ranges.Min##name, ranges.Max##name);

#define WRITE_TEXTURE_HASH(name, usd_attr, type, minVal, maxVal, defaultVal) \
      h += m_##name.getImageHash();

// Constants added after material keys were published fold in only when they differ from their default, so the keys of
// materials that do not use them stay the same (see rtx_asset_resolver.cpp).
constexpr bool isKeyNeutralAtDefault(std::string_view name) {
  return name == "DielectricSpecular" || name == "DielectricSpecularDirectOnly" || name == "DielectricSpecularInNormalAlpha" ||
         name == "SpecularOcclusionConstant" || name == "SpecularOcclusionStrength" ||
         name == "BsdfModel" || name == "SpecularWeight" || name == "SpecularColor" || name == "SpecularIor" ||
         name == "DiffuseRoughness" || name == "CoatWeight" || name == "CoatColor" || name == "CoatRoughness" ||
         name == "CoatIor" || name == "CoatDarkening" || name == "FuzzWeight" || name == "FuzzColor" ||
         name == "FuzzRoughness" || name == "CoatWeightTextureChannel" || name == "CoatRoughnessRampMin" ||
         name == "CoatRoughnessRampMax" || name == "ThinFilmIor" || name == "AnimatedNormalFlags" ||
         name == "AnimatedNormalIntensity" || name == "AnimatedNormalPrimaryMotionU" ||
         name == "AnimatedNormalPrimaryMotionV" || name == "AnimatedNormalSecondaryMotionU" ||
         name == "AnimatedNormalSecondaryMotionV" || name == "AnimatedNormalSecondaryScale" ||
         name == "InScatterColor" || name == "ReflectionScale" || name == "ShoreFadeDepth" ||
         name == "SparkleStrength" || name == "SparklePower";
}

#define WRITE_CONSTANT_HASH(name, usd_attr, type, minVal, maxVal, defaultVal) \
      if (!(isKeyNeutralAtDefault(#name) && m_##name == type(defaultVal))) { \
        h = XXH64(&m_##name, sizeof(m_##name), h); \
      }

#define WRITE_PARAMETER_MEMBERS(name, usd_attr, type, minVal, maxVal, defaultVal) \
      type m_##name = defaultVal;

#define WRITE_DIRTY_FLAGS(name, usd_attr, type, minVal, maxVal, defaultVal) \
      k_##name,


// The parameters a material sets explicitly (USD attributes present, setters called), one bit per parameter. The opaque
// material has more than 64 parameters, so this is wider than a Flags<> word.
constexpr size_t kMaxMaterialParameters = 128;
struct MaterialDirtyBits {
  MaterialDirtyBits(uint64_t initial = 0) : m_bits(initial) { }
  template<typename E> void set(E flag) { m_bits.set(size_t(flag)); }
  template<typename E> bool test(E flag) const { return m_bits.test(size_t(flag)); }
private:
  std::bitset<kMaxMaterialParameters> m_bits;
};

#define REMIX_MATERIAL(name, X_CONSTANTS, X_TEXTURES, X_PARAMS)                                      \
struct name##Data {                                                                                  \
  /* Instantiates a material with all parameters set to default values */                            \
  name##Data() = default;                                                                            \
  /* Instantiates a material, must explicitly set all parameters */                                  \
  name##Data(                                                                                        \
    X_PARAMS(WRITE_CTOR_ARGS)                                                                        \
    uint64_t dirtyFlags = 0                                                                          \
  )                                                                                                  \
    : X_PARAMS(WRITE_CTOR_INIT)                                                                      \
    m_dirty {dirtyFlags}                                                                             \
  {                                                                                                  \
    sanitizeData();                                                                                  \
    /* Note: Called after data is sanitized to have the hashed value reflect the adjusted values. */ \
    updateCachedHash();                                                                              \
  }                                                                                                  \
                                                                                                     \
  X_CONSTANTS(WRITE_CONSTANT_MEMBER_FUNC)                                                            \
  X_TEXTURES(WRITE_TEXTURE_MEMBER_FUNC)                                                              \
                                                                                                     \
  template<typename F>                                                                               \
  static name##Data deserialize(const F& getTexture, const pxr::UsdPrim& shader) {                   \
    name##Data target;                                                                               \
    X_CONSTANTS(WRITE_CONSTANT_DESERIALIZER)                                                         \
    X_TEXTURES(WRITE_TEXTURE_DESERIALIZER)                                                           \
    target.sanitizeData();                                                                           \
    /* Note: Called after data is sanitized to have the hashed value reflect the adjusted values. */ \
    target.updateCachedHash();                                                                       \
    return target;                                                                                   \
  }                                                                                                  \
                                                                                                     \
  void merge(const name##Data& input)  {                                                             \
    X_PARAMS(WRITE_PARAMETER_MERGE)                                                                  \
    updateCachedHash();                                                                              \
  }                                                                                                  \
                                                                                                     \
  const XXH64_hash_t getHash() const {                                                               \
    return m_cachedHash;                                                                             \
  }                                                                                                  \
                                                                                                     \
  void setSamplerOverride(const Rc<DxvkSampler>& sampler) {                                          \
    m_samplerOverride = sampler;                                                                     \
  }                                                                                                  \
                                                                                                     \
  const Rc<DxvkSampler>& getSamplerOverride() const {                                                \
    return m_samplerOverride;                                                                        \
  }                                                                                                  \
                                                                                                     \
  void setIgnoreAlphaChannel(const bool ignoreAlphaChannel) {                                        \
    m_ignoreAlphaChannelOverride = ignoreAlphaChannel;                                               \
  }                                                                                                  \
                                                                                                     \
  const bool getIgnoreAlphaChannel() const {                                                         \
    return m_ignoreAlphaChannelOverride;                                                             \
  }                                                                                                  \
                                                                                                     \
private:                                                                                             \
                                                                                                     \
  struct Ranges {                                                                                    \
    X_CONSTANTS(WRITE_CONSTANT_RANGES)                                                               \
  };                                                                                                 \
                                                                                                     \
  /* Note: Ensures the data falls within the desired valid ranges in */                              \
  /*       case its source was malformed (e.g. manual USD editing).  */                              \
  void sanitizeData() {                                                                              \
    constexpr Ranges ranges = {};                                                                    \
    X_CONSTANTS(WRITE_CONSTANT_SANITIZATION)                                                         \
    /* This matches the behavior of materials in toolkit */                                          \
    if (m_dirty.test(DirtyFlags::k_EnableEmission)) {                                                \
      m_dirty.set(DirtyFlags::k_EmissiveIntensity);                                                  \
    }                                                                                                \
  }                                                                                                  \
                                                                                                     \
  void updateCachedHash() {                                                                          \
    XXH64_hash_t h = 0;                                                                              \
    X_TEXTURES(WRITE_TEXTURE_HASH)                                                                   \
    X_CONSTANTS(WRITE_CONSTANT_HASH)                                                                 \
    m_cachedHash = h;                                                                                \
  }                                                                                                  \
                                                                                                     \
  X_PARAMS(WRITE_PARAMETER_MEMBERS)                                                                  \
                                                                                                     \
  enum class DirtyFlags : uint64_t {                                                                 \
    X_PARAMS(WRITE_DIRTY_FLAGS)                                                                      \
  };                                                                                                 \
                                                                                                     \
  MaterialDirtyBits m_dirty { 0 };                                                                   \
  XXH64_hash_t m_cachedHash { 0 };                                                                   \
  Rc<DxvkSampler> m_samplerOverride = nullptr;                                                       \
  bool m_ignoreAlphaChannelOverride = false;                                                         \
};

namespace dxvk {
  REMIX_MATERIAL(OpaqueMaterial, LIST_OPAQUE_MATERIAL_CONSTANTS, LIST_OPAQUE_MATERIAL_TEXTURES, LIST_OPAQUE_MATERIAL_PARAMS)
  REMIX_MATERIAL(TranslucentMaterial, LIST_TRANSLUCENT_MATERIAL_CONSTANTS, LIST_TRANSLUCENT_MATERIAL_TEXTURES, LIST_TRANSLUCENT_MATERIAL_PARAMS)
  REMIX_MATERIAL(RayPortalMaterial, LIST_PORTAL_MATERIAL_CONSTANTS, LIST_PORTAL_MATERIAL_TEXTURES, LIST_PORTAL_MATERIAL_PARAMS)
}

#undef LIST_OPAQUE_MATERIAL_TEXTURES
#undef LIST_OPAQUE_MATERIAL_CONSTANTS
#undef LIST_OPAQUE_MATERIAL_PARAMS
#undef LIST_TRANSLUCENT_MATERIAL_TEXTURES
#undef LIST_TRANSLUCENT_MATERIAL_CONSTANTS
#undef LIST_TRANSLUCENT_MATERIAL_PARAMS
#undef LIST_PORTAL_MATERIAL_TEXTURES
#undef LIST_PORTAL_MATERIAL_CONSTANTS
#undef LIST_PORTAL_MATERIAL_PARAMS

#undef WRITE_CTOR_ARGS
#undef WRITE_CTOR_INIT
#undef WRITE_MEMBER_FUNC
#undef WRITE_CONSTANT_DESERIALIZER
#undef WRITE_TEXTURE_DESERIALIZER
#undef WRITE_PARAMETER_MERGE
#undef WRITE_CONSTANT_RANGES
#undef WRITE_CONSTANT_SANITIZATION
#undef WRITE_TEXTURE_HASH
#undef WRITE_CONSTANT_HASH
#undef WRITE_PARAMETER_MEMBERS
#undef WRITE_DIRTY_FLAGS

#undef REMIX_MATERIAL
