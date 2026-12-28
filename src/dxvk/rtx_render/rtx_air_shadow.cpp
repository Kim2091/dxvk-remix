#include "rtx_air_shadow.h"

#include "dxvk_device.h"
#include "dxvk_context.h"
#include "dxvk_scoped_annotation.h"
#include "rtx_context.h"
#include "rtx_imgui.h"
#include "rtx_render/rtx_shader_manager.h"

#include "rtx/pass/common_binding_indices.h"
#include "rtx/pass/raytrace_args.h"
#include "rtx/pass/air_shadow/air_shadow.h"

#include <rtx_shaders/air_shadow.h>

namespace dxvk {

  namespace {

    class AirShadowShader : public ManagedShader {
      SHADER_SOURCE(AirShadowShader, VK_SHADER_STAGE_COMPUTE_BIT, air_shadow)

      // The alpha test reads the surfaces' textures.
      BINDLESS_ENABLED()

      PUSH_CONSTANTS(AirShadowArgs)

      BEGIN_PARAMETER()
        COMMON_RAYTRACING_BINDINGS
        SAMPLER3D(AIR_SHADOW_BINDING_HISTORY)
        RW_TEXTURE3D(AIR_SHADOW_BINDING_LIT_OUTPUT)
        RW_TEXTURE3D(AIR_SHADOW_BINDING_SUM_OUTPUT)
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(AirShadowShader);

  }

  RtxAirShadow::RtxAirShadow(DxvkDevice* device)
    : CommonDeviceObject(device) {
  }

  void RtxAirShadow::dispatch(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput) {
    m_valid = false;
    const float size = length(direction());
    if (!(reach() > 0.0f) || !(size > 1.0e-6f)) {
      return;
    }
    const auto& tlas = ctx.getResourceManager().getTLAS(Tlas::Opaque).accelStructure;
    if (tlas.ptr() == nullptr) {
      return;
    }

    ScopedGpuProfileZone(&ctx, "Air Shadow");

    if (!m_sum.isValid()) {
      Rc<DxvkContext> base = &ctx;
      const VkExtent3D cells = { AIR_SHADOW_WIDTH, AIR_SHADOW_HEIGHT, AIR_SHADOW_SLICES };
      for (Resources::Resource& lit : m_lit) {
        lit = Resources::createImageResource(base, "air shadow", cells, VK_FORMAT_R16_SFLOAT, 1, VK_IMAGE_TYPE_3D, VK_IMAGE_VIEW_TYPE_3D);
      }
      m_sum = Resources::createImageResource(base, "air shadow before a distance", { cells.width, cells.height, cells.depth + 1 },
                                             VK_FORMAT_R16_SFLOAT, 1, VK_IMAGE_TYPE_3D, VK_IMAGE_VIEW_TYPE_3D);
      m_lastReach = 0.0f;
    }

    const Vector3 travels = direction() / size;
    const uint32_t frame = ctx.getDevice()->getCurrentFrameId();
    const RtCamera& camera = ctx.getSceneManager().getCamera();
    // cos(3 degrees): a light that jumps (the moon after the sun) starts the mean again, one that travels does not.
    // A game that blends two weathers moves the reach a little every frame. The slices move as little then, and the mean goes on.
    const bool sameReach = std::fabs(m_lastReach - reach()) <= 0.05f * reach();
    const bool history = sameReach && m_lastFrame + 1 == frame && dot(travels, m_lastDirection) > 0.9986f &&
                         !camera.isCameraCut();

    AirShadowArgs args = {};
    args.toLight = vec3(-travels.x, -travels.y, -travels.z);
    args.reach = reach();
    args.rayLength = rayLengthMeters() * RtxOptions::getMeterToWorldUnitScale();
    args.newShare = newShare();
    args.historyValid = history ? 1 : 0;

    const uint32_t last = m_current;
    m_current ^= 1;
    ctx.bindCommonRayTracingResources(rtOutput);
    ctx.bindResourceView(AIR_SHADOW_BINDING_HISTORY, m_lit[last].view, nullptr);
    ctx.bindResourceSampler(AIR_SHADOW_BINDING_HISTORY,
      ctx.getResourceManager().getSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE));
    ctx.bindResourceView(AIR_SHADOW_BINDING_LIT_OUTPUT, m_lit[m_current].view, nullptr);
    ctx.bindResourceView(AIR_SHADOW_BINDING_SUM_OUTPUT, m_sum.view, nullptr);
    ctx.setPushConstantBank(DxvkPushConstantBank::RTX);
    ctx.pushConstants(0, sizeof(args), &args);
    ctx.bindShader(VK_SHADER_STAGE_COMPUTE_BIT, AirShadowShader::getShader());
    ctx.dispatch((AIR_SHADOW_WIDTH + 7) / 8, (AIR_SHADOW_HEIGHT + 3) / 4, 1);

    m_lastFrame = frame;
    m_lastReach = reach();
    m_lastDirection = travels;
    m_valid = true;
  }

  void RtxAirShadow::showImguiSettings() {
    if (!RemixGui::CollapsingHeader("Shadow in the Air's Light")) {
      return;
    }
    ImGui::PushID("air shadow");
    ImGui::Indent();
    ImGui::Text(m_valid ? "On: a game's light in the air is shaded" : "Off: no game light in the air");
    RemixGui::DragFloat("Ray Length (m)", &rayLengthMetersObject(), 1.0f, 1.0f, 20000.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("New Share per Frame", &newShareObject(), 0.005f, 0.01f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Unindent();
    ImGui::PopID();
  }

}
