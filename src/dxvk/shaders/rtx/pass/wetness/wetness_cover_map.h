#pragma once

// The surface wetness cover map (documentation/Wetness.md, Cover map): the layout the CPU and the shaders share.
// Cells and heights are in cache space (renderToCachePosition), so the map holds across render origin shifts.

#include "rtx/utility/shader_types.h"

// Cells per side. A power of two: cells are stored at their cell index modulo the size.
#define WETNESS_MAP_SIZE 256
// The key of a texel that holds no cell yet.
#define WETNESS_MAP_EMPTY_KEY 0xFFFFFFFFu

#define WETNESS_COVER_BINDING_OUTPUT 40

struct WetnessCoverArgs {
  // The map's horizontal axes and the up axis, in world space.
  vec3 axisU;
  float cellSize;
  vec3 axisV;
  // Height along up, in cache space, the cover rays start from.
  float rayStart;
  vec3 up;
  float rayLength;
  // The camera's cell. The map holds the cells within half its size of it.
  int cameraCellU;
  int cameraCellV;
  // This frame's rows of texels.
  uint firstRow;
  uint rowCount;
  // Height in world units an alpha-tested surface must have over the surface below it to cover it.
  float cutoutClearance;
  uint pad0;
  uint pad1;
  uint pad2;
};
