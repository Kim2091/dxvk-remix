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

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../../util/xxHash/xxhash.h"

// The decisions behind cheap per-frame geometry refreshes, kept free of device code so they can be unit tested
// (tests/rtx/unit/test_mesh_refresh.cpp):
// - rtx.hostImport.refreshGeometryInPlace: which path a surface of remixapi_CreateMesh takes;
// - rtx.hostImport.keepBlasOnContentRefresh: whether a refresh moved a vertex, and which geometry can take new colors
//   and texture coordinates without an update of its BLAS;
// - rtx.rebuildParticleBlas: whether a per-geometry BLAS is rebuilt instead of refit;
// - the spare BLAS of a geometry that is rebuilt every frame: whether it can take the build, and when it is given back;
// - rtx.refitMergedBucketsInPlace: whether a dirty merged bucket refits the BLAS it already has.
namespace dxvk::mesh_refresh {

  enum class SurfacePath : uint8_t {
    Usual,     // The path every create took before: new buffers, staged to device memory where that applies.
    Allocate,  // New host-visible buffers, kept as the surface's slot for the next refresh.
    InPlace,   // A new physical slice of the slot's buffers; nothing is allocated.
  };

  struct SurfaceInput {
    bool refresh = false;            // remixapi_MeshInfoRefreshGeometryEXT is chained
    bool optionOn = false;           // rtx.hostImport.refreshGeometryInPlace
    bool skinned = false;            // the surface has skinning data (staged to device memory for GPU skinning)
    bool deviceLocalStatic = false;  // rtx.hostImport.deviceLocalStaticMeshes
    size_t vertexBytes = 0;
    size_t indexBytes = 0;
    // The surface's slot from the last refresh, if any.
    bool haveSlot = false;
    size_t slotVertexBytes = 0;
    size_t slotIndexBytes = 0;
  };

  inline SurfacePath chooseSurfacePath(const SurfaceInput& in) {
    // Only refreshes change paths. Skinned surfaces live in device memory for GPU skinning, and with device-local
    // static meshes an indexed surface is staged to device memory (and read by no CPU feature): both keep the usual
    // path, so what they produce does not change.
    if (!in.refresh || !in.optionOn || in.skinned || (in.deviceLocalStatic && in.indexBytes > 0) || in.vertexBytes == 0) {
      return SurfacePath::Usual;
    }
    if (in.haveSlot && in.slotVertexBytes == in.vertexBytes && in.slotIndexBytes == in.indexBytes) {
      return SurfacePath::InPlace;
    }
    return SurfacePath::Allocate;
  }

  // Hashes the part of a surface that its BLAS and its shading frame depend on: positions, normals, indices and counts.
  // Two refreshes with the same hash differ at most in colors and texture coordinates.
  // vertices points to the first vertex. Its first shapeBytes bytes are the position and the normal.
  // Returns 0, which never matches, for a surface without vertices.
  inline uint64_t shapeHash(const void* vertices, size_t vertexStride, size_t shapeBytes, size_t vertexCount,
                            const uint32_t* indices, size_t indexCount) {
    if (vertices == nullptr || vertexCount == 0) {
      return 0;
    }
    constexpr size_t kChunkBytes = 3072;
    uint8_t chunk[kChunkBytes];
    const uint64_t counts[2] = { vertexCount, indexCount };
    uint64_t hash = XXH3_64bits(counts, sizeof(counts));
    const uint8_t* src = static_cast<const uint8_t*>(vertices);
    size_t used = 0;
    for (size_t i = 0; i < vertexCount; ++i, src += vertexStride) {
      if (used + shapeBytes > kChunkBytes) {
        hash = XXH3_64bits_withSeed(chunk, used, hash);
        used = 0;
      }
      std::memcpy(chunk + used, src, shapeBytes);
      used += shapeBytes;
    }
    hash = XXH3_64bits_withSeed(chunk, used, hash);
    if (indices != nullptr && indexCount > 0) {
      hash = XXH3_64bits_withSeed(indices, indexCount * sizeof(uint32_t), hash);
    }
    return hash != 0 ? hash : 1;
  }

  // Whether a refresh left the shape of its surface alone. A hash of 0 means that the shape is not known.
  inline bool sameShape(uint64_t lastHash, uint64_t hash) {
    return hash != 0 && hash == lastHash;
  }

  // What is known about geometry whose vertices are about to be overwritten in the buffer its BLAS was built from.
  struct VertexCopyInput {
    bool vertexShader = false;       // the vertices come from a captured vertex shader
    bool skinned = false;            // the buffer holds the posed vertices, not the mesh's
    bool wind = false;               // the buffer holds the vertices the wind moved
    bool smoothNormals = false;      // the buffer holds generated normals
    bool viewModel = false;          // the perspective correction of a view model may have moved the vertices
    bool sharedBuffer = false;       // the buffer belongs to the mesh or to several geometries
    bool interleaved = false;        // the source has the cached layout and formats the card reads
    bool sameLayout = false;         // every attribute lies where the cached geometry has it
    uint32_t vertexCount = 0;
    uint32_t cachedVertexCount = 0;
    size_t vertexBytes = 0;          // aligned as the cached buffer is
    size_t cachedBytes = 0;          // 0 without a cached buffer
  };

  // Whether the new vertices can be copied over the cached ones. The BLAS keeps its addresses, and nothing that was
  // computed into the cached buffer is lost.
  inline bool canCopyVerticesInPlace(const VertexCopyInput& in) {
    if (in.vertexShader || in.skinned || in.wind || in.smoothNormals || in.viewModel || in.sharedBuffer) {
      return false;
    }
    return in.interleaved && in.sameLayout && in.vertexCount != 0 && in.vertexCount == in.cachedVertexCount &&
           in.cachedBytes != 0 && in.vertexBytes == in.cachedBytes;
  }

  // rtx.rebuildParticleBlas: a per-geometry BLAS that would be refit this frame is rebuilt instead when it holds
  // particle geometry. A build that is already due stays a build.
  inline bool rebuildInsteadOfRefit(bool optionOn, bool particle, bool update, bool build) {
    return optionOn && particle && update && !build;
  }

  // Whether the spare BLAS of a geometry can take a full build this frame. Same rule as the merged-BLAS pool: the
  // previous frame's TLAS may still be traversed this frame, so a BLAS it references (touched last frame) must not
  // be built into. lastTouched is kInvalidFrameIndex (UINT32_MAX) for a BLAS never used, which wraps to "idle".
  inline bool spareCanTakeBuild(bool haveSpare, uint32_t lastTouched, uint32_t currentFrame, uint32_t previousTlasFrames,
                                uint64_t spareSize, uint64_t neededSize, bool spareCompacted) {
    if (!haveSpare || spareCompacted || spareSize < neededSize) {
      return false;
    }
    const uint32_t paddedLastTouched = lastTouched + 1u + previousTlasFrames;
    return paddedLastTouched <= currentFrame;
  }

  // rtx.refitMergedBucketsInPlace: what is known about a dirty merged bucket and the BLAS it held before this frame.
  struct BucketRefitInput {
    bool optionOn = false;
    bool haveBlas = false;            // the bucket's first member was in a dirty cached bucket that held a BLAS
    bool touchedThisFrame = false;    // another bucket already took or restored that BLAS this frame
    bool compacted = false;
    bool builtWithOmm = false;        // the BLAS was built with opacity micromaps (or still holds some)
    bool bucketHasOmm = false;        // a member of the bucket binds an opacity micromap now
    bool sameTopology = false;        // same geometries in the same order with the same indices
    bool samePrimitiveCounts = false;
    bool hidesOtherVertices = false;  // captured geometry may hide other vertices than the BLAS holds (blasRefitAllowed)
    bool updateCompatible = false;    // AccelManager::validateUpdateMode: built with refit support and the same flags
    bool fits = false;                // the BLAS is at least as large as this frame's build needs
    uint32_t refitCount = 0;          // consecutive refits since the BLAS was last built
    uint32_t maxRefits = 0;           // rtx.maxBlasRefitsBeforeRebuild, 0 = never rebuild
  };

  // Whether a dirty merged bucket refits the BLAS it already has instead of taking a BLAS from the pool.
  // A refit leaves the tree valid at every point, so it may land in a BLAS that the previous frame's TLAS references,
  // as per-geometry BLASes are refit. A full build never may, so a refit that is due for a rebuild
  // (rtx.maxBlasRefitsBeforeRebuild) takes the pool path and builds into another BLAS.
  inline bool bucketCanRefitInPlace(const BucketRefitInput& in) {
    if (!in.optionOn || !in.haveBlas || in.touchedThisFrame || in.compacted || in.builtWithOmm || in.bucketHasOmm) {
      return false;
    }
    if (in.hidesOtherVertices || !in.sameTopology || !in.samePrimitiveCounts || !in.updateCompatible || !in.fits) {
      return false;
    }
    return in.maxRefits == 0 || in.refitCount < in.maxRefits;
  }

  // Frames a geometry keeps its spare BLAS after the last rebuild that used it.
  inline constexpr uint32_t kSpareKeepFrames = 60;

  // Whether the memory of a geometry's spare BLAS is released, because the geometry has stopped being rebuilt.
  inline bool spareIsIdle(uint32_t lastTouched, uint32_t currentFrame, uint32_t keepFrames = kSpareKeepFrames) {
    return lastTouched + keepFrames < currentFrame;
  }

}  // namespace dxvk::mesh_refresh
