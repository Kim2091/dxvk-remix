#pragma once

#include <cstdint>

#include "../dxvk_include.h"
#include "rtx_common_object.h"
#include "rtx_option.h"
#include "rtx_resources.h"

namespace dxvk {

  class RtxContext;

  // The shadow in a game's own light in the air: a coarse grid in front of the camera that says how much of that light reaches the
  // air there. Effects read it (docs/RemixFx.md, "Light in the air").
  class RtxAirShadow : public CommonDeviceObject {
  public:
    RTX_OPTION_FLAG("rtx.airShadow", Vector3, direction, Vector3(0.0f, 0.0f, -1.0f), RtxOptionFlags::NoSave,
      "The direction a game's light in the air (its light beams) travels in, in world space, for the shadow effects read as "
      "RemixFxAirShadow. A game plugin sets it.");
    RTX_OPTION_FLAG("rtx.airShadow", float, reach, 0.0f, RtxOptionFlags::NoSave,
      "How that light is spread over the distance, in world units: a share exp(-reach / distance) of it is in front of a "
      "distance. The shadow is worked out for slices of air that hold the same share each. 0 turns the shadow off. A game plugin "
      "sets it.");
    RTX_OPTION_ARGS("rtx.airShadow", float, rayLengthMeters, 400.0f,
      "How far away something may be and still shade the air, in metres.",
      args.minValue = 1.0f, args.maxValue = 20000.0f);
    RTX_OPTION_ARGS("rtx.airShadow", float, newShare, 0.08f,
      "The share of a frame's own shadow rays in the running mean. Lower is steadier, higher follows moving things sooner.",
      args.minValue = 0.01f, args.maxValue = 1.0f);

    explicit RtxAirShadow(DxvkDevice* device);
    ~RtxAirShadow() = default;

    void showImguiSettings();

    // Once per frame, before the effects run.
    void dispatch(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput);
    // This frame's shadow: x, y = the picture, layer i = the lit share of all the air before slice i. Null when it is off.
    Rc<DxvkImageView> view() const { return m_valid ? m_sum.view : nullptr; }

  private:
    Resources::Resource m_lit[2];
    Resources::Resource m_sum;
    uint32_t m_current = 0;
    uint32_t m_lastFrame = 0;
    Vector3 m_lastDirection = Vector3(0.0f);
    float m_lastReach = 0.0f;
    bool m_valid = false;
  };

}
