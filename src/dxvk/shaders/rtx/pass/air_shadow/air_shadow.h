#pragma once

// The shadow in a game's own light in the air (docs/RemixFx.md, "Light in the air"): the layout the CPU and the shaders share.
//
// The air in front of the camera is cut into slices that each hold the same share of that light: a share exp(-reach / distance) of
// it is in front of a distance. A cell of the picture has one shadow ray per slice.

#include "rtx/utility/shader_types.h"

#define AIR_SHADOW_WIDTH 64
#define AIR_SHADOW_HEIGHT 36
#define AIR_SHADOW_SLICES 12

#define AIR_SHADOW_BINDING_HISTORY 40
#define AIR_SHADOW_BINDING_LIT_OUTPUT 41
#define AIR_SHADOW_BINDING_SUM_OUTPUT 42

struct AirShadowArgs {
  // From the air toward the light, unit length, world space.
  vec3 toLight;
  // World units: exp(-reach / distance) of the light is in front of a distance.
  float reach;
  // The length of a shadow ray, in world units.
  float rayLength;
  // The share of a frame's own rays in the running mean where the last frame knows the place.
  float newShare;
  // 0 on the first frame, after a camera cut and after the light jumped.
  uint historyValid;
  uint pad0;
};
