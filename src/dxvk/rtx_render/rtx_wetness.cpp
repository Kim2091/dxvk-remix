#include "rtx_wetness.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "dxvk_device.h"
#include "dxvk_context.h"
#include "dxvk_scoped_annotation.h"
#include "rtx_context.h"
#include "rtx_fork_game_state.h"
#include "rtx_imgui.h"
#include "rtx_raster_particles.h"
#include "rtx_render/rtx_shader_manager.h"
#include "../util/util_global_time.h"

#include "rtx/pass/common_binding_indices.h"
#include "rtx/pass/raytrace_args.h"
#include "rtx/pass/wetness/wetness_cover_map.h"

#include <rtx_shaders/wetness_cover_map.h>

namespace dxvk {

  namespace {

    class WetnessCoverMapShader : public ManagedShader {
      SHADER_SOURCE(WetnessCoverMapShader, VK_SHADER_STAGE_COMPUTE_BIT, wetness_cover_map)

      // The alpha test reads the surfaces' textures.
      BINDLESS_ENABLED()

      PUSH_CONSTANTS(WetnessCoverArgs)

      BEGIN_PARAMETER()
        COMMON_RAYTRACING_BINDINGS
        RW_TEXTURE2D(WETNESS_COVER_BINDING_OUTPUT)
      END_PARAMETER()
    };

    // The map's horizontal axes for an up axis: a right-handed basis (u, v, up).
    void coverAxes(const Vector3& up, Vector3& u, Vector3& v) {
      const Vector3 helper = std::abs(up.z) < 0.999f ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(1.0f, 0.0f, 0.0f);
      u = normalize(cross(helper, up));
      v = cross(up, u);
    }

    // A game value as one number; false when it is not set or does not parse.
    bool readGameFloat(const char* key, float& out) {
      std::string value;
      float result = 0.0f;
      if (!fork_game_state::GameStateStore::get().tryGet(key, value) ||
          std::sscanf(value.c_str(), "%f", &result) != 1 || !std::isfinite(result)) {
        return false;
      }
      out = result;
      return true;
    }

  }

  RtxWetness::RtxWetness(DxvkDevice* device)
    : CommonDeviceObject(device) {
  }

  void RtxWetness::createMap(RtxContext& ctx) {
    DxvkImageCreateInfo info = {};
    info.type = VK_IMAGE_TYPE_2D;
    info.format = VK_FORMAT_R32G32_UINT;
    info.flags = 0;
    info.sampleCount = VK_SAMPLE_COUNT_1_BIT;
    info.extent = { WETNESS_MAP_SIZE, WETNESS_MAP_SIZE, 1 };
    info.numLayers = 1;
    info.mipLevels = 1;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.stages = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    info.access = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    m_map = ctx.getDevice()->createImage(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget,
                                         "Wetness cover map");
    ctx.changeImageLayout(m_map, VK_IMAGE_LAYOUT_GENERAL);

    DxvkImageViewCreateInfo viewInfo = {};
    viewInfo.type = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R32G32_UINT;
    viewInfo.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    viewInfo.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.minLevel = 0;
    viewInfo.numLevels = 1;
    viewInfo.minLayer = 0;
    viewInfo.numLayers = 1;
    m_mapView = ctx.getDevice()->createImageView(m_map, viewInfo);

    // Every texel starts empty: no cell is known, so nothing is open to the sky until the map has refreshed it.
    VkClearColorValue clear = {};
    clear.uint32[0] = 0;
    clear.uint32[1] = WETNESS_MAP_EMPTY_KEY;
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    ctx.clearColorImage(m_map, clear, range);
    m_refreshRow = 0;
  }

  float RtxWetness::advance(float wetness, float target, float seconds, float wetSeconds, float drySeconds) {
    if (target > wetness) {
      return wetSeconds > 0.0f ? std::min(target, wetness + seconds / wetSeconds) : target;
    }
    return drySeconds > 0.0f ? std::max(target, wetness - seconds / drySeconds) : target;
  }

  void RtxWetness::update(RtxContext& ctx) {
    if (!enable()) {
      m_wetness = 0.0f;
      m_target = 0.0f;
      m_applied = 0.0f;
      return;
    }

    // The target: the game's own wetness when it sets __precip.wetness, else the weather's rain amount.
    float rain = 0.0f;
    float snow = 0.0f;
    RtxRasterParticles::weatherPrecipitation(ctx, rain, snow);
    float target = rain;
    readGameFloat("__precip.wetness", target);
    m_target = std::clamp(target + amount(), 0.0f, 1.0f);

    // Wetting and drying run on the scene's clock, so a paused game holds them.
    float timeScale = 1.0f;
    readGameFloat("__precip.timeScale", timeScale);
    const float seconds = std::clamp(GlobalTime::get().deltaTime(), 0.0f, 0.25f) * std::max(timeScale, 0.0f);
    m_wetness = advance(m_wetness, m_target, seconds, wetSeconds(), drySeconds());

    // Where the game shows no weather (interiors), nothing is wet; the wetness itself carries on.
    m_applied = m_wetness * RtxRasterParticles::precipitationScale();
  }

  void RtxWetness::fillConstants(RaytraceArgs& constants) const {
    constants.wetnessAmount = m_applied;
    constants.wetnessDarkening = darkening();
    constants.wetnessRoughness = roughness();
    constants.wetnessVerticalShare = verticalShare();
    const float unitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
    const Vector3 up = normalize(SceneManager::getSceneUp());
    Vector3 u;
    Vector3 v;
    coverAxes(up, u, v);
    constants.wetnessAxisU = vec3(u.x, u.y, u.z);
    constants.wetnessAxisV = vec3(v.x, v.y, v.z);
    constants.wetnessUp = vec3(up.x, up.y, up.z);
    constants.wetnessCellSize = coverCellMeters() * unitsPerMeter;
    constants.wetnessBias = std::max(coverBiasMeters() * unitsPerMeter, 1.0e-3f);
    constants.wetnessPad = 0;
  }

  void RtxWetness::bind(RtxContext& ctx) {
    // The map is made on the first frame with wetness on and dropped when it is turned off, so a game without wetness
    // allocates nothing. While it is off, wetnessAmount is 0 and no shader reads the slot.
    if (enable()) {
      if (m_mapView == nullptr) {
        createMap(ctx);
      }
    } else if (m_mapView != nullptr) {
      m_mapView = nullptr;
      m_map = nullptr;
    }
    ctx.bindResourceView(BINDING_WETNESS_MAP, m_mapView, nullptr);
  }

  void RtxWetness::dispatchCoverMap(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput) {
    if (m_applied <= 0.0f || m_mapView == nullptr) {
      return;
    }
    const auto& tlas = ctx.getResourceManager().getTLAS(Tlas::Opaque).accelStructure;
    if (tlas.ptr() == nullptr) {
      return;
    }

    ScopedGpuProfileZone(&ctx, "Wetness Cover Map");

    const float unitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
    const Vector3 up = normalize(SceneManager::getSceneUp());
    Vector3 u;
    Vector3 v;
    coverAxes(up, u, v);
    const Vector3 camera = ctx.getSceneManager().getCamera().getPosition();

    WetnessCoverArgs args = {};
    args.axisU = vec3(u.x, u.y, u.z);
    args.axisV = vec3(v.x, v.y, v.z);
    args.up = vec3(up.x, up.y, up.z);
    args.cellSize = coverCellMeters() * unitsPerMeter;
    // From 500 m above the camera down to 500 m below it.
    args.rayStart = dot(camera, up) + 500.0f * unitsPerMeter;
    args.rayLength = 1000.0f * unitsPerMeter;
    args.cameraCellU = int(std::floor(dot(camera, u) / args.cellSize));
    args.cameraCellV = int(std::floor(dot(camera, v) / args.cellSize));
    const uint32_t rows = std::clamp(uint32_t(coverRaysPerFrame()) / WETNESS_MAP_SIZE, 1u, uint32_t(WETNESS_MAP_SIZE));
    args.firstRow = m_refreshRow;
    args.rowCount = rows;
    args.cutoutClearance = 1.5f * unitsPerMeter;
    m_refreshRow = (m_refreshRow + rows) % WETNESS_MAP_SIZE;

    ctx.bindCommonRayTracingResources(rtOutput);
    ctx.bindResourceView(WETNESS_COVER_BINDING_OUTPUT, m_mapView, nullptr);
    ctx.setPushConstantBank(DxvkPushConstantBank::RTX);
    ctx.pushConstants(0, sizeof(args), &args);
    ctx.bindShader(VK_SHADER_STAGE_COMPUTE_BIT, WetnessCoverMapShader::getShader());
    ctx.dispatch((rows * WETNESS_MAP_SIZE + 63) / 64, 1, 1);
  }

  void RtxWetness::showImguiSettings() {
    if (!RemixGui::CollapsingHeader("Surface Wetness")) {
      return;
    }
    ImGui::PushID("wetness");
    ImGui::Indent();
    RemixGui::Checkbox("Enable", &enableObject());
    ImGui::BeginDisabled(!enable());
    RemixGui::DragFloat("Extra Wetness", &amountObject(), 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Wetting Time (s)", &wetSecondsObject(), 1.0f, 0.0f, 3600.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Drying Time (s)", &drySecondsObject(), 1.0f, 0.0f, 36000.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Darkening", &darkeningObject(), 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Wet Roughness", &roughnessObject(), 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Vertical Share", &verticalShareObject(), 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Cover Cell (m)", &coverCellMetersObject(), 0.05f, 0.05f, 8.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragFloat("Cover Bias (m)", &coverBiasMetersObject(), 0.01f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    RemixGui::DragInt("Cover Rays per Frame", &coverRaysPerFrameObject(), 64.0f, 256, 65536, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Text("Wetness %.2f (target %.2f, applied %.2f)", m_wetness, m_target, m_applied);
    ImGui::EndDisabled();
    ImGui::Unindent();
    ImGui::PopID();
  }

}
