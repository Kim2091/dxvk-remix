/*
* Copyright (c) 2023-2026, NVIDIA CORPORATION. All rights reserved.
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
#include "rtx_tone_mapping.h"
#include "dxvk_device.h"
#include "dxvk_scoped_annotation.h"
#include "rtx_render/rtx_shader_manager.h"
#include "rtx.h"
#include "rtx/pass/tonemap/tonemapping.h"
#include "rtx_host_calibration.h"

#include <rtx_shaders/auto_exposure_halo_meter.h>
#include <rtx_shaders/auto_exposure_halo_resolve.h>
#include <rtx_shaders/auto_exposure_open_light.h>
#include "rtx/pass/common_binding_indices.h"
#include "rtx_imgui.h"
#include "rtx_context.h"
#include "rtx_pre_exposure.h"
#include "rtx_photometer.h"
#include "rtx_fork_game_state.h"
#include "rtx_numos_weather.h"
#include "rtx_numos.h"
#include "rtx_perf_log.h"
#include "numos/renderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include "rtx_render/rtx_debug_view.h"

#include "rtx/utility/debug_view_indices.h"

namespace dxvk {

  namespace {
    // How much of the night compensation the game wants (__sky.nightCompensation, docs/RemixSkyAPI.md): 1 without
    // one. A game whose dim interiors are not meant to look like night sends 0 there.
    float gameNightCompensation() {
      std::string text;
      if (NumosWeather::gameSky() && fork_game_state::GameStateStore::get().tryGet("__sky.nightCompensation", text)) {
        char* end = nullptr;
        const float game = std::strtof(text.c_str(), &end);
        if (end != text.c_str() && std::isfinite(game)) {
          return std::clamp(game, 0.0f, 1.0f);
        }
      }
      return 1.0f;
    }

    // The exposure limits the game sets for the place the player is in (__sky.exposureRange, "low high" in stops). A
    // game that never adapts to its rooms sends the same value twice, and a dark room stays dark.
    bool gameExposureRange(float& low, float& high) {
      std::string text;
      if (!NumosWeather::gameSky() || !fork_game_state::GameStateStore::get().tryGet("__sky.exposureRange", text)) {
        return false;
      }
      char* next = nullptr;
      const float a = std::strtof(text.c_str(), &next);
      if (next == text.c_str()) {
        return false;
      }
      char* end = nullptr;
      const float b = std::strtof(next, &end);
      if (end == next || !std::isfinite(a) || !std::isfinite(b)) {
        return false;
      }
      low = std::clamp(std::min(a, b), -24.0f, 24.0f);
      high = std::clamp(std::max(a, b), -24.0f, 24.0f);
      return true;
    }

    // The exposure, in stops, that shows an 18 % grey card lying in open sunlight at the meter's target, under a clear sky
    // with the sun where it stands now. False without a sky provider or with the sun under the horizon.
    bool openSunExposure(const numos::FrameOutputs* outputs, const float target, float& ev) {
      if (outputs == nullptr) {
        return false;
      }
      const numos::EmittedLight& sun = outputs->lights[numos::FrameOutputs::kSunLight];
      const float height = std::abs(RtxOptions::zUp() ? sun.direction.z : sun.direction.y);
      if (!sun.active || !(height > 0.01f) || !(outputs->radianceScale > 0.0f)) {
        return false;
      }
      const float radiance = (sun.radiance.x + sun.radiance.y + sun.radiance.z) / (3.0f * outputs->radianceScale);
      const float angle = std::max(sun.halfAngle, 0.0005f);  // as RtxNumos::syncLights sends it
      const float direct = radiance * 3.14159265f * std::sin(angle) * std::sin(angle) * height;
      // A clear sky gives a level ground about 20 klx with a high sun, 10 at 20 degrees and 4 at 5.
      const float sky = 20500.0f * std::pow(height, 0.65f) / std::max(outputs->luxPerUnit, 1e-6f);
      const float card = 0.18f / 3.14159265f * (direct + sky);
      ev = std::log2(target / card);
      return std::isfinite(ev);
    }

    // __sky.openExposure = "share stops band" (docs/RemixSkyAPI.md): how far the exposure goes by the light on open
    // ground instead of the picture. A share of 0 without a sky provider.
    void gameOpenExposure(const numos::FrameOutputs* outputs, float& share, float& stops, float& band) {
      share = stops = band = 0.0f;
      std::string text;
      if (outputs == nullptr || !(outputs->radianceScale > 0.0f) || !NumosWeather::gameSky() ||
          !fork_game_state::GameStateStore::get().tryGet("__sky.openExposure", text)) {
        return;
      }
      std::istringstream in(text);
      float a = 0.0f, b = 0.0f, c = 0.0f;
      if (!(in >> a >> b >> c) || !std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c)) {
        return;
      }
      share = std::clamp(a, 0.0f, 1.0f);
      stops = std::clamp(b, -8.0f, 8.0f);
      band = std::clamp(c, 0.0f, 24.0f);
    }
  }
  // Defined within an unnamed namespace to ensure unique definition across binary
  namespace {
    // The frames after a pre-exposure step the meter holds the exposure for. A step restarts the temporal histories
    // that are not rescaled (the froxel radiance, NRC), so these frames are not a fair reading of the
    // scene. Adapting to them can move the exposure far enough for the next step, which restarts the histories
    // again. A step needs at least hysteresisStops + 0.5 stops of drift, so a short hold is not visible.
    constexpr uint32_t kPreExposureStepHoldFrames = 8;

    // Halo Meter (halocedlaart Halo CE addon's Meter / MeterResolve, see the .comp.slang
    // headers for provenance).
    class AutoExposureHaloMeterShader : public ManagedShader {
      SHADER_SOURCE(AutoExposureHaloMeterShader, VK_SHADER_STAGE_COMPUTE_BIT, auto_exposure_halo_meter)

      PUSH_CONSTANTS(ToneMappingHaloMeterArgs)

      BEGIN_PARAMETER()
        RW_TEXTURE2D(AUTO_EXPOSURE_HALO_COLOR_INPUT)
        TEXTURE2D(AUTO_EXPOSURE_HALO_ALBEDO_INPUT)
        TEXTURE2D(AUTO_EXPOSURE_HALO_LINEAR_VIEW_Z_INPUT)
        TEXTURE2D(AUTO_EXPOSURE_HALO_SHARED_FLAGS_INPUT)
        TEXTURE2D(AUTO_EXPOSURE_HALO_FOREGROUND_INPUT)
        RW_TEXTURE2D(AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT)
        RW_TEXTURE1D(AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT)
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(AutoExposureHaloMeterShader);

    class AutoExposureHaloResolveShader : public ManagedShader {
      SHADER_SOURCE(AutoExposureHaloResolveShader, VK_SHADER_STAGE_COMPUTE_BIT, auto_exposure_halo_resolve)

      PUSH_CONSTANTS(ToneMappingHaloMeterArgs)

      BEGIN_PARAMETER()
        RW_TEXTURE2D(AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT)
        RW_TEXTURE1D(AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT)
        RW_TEXTURE1D(AUTO_EXPOSURE_HALO_EXPOSURE_OUTPUT)
        RW_TEXTURE1D(AUTO_EXPOSURE_HALO_OPEN_LIGHT_INPUT)
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(AutoExposureHaloResolveShader);

    class AutoExposureOpenLightShader : public ManagedShader {
      SHADER_SOURCE(AutoExposureOpenLightShader, VK_SHADER_STAGE_COMPUTE_BIT, auto_exposure_open_light)

      PUSH_CONSTANTS(ToneMappingOpenLightArgs)

      BEGIN_PARAMETER()
        COMMON_RAYTRACING_BINDINGS
        RW_TEXTURE1D(AUTO_EXPOSURE_OPEN_LIGHT_OUTPUT)
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(AutoExposureOpenLightShader);
  }

  DxvkAutoExposure::DxvkAutoExposure(DxvkDevice* device)
  : CommonDeviceObject(device), m_vkd(device->vkd())  {
  }

  DxvkAutoExposure::~DxvkAutoExposure()  {  }

  void DxvkAutoExposure::showImguiSettings() {
    RemixGui::Checkbox("Auto Exposure", &enabledObject());
    if (enabled()) {
      ImGui::Indent();
      if (ImGui::Button("Preset: Addon-Faithful")) {
        addonFaithfulObject().setDeferred(true);
        maxEvObject().setDeferred(8.0f);
      }
      // Ranges are the addon's own slider ranges (addon.cpp).
      RemixGui::DragFloat("Exposure Target",  &targetObject(),       0.001f, 0.02f,  0.6f, "%.3f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Adaptation Speed", &speedObject(),        0.01f,  0.1f,  16.0f, "%.2f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Center Weighting", &centreWeightObject(), 0.01f,  0.0f,   1.0f, "%.2f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Exposure Floor",   &minEvObject(),        0.1f, -24.0f,   0.0f, "%.1f EV", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Exposure Ceiling", &maxEvObject(),        0.1f,   0.0f,  24.0f, "%.1f EV", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::Checkbox("Meter Lighting (divide albedo out)", &demodulateAlbedoObject());
      RemixGui::Checkbox("Exclude View Model", &excludeViewModelObject());
      RemixGui::DragFloat("Saturated Light Weight", &saturatedLightWeightObject(), 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Brightest Picture", &brightLimitObject(), 0.01f, 0.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::SetTooltipToLastWidgetOnHover("How bright the picture may be on average, 0 to 4. Stops a dark roof or doorway from turning the "
                                              "land outside white. About 0.3. 0 = no limit.");
      RemixGui::Checkbox("Addon-Faithful Sky (no floor / hold)", &addonFaithfulObject());
      ImGui::BeginDisabled(addonFaithful());
      RemixGui::DragFloat("Sky Weight Max",       &skyWeightMaxObject(), 0.01f,  0.0f,   1.0f, "%.2f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Sky Luminance Low",    &skyLumLowObject(),    0.001f, 0.0f,  10.0f, "%.4f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Sky Luminance High",   &skyLumHighObject(),   0.001f, 0.0f,  10.0f, "%.4f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Darkest Scene (Mean Floor)", &meanFloorEvObject(), 0.1f, -24.0f, 4.0f, "%.1f EV", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Darkest Pixel",        &pixelFloorObject(),   1e-6f,  1e-8f,  1.0f, "%.7f",    ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
      RemixGui::DragFloat("Min Scene Coverage",   &minCoverageObject(),  0.005f, 0.0f,   0.5f, "%.3f",    ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Hold Range",           &holdMaxStopsObject(), 0.05f,  0.0f,  16.0f, "%.2f stops", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::Checkbox("Exclude Effects in Front of the Sky", &excludeGlowBeforeSkyObject());
      RemixGui::Checkbox("Exclude Effects in Front of Surfaces", &excludeGlowBeforeSurfacesObject());
      ImGui::BeginDisabled(!excludeGlowBeforeSurfaces());
      RemixGui::Checkbox("Exclude Haze in Front of Surfaces", &excludeHazeObject());
      ImGui::EndDisabled();
      ImGui::EndDisabled();
      RemixGui::DragFloat("Night Compensation",   &compensationNightStopsObject(), 0.05f, -8.0f, 8.0f, "%.2f stops", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::SetTooltipToLastWidgetOnHover("Exposure compensation curve: bias at night (scene EV100 at or below Night EV), "
                                              "fading to 0 at Day EV. About -2 to -4 keeps a night darker than mid gray.");
      RemixGui::DragFloat("Night EV",             &compensationNightEvObject(),    0.1f, -12.0f, 16.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
      RemixGui::DragFloat("Day EV",               &compensationDayEvObject(),      0.1f, -12.0f, 20.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
      ImGui::TextDisabled("Global Exposure (tonemapper) stays an EV offset on top of the meter.");
      RemixGui::Separator();
      ImGui::Unindent();
    }
    PreExposure::showImguiSettings();
  }

  void DxvkAutoExposure::createResources(Rc<DxvkContext> ctx) {
    if (m_exposure.image != nullptr) {
      return;
    }

    DxvkImageCreateInfo desc;
    desc.type = VK_IMAGE_TYPE_1D;
    desc.flags = 0;
    desc.sampleCount = VK_SAMPLE_COUNT_1_BIT;
    desc.numLayers = 1;
    desc.mipLevels = 1;
    desc.stages = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    desc.access = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.layout = VK_IMAGE_LAYOUT_UNDEFINED;

    DxvkImageViewCreateInfo viewInfo;
    viewInfo.type = VK_IMAGE_VIEW_TYPE_1D;
    viewInfo.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.minLevel = 0;
    viewInfo.numLevels = 1;
    viewInfo.minLayer = 0;
    viewInfo.numLayers = 1;
    viewInfo.format = desc.format;

    desc.extent = VkExtent3D{ 1, 1, 1 };

    viewInfo.format = desc.format = VK_FORMAT_R32_SFLOAT;
    // Transfer source: PreExposure reads the exposure back (rtx_pre_exposure.cpp).
    // The transfer stage and access make DXVK's barriers after clears and compute writes cover that copy.
    viewInfo.usage = desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.stages |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    desc.access |= VK_ACCESS_TRANSFER_READ_BIT;
    m_exposure.image = device()->createImage(desc, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget, "autoexposure");
    m_exposure.view = device()->createImageView(m_exposure.image, viewInfo);
    ctx->changeImageLayout(m_exposure.image, VK_IMAGE_LAYOUT_GENERAL);

    // Meter state: (adapted exposure, has-metered flag, adapted average light, unused), read back too. The per-tile
    // partials are sized lazily.
    viewInfo.format = desc.format = VK_FORMAT_R32G32B32A32_SFLOAT;
    m_haloState.image = device()->createImage(desc, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget, "autoexposure halo meter state");
    m_haloState.view = device()->createImageView(m_haloState.image, viewInfo);
    ctx->changeImageLayout(m_haloState.image, VK_IMAGE_LAYOUT_GENERAL);
    desc.stages &= ~VK_PIPELINE_STAGE_TRANSFER_BIT;
    desc.access &= ~VK_ACCESS_TRANSFER_READ_BIT;
    m_haloResetState = true;

    viewInfo.format = desc.format = VK_FORMAT_R32_SFLOAT;
    viewInfo.usage = desc.usage = VK_IMAGE_USAGE_STORAGE_BIT;
    m_openLight.image = device()->createImage(desc, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget, "autoexposure open light");
    m_openLight.view = device()->createImageView(m_openLight.image, viewInfo);
    ctx->changeImageLayout(m_openLight.image, VK_IMAGE_LAYOUT_GENERAL);
  }

  void DxvkAutoExposure::dispatchOpenLight(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput) {
    ScopedGpuProfileZone(&ctx, "Open Light");

    ToneMappingOpenLightArgs args = {};
    args.unitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
    const numos::FrameOutputs* outputs = device()->getCommon()->metaNumos().outputs();
    const numos::EmittedLight& sun = outputs->lights[numos::FrameOutputs::kSunLight];
    const float height = std::abs(RtxOptions::zUp() ? sun.direction.z : sun.direction.y);
    if (sun.active && height > 0.0f) {
      // An emitted light's direction is the way its light travels.
      args.toSun = { -sun.direction.x, -sun.direction.y, -sun.direction.z };
      const float angle = std::max(sun.halfAngle, 0.0005f);  // as RtxNumos::syncLights sends it
      args.sunIrradiance = std::max(sun.radiance.x + sun.radiance.y + sun.radiance.z, 0.0f) / (3.0f * outputs->radianceScale) *
                           3.14159265f * std::sin(angle) * std::sin(angle) * height;
    }

    ctx.bindCommonRayTracingResources(rtOutput);
    ctx.pushConstants(0, sizeof(args), &args);
    ctx.bindResourceView(AUTO_EXPOSURE_OPEN_LIGHT_OUTPUT, m_openLight.view, nullptr);
    ctx.bindShader(VK_SHADER_STAGE_COMPUTE_BIT, AutoExposureOpenLightShader::getShader());
    ctx.dispatch(1, 1, 1);
  }

  void DxvkAutoExposure::createHaloPartials(Rc<DxvkContext> ctx, uint32_t groupsX, uint32_t groupsY) {
    if (m_haloPartials.image != nullptr && m_haloPartialsX == groupsX && m_haloPartialsY == groupsY) {
      return;
    }

    DxvkImageCreateInfo desc;
    desc.type = VK_IMAGE_TYPE_2D;
    desc.flags = 0;
    desc.sampleCount = VK_SAMPLE_COUNT_1_BIT;
    desc.numLayers = 1;
    desc.mipLevels = 1;
    desc.stages = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    desc.access = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    // Twice the tiles: the lower half is for rtx.autoExposure.halo.brightLimit.
    desc.extent = VkExtent3D { groupsX, groupsY * 2, 1 };
    // (sum w*log, sum w, surface centre weight, total centre weight) per tile.
    desc.format = VK_FORMAT_R32G32B32A32_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT;

    DxvkImageViewCreateInfo viewInfo;
    viewInfo.type = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.minLevel = 0;
    viewInfo.numLevels = 1;
    viewInfo.minLayer = 0;
    viewInfo.numLayers = 1;
    viewInfo.format = desc.format;
    viewInfo.usage = desc.usage;

    m_haloPartials.image = device()->createImage(desc, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXRenderTarget, "autoexposure halo meter partials");
    m_haloPartials.view = device()->createImageView(m_haloPartials.image, viewInfo);
    ctx->changeImageLayout(m_haloPartials.image, VK_IMAGE_LAYOUT_GENERAL);
    m_haloPartialsX = groupsX;
    m_haloPartialsY = groupsY;
  }

  void DxvkAutoExposure::dispatchHaloMeter(
    Rc<DxvkContext> ctx,
    const Resources::RaytracingOutput& rtOutput,
    const float frameTimeMilliseconds) {
    RtxContext* rtxCtx = static_cast<RtxContext*>(ctx.ptr());

    // The addon snaps (instead of adapting) on its first frame and whenever the camera
    // teleports (> 20 units in a frame); Remix's camera-cut detection is the analogue.
    if (rtxCtx->getSceneManager().getCamera().isCameraCut()) {
      m_haloResetState = true;
    }

    VkImageSubresourceRange subRange = {};
    subRange.layerCount = 1;
    subRange.levelCount = 1;
    subRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

    if (m_haloResetState) {
      // Zero clears the has-metered flag too, so the resolve snaps this frame.
      VkClearColorValue clearColor = {};
      ctx->clearColorImage(m_haloState.image, clearColor, subRange);
      m_haloResetState = false;
    }

    const VkExtent3D extent = rtOutput.m_finalOutputExtent;
    const VkExtent3D groups = util::computeBlockCount(extent, VkExtent3D { AUTO_EXPOSURE_HALO_TILE, AUTO_EXPOSURE_HALO_TILE, 1 });
    createHaloPartials(ctx, groups.width, groups.height);

    NrdArgs primaryDirectNrdArgs;
    NrdArgs primaryIndirectNrdArgs;
    NrdArgs secondaryNrdArgs;
    rtxCtx->getDenoiseArgs(primaryDirectNrdArgs, primaryIndirectNrdArgs, secondaryNrdArgs);

    ToneMappingHaloMeterArgs args = {};
    args.groupsX = groups.width;
    args.groupsY = groups.height;
    args.centreWeight = centreWeight();
    args.target = target();
    args.minEv = minEv();
    args.maxEv = maxEv();
    gameExposureRange(args.minEv, args.maxEv);
    gameOpenExposure(device()->getCommon()->metaNumos().outputs(), args.openLightShare, args.openLightStops, args.openLightBand);
    if (RtxPerfLog::detailedLogging()) {
      static std::chrono::steady_clock::time_point s_logged {};
      const auto now = std::chrono::steady_clock::now();
      if (now - s_logged >= std::chrono::seconds(1)) {
        s_logged = now;
        const float shown = PreExposure::trackedExposure();
        float sunEv = NAN;
        openSunExposure(device()->getCommon()->metaNumos().outputs(), args.target, sunEv);
        Logger::info(str::format("[Exposure] shown ", shown > 0.0f ? std::log2(shown) : 0.0f, " stops (with the biases), limits ",
                                 args.minEv, " to ", args.maxEv, ", by the open light ", args.openLightShare,
                                 " (", args.openLightStops, " stops, band ", args.openLightBand, "), a clear sky asks for ", sunEv, ", the picture's mean level ",
                                 PreExposure::brightLevel(), " (limit ", brightLimit(), ")"));
      }
    }
    args.primaryMissLinearViewZ = primaryDirectNrdArgs.missLinearViewZ;
    args.invPreExposure = PreExposure::inverse();
    {
      // Scene EV100 of the metered grey card: its luminance in cd/m^2 from the sky provider's calibration
      // (NUMOS's lux per unit is also its cd/m^2 per radiance unit), 1 without one.
      const numos::FrameOutputs* numosOutputs = device()->getCommon()->metaNumos().outputs();
      const float candelaPerUnit = numosOutputs && numosOutputs->luxPerUnit > 0.0f ? numosOutputs->luxPerUnit : 1.0f;
      args.evOffset = std::log2(candelaPerUnit * 100.0f / 12.5f);
      args.compensationNightStops = compensationNightStops() * gameNightCompensation();
      args.compensationNightEv = compensationNightEv();
      args.compensationDayEv = compensationDayEv();
    }
    args.demodulateAlbedo = demodulateAlbedo() ? 1u : 0u;
    args.excludeViewModel = excludeViewModel() ? 1u : 0u;
    args.saturatedLightWeight = std::clamp(saturatedLightWeight(), 0.0f, 1.0f);
    args.pixelFloor = std::clamp(pixelFloor(), 1e-8f, 1.0f);
    args.brightLimit = std::max(brightLimit(), 0.0f);
    if (addonFaithful()) {
      // The addon: sky at full weight whatever its brightness, no mean floor, no hold.
      args.skyWeightMax = 1.0f;
      args.skyLumLow = 0.0f;
      args.skyLumHigh = 0.0f;   // high <= low => full weight
      args.meanFloor = 0.0f;
      args.minCoverage = 0.0f;
      args.holdMaxStops = 0.0f;
      args.excludeGlowBeforeSky = 0u;
      args.glowUnitsPerKm = 0.0f;
    } else {
      // The backdrop shown in place of the sky follows the exposure, so it cannot set it.
      args.skyWeightMax = RtxNumos::visibleToCamera() ? std::clamp(skyWeightMax(), 0.0f, 1.0f) : 0.0f;
      args.skyLumLow = std::max(skyLumLow(), 0.0f);
      args.skyLumHigh = std::max(skyLumHigh(), 0.0f);
      args.meanFloor = std::exp2(std::clamp(meanFloorEv(), -24.0f, 8.0f));
      args.minCoverage = std::clamp(minCoverage(), 0.0f, 1.0f);
      args.holdMaxStops = std::clamp(holdMaxStops(), 0.0f, 16.0f);
      // The geometry resolver writes AtmosphereForeground for the sky provider only.
      args.excludeGlowBeforeSky = excludeGlowBeforeSky() && RtxOptions::skyMode() == SkyMode::Numos ? 1u : 0u;
      const numos::FrameOutputs* numosOutputs = device()->getCommon()->metaNumos().outputs();
      args.glowUnitsPerKm = excludeGlowBeforeSurfaces() && RtxOptions::skyMode() == SkyMode::Numos && numosOutputs
        ? numosOutputs->args.worldUnitsPerKm : 0.0f;
      const RtCamera& camera = rtxCtx->getSceneManager().getCamera();
      args.viewTangentY = std::tan(0.5f * camera.getFov());
      args.viewTangentX = args.viewTangentY * camera.getAspectRatio();
      const RtxNumos::GlowFog& fog = device()->getCommon()->metaNumos().glowFog();
      args.glowFogMax = fog.maxShare;
      args.glowFogRadiance = { fog.radiance.x * args.invPreExposure, fog.radiance.y * args.invPreExposure,
                               fog.radiance.z * args.invPreExposure };
      args.glowFogStart = fog.start;
      args.glowFogInverseRange = fog.inverseRange;
      args.glowFogPower = fog.power;
      args.glowFogDisplayBlend = fog.displayBlend ? 1u : 0u;
      args.glowFogCutAtMax = fog.cutAtMax ? 1u : 0u;
      args.glowFogNearRadiance = { fog.nearRadiance.x * args.invPreExposure, fog.nearRadiance.y * args.invPreExposure,
                                   fog.nearRadiance.z * args.invPreExposure };
      args.glowFogSurfaceLight = fog.surfaceLight * args.invPreExposure;
    }
    {
      // The addon's stops-per-second speed as a per-frame fraction, 1 - exp(-dt * speed). dt is wall-clock
      // time (1/60 s before the first measured frame), clamped to [0, 0.25] s so a hitch does not land the
      // whole adaptation in one frame.
      float dt = frameTimeMilliseconds > 0.0f ? frameTimeMilliseconds * 0.001f : (1.0f / 60.0f);
      dt = std::clamp(dt, 0.0f, 0.25f);
      const float speedValue = speed() > 0.0f ? speed() : 0.0f;
      args.adaptation = 1.0f - std::exp(-dt * speedValue);
    }
    // A blend of 0 keeps the adapted exposure. A snap after a reset still happens, because the resolve snaps
    // whenever nothing has been metered since the reset.
    if (PreExposure::stepped()) {
      m_framesSincePreExposureStep = 0;
    }
    if (m_framesSincePreExposureStep < kPreExposureStepHoldFrames) {
      args.adaptation = 0.0f;
    }
    if (m_framesSincePreExposureStep != ~0u) {
      ++m_framesSincePreExposureStep;
    }

    if (args.openLightShare > 0.0f) {
      dispatchOpenLight(*rtxCtx, rtOutput);
    }

    ctx->pushConstants(0, sizeof(args), &args);

    {
      ScopedGpuProfileZone(ctx, "Halo Meter");
      rtxCtx->setFramePassStage(RtxFramePassStage::AutoExposure_Histogram);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_COLOR_INPUT, rtOutput.m_finalOutput.view(Resources::AccessType::Read), nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_ALBEDO_INPUT, rtOutput.m_primaryAlbedo.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_LINEAR_VIEW_Z_INPUT, rtOutput.m_primaryLinearViewZ.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_SHARED_FLAGS_INPUT, rtOutput.m_sharedFlags.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_FOREGROUND_INPUT, rtOutput.m_atmosphereForeground.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT, m_haloPartials.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT, m_haloState.view, nullptr);
      ctx->bindShader(VK_SHADER_STAGE_COMPUTE_BIT, AutoExposureHaloMeterShader::getShader());
      ctx->dispatch(groups.width, groups.height, 1);
    }

    {
      ScopedGpuProfileZone(ctx, "Halo Meter Resolve");
      rtxCtx->setFramePassStage(RtxFramePassStage::AutoExposure_Exposure);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_PARTIALS_INPUT_OUTPUT, m_haloPartials.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_STATE_INPUT_OUTPUT, m_haloState.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_EXPOSURE_OUTPUT, m_exposure.view, nullptr);
      ctx->bindResourceView(AUTO_EXPOSURE_HALO_OPEN_LIGHT_INPUT, m_openLight.view, nullptr);
      ctx->bindShader(VK_SHADER_STAGE_COMPUTE_BIT, AutoExposureHaloResolveShader::getShader());
      ctx->dispatch(1, 1, 1);
    }
  }

  void DxvkAutoExposure::dispatch(
    Rc<DxvkContext> ctx,
    Rc<DxvkSampler> linearSampler,
    const Resources::RaytracingOutput& rtOutput,
    const float frameTimeMilliseconds,
    bool resetHistory) {

    ScopedGpuProfileZone(ctx, "Auto Exposure");

    m_resetState |= resetHistory;

    ctx->setPushConstantBank(DxvkPushConstantBank::RTX);

    if (m_exposure.image.ptr() == nullptr) {
      createResources(ctx);
      m_resetState = true;
    }

    if (m_resetState || !enabled()) {
      // Exposure scale 1.0, so a disabled or reset frame is unmodified.
      VkClearColorValue clearColor;
      clearColor.float32[0] = clearColor.float32[1] = clearColor.float32[2] = clearColor.float32[3] = 1.0f;

      VkImageSubresourceRange subRange = {};
      subRange.layerCount = 1;
      subRange.levelCount = 1;
      subRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

      ctx->clearColorImage(m_exposure.image, clearColor, subRange);

      // The meter snaps on the next frame it runs, as the addon does after its state buffer is cleared.
      m_haloResetState = true;
    }

    if (enabled()) {
      dispatchHaloMeter(ctx, rtOutput, frameTimeMilliseconds);
      PreExposure::queueExposureReadback(ctx.ptr(), m_exposure, m_haloState);
    }
    // The final output still holds the pre-tonemap image here.
    Photometer::queueReadback(ctx.ptr(), rtOutput);

    m_resetState = false;
  }
}
