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

#include <remix/remix_c.h>

#include "rtx_texture.h"

#include <cstdint>
#include <vector>

// Material descriptions of the Remix API (remixapi_MaterialInfoMappingEXT, docs/RemixApi.md, "Material descriptions").
// A mapping becomes a plan on the calling thread: the texture each material input reads, and the textures to make for
// the inputs that the material cannot read as they are. The command stream runs the plan before the material is made,
// so the material names the made textures by hash, as it names any API texture.
// Material layers (remixapi_MaterialInfoLayersEXT, docs/RemixApi.md, "Layered materials") join the same plan: each
// layer's slots become textures the material reads as they are, a mask texture goes into the alpha of the layer's
// albedo, and the command stream registers the layers' textures under a key that the material carries. The scene
// manager writes them as extension entries, and the material shader blends them per hit.
// A cover (remixapi_MaterialInfoCoverEXT, docs/RemixApi.md, "Cover layer") goes the same way, as the last entry of the
// material's layers.
namespace dxvk {
  class DxvkContext;
  class DxvkDevice;

  namespace remix_material {

    // The material inputs that a mapping can give a texture.
    enum Output : uint32_t {
      kAlbedo,
      kNormal,
      kRoughness,
      kMetallic,
      kEmissive,
      kHeight,
      kOutputCount
    };

    // The textures of layer i are textures[kLayerOutputs + i * kLayerOutputCount + LayerOutput].
    enum LayerOutput : uint32_t {
      kLayerAlbedo,
      kLayerNormal,
      kLayerRoughness,
      kLayerOutputCount
    };
    constexpr uint32_t kLayerOutputs = kOutputCount;

    // The textures of the cover are textures[kCoverOutputs + CoverOutput].
    enum CoverOutput : uint32_t {
      kCoverAlbedo,
      kCoverNormal,
      kCoverDetailNormal,
      kCoverNoise,
      kCoverOutputCount
    };
    constexpr uint32_t kCoverOutputs = kLayerOutputs + REMIXAPI_MATERIAL_MAX_LAYERS * kLayerOutputCount;
    constexpr uint32_t kPlanTextureCount = kCoverOutputs + kCoverOutputCount;

    // A texture made for one input, or with alias set, a second name for sources[0] under its own encoding.
    struct Prep {
      uint32_t output = kAlbedo;
      // The hash that the material names the texture by.
      uint64_t key = 0;
      uint64_t sources[2] = {};
      uint64_t palette = 0;
      // MATERIAL_TEXTURE_PREP_* channel descriptions of R, G, B and A.
      uint32_t channels[4] = {};
      float scales[4] = { 1.f, 1.f, 1.f, 1.f };
      float biases[4] = {};
      float tint[3] = { 1.f, 1.f, 1.f };
      float floorValue = 0.f;
      float paletteRow = 0.f;
      // remixapi_MaterialInfoMappingAlbedoEXT's palette lookup. The defaults are the lookup of the mapping alone.
      float paletteGamma = 1.f;
      float paletteShade = 0.f;
      // remixapi_MaterialInfoMappingAlbedoEXT's palette bands (revision 2). 0 or 1 is one row.
      uint32_t paletteBands = 0;
      float paletteRowEnd = 0.f;
      // MATERIAL_TEXTURE_PREP_USE_PALETTE, _USE_FLOOR and the palette input bits.
      uint32_t flags = 0;
      bool alias = false;
      // The caller gave the key (remixapi_MaterialInfoMappingAlbedoEXT::madeHash), so other materials may share the texture.
      bool sharedKey = false;
      // Source 1 is read with linear filtering: a layer's mask texture, which may be smaller than the albedo.
      bool linearSource1 = false;
      // The HostTextureEncoding of the texture, or kSourceEncoding for the encoding of sources[0].
      uint8_t encoding = 0;
    };
    constexpr uint8_t kSourceEncoding = 0xFF;

    // How a layer's mask and tint read, besides its textures.
    struct LayerPlan {
      float tint[3] = { 1.f, 1.f, 1.f };
      // The mask is component maskChannel of the vertex color. Otherwise it is the alpha of the layer's albedo texture,
      // into which a mask texture was made.
      bool vertexMask = false;
      uint32_t maskChannel = 0;
    };

    // How a cover lies and reads, besides its textures: the fields of remixapi_MaterialInfoCoverEXT with their defaults
    // filled in.
    struct CoverValues {
      float tint[3] = { 1.f, 1.f, 1.f };
      float roughness = 1.f;
      float threshold = 0.f;
      float noiseAmount = 0.f;
      float edge = 0.f;
      float textureScale = 1.f;
      float detailScale = 1.f;
      // A unit vector, or zero for the scene's up.
      float up[3] = {};
      float axisU[3] = {};
      float axisV[3] = {};
      bool vertexAlpha = false;
      float vertexAlphaShift = 0.f;
    };

    struct Plan {
      // The hash of the texture each input and layer slot reads, 0 for the material's own field (or none for a layer).
      uint64_t textures[kPlanTextureCount] = {};
      std::vector<Prep> preps;
      // Multiplies the material's albedo tint (remixapi_MaterialInfoOpaqueAlbedoTintEXT).
      float albedoTint[3] = { 1.f, 1.f, 1.f };
      uint32_t vertexColor = REMIXAPI_VERTEX_COLOR_IGNORE;
      // remixapi_MaterialInfoLayersEXT: the layers, their REMIXAPI_MATERIAL_LAYERS_FLAG_* bits, and the key that the
      // material carries (MaterialData::setLayersKey), 0 without layers.
      uint32_t layerCount = 0;
      uint32_t layerFlags = 0;
      LayerPlan layers[REMIXAPI_MATERIAL_MAX_LAYERS];
      uint64_t layersKey = 0;
      // remixapi_MaterialInfoCoverEXT. It shares the layers' key.
      bool hasCover = false;
      CoverValues cover;
    };

    // A layer as the scene manager writes it.
    struct ResolvedLayer {
      TextureRef albedo;
      TextureRef normal;
      TextureRef roughness;
      float tint[3] = { 1.f, 1.f, 1.f };
      bool vertexMask = false;
      uint32_t maskChannel = 0;
    };

    struct ResolvedLayers {
      // REMIXAPI_MATERIAL_LAYERS_FLAG_*, which are the SURFACE_MATERIAL_LAYERS_FLAG_* bits.
      uint32_t flags = 0;
      std::vector<ResolvedLayer> layers;
      bool hasCover = false;
      CoverValues cover;
      // By CoverOutput.
      TextureRef coverTextures[kCoverOutputCount];
    };

    // Returns the mapping chained from pNext, or null.
    const remixapi_MaterialInfoMappingEXT* findMapping(const void* pNext);

    // Returns the layers chained from pNext, or null.
    const remixapi_MaterialInfoLayersEXT* findLayers(const void* pNext);

    // Returns the cover chained from pNext, or null.
    const remixapi_MaterialInfoCoverEXT* findCover(const void* pNext);

    // Returns the made albedo's description chained from pNext, or null.
    const remixapi_MaterialInfoMappingAlbedoEXT* findMappingAlbedo(const void* pNext);
    // Returns the chain's remixapi_MaterialInfoDielectricSpecularEXT.
    // Returns nullptr when there is none or its body is too small for revision 1.
    const remixapi_MaterialInfoDielectricSpecularEXT* findDielectricSpecular(const void* pNext);
    // Returns the chain's remixapi_MaterialInfoSpecularOcclusionEXT.
    // Returns nullptr when there is none or its body is too small for revision 1.
    const remixapi_MaterialInfoSpecularOcclusionEXT* findSpecularOcclusion(const void* pNext);
    // Returns the chain's remixapi_MaterialInfoTranslucentAnimatedNormalEXT.
    // Returns nullptr when there is none or its body is too small for revision 1. The struct may be a revision 1 body
    // only (40 bytes): read its later fields only when translucentAnimatedNormalHasRevision2 or 3 says so.
    const remixapi_MaterialInfoTranslucentAnimatedNormalEXT* findTranslucentAnimatedNormal(const void* pNext);

    // The body sizes of remixapi_MaterialInfoTranslucentAnimatedNormalEXT per revision.
    inline constexpr uint32_t kTranslucentAnimatedNormalBodyRevision1 = 40;
    inline constexpr uint32_t kTranslucentAnimatedNormalBodyRevision2 = 64;
    inline constexpr uint32_t kTranslucentAnimatedNormalBodyRevision3 = 72;

    // True when the body holds at least the revision 1 fields (40 bytes).
    inline bool translucentAnimatedNormalBodyAccepted(const remixapi_MaterialInfoTranslucentAnimatedNormalEXT& ext) {
      return ext.bodySize >= kTranslucentAnimatedNormalBodyRevision1 && ext.revision >= 1;
    }

    // True when the struct carries the revision 2 fields (in-scatter, reflection scale, shore fade).
    inline bool translucentAnimatedNormalHasRevision2(const remixapi_MaterialInfoTranslucentAnimatedNormalEXT& ext) {
      return ext.revision >= 2 && ext.bodySize >= kTranslucentAnimatedNormalBodyRevision2;
    }

    // True when the struct carries the revision 3 fields (sparkle).
    inline bool translucentAnimatedNormalHasRevision3(const remixapi_MaterialInfoTranslucentAnimatedNormalEXT& ext) {
      return ext.revision >= 3 && ext.bodySize >= kTranslucentAnimatedNormalBodyRevision3;
    }

    // The part of the body the runtime knows: 40 bytes for a revision 1 body, 64 for a revision 2 one, 72 for revision 3.
    inline uint32_t translucentAnimatedNormalKnownBodySize(const remixapi_MaterialInfoTranslucentAnimatedNormalEXT& ext) {
      return translucentAnimatedNormalHasRevision3(ext) ? kTranslucentAnimatedNormalBodyRevision3
           : translucentAnimatedNormalHasRevision2(ext) ? kTranslucentAnimatedNormalBodyRevision2
                                                        : kTranslucentAnimatedNormalBodyRevision1;
    }
    // Returns the chain's remixapi_MaterialInfoOpenPbrEXT.
    // Returns nullptr when there is none or its body is too small for revision 1.
    const remixapi_MaterialInfoOpenPbrEXT* findOpenPbr(const void* pNext);
    // The body sizes of remixapi_MaterialInfoOpenPbrEXT: revisions 1 to 3, revision 4 (the coat-weight sources) and
    // revision 5 (the thin-film IOR).
    constexpr uint32_t kOpenPbrBodyRevision1 = 88;
    constexpr uint32_t kOpenPbrBodyRevision4 = 112;
    constexpr uint32_t kOpenPbrBodyRevision5 = 120;
    // The body bytes of a found struct the runtime knows: its bodySize, at most the runtime's body.
    inline uint32_t openPbrKnownBodySize(const remixapi_MaterialInfoOpenPbrEXT& ext) {
      if (ext.bodySize >= kOpenPbrBodyRevision5) {
        return kOpenPbrBodyRevision5;
      }
      return ext.bodySize < kOpenPbrBodyRevision4 ? kOpenPbrBodyRevision1 : kOpenPbrBodyRevision4;
    }
    // The struct holds the revision 4 fields (coatWeightTexture to coatRoughnessRampMax).
    inline bool openPbrHasCoatWeightSources(const remixapi_MaterialInfoOpenPbrEXT& ext) {
      return ext.bodySize >= kOpenPbrBodyRevision4;
    }
    // The struct holds the revision 5 field (thinFilmIor).
    inline bool openPbrHasThinFilmIor(const remixapi_MaterialInfoOpenPbrEXT& ext) {
      return ext.bodySize >= kOpenPbrBodyRevision5;
    }

    // Checks a mapping, and the description of its made albedo when there is one (null otherwise), and makes its plan.
    // material is the material's hash, which keys the textures it makes unless the albedo description gives a key.
    // Returns REMIXAPI_ERROR_CODE_INVALID_ARGUMENTS for a mapping that cannot be read.
    remixapi_ErrorCode makePlan(const remixapi_MaterialInfoMappingEXT& mapping, const remixapi_MaterialInfoMappingAlbedoEXT* albedo,
                                uint64_t material, Plan& out);

    // Checks the layers and adds them to the plan, which makePlan made first when the material has a mapping (null
    // otherwise). Returns REMIXAPI_ERROR_CODE_INVALID_ARGUMENTS for layers that cannot be read.
    remixapi_ErrorCode addLayers(const remixapi_MaterialInfoLayersEXT& layers, const remixapi_MaterialInfoMappingEXT* mapping,
                                 uint64_t material, Plan& out);

    // Checks the cover and adds it to the plan, after addLayers when the material has layers too.
    // Returns REMIXAPI_ERROR_CODE_INVALID_ARGUMENTS for a cover that cannot be read.
    remixapi_ErrorCode addCover(const remixapi_MaterialInfoCoverEXT& cover, uint64_t material, Plan& out);

    // Command stream: drops the textures and layers that the material made before, then makes and registers the plan's
    // textures and layers.
    void runPlan(DxvkContext& ctx, uint64_t material, const Plan& plan);

    // Command stream: drops the textures and layers that the material made.
    void releaseMaterial(DxvkContext& ctx, uint64_t material);

    // The layer store (rtx_remix_api_layers.cpp). The command stream stores and releases a material's layers.
    void storeLayers(uint64_t material, uint64_t key, ResolvedLayers&& layers);
    void releaseLayers(uint64_t material);

    // Command stream: the layers registered under key (MaterialData::getLayersKey). Returns false for none.
    bool findResolvedLayers(uint64_t key, ResolvedLayers& out);

    // Shutdown: forgets the layers.
    void clearLayers();

    // QueryFormatSupport with REMIXAPI_FORMAT_USE_TEXTURE: the shared table, and the device's answer when there is a
    // device. A format that the two disagree on is logged once.
    bool textureFormatSupported(DxvkDevice* device, uint32_t format);

    // Shutdown: forgets the made textures and the layers. The textures themselves go with their materials.
    void clear();
  }
}
