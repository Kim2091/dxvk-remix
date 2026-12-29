#pragma once

#include <algorithm>
#include <cstdint>

namespace dxvk {
  // The source triangles shared by passes, independent of their shader and material.
  struct ShaderMeshRange {
    uint64_t vertexBuffer = 0, vertexVersion = 0;
    uint64_t indexBuffer = 0, indexVersion = 0;
    uint32_t vertexOffset = 0, vertexStride = 0, indexFormat = 0;
    int32_t baseVertex = 0;
    uint32_t startIndex = 0, primitiveCount = 0, primitiveType = 0;

    // Zero means that the source cannot be identified safely.
    uint64_t key() const;
  };

  // When to measure a mesh again whose buffers the game keeps writing, such as a moving face: at once until three results
  // in a row were the same, then after about 2, 4 and up to 64 further contents. A different result starts over.
  // Meshes that came into view together would stay due in the same frames, so each has a spread of its own, any number,
  // that shortens its waits by up to half.
  class RemeasurePace {
  public:
    // Returns true when the next content has to be measured, without counting it.
    bool isDue() const { return m_wait == 0; }
    // Call once per new content. Returns true when it has to be measured.
    bool due() {
      if (m_wait != 0) {
        --m_wait;
        return false;
      }
      return true;
    }
    void measured(bool same, uint64_t spread) {
      m_same = same ? std::min(m_same + 1, 8u) : 0;
      m_wait = m_same > 2 ? 1u << (m_same - 2) : 0;
      m_wait -= uint32_t(spread % (m_wait / 2 + 1));
    }

  private:
    uint32_t m_same = 0;
    uint32_t m_wait = 0;
  };

  // How many registers of a vertex shader's constant array tell the instances of one model apart in every pass.
  // Of a bone palette that is the first bone. A part that hangs on one bone fills no more than its three registers, and the
  // rest still holds what an earlier draw left there, which differs from pass to pass.
  // Of any other array it is the first 12 registers.
  inline uint32_t instanceKeyRegisters(bool bones, uint32_t firstRegister, uint32_t registerCount, uint32_t registerLimit) {
    constexpr uint32_t kFirstBone = 3;
    constexpr uint32_t kFirstEntries = 12;
    return firstRegister < registerLimit ? std::min({ registerCount, bones ? kFirstBone : kFirstEntries, registerLimit - firstRegister }) : 0u;
  }

  enum class ShaderPassBlend { Opaque, Additive, Modulate, Other };
  enum class ShaderPassAction { Keep, LightingOnly, DiffuseMaterial };

  // The passes a frame draws over one surface: an opaque base that holds only its light, more light added to it, and the
  // surface's texture multiplied over the sum. See documentation/WorldSpaceShaderCapture.md, "Normal samplers and
  // repeated lighting passes".
  class ShaderMaterialPasses {
  public:
    ShaderPassAction observe(bool normals, bool colors, ShaderPassBlend blend, bool depthTest, bool depthWrite);
    // The surface's opaque pass holds only light, as another rule found.
    void noteLightingBase() { m_hasLightingBase = true; m_painted = false; }
    // True between the lighting base and the first texture multiplied over it.
    bool awaitsPaint() const { return m_hasLightingBase && !m_painted; }

  private:
    bool m_hasLightingBase = false;
    bool m_painted = false;
  };
}
