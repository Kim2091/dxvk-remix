// Refreshes rows of the wetness cover map (documentation/Wetness.md, Cover map): for each cell, the height of the
// highest surface along the up axis, found by one ray down from above the scene against the TLAS.

#include "rtx/pass/common_bindings.slangh"
#include "rtx/pass/wetness/wetness_cover_map.h"
#include "rtx/algorithm/precipitation_cover.slangh"
#include "rtx/utility/render_origin.slangh"

layout(binding = WETNESS_COVER_BINDING_OUTPUT)
RWTexture2D<uint2> CoverMap;

layout(push_constant)
ConstantBuffer<WetnessCoverArgs> args;

// The width in texture coordinates an alpha-tested texture is read over. One ray stands for a whole cell, so the read is
// coarse: a roof with a few holes is solid, a sparse leaf or branch texture mostly is not.
static const float kCoverFootprint = 1.0f / 16.0f;

// Returns the cell, within half the map of the camera's, that a texel coordinate stores.
int windowCell(uint texel, int cameraCell)
{
  const int size = WETNESS_MAP_SIZE;
  int offset = (int(texel) - cameraCell) % size;
  offset = offset < 0 ? offset + size : offset;
  offset = offset >= size / 2 ? offset - size : offset;
  return cameraCell + offset;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint threadIndex : SV_DispatchThreadID)
{
  const uint size = WETNESS_MAP_SIZE;
  if (threadIndex >= args.rowCount * size)
  {
    return;
  }
  const uint2 texel = uint2(threadIndex % size, (args.firstRow + threadIndex / size) % size);
  const int cellU = windowCell(texel.x, args.cameraCellU);
  const int cellV = windowCell(texel.y, args.cameraCellV);

  const vec3 cacheOrigin = args.axisU * ((float(cellU) + 0.5f) * args.cellSize) + args.axisV * ((float(cellV) + 0.5f) * args.cellSize) +
               args.up * args.rayStart;
  const Ray ray = precipitationCoverRay(cacheToRenderPosition(cacheOrigin), -args.up, args.rayLength);

  // The nearest solid alpha-tested hit is kept apart from the committed (opaque or glass) one. Every triangle has to
  // come back as a candidate for that, as an opacity micromap would otherwise commit a blade of grass as opaque.
  float cutoutT = 3.0e38f;
  RayQuery<RAY_FLAG_FORCE_NON_OPAQUE> query;
  query.TraceRayInline(topLevelAS, RAY_FLAG_FORCE_NON_OPAQUE, kPrecipitationCoverMask, rayToRayDesc(ray));
  while (query.Proceed())
  {
    if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || query.CandidateTriangleRayT() >= cutoutT)
    {
      continue;
    }
    RayHitInfo rayHitInfo;
    RAY_HIT_INFO_CREATE_RAY_QUERY_CANDIDATE(rayHitInfo, query)
    const uint cover = precipitationClassifyCandidate(ray, rayHitInfo, kCoverFootprint);
    if (cover == kPrecipitationSolid)
    {
      query.CommitNonOpaqueTriangleHit();
    }
    else if (cover == kPrecipitationCutout)
    {
      cutoutT = rayHitInfo.hitDistance;
    }
  }

  // An alpha-tested surface covers the cell only from well above what lies under it, so grass does not keep its own
  // ground dry.
  float hitT = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? query.CommittedRayT() : 3.0e38f;
  if (cutoutT + args.cutoutClearance < hitT)
  {
    hitT = cutoutT;
  }

  // A miss leaves nothing above any surface of the cell: the lowest height there is.
  const float height = hitT < 3.0e38f ? args.rayStart - hitT : -3.0e38f;
  const uint key = (uint(cellU) & 0xffffu) | ((uint(cellV) & 0xffffu) << 16);
  CoverMap[texel] = uint2(asuint(height), key);
}
