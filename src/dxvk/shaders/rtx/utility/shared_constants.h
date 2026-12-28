/*
* Copyright (c) 2022-2024, NVIDIA CORPORATION. All rights reserved.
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
#ifndef SHARED_CONSTANTS_H
#define SHARED_CONSTANTS_H

// contains constants shared between shader and host code

static const uint8_t surfaceMaterialTypeOpaque = uint8_t(0u);
static const uint8_t surfaceMaterialTypeTranslucent = uint8_t(1u);
static const uint8_t surfaceMaterialTypeRayPortal = uint8_t(2u);
static const uint8_t surfaceMaterialTypeMask = uint8_t(0x3u);

#define COMMON_MATERIAL_FLAG_TYPE_MASK surfaceMaterialTypeMask
#define COMMON_MATERIAL_FLAG_TYPE_OFFSET(X) (2 + X)

// NOTE: Each material memory structure contains a set of flags.  The first 2 bits in that flag identify the material type (opaque, etc).
//       We must ensure all other material flags are written to byte addresses after these first two bits.  Use the COMMON_MATERIAL_FLAG_TYPE_OFFSET(x) 
//       macro, and ensure there is enough storage in the flags to represent desired bits accordingly.

// maximum value for thin film thickness in nanometers
#define OPAQUE_SURFACE_MATERIAL_THIN_FILM_MAX_THICKNESS (1500.0f)

// 1 compiles the OpenPBR layer code (coat, fuzz) into a kernel. A kernel with a `layers` twin compiles it out
// (OPAQUE_MATERIAL_LAYERS=0, its //!twin line) and its twin carries it; every other kernel carries it.
// See documentation/EnergyConservingBsdf.md, "Layers variant".
#ifndef OPAQUE_MATERIAL_LAYERS
#define OPAQUE_MATERIAL_LAYERS 1
#endif

// 1 compiles the optional SCCR relief code of the G-buffer into a kernel: the shell march (rtx.displacement.shell.enable).
// A kernel with a `relief` twin compiles it out
// (OPAQUE_MATERIAL_RELIEF_EXTRAS=0) and its twin carries it. Every other kernel with displacement carries it.
#ifndef OPAQUE_MATERIAL_RELIEF_EXTRAS
#define OPAQUE_MATERIAL_RELIEF_EXTRAS 1
#endif

// 1 compiles the particles and other unordered surfaces along indirect rays (rtx.enableUnorderedResolveInIndirectRays)
// into an indirect kernel. A kernel with an `unordered` twin compiles them out (INDIRECT_UNORDERED_RESOLVE=0) and its twin
// carries them. Every other kernel carries them.
#ifndef INDIRECT_UNORDERED_RESOLVE
#define INDIRECT_UNORDERED_RESOLVE 1
#endif

// The base reflectivity at and above which the grazing reflectance stays 1 when it follows the base reflectivity.
// The standard dielectric F0 is 0.04; 0.039 absorbs the 16-bit float rounding of the stored base reflectivity.
#define GRAZING_FOLLOWS_BASE_REFLECTIVITY_REFERENCE 0.039f
// Specular occlusion estimators (OpaqueMaterialArgs::specularOcclusionMode; 0 = off).
#define SPECULAR_OCCLUSION_ESTIMATOR_CONE 1
#define SPECULAR_OCCLUSION_ESTIMATOR_LAGARDE 2
// Energy-conserving opaque BSDF modes (OpaqueMaterialArgs::energyConservingBsdfMode).
#define ENERGY_CONSERVING_BSDF_MODE_LEGACY 0
#define ENERGY_CONSERVING_BSDF_MODE_OPT_IN 1
#define ENERGY_CONSERVING_BSDF_MODE_ALL 2
// Bits of OpaqueMaterialArgs::enableSplitCoatPsr above bit 0, which is the option itself. Set only together with bit 0.
// The PSR surface's ReSTIR GI specular is added only on frames that integrate it (a comparison path).
#define SPLIT_COAT_PSR_FLAG_RESTIR_GI_SPECULAR_SELECTED_ONLY (1u << 1)
// bits for flags field in OpaqueSurfaceMaterial
#define OPAQUE_SURFACE_MATERIAL_FLAG_USE_THIN_FILM_LAYER (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(0))
#define OPAQUE_SURFACE_MATERIAL_FLAG_ALPHA_IS_THIN_FILM_THICKNESS (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(1))
#define OPAQUE_SURFACE_MATERIAL_FLAG_IGNORE_ALPHA_CHANNEL (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(2))
#define OPAQUE_SURFACE_MATERIAL_FLAG_IS_RAYTRACED_RENDER_TARGET (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(3))
#define OPAQUE_SURFACE_MATERIAL_FLAG_HAS_DISPLACEMENT (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(4))
#define OPAQUE_SURFACE_MATERIAL_FLAG_IS_HAIR_CARD (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(5))
// Set when the albedo or emissive texture has an sRGB format, so the sampler already linearizes it and the
// shader skips its own gammaToLinear(). Constants stay gamma-encoded. See opaque_surface_material_interaction.slangh.
#define OPAQUE_SURFACE_MATERIAL_FLAG_ALBEDO_TEXTURE_IS_SRGB (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(6))
#define OPAQUE_SURFACE_MATERIAL_FLAG_EMISSIVE_TEXTURE_IS_SRGB (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(7))
// Marks a particle material whose sprites see open sky, such as precipitation after the shelter probe.
// The opacity lighting approximation adds a sky-ambient term for it, since the froxel grid has no skylight.
#define OPAQUE_SURFACE_MATERIAL_FLAG_SKY_LIT_PARTICLE (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(8))
// NV-DXVK start: Preserve legacy material provenance through material and G-buffer flags.
#define OPAQUE_SURFACE_MATERIAL_FLAG_USE_LEGACY_DEFAULTS (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(9))
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_LEGACY_DEFAULTS (1 << 2)
// NV-DXVK end
// NV-DXVK start: textures imported from a host keep the host's own encoding.
// The normal texture holds tangent-space X and Y as unsigned values with Z
// rebuilt, rather than Remix's octahedral encoding.
#define OPAQUE_SURFACE_MATERIAL_FLAG_NORMAL_TANGENT_XY (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(10))
// The roughness texture holds smoothness: roughness = 1 - sample, floored at
// the material's roughnessFloor.
#define OPAQUE_SURFACE_MATERIAL_FLAG_ROUGHNESS_FROM_SMOOTHNESS (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(11))
// With ROUGHNESS_FROM_SMOOTHNESS: smoothness is in green rather than red.
#define OPAQUE_SURFACE_MATERIAL_FLAG_SMOOTHNESS_IN_GREEN (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(12))
// With SMOOTHNESS_IN_GREEN: the roughness texture's red channel is a specular
// level (spec/gloss content) and drives a per-pixel metalness from the
// material's specularMetalParams/specularMetalTint. Last free flag bit.
#define OPAQUE_SURFACE_MATERIAL_FLAG_METALLIC_FROM_SPECULAR (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(13))
// NV-DXVK end


#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_HAS_HEIGHT_TEXTURE (1 << 0)
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_USE_THIN_FILM_LAYER (1 << 1)
// The base reflectivity holds a material F0 that applies to light-source highlights only. Sampled reflections use at
// most the standard dielectric F0 (SURFACE_MATERIAL_EXTENSION_FLAG_DIELECTRIC_SPECULAR_DIRECT_ONLY).
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_DIRECT_ONLY_SPECULAR (1 << 3)
// The material is shaded by the energy-conserving BSDF with its OpenPBR inputs (SURFACE_MATERIAL_EXTENSION_FLAG_OPEN_PBR):
// it opts in under ENERGY_CONSERVING_BSDF_MODE_OPT_IN, and its base diffuse roughness replaces the derived one.
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR (1 << 4)
// With OPEN_PBR: the material has OpenPBR layer inputs in its BSDF entry: a coat (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT),
// a fuzz (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ), a metal tint (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_METAL_TINT), a thin-film
// IOR (SURFACE_MATERIAL_BSDF_ENTRY_FLAG_THIN_FILM_IOR), or several. Their parameters do not fit the G-buffer, so a
// G-buffer read fetches them from the material's BSDF entry (SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY) for these
// pixels only, and the per-pixel coat weight, coat roughness and metalness from the layer image. The last free G-buffer
// flag bit, so the inputs share it: each is present when its weight (or metalness) is above 0, since an absent input's
// words are 0.
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_OPEN_PBR_LAYERS (1 << 5)
// flags overlap with type field when in gbuffer, which occupies last 2 bits.
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_MASK 0x3F
// With OPEN_PBR_LAYERS: the coat lobe is integrated by a split PSR ray (GeometryFlags::splitPSRCoat), so this surface
// keeps the coat's attenuation of the base but not its lobe. Set on the interaction only, outside the G-buffer bits
// (FLAG_MASK), by the integrator's read of a split pixel's secondary surface.
#define OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_COAT_LOBE_IN_PSR (1 << 6)


// Bits for the flags word of a surface material extension entry (SubsurfaceMaterial layout,
// OpaqueSurfaceMaterial::subsurfaceMaterialIndex). They take no opaque material flag bits.
// The entry carries an albedo tint (SubsurfaceMaterial::albedoTint, a gamma-space RGB multiplier on the albedo texture).
#define SURFACE_MATERIAL_EXTENSION_FLAG_ALBEDO_TINT (1 << 0)
// The entry exists only for the tint, so subsurface reads treat it as absent.
#define SURFACE_MATERIAL_EXTENSION_FLAG_NO_SUBSURFACE (1 << 1)
// rtx.subsurface.transmittanceFollowsAlbedo: the diffusion-profile transmittance texture, or the thin-opaque
// single-scattering albedo texture, is the albedo texture. TINT multiplies it by albedoTint like the albedo.
// SRGB means its view is sRGB, so the shader skips gammaToLinear.
#define SURFACE_MATERIAL_EXTENSION_FLAG_TRANSMITTANCE_TINT (1 << 2)
#define SURFACE_MATERIAL_EXTENSION_FLAG_TRANSMITTANCE_SRGB (1 << 3)
// The entry lists the layers of a layered material (remixapi_MaterialInfoLayersEXT) in bytes 32 to 51: a u16 layer count,
// a u16 of SURFACE_MATERIAL_LAYERS_FLAG_* bits and the extension index (u32) of each layer's entry.
#define SURFACE_MATERIAL_EXTENSION_FLAG_LAYERS (1 << 4)
// The entry carries its opaque material's dielectric F0 in words 26 to 28 (bytes 52-57), as f16 linear RGB
// (remixapi_MaterialInfoDielectricSpecularEXT).
#define SURFACE_MATERIAL_EXTENSION_FLAG_DIELECTRIC_SPECULAR (1 << 5)
// With DIELECTRIC_SPECULAR: the F0 lights highlights from light sources only, and reflections of the surroundings use
// at most the standard dielectric F0 (OPAQUE_SURFACE_MATERIAL_INTERACTION_FLAG_DIRECT_ONLY_SPECULAR).
#define SURFACE_MATERIAL_EXTENSION_FLAG_DIELECTRIC_SPECULAR_DIRECT_ONLY (1 << 6)
// Word 30 of the entry holds a specular occlusion constant (low byte) and its strength (high byte), 8 bits each
// (remixapi_MaterialInfoSpecularOcclusionEXT, rtx.specularOcclusion.enable). Words 29 and 31 are kept for its texture.
#define SURFACE_MATERIAL_EXTENSION_FLAG_SPECULAR_OCCLUSION (1 << 7)
// The opaque material is shaded by the energy-conserving BSDF with its OpenPBR inputs (remixapi_MaterialInfoOpenPbrEXT):
// the low byte of word 31 is the base diffuse roughness (unorm8). Its specular inputs arrive as the dielectric F0
// (SURFACE_MATERIAL_EXTENSION_FLAG_DIELECTRIC_SPECULAR). Written only while the mode lets the BSDF shade the material.
#define SURFACE_MATERIAL_EXTENSION_FLAG_OPEN_PBR (1 << 8)
// With DIELECTRIC_SPECULAR: the F0 is multiplied by the alpha of the opaque material's normal texture, where many older
// games keep their specular level (REMIXAPI_DIELECTRIC_SPECULAR_FLAG_LEVEL_IN_NORMAL_ALPHA).
#define SURFACE_MATERIAL_EXTENSION_FLAG_DIELECTRIC_SPECULAR_IN_NORMAL_ALPHA (1 << 9)
// The entry is followed by its BSDF entry ("entry B", deploy/bsdf-plan/STORAGE-LAYOUT.md) at index + 1, which holds the
// OpenPBR layer inputs (coat, fuzz, the coat-weight sources). Set only with OPEN_PBR, for an entry with any of them.
// The pair is appended together (SparseUniqueCache::trackWithSuccessor), so B always follows its entry.
#define SURFACE_MATERIAL_EXTENSION_FLAG_BSDF_ENTRY (1 << 13)

// The BSDF entry ("entry B"). Its 16-bit words, as data[0] and data[1] of the extension buffer read them:
// - word 0: SURFACE_MATERIAL_BSDF_ENTRY_FLAG_* bits; word 1: the coat-weight texture index (u16).
// - words 2 and 3 (data[0].y, the interaction's coatData0): coat weight, coat perceptual roughness, coat colour R, G.
// - words 4 and 5 (data[0].z, coatData1): coat colour B, coat IOR ((ior - 1) / 2), coat darkening, fuzz roughness.
// - words 6 and 7 (data[0].w, fuzzData): fuzz weight, fuzz colour R, G, B.
// - word 8 (data[1].x low half): the coat roughness ramp, lower bound (low byte) and upper bound (high byte), perceptual.
// - word 9 (data[1].x high half): the coat-weight texture channel (0-3, R G B A).
// - words 10 and 11 (data[1].y, the interaction's metalTintData): metal tint R, G, B, and the thin-film IOR
//   ((ior - 1) / 2, 0 = BSDF_THIN_FILM_DEFAULT_IOR).
// - words 12 to 15: reserved (specular IOR); words 16 to 31: 0, reserved for the dev merge.
// unorm8 each; colours are linear.
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT (1 << 0)
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_FUZZ (1 << 1)
// With COAT: the coat weight is multiplied by a channel of the coat-weight texture (words 1 and 9).
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT_WEIGHT_TEXTURE (1 << 2)
// With COAT: the coat weight is multiplied by the base roughness ramp (word 8, bsdf_coat_ramp.h).
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_COAT_ROUGHNESS_RAMP (1 << 3)
// The F82-tint metal Fresnel (OpenPBR specular_color on the metal part): the metal tint in words 10 and 11. The pixel's
// metalness is not stored: it comes from material creation, through the layer image's third channel.
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_METAL_TINT (1 << 4)
// An authored thin-film IOR (OpenPBR thin_film_ior) in the high byte of word 11.
#define SURFACE_MATERIAL_BSDF_ENTRY_FLAG_THIN_FILM_IOR (1 << 5)
// The first word of the coat in entry B (words 2 to 5), of the fuzz (words 5 high byte to 7) and of the ramp.
#define SURFACE_MATERIAL_BSDF_ENTRY_COAT_WORD 2
#define SURFACE_MATERIAL_BSDF_ENTRY_FUZZ_WORD 5
#define SURFACE_MATERIAL_BSDF_ENTRY_RAMP_WORD 8
#define SURFACE_MATERIAL_BSDF_ENTRY_WEIGHT_TEXTURE_WORD 1
#define SURFACE_MATERIAL_BSDF_ENTRY_WEIGHT_CHANNEL_WORD 9
#define SURFACE_MATERIAL_BSDF_ENTRY_METAL_TINT_WORD 10
#define SURFACE_MATERIAL_MAX_LAYERS 4
// The masks are weights: value = base * (1 - sum of masks) + sum of (layer * mask). Otherwise value = lerp(value, layer, mask)
// for each layer in order.
#define SURFACE_MATERIAL_LAYERS_FLAG_WEIGHTED_SUM (1 << 0)
// A layer's entry, bytes 0 to 13: a u16 of SURFACE_MATERIAL_LAYER_FLAG_* bits, the u16 albedo, normal and roughness
// texture indices, and the f16 RGB tint (gamma). The albedo's alpha is the mask unless MASK_VERTEX_COLOR is set.
#define SURFACE_MATERIAL_LAYER_FLAG_MASK_VERTEX_COLOR (1 << 0)
// With MASK_VERTEX_COLOR: the vertex color channel (R, G, B or A) that is the mask, 2 bits.
#define SURFACE_MATERIAL_LAYER_MASK_CHANNEL_SHIFT 1
#define SURFACE_MATERIAL_LAYER_MASK_CHANNEL_MASK 0x3
// The albedo texture has an sRGB format, so the sampler linearizes it.
#define SURFACE_MATERIAL_LAYER_FLAG_ALBEDO_SRGB (1 << 3)
// The normal texture holds tangent-space X and Y (OPAQUE_SURFACE_MATERIAL_FLAG_NORMAL_TANGENT_XY).
#define SURFACE_MATERIAL_LAYER_FLAG_NORMAL_TANGENT_XY (1 << 4)
// The entry is the material's cover (remixapi_MaterialInfoCoverEXT) instead of a layer, and the last one of the list.
// It fills the 64 bytes. Its 16-bit words:
// - word 0: SURFACE_MATERIAL_LAYER_FLAG_* bits; words 1 to 4: the albedo, normal, detail normal and noise texture indices.
// - word 5: the sampler index; words 6 to 8: the tint (f16 RGB, gamma); word 9: the perceptual roughness (f16).
// - words 10 to 14: the threshold, the noise amount, the edge, the texture scale and the detail scale (f16 each).
// - words 15 to 17: the direction it settled from (f16 XYZ, unit length); word 18: how much facing the vertex
//   alpha adds per unit above 0.5 (f16); word 19: 0.
// - words 20 to 31: axisU and axisV (f32 XYZ each).
// ALBEDO_SRGB and NORMAL_TANGENT_XY describe its textures as they do a layer's.
#define SURFACE_MATERIAL_LAYER_FLAG_COVER (1 << 5)
// With COVER: the detail normal texture holds tangent-space X and Y.
#define SURFACE_MATERIAL_LAYER_FLAG_COVER_DETAIL_TANGENT_XY (1 << 6)
// With COVER: the alpha of the vertex color scales how far the surface faces up.
#define SURFACE_MATERIAL_LAYER_FLAG_COVER_VERTEX_ALPHA (1 << 7)
#define SURFACE_MATERIAL_COVER_TINT_WORD 6
#define SURFACE_MATERIAL_COVER_ROUGHNESS_WORD 9
#define SURFACE_MATERIAL_COVER_ALPHA_SHIFT_WORD 18
#define SURFACE_MATERIAL_COVER_VALUES_WORD 10
#define SURFACE_MATERIAL_COVER_UP_WORD 15
#define SURFACE_MATERIAL_COVER_AXES_WORD 20

// Note: Bits for flags field in TranslucentSurfaceMaterial and TranslucentSurfaceMaterialInteraction
// If set, then the texture bound to transmittanceOrDiffuseTextureIndex is an albedo map for the diffuse layer
#define TRANSLUCENT_SURFACE_MATERIAL_FLAG_USE_DIFFUSE_LAYER (1 << COMMON_MATERIAL_FLAG_TYPE_OFFSET(0))

// Bits of TranslucentSurfaceMaterial::animatedNormalFlags (remixapi_MaterialInfoTranslucentAnimatedNormalEXT, the same
// values as REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_*). A set bit makes the material's own value replace the global
// rtx.translucentMaterial setting. With no bit set the material uses the global settings.
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY (1 << 0)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION (1 << 1)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE (1 << 2)
// Revision 2: the medium's look. No global setting is replaced; with the bit clear the shader does what it did before.
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER (1 << 3)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE (1 << 4)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE (1 << 5)
// Revision 3: the sparkle of the rippled surface.
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE (1 << 6)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_1 (TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY | TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION | TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_2 (TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER | TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE | TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_3 (TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE)
#define TRANSLUCENT_ANIMATED_NORMAL_FLAG_ALL (TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_1 | TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_2 | TRANSLUCENT_ANIMATED_NORMAL_FLAG_REVISION_3)

#endif // ifndef SHARED_CONSTANTS_H
