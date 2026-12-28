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
#include <cstddef>
#include <cstring>

#include "../../test_utils.h"
#include "../../../src/dxvk/rtx_render/rtx_materials.h"
#include "../../../src/dxvk/rtx_render/rtx_remix_api_material.h"
#include "../../../src/util/util_remix_api_discovery.h"

// remixapi_MaterialInfoTranslucentAnimatedNormalEXT (docs/RemixApi.md, "Translucent animated normals (1.16)"). A
// material without the struct, or with flags 0, keeps its material key, its surface material hash and its GPU record
// words 0 to 17, and writes zeros to words 18 to 29, where the shader then reads the global options (revision 1) or
// does what it did before (revision 2: in-scatter, reflection scale, shore fade).
namespace dxvk {
  Logger Logger::s_instance("test_translucent_animated_normal.log");

  // rtx_remix_api_material.cpp pulls rtx_remix_api.cpp.obj out of libdxvk, which references this function. Its real
  // definition is in the API frontend, which only the d3d9 DLL links, and this test never calls it.
  namespace remix_api {
    void fillDeviceEntries(remixapi_Interface&) { }
  }

  namespace {
    using Record = std::array<unsigned char, kSurfaceMaterialGPUSize>;

    // All 32 words are written since revision 3.
    constexpr std::size_t kWrittenBytes = kSurfaceMaterialGPUSize;

    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    RtTranslucentSurfaceMaterial makeMaterial(const RtTranslucentAnimatedNormal& animatedNormal) {
      return RtTranslucentSurfaceMaterial {
        7, kSurfaceMaterialInvalidTextureIndex, kSurfaceMaterialInvalidTextureIndex,
        1.33f, 295.f, Vector3(0.6f, 0.7f, 0.65f),
        false, 0.f, Vector3(0.f),
        false, 0.001f, false, 3, SAMPLER_FEEDBACK_INVALID, animatedNormal };
    }

    RtTranslucentSurfaceMaterial makePlainMaterial() {
      return RtTranslucentSurfaceMaterial {
        7, kSurfaceMaterialInvalidTextureIndex, kSurfaceMaterialInvalidTextureIndex,
        1.33f, 295.f, Vector3(0.6f, 0.7f, 0.65f),
        false, 0.f, Vector3(0.f),
        false, 0.001f, false, 3 };
    }

    Record gpuBytes(const RtTranslucentSurfaceMaterial& material) {
      Record bytes {};
      std::size_t offset = 0;
      material.writeGPUData(bytes.data(), offset, 42);
      require(offset == kSurfaceMaterialGPUSize, "The translucent record stays 64 bytes.");
      return bytes;
    }

    uint16_t word(const Record& bytes, std::size_t index) {
      uint16_t value = 0;
      std::memcpy(&value, bytes.data() + index * 2, sizeof(value));
      return value;
    }

    // The surface material hash of a material without the values is the hash of the fields it had before them.
    XXH64_hash_t referenceHash() {
      struct HashStruct {
        uint32_t normalTextureIndex;
        uint32_t transmittanceTextureIndex;
        uint32_t emissiveColorTextureIndex;
        float refractiveIndex;
        Vector3 transmittanceColor;
        float transmittanceMeasurementDistance;
        uint32_t enableEmission;
        float emissiveIntensity;
        Vector3 emissiveColorConstant;
        uint32_t isThinWalled;
        float thinWallThickness;
        uint32_t useDiffuseLayer;
        uint32_t samplerIndex;
        uint32_t samplerFeedbackStamp;
      };
      const HashStruct data {
        7, kSurfaceMaterialInvalidTextureIndex, kSurfaceMaterialInvalidTextureIndex, 1.33f,
        Vector3(0.6f, 0.7f, 0.65f), 295.f, 0, 0.f, Vector3(0.f), 0, 0.001f, 0, 3, SAMPLER_FEEDBACK_INVALID };
      return XXH3_64bits(&data, sizeof(data));
    }

    void testSurfaceMaterialNeutral() {
      const RtTranslucentSurfaceMaterial plain = makePlainMaterial();
      require(plain.getHash() == referenceHash(), "A material without the values keeps its surface material hash.");

      // Values whose flags are clear are ignored, as the API conversion and the USD inputs may leave them set.
      RtTranslucentAnimatedNormal unflagged;
      unflagged.intensity = 0.2f;
      unflagged.primaryMotion[0] = 0.5f;
      unflagged.secondaryScale = 0.31f;
      const RtTranslucentSurfaceMaterial ignored = makeMaterial(unflagged);
      require(ignored.getHash() == plain.getHash(), "Unflagged values must not change the hash.");

      const Record plainBytes = gpuBytes(plain);
      const Record ignoredBytes = gpuBytes(ignored);
      require(std::memcmp(plainBytes.data(), ignoredBytes.data(), kWrittenBytes) == 0,
              "Unflagged values must not change the record.");
      for (std::size_t w = 18; w <= 31; ++w) {
        require(word(plainBytes, w) == 0, "Words 18 to 31 of a material without the values are 0.");
      }

      // Revision 2 values whose flags are clear are ignored as well, and a shore fade over no depth clears its flag.
      RtTranslucentAnimatedNormal unflaggedLook;
      unflaggedLook.inScatterColor[0] = 0.3f;
      unflaggedLook.reflectionScale = 0.3f;
      unflaggedLook.shoreFadeDepth = 4.f;
      require(makeMaterial(unflaggedLook).getHash() == plain.getHash(), "Unflagged revision 2 values must not change the hash.");
      require(std::memcmp(gpuBytes(makeMaterial(unflaggedLook)).data(), plainBytes.data(), kWrittenBytes) == 0,
              "Unflagged revision 2 values must not change the record.");
      RtTranslucentAnimatedNormal noDepth;
      noDepth.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE;
      noDepth.shoreFadeDepth = 0.f;
      require(makeMaterial(noDepth).getHash() == plain.getHash() &&
              std::memcmp(gpuBytes(makeMaterial(noDepth)).data(), plainBytes.data(), kWrittenBytes) == 0,
              "A shore fade of depth 0 is no shore fade: no flag, no ray, same record.");
      RtTranslucentAnimatedNormal unflaggedSparkle;
      unflaggedSparkle.sparkleStrength = 3.f;
      unflaggedSparkle.sparklePower = 3520.f;
      RtTranslucentAnimatedNormal noStrength;
      noStrength.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE;
      noStrength.sparklePower = 3520.f;
      for (const RtTranslucentAnimatedNormal& none : { unflaggedSparkle, noStrength }) {
        require(makeMaterial(none).getHash() == plain.getHash() &&
                std::memcmp(gpuBytes(makeMaterial(none)).data(), plainBytes.data(), kWrittenBytes) == 0,
                "A sparkle without its flag or without strength is no sparkle: same hash, same record.");
      }
      require(word(plainBytes, 0) == surfaceMaterialTypeTranslucent, "Word 0 holds the type and no other flag.");
    }

    void testSurfaceMaterialValues() {
      const Record plainBytes = gpuBytes(makePlainMaterial());

      RtTranslucentAnimatedNormal values;
      values.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY | TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION |
                     TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE;
      values.intensity = 0.25f;
      values.primaryMotion[0] = 0.5f;
      values.primaryMotion[1] = -0.125f;
      values.secondaryMotion[0] = -0.75f;
      values.secondaryMotion[1] = 2.f;
      values.secondaryScale = 0.5f;
      const RtTranslucentSurfaceMaterial water = makeMaterial(values);
      const Record waterBytes = gpuBytes(water);

      require(std::memcmp(plainBytes.data(), waterBytes.data(), 18 * 2) == 0,
              "Words 0 to 17 (and so the 36-byte core record) do not change.");
      require(word(waterBytes, 18) == glm::packHalf1x16(0.25f), "Word 18 is the normal intensity.");
      require(word(waterBytes, 19) == glm::packHalf1x16(0.5f) && word(waterBytes, 20) == glm::packHalf1x16(-0.125f),
              "Words 19 and 20 are the primary motion.");
      require(word(waterBytes, 21) == glm::packHalf1x16(-0.75f) && word(waterBytes, 22) == glm::packHalf1x16(2.f),
              "Words 21 and 22 are the secondary motion.");
      require(word(waterBytes, 23) == glm::packHalf1x16(0.5f), "Word 23 is the secondary scale.");
      require(word(waterBytes, 24) == 7, "Word 24 holds the flags.");
      require(water.getHash() != makePlainMaterial().getHash(), "The surface material cache keeps the water apart.");

      // One flag writes its own value only.
      RtTranslucentAnimatedNormal intensityOnly = values;
      intensityOnly.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY;
      const Record intensityBytes = gpuBytes(makeMaterial(intensityOnly));
      require(word(intensityBytes, 18) == glm::packHalf1x16(0.25f) && word(intensityBytes, 24) == 1,
              "The intensity flag writes the intensity.");
      for (std::size_t w = 19; w <= 23; ++w) {
        require(word(intensityBytes, w) == 0, "Values whose flags are clear are written as 0.");
      }

      for (std::size_t w = 25; w <= 31; ++w) {
        require(word(waterBytes, w) == 0, "Revision 1 values leave the later words at 0.");
      }

      // Unknown bits are dropped.
      RtTranslucentAnimatedNormal unknown;
      unknown.flags = 0x80;
      require(word(gpuBytes(makeMaterial(unknown)), 24) == 0, "Unknown flag bits are not written.");
    }

    // Revision 2: in-scatter colour, reflection scale and shore fade depth in words 25 to 29.
    void testSurfaceMaterialLook() {
      const Record plainBytes = gpuBytes(makePlainMaterial());

      RtTranslucentAnimatedNormal revision1;
      revision1.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY;
      revision1.intensity = 0.25f;
      const XXH64_hash_t revision1Hash = makeMaterial(revision1).getHash();
      // The hash of revision 1 values is the one revision 1 gave: the first 28 bytes of the old 28-byte struct.
      struct Revision1Values { uint32_t flags; float intensity; float primaryMotion[2]; float secondaryMotion[2]; float secondaryScale; };
      const Revision1Values revision1Values { TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY, 0.25f, { 0.f, 0.f }, { 0.f, 0.f }, 1.f };
      require(revision1Hash == XXH3_64bits_withSeed(&revision1Values, sizeof(revision1Values), referenceHash()),
              "A material with revision 1 values keeps the hash revision 1 gave it.");

      RtTranslucentAnimatedNormal look;
      look.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER | TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE |
                   TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE;
      look.inScatterColor[0] = 0.5f;
      look.inScatterColor[1] = 0.75f;
      look.inScatterColor[2] = 1.25f;
      look.reflectionScale = 0.3f;
      look.shoreFadeDepth = 3.75f;
      const RtTranslucentSurfaceMaterial water = makeMaterial(look);
      const Record waterBytes = gpuBytes(water);
      require(std::memcmp(plainBytes.data(), waterBytes.data(), 18 * 2) == 0, "Words 0 to 17 do not change.");
      for (std::size_t w = 18; w <= 23; ++w) {
        require(word(waterBytes, w) == 0, "Revision 2 values leave the revision 1 words at 0.");
      }
      require(word(waterBytes, 24) == 0x38, "Word 24 holds the revision 2 flags.");
      require(word(waterBytes, 25) == glm::packHalf1x16(0.5f) && word(waterBytes, 26) == glm::packHalf1x16(0.75f) &&
              word(waterBytes, 27) == glm::packHalf1x16(1.25f), "Words 25 to 27 are the in-scatter colour.");
      require(word(waterBytes, 28) == glm::packHalf1x16(0.3f), "Word 28 is the reflection scale.");
      require(word(waterBytes, 29) == glm::packHalf1x16(3.75f), "Word 29 is the shore fade depth.");
      require(water.getHash() != makePlainMaterial().getHash(), "The look keeps the water apart in the cache.");

      // The hash of revision 2 values is the one revision 2 gave: the old struct ended after the shore fade depth.
      struct Revision2Values { float inScatterColor[3]; float reflectionScale; float shoreFadeDepth; };
      const Revision1Values lookRevision1 { look.flags, 1.f, { 0.f, 0.f }, { 0.f, 0.f }, 1.f };
      const Revision2Values lookRevision2 { { 0.5f, 0.75f, 1.25f }, 0.3f, 3.75f };
      require(water.getHash() == XXH3_64bits_withSeed(&lookRevision2, sizeof(lookRevision2),
                                                      XXH3_64bits_withSeed(&lookRevision1, sizeof(lookRevision1), referenceHash())),
              "A material with revision 2 values keeps the hash revision 2 gave it.");

      // Revision 3: the sparkle in words 30 and 31.
      RtTranslucentAnimatedNormal sparkle = look;
      sparkle.flags |= TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE;
      sparkle.sparkleStrength = 2.875f;
      sparkle.sparklePower = 3520.f;
      const Record sparkleBytes = gpuBytes(makeMaterial(sparkle));
      require(std::memcmp(sparkleBytes.data(), waterBytes.data(), 24 * 2) == 0 && word(sparkleBytes, 24) == 0x78 &&
              std::memcmp(sparkleBytes.data() + 25 * 2, waterBytes.data() + 25 * 2, 5 * 2) == 0,
              "The sparkle changes its flag and its own two words only.");
      require(word(sparkleBytes, 30) == glm::packHalf1x16(2.875f) && word(sparkleBytes, 31) == glm::packHalf1x16(3520.f),
              "Words 30 and 31 are the sparkle's strength and power.");
      require(word(waterBytes, 30) == 0 && word(waterBytes, 31) == 0, "Without a sparkle its words are 0.");
      RtTranslucentAnimatedNormal otherPower = sparkle;
      otherPower.sparklePower = 1000.f;
      require(makeMaterial(sparkle).getHash() != water.getHash() &&
              makeMaterial(otherPower).getHash() != makeMaterial(sparkle).getHash(), "The sparkle enters the hash.");

      RtTranslucentAnimatedNormal otherScale = look;
      otherScale.reflectionScale = 0.5f;
      require(makeMaterial(otherScale).getHash() != water.getHash(), "Each revision 2 value enters the hash.");

      // One flag writes its own value only.
      RtTranslucentAnimatedNormal scaleOnly = look;
      scaleOnly.flags = TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE;
      const Record scaleBytes = gpuBytes(makeMaterial(scaleOnly));
      require(word(scaleBytes, 28) == glm::packHalf1x16(0.3f) && word(scaleBytes, 24) == 0x10,
              "The reflection scale flag writes the scale.");
      require(word(scaleBytes, 25) == 0 && word(scaleBytes, 26) == 0 && word(scaleBytes, 27) == 0 && word(scaleBytes, 29) == 0,
              "Values whose flags are clear are written as 0.");
    }

    // The G-buffer keeps the reflection scale as baseReflectivity.y = baseReflectivity x scale (16-bit floats) and the
    // shader decodes it as .y / .x. With a scale of 1 the encoded texel equals the old one and decodes to exactly 1, for
    // every refractive index a material can have.
    void testGBufferReflectionScaleNeutral() {
      for (uint32_t i = 0; i <= 2000; ++i) {
        const float ior = 1.f + 2.f * float(i) / 2000.f;
        const float x = (1.f - ior) / (1.f + ior);
        const float baseReflectivity = glm::unpackHalf1x16(glm::packHalf1x16(x * x));
        const uint16_t encodedX = glm::packHalf1x16(baseReflectivity);
        const uint16_t encodedY = glm::packHalf1x16(baseReflectivity * 1.0f);
        require(encodedX == encodedY, "Without a scale, .y is written as before.");
        const float decodedX = glm::unpackHalf1x16(encodedX);
        const float scale = decodedX > 0.f ? glm::unpackHalf1x16(encodedY) / decodedX : 1.f;
        require(scale == 1.f, "Without a scale, the decoded scale is exactly 1.");
      }
    }

    // Materials without the struct keep their key: the new constants fold in only away from their defaults.
    void testKeyNeutralDefaults() {
      require(isHashedOnlyWhenSet("InScatterColor") && isHashedOnlyWhenSet("ReflectionScale") &&
              isHashedOnlyWhenSet("ShoreFadeDepth"), "Every revision 2 constant must be key-neutral at its default.");
      require(isHashedOnlyWhenSet("SparkleStrength") && isHashedOnlyWhenSet("SparklePower"),
              "Every revision 3 constant must be key-neutral at its default.");
      require(isHashedOnlyWhenSet("AnimatedNormalFlags") && isHashedOnlyWhenSet("AnimatedNormalIntensity") &&
              isHashedOnlyWhenSet("AnimatedNormalPrimaryMotionU") && isHashedOnlyWhenSet("AnimatedNormalPrimaryMotionV") &&
              isHashedOnlyWhenSet("AnimatedNormalSecondaryMotionU") &&
              isHashedOnlyWhenSet("AnimatedNormalSecondaryMotionV") && isHashedOnlyWhenSet("AnimatedNormalSecondaryScale"),
              "Every animated-normal constant must be key-neutral at its default.");

      TranslucentMaterialData material;
      material.setRefractiveIndex(1.33f);
      const XXH64_hash_t base = material.getHash();

      material.setAnimatedNormalFlags(0);
      material.setAnimatedNormalIntensity(1.f);
      material.setAnimatedNormalPrimaryMotionU(0.f);
      material.setAnimatedNormalPrimaryMotionV(0.f);
      material.setAnimatedNormalSecondaryMotionU(0.f);
      material.setAnimatedNormalSecondaryMotionV(0.f);
      material.setAnimatedNormalSecondaryScale(1.f);
      require(material.getHash() == base, "Explicit defaults must not change a material's key.");

      material.setAnimatedNormalFlags(TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY);
      material.setAnimatedNormalIntensity(0.2f);
      require(material.getHash() != base, "A flagged value must change the key.");
      material.setAnimatedNormalFlags(0);
      material.setAnimatedNormalIntensity(1.f);
      require(material.getHash() == base, "Back at the defaults the key is the original one.");

      material.setInScatterColor(Vector3(0.f));
      material.setReflectionScale(1.f);
      material.setShoreFadeDepth(0.f);
      material.setSparkleStrength(0.f);
      material.setSparklePower(1.f);
      require(material.getHash() == base, "Explicit revision 2 and 3 defaults must not change a material's key.");
      material.setAnimatedNormalFlags(TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE);
      material.setReflectionScale(0.3f);
      require(material.getHash() != base, "A flagged revision 2 value must change the key.");
      material.setAnimatedNormalFlags(0);
      material.setReflectionScale(1.f);
      require(material.getHash() == base, "Back at the revision 2 defaults the key is the original one.");
      material.setReflectionScale(5.f);
      require(material.getReflectionScale() == 5.f, "A reflection scale above 1 raises the reflectance.");
      material.setReflectionScale(100.f);
      require(material.getReflectionScale() == 64.f, "The reflection scale is clamped to 64.");
      material.setInScatterColor(Vector3(100.f, -1.f, 0.5f));
      require(material.getInScatterColor() == Vector3(64.f, 0.f, 0.5f), "The in-scatter colour is clamped to [0, 64].");
      material.setAnimatedNormalFlags(255);
      require(material.getAnimatedNormalFlags() == 127, "Only the seven known flags are kept.");

      material.setAnimatedNormalSecondaryScale(1000.f);
      require(material.getAnimatedNormalSecondaryScale() == 64.f, "The secondary scale is clamped to 64.");
      material.setAnimatedNormalIntensity(-1.f);
      require(material.getAnimatedNormalIntensity() == 0.f, "The intensity is clamped to at least 0.");
    }

    // The Remix API struct: flat, the same body on x86 and x64, read at revision 1 on CreateMaterial.
    void testApiStruct() {
      static_assert(REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT == 0x4E56100C,
                    "The next flat sType after the wind struct's 0x4E56100B.");
      static_assert(sizeof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 72,
                    "The revision 3 body is 72 bytes.");
      static_assert(offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, flags) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 8 &&
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, secondaryNormalScale) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 32,
                    "The fields sit where docs/RemixApi.md says.");
      static_assert(REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY == TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY &&
                    REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION == TRANSLUCENT_ANIMATED_NORMAL_FLAG_MOTION &&
                    REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE == TRANSLUCENT_ANIMATED_NORMAL_FLAG_SECONDARY_SCALE,
                    "The API flags reach the shader as they are.");
      static_assert(offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, inScatterColor) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 40 &&
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, reflectionScale) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 52 &&
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, shoreFadeDepth) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 56,
                    "The revision 2 fields follow the 40-byte revision 1 body.");
      static_assert(offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, sparkleStrength) -
                    offsetof(remixapi_MaterialInfoTranslucentAnimatedNormalEXT, bodySize) == 64,
                    "The revision 3 fields follow the 64-byte revision 2 body.");
      static_assert(REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER == TRANSLUCENT_ANIMATED_NORMAL_FLAG_IN_SCATTER &&
                    REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE == TRANSLUCENT_ANIMATED_NORMAL_FLAG_REFLECTION_SCALE &&
                    REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE == TRANSLUCENT_ANIMATED_NORMAL_FLAG_SHORE_FADE &&
                    REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE == TRANSLUCENT_ANIMATED_NORMAL_FLAG_SPARKLE,
                    "The revision 2 and 3 flags reach the shader as they are.");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_CREATE_MATERIAL,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT) == 3,
              "QueryStructSupport must report revision 3 on CreateMaterial.");

      // A revision 1 caller's 40-byte body is still read, without revision 2 fields; a revision 2 body has them.
      struct Revision1Caller {
        remixapi_StructType sType;
        void* pNext;
        uint32_t bodySize;
        uint32_t revision;
        uint32_t flags;
        float values[6];
        uint32_t reserved;
      } revision1 {};
      revision1.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT;
      revision1.bodySize = 40;
      revision1.revision = 1;
      revision1.flags = REMIXAPI_TRANSLUCENT_ANIMATED_NORMAL_FLAG_NORMAL_INTENSITY;
      // The lookup reads the caller's struct through the full type; only the first 40 bytes may be touched.
      const auto* found = reinterpret_cast<const remixapi_MaterialInfoTranslucentAnimatedNormalEXT*>(&revision1);
      require(remix_material::translucentAnimatedNormalBodyAccepted(*found) &&
              !remix_material::translucentAnimatedNormalHasRevision2(*found) &&
              remix_material::translucentAnimatedNormalKnownBodySize(*found) == 40,
              "A revision 1 body is read as revision 1.");

      remixapi_MaterialInfoTranslucentAnimatedNormalEXT revision2 {};
      revision2.sType = REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT;
      revision2.bodySize = 64;
      revision2.revision = 2;
      require(remix_material::translucentAnimatedNormalBodyAccepted(revision2) &&
              remix_material::translucentAnimatedNormalHasRevision2(revision2) &&
              remix_material::translucentAnimatedNormalKnownBodySize(revision2) == 64,
              "A revision 2 body is read as revision 2.");
      require(!remix_material::translucentAnimatedNormalHasRevision3(revision2), "A revision 2 body has no revision 3 fields.");
      remixapi_MaterialInfoTranslucentAnimatedNormalEXT revision3 = revision2;
      revision3.bodySize = 72;
      revision3.revision = 3;
      require(remix_material::translucentAnimatedNormalHasRevision2(revision3) &&
              remix_material::translucentAnimatedNormalHasRevision3(revision3) &&
              remix_material::translucentAnimatedNormalKnownBodySize(revision3) == 72,
              "A revision 3 body is read as revision 3.");
      revision2.revision = 1;
      require(!remix_material::translucentAnimatedNormalHasRevision2(revision2), "Revision 1 in a long body reads revision 1 only.");
      revision2.revision = 2;
      revision2.bodySize = 39;
      require(!remix_material::translucentAnimatedNormalBodyAccepted(revision2), "A body shorter than revision 1 is ignored.");
      require(remixapi_discovery::runtimeStructRevision(REMIXAPI_FUNCTION_DRAW_INSTANCE,
                                                        REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT) == 0,
              "The struct is read on CreateMaterial only.");
      require(remixapi_discovery::bridgeForwardsStruct(REMIXAPI_FUNCTION_CREATE_MATERIAL,
                                                       REMIXAPI_STRUCT_TYPE_MATERIAL_INFO_TRANSLUCENT_ANIMATED_NORMAL_EXT),
              "The bridge forwards the flat struct as bytes.");
    }
  }
}

int main() {
  try {
    dxvk::RtxOptionLayer::initializeSystemLayers();
    dxvk::RtxOptionImpl::setInitialized(true);
    dxvk::testSurfaceMaterialNeutral();
    dxvk::testSurfaceMaterialValues();
    dxvk::testSurfaceMaterialLook();
    dxvk::testGBufferReflectionScaleNeutral();
    dxvk::testKeyNeutralDefaults();
    dxvk::testApiStruct();
  } catch (const dxvk::DxvkError& error) {
    dxvk::Logger::err(error.message());
    return -1;
  }
  return 0;
}
