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
// The decisions behind cheap per-frame geometry refreshes (rtx_mesh_refresh.h): which path a refreshed surface takes
// under rtx.hostImport.refreshGeometryInPlace, what rtx.hostImport.keepBlasOnContentRefresh takes for an unchanged shape
// and where it can copy the vertices, when rtx.rebuildParticleBlas rebuilds into the spare BLAS, and when
// rtx.refitMergedBucketsInPlace refits a dirty merged bucket's own BLAS.
// Also which geometry counts as changing for rtx.opacityMicromap.changingGeometryFrames (rtx_blas_refit.h).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "../../../src/dxvk/rtx_render/rtx_blas_refit.h"
#include "../../../src/dxvk/rtx_render/rtx_mesh_refresh.h"

namespace {
  using namespace dxvk::mesh_refresh;

  int g_failures = 0;

  void expect(bool condition, const char* what) {
    if (!condition) {
      std::printf("FAILED: %s\n", what);
      ++g_failures;
    }
  }

  SurfaceInput particleRefresh() {
    SurfaceInput in;
    in.refresh = true;
    in.optionOn = true;
    in.vertexBytes = 64 * 4 * 256;
    in.indexBytes = 4 * 6 * 256;
    return in;
  }

  void testSurfacePath() {
    SurfaceInput in = particleRefresh();
    expect(chooseSurfacePath(in) == SurfacePath::Allocate, "the first refresh of a surface allocates its slot");

    in.haveSlot = true;
    in.slotVertexBytes = in.vertexBytes;
    in.slotIndexBytes = in.indexBytes;
    expect(chooseSurfacePath(in) == SurfacePath::InPlace, "a refresh with the slot's sizes is written in place");

    SurfaceInput grown = in;
    grown.vertexBytes *= 2;
    grown.indexBytes *= 2;
    expect(chooseSurfacePath(grown) == SurfacePath::Allocate, "a refresh with other sizes allocates a new slot");
    SurfaceInput otherIndices = in;
    otherIndices.indexBytes += 12;
    expect(chooseSurfacePath(otherIndices) == SurfacePath::Allocate, "an index size change alone allocates too");

    SurfaceInput off = in;
    off.optionOn = false;
    expect(chooseSurfacePath(off) == SurfacePath::Usual, "with the option off every refresh takes the usual path");
    SurfaceInput create = in;
    create.refresh = false;
    expect(chooseSurfacePath(create) == SurfacePath::Usual, "a plain create takes the usual path");
    SurfaceInput skinned = in;
    skinned.skinned = true;
    expect(chooseSurfacePath(skinned) == SurfacePath::Usual, "skinned surfaces keep their device-memory path");
    SurfaceInput deviceLocal = in;
    deviceLocal.deviceLocalStatic = true;
    expect(chooseSurfacePath(deviceLocal) == SurfacePath::Usual,
           "with device-local static meshes an indexed surface keeps the staged path");
    deviceLocal.indexBytes = 0;
    deviceLocal.slotIndexBytes = 0;
    expect(chooseSurfacePath(deviceLocal) == SurfacePath::InPlace,
           "an unindexed surface stays host-visible with device-local static meshes, so it can be written in place");
    SurfaceInput empty = in;
    empty.vertexBytes = 0;
    empty.slotVertexBytes = 0;
    expect(chooseSurfacePath(empty) == SurfacePath::Usual, "a surface without vertices takes the usual path");
  }

  // The layout of remixapi_HardcodedVertex.
  struct Vertex {
    float position[3];
    float normal[3];
    float texcoord[2];
    uint32_t color;
    uint32_t pad[7];
  };

  struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    explicit Mesh(uint32_t quads) {
      for (uint32_t v = 0; v < quads * 4; ++v) {
        Vertex vertex {};
        vertex.position[0] = float(v);
        vertex.position[1] = float(v % 7);
        vertex.normal[2] = 1.f;
        vertex.color = 0xFFFFFFFFu;
        vertices.push_back(vertex);
      }
      for (uint32_t q = 0; q < quads; ++q) {
        for (const uint32_t corner : { 0u, 1u, 2u, 0u, 2u, 3u }) {
          indices.push_back(q * 4 + corner);
        }
      }
    }

    uint64_t hash() const {
      return shapeHash(vertices.data(), sizeof(Vertex), offsetof(Vertex, texcoord), vertices.size(), indices.data(),
                       indices.size());
    }
  };

  void testShapeHash() {
    // Part of a chunk of the hash, exactly one chunk, a second chunk with one quad, and many chunks.
    for (const uint32_t quads : { 1u, 32u, 33u, 500u }) {
      const Mesh mesh(quads);
      const uint64_t base = mesh.hash();
      expect(base != 0 && mesh.hash() == base, "the hash is stable");

      Mesh content = mesh;
      for (Vertex& vertex : content.vertices) {
        vertex.color = 0x10203040u;
        vertex.texcoord[0] += 0.25f;
        vertex.texcoord[1] -= 3.f;
      }
      expect(sameShape(base, content.hash()), "colors and texture coordinates are not part of the shape");

      for (const size_t v : { size_t(0), mesh.vertices.size() / 2, mesh.vertices.size() - 1 }) {
        Mesh moved = mesh;
        moved.vertices[v].position[2] += 1.0e-4f;
        expect(!sameShape(base, moved.hash()), "any moved vertex is another shape");
        Mesh turned = mesh;
        turned.vertices[v].normal[0] = 0.01f;
        expect(!sameShape(base, turned.hash()), "a turned normal is another shape");
      }
      Mesh wound = mesh;
      std::swap(wound.indices[mesh.indices.size() - 1], wound.indices[mesh.indices.size() - 2]);
      expect(!sameShape(base, wound.hash()), "other indices are another shape");
      Mesh fewer = mesh;
      fewer.indices.resize(mesh.indices.size() - 3);
      expect(!sameShape(base, fewer.hash()), "a triangle less is another shape");
      Mesh unindexed = mesh;
      unindexed.indices.clear();
      expect(!sameShape(base, unindexed.hash()), "a mesh without indices is another shape");
    }
    expect(Mesh(3).hash() != Mesh(4).hash(), "other counts are another shape");
    expect(shapeHash(nullptr, 64, 24, 0, nullptr, 0) == 0, "a surface without vertices has no known shape");
    expect(!sameShape(0, 0), "two unknown shapes are not the same");
    expect(!sameShape(0, Mesh(1).hash()), "the first refresh with a hash is an update");
  }

  VertexCopyInput copyable() {
    VertexCopyInput in;
    in.interleaved = true;
    in.sameLayout = true;
    in.vertexCount = 100;
    in.cachedVertexCount = 100;
    in.vertexBytes = 6400;
    in.cachedBytes = 6400;
    return in;
  }

  void testVertexCopy() {
    expect(canCopyVerticesInPlace(copyable()), "a plain mesh with the cached layout takes the copy");
    const auto rejects = [](bool VertexCopyInput::*member, bool value) {
      VertexCopyInput in = copyable();
      in.*member = value;
      return !canCopyVerticesInPlace(in);
    };
    expect(rejects(&VertexCopyInput::vertexShader, true), "not over captured vertices");
    expect(rejects(&VertexCopyInput::skinned, true), "not over a pose");
    expect(rejects(&VertexCopyInput::wind, true), "not over vertices the wind moved");
    expect(rejects(&VertexCopyInput::smoothNormals, true), "not over generated normals");
    expect(rejects(&VertexCopyInput::viewModel, true), "not over a view model's corrected vertices");
    expect(rejects(&VertexCopyInput::sharedBuffer, true), "not into a buffer that others read");
    expect(rejects(&VertexCopyInput::interleaved, false), "not from a source that needs a conversion");
    expect(rejects(&VertexCopyInput::sameLayout, false), "not when an attribute appears, goes or moves");
    VertexCopyInput in = copyable();
    in.vertexCount = 99;
    expect(!canCopyVerticesInPlace(in), "not with another vertex count");
    in = copyable();
    in.vertexBytes = 6464;
    expect(!canCopyVerticesInPlace(in), "not with another buffer size");
    in = VertexCopyInput {};
    in.interleaved = true;
    in.sameLayout = true;
    expect(!canCopyVerticesInPlace(in), "not without a cached buffer");
  }

  void testParticleRebuild() {
    expect(rebuildInsteadOfRefit(true, true, true, false), "a particle refit becomes a rebuild");
    expect(!rebuildInsteadOfRefit(false, true, true, false), "not with the option off");
    expect(!rebuildInsteadOfRefit(true, false, true, false), "not for other geometry");
    expect(!rebuildInsteadOfRefit(true, true, false, false), "not when the BLAS is not updated this frame");
    expect(!rebuildInsteadOfRefit(true, true, true, true), "a build that is due anyway is not counted again");
  }

  void testSpare() {
    constexpr uint32_t kInvalid = UINT32_MAX;
    // With the previous TLAS: a spare last in frame N-1's TLAS takes the build at N+1, not at N.
    expect(!spareCanTakeBuild(true, 99, 100, 1, 4096, 4096, false), "the previous frame's TLAS still uses the spare");
    expect(spareCanTakeBuild(true, 99, 101, 1, 4096, 4096, false), "free once that TLAS is no longer traversed");
    expect(spareCanTakeBuild(true, 99, 100, 0, 4096, 4096, false), "without the previous TLAS it is free a frame earlier");
    expect(!spareCanTakeBuild(true, 100, 100, 0, 4096, 4096, false), "never the BLAS touched this frame");
    expect(spareCanTakeBuild(true, 90, 101, 1, 8192, 4096, false), "a larger spare fits");
    expect(!spareCanTakeBuild(true, 90, 101, 1, 2048, 4096, false), "a smaller spare does not");
    expect(!spareCanTakeBuild(true, 90, 101, 1, 4096, 4096, true), "a compacted spare has no room for a build");
    expect(!spareCanTakeBuild(false, 90, 101, 1, 4096, 4096, false), "no spare");
    expect(spareCanTakeBuild(true, kInvalid, 5, 1, 4096, 4096, false), "a BLAS never used is free");

    // Ping-pong: the geometry alternates between two BLASes, each built every other frame.
    uint32_t touched[2] = { 9, kInvalid };  // [0] = current (built at frame 9), [1] = spare
    int creations = 0;
    bool haveSpare = false;
    for (uint32_t frame = 10; frame < 40; ++frame) {
      if (haveSpare && spareCanTakeBuild(true, touched[1], frame, 1, 4096, 4096, false)) {
        const uint32_t t = touched[0];
        touched[0] = touched[1];
        touched[1] = t;
      } else {
        touched[1] = touched[0];
        haveSpare = true;
        ++creations;
      }
      expect(touched[1] + 1 == frame, "the spare is always the BLAS of the previous frame's TLAS");
      touched[0] = frame;
    }
    expect(creations == 1, "after the first rebuild no BLAS is created again");

    // Geometry that stops being rebuilt gives its spare back, a short pause does not.
    expect(!spareIsIdle(100, 101), "a spare in use stays");
    expect(!spareIsIdle(100, 100 + kSpareKeepFrames), "a pause of the kept frames is no reason to release it");
    expect(spareIsIdle(100, 101 + kSpareKeepFrames), "after that it goes back");
    expect(!spareIsIdle(100, 103, 3) && spareIsIdle(100, 104, 3), "with little memory left it goes back sooner");
  }

  BucketRefitInput refittableBucket() {
    BucketRefitInput in;
    in.optionOn = true;
    in.haveBlas = true;
    in.sameTopology = true;
    in.samePrimitiveCounts = true;
    in.updateCompatible = true;
    in.fits = true;
    return in;
  }

  void testBucketRefitInPlace() {
    expect(bucketCanRefitInPlace(refittableBucket()), "a bucket that kept its members refits its own BLAS");
    BucketRefitInput in = refittableBucket();
    in.optionOn = false;
    expect(!bucketCanRefitInPlace(in), "not with the option off");
    in = refittableBucket();
    in.haveBlas = false;
    expect(!bucketCanRefitInPlace(in), "not for a bucket without a BLAS of last frame");
    in = refittableBucket();
    in.touchedThisFrame = true;
    expect(!bucketCanRefitInPlace(in), "not into a BLAS another bucket took this frame (a split bucket)");
    in = refittableBucket();
    in.compacted = true;
    expect(!bucketCanRefitInPlace(in), "a compacted BLAS is never refit");
    in = refittableBucket();
    in.builtWithOmm = true;
    expect(!bucketCanRefitInPlace(in), "a BLAS built with opacity micromaps is never refit");
    in = refittableBucket();
    in.bucketHasOmm = true;
    expect(!bucketCanRefitInPlace(in), "a bucket that binds opacity micromaps is never refit");
    in = refittableBucket();
    in.sameTopology = false;
    expect(!bucketCanRefitInPlace(in), "a bucket whose members changed is rebuilt");
    in = refittableBucket();
    in.samePrimitiveCounts = false;
    expect(!bucketCanRefitInPlace(in), "a bucket whose triangle counts changed is rebuilt");
    in = refittableBucket();
    in.hidesOtherVertices = true;
    expect(!bucketCanRefitInPlace(in), "a bucket whose captured geometry hides other vertices is rebuilt");
    in = refittableBucket();
    in.updateCompatible = false;
    expect(!bucketCanRefitInPlace(in), "a BLAS built without refit support (a static cluster) is rebuilt");
    in = refittableBucket();
    in.fits = false;
    expect(!bucketCanRefitInPlace(in), "a BLAS too small for the build is not used");

    // rtx.maxBlasRefitsBeforeRebuild: the refit that is due for a rebuild goes to the pool instead.
    in = refittableBucket();
    in.maxRefits = 30;
    in.refitCount = 29;
    expect(bucketCanRefitInPlace(in), "below the refit limit the bucket refits in place");
    in.refitCount = 30;
    expect(!bucketCanRefitInPlace(in), "at the refit limit the bucket is rebuilt into another BLAS");
    in.maxRefits = 0;
    in.refitCount = 100000;
    expect(bucketCanRefitInPlace(in), "without a refit limit it keeps refitting");

    // Small skinned geometry posed every other frame: the bucket is dirty on even frames only. With the limit of 30
    // it refits 30 times, then is rebuilt, on every 31st dirty frame.
    uint32_t refitCount = 0;
    int rebuilds = 0;
    int refits = 0;
    for (uint32_t frame = 0; frame < 300; frame += 2) {
      BucketRefitInput step = refittableBucket();
      step.maxRefits = 30;
      step.refitCount = refitCount;
      if (bucketCanRefitInPlace(step)) {
        ++refitCount;
        ++refits;
      } else {
        refitCount = 0;
        ++rebuilds;
      }
    }
    expect(refits + rebuilds == 150, "every dirty frame either refits or rebuilds");
    expect(rebuilds == 4, "150 dirty frames with a limit of 30 rebuild 4 times");
  }

  void testChangeHistory() {
    using dxvk::ChangeHistory;
    ChangeHistory swaying;
    uint32_t frame = 100;
    for (uint32_t i = 0; i < 7; ++i) {
      expect(!swaying.update(true, frame++, 8), "seven changes are not enough");
    }
    expect(swaying.update(true, frame++, 8), "the eighth change in a row counts as changing");
    for (uint32_t i = 0; i < 7; ++i) {
      expect(swaying.update(false, frame++, 8), "a short pause changes nothing");
    }
    expect(!swaying.update(false, frame++, 8), "after eight still frames the geometry is still");
    expect(!swaying.update(true, frame++, 8), "a single change after that does not count");

    ChangeHistory everyOther;
    bool changing = false;
    for (uint32_t i = 0; i < 16; ++i) {
      changing = everyOther.update(i % 2 == 0, 100 + i, 8);
    }
    expect(changing, "a change in every other frame counts as changing");

    ChangeHistory rare;
    for (uint32_t i = 0; i < 200; ++i) {
      expect(!rare.update(i % 10 == 0, 100 + i, 8), "a change every ten frames does not count");
    }

    ChangeHistory hidden;
    for (uint32_t i = 0; i < 8; ++i) {
      hidden.update(true, 100 + i, 8);
    }
    expect(!hidden.update(true, 500, 8), "geometry that was out of the scene starts again");

    ChangeHistory off;
    for (uint32_t i = 0; i < 20; ++i) {
      expect(!off.update(true, 100 + i, 0), "a limit of zero turns the rule off");
    }
  }
}

int main() {
  testSurfacePath();
  testShapeHash();
  testVertexCopy();
  testParticleRebuild();
  testSpare();
  testBucketRefitInPlace();
  testChangeHistory();
  if (g_failures != 0) {
    std::printf("test_mesh_refresh: %d failures\n", g_failures);
    return 1;
  }
  std::printf("test_mesh_refresh: all passed\n");
  return 0;
}
