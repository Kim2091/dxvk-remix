#include "rtx_fork_light_bvh.h"
#include "rtx_host_calibration.h"
#include "rtx_pre_exposure.h"
#include "rtx_numos.h"
#include "rtx_numos_game_fog.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

#include "numos/renderer.h"
#include "numos/weather.h"

#include "rtx_composite.h"
#include "rtx_context.h"
#include "rtx_numos_gpu.h"
#include "rtx_numos_settings.h"
#include "rtx_numos_weather.h"
#include "rtx_options.h"
#include "rtx_perf_log.h"
#include "rtx_global_volumetrics.h"
#include "rtx_debug_view.h"
#include "rtx_light_manager.h"
#include "rtx_fork_camera_origin.h"
#include "rtx_fork_game_state.h"
#include "rtx/pass/common_binding_indices.h"
#include "rtx/pass/instance_definitions.h"
#include "rtx/pass/composite/composite_binding_indices.h"
#include "rtx/pass/raytrace_args.h"
#include "rtx/pass/numos/haze_shaping_bake_indices.h"
#include "rtx_shader_manager.h"
#include "dxvk_scoped_annotation.h"

#include <rtx_shaders/haze_shaping_bake.h>
#include "../../util/util_env.h"
#include "../../util/util_global_time.h"
#include "../../util/log/log.h"
#include "../../util/util_once.h"

namespace dxvk {

  namespace {
    numos::Vector3 toNumos(const Vector3& v) { return numos::Vector3(v.x, v.y, v.z); }
    Vector3 toRemix(const numos::Vector3& v) { return Vector3(v.x, v.y, v.z); }

    // External view indices of NumosGpu.
    constexpr uint32_t kLinearViewZView = 0;
    constexpr uint32_t kBlueNoiseView = 1;
    constexpr uint32_t kShapingAtlasView = 2;

    // Bakes the gobos of the haze's shaped lights into the light shaping atlas (haze_shaping_bake.comp.slang).
    class HazeShapingBakeShader : public ManagedShader {
      SHADER_SOURCE(HazeShapingBakeShader, VK_SHADER_STAGE_COMPUTE_BIT, haze_shaping_bake)

      BINDLESS_ENABLED()

      PUSH_CONSTANTS(HazeShapingBakeArgs)

      BEGIN_PARAMETER()
        COMMON_RAYTRACING_BINDINGS
        STRUCTURED_BUFFER(HAZE_SHAPING_BAKE_BINDING_JOBS)
        RW_TEXTURE2DARRAY(HAZE_SHAPING_BAKE_BINDING_ATLAS_OUTPUT)
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(HazeShapingBakeShader);

    constexpr float kMinDistantHalfAngle = 0.0005f;

    static_assert(sizeof(Camera) == sizeof(numos::Camera), "Remix's Camera and NUMOS's copy of it differ");
    static_assert(sizeof(numos::Camera::viewToWorld) == 16 * sizeof(float), "NUMOS mat4 is not 16 floats");

    std::vector<uint8_t> readFile(const std::string& path) {
      std::ifstream f(path, std::ios::binary);
      if (!f) {
        return {};
      }
      return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }

    // The cloud render variant NUMOS dispatches with these settings, as Renderer::Impl::dispatchCloudRender picks it.
    numos::PassId cloudRenderPass(const numos::Settings& settings) {
      if (settings.cloudProfilingMode == 9) {
        return numos::PassId::cloud_render_reference;
      }
      return settings.cloudPerformancePreset == 1 ? numos::PassId::cloud_render_fast : numos::PassId::cloud_render;
    }

    // Passes NUMOS renders without while their pipelines compile: RtxNumos::holdBackUncompiledPasses switches off
    // the settings that dispatch them.
    bool isOptionalPass(numos::PassId pass) {
      switch (pass) {
      case numos::PassId::cloud_render:
      case numos::PassId::cloud_render_fast:
      case numos::PassId::cloud_render_reference:
      case numos::PassId::cloud_denoise:
      case numos::PassId::cloud_sample_statistics:
      case numos::PassId::cloud_secondary_lut:
      // Haze v3 options that are off by default: NUMOS takes the plain passes while these compile.
      case numos::PassId::haze_v3_fog_light_table:
      case numos::PassId::haze_v3_fog_light_table_check:
      case numos::PassId::haze_v3_lit_medium_table:
      case numos::PassId::haze_v3_lit_medium_roll:
      case numos::PassId::haze_v3_lit_medium_table_roll:
      case numos::PassId::haze_v3_roll_noise_bake:
      case numos::PassId::haze_v3_sky_cell_filter:
      // The half cloud march (rtx.atmosphere.cloudMarchRate 4, cloudMarchHalfAuto), off by default: Auto's own choice
      // runs while these compile.
      case numos::PassId::cloud_render_march_half:
      case numos::PassId::cloud_render_march_half_fast:
      case numos::PassId::cloud_render_rebuild_half:
      case numos::PassId::cloud_render_fallback_half:
      case numos::PassId::cloud_render_fallback_half_fast:
      // The tiles without cloud (rtx.atmosphere.cloudSkipUnseenTiles), off by default: the clouds cover the whole
      // screen while this compiles.
      case numos::PassId::cloud_render_tiles:
      // Work spread over frames (hazeLitMediumInterval 2, aerialPerspectiveFarLutInterval above 1), off by default:
      // the every-frame passes run while these compile.
      case numos::PassId::haze_v3_lit_medium_interval:
      case numos::PassId::haze_v3_lit_medium_roll_interval:
      case numos::PassId::haze_v3_lit_medium_table_interval:
      case numos::PassId::haze_v3_lit_medium_table_roll_interval:
      case numos::PassId::aerial_perspective_far_interval:
      // The sky fog lookup table (hazeSkyFogLut) and its check, off by default: the sky's fog is worked out per pixel
      // while these compile.
      case numos::PassId::haze_v3_sky_fog_lut:
      case numos::PassId::haze_v3_sky_fog_check:
        return true;
      default:
        return false;
      }
    }
  }

  // A game value "r g b amount": the colour (luminance 1) a light of the sky takes, and how much of it, 0 to 1
  // (docs/RemixSkyAPI.md). False = none, the light keeps its own.
  static bool gameLightColor(const char* key, Vector3& color, float& amount) {
    std::string text;
    if (!NumosWeather::gameSky() || !fork_game_state::GameStateStore::get().tryGet(key, text)) {
      return false;
    }
    std::istringstream in(text);
    float r = 0.0f, g = 0.0f, b = 0.0f, share = 0.0f;
    if (!(in >> r >> g >> b >> share)) {
      return false;
    }
    const float luminance = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    if (!std::isfinite(luminance) || !std::isfinite(share) || std::min({ r, g, b }) < 0.0f || luminance <= 1e-6f) {
      return false;
    }
    color = Vector3(r / luminance, g / luminance, b / luminance);
    amount = std::clamp(share, 0.0f, 1.0f);
    return amount > 0.0f;
  }

  struct RtxNumos::Impl {
    NumosGpu gpu;
    numos::Renderer renderer;
    std::vector<numos::LocalLight> localLights;
    numos_game_fog::Smoother gameFog;
    // The haze's light shaping atlas: this frame's bake jobs, the atlas (all mips) and its top mip for the bake.
    std::vector<HazeShapingBakeJob> shapingJobs;
    Resources::Resource shapingAtlas;
    Rc<DxvkImageView> shapingAtlasTop;
    Rc<DxvkBuffer> shapingJobBuffer;
    RtLight* lights[numos::kMaxMoons + 2] = {};

    // Per pass, whether RtxNumos::pipelineReady found its pipeline compiled. A compiled pipeline stays compiled.
    std::vector<bool> passPipelineReady = std::vector<bool>(numos::passCount(), false);
    bool corePipelinesReady = false;
    bool coreWaitLogged = false;
    bool cloudRenderHeldBack = false;
    bool secondaryLutHeldBack = false;
    bool fogLightTableHeldBack = false;
    bool fogLightTableCheckHeldBack = false;
    bool rollNoiseHeldBack = false;
    bool skyCellFilterHeldBack = false;
    bool cloudHalfHeldBack = false;
    bool cloudTilesHeldBack = false;
    bool litMediumIntervalHeldBack = false;
    bool farLutIntervalHeldBack = false;
    bool cloudFogShortcutHeldBack = false;
    bool skyFogLutHeldBack = false;
    bool skyFogLutCheckHeldBack = false;

    explicit Impl(DxvkDevice* device) : gpu(device, env::getDllDirectory() + "/numos/spirv") { }
  };

  RtxNumos::RtxNumos(DxvkDevice* device)
    : CommonDeviceObject(device)
    , m_impl(std::make_unique<Impl>(device)) {
    NumosSettings::installLog();

    DxvkBufferCreateInfo info;
    info.size = align(sizeof(numos::AtmosphereArgs) + 256, 256);  // never written whole: see NumosGpu
    info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.stages = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                  VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    info.access = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_UNIFORM_READ_BIT;
    m_argsBuffer = device->createBuffer(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, DxvkMemoryStats::Category::RTXBuffer,
                                        "NUMOS AtmosphereArgs");
  }

  RtxNumos::~RtxNumos() {
    m_impl->renderer.releaseGpuResources(m_impl->gpu);
  }

  const numos::FrameOutputs* RtxNumos::outputs() const {
    return m_rendering ? &m_impl->renderer.outputs() : nullptr;
  }

  bool RtxNumos::writesUpscalerBiasMask() const {
    return outputs() != nullptr && upscalerSkyMask() != UpscalerSkyMask::Off &&
           (RtxOptions::isDLSSOrRayReconstructionEnabled() || RtxOptions::isFSREnabled());
  }

  bool RtxNumos::writesCloudMotionVectors() const {
    return outputs() != nullptr && cloudMotionVectors();
  }

  NumosGpu& RtxNumos::gpu() {
    return m_impl->gpu;
  }

  numos::Renderer& RtxNumos::renderer() {
    return m_impl->renderer;
  }

  bool RtxNumos::active() const {
    return RtxOptions::skyMode() == SkyMode::Numos && m_impl->gpu.shadersValid();
  }

  bool RtxNumos::hazeReplacesVolumetrics() {
    return RtxOptions::skyMode() == SkyMode::Numos && NumosSettings::resolved().hazeMode != 0;
  }

  void RtxNumos::prewarmShaders() {
    if (RtxOptions::skyMode() == SkyMode::Numos) {
      const numos::Settings& settings = NumosSettings::resolved();
      const bool cloudHalfMarch = settings.cloudMarchRate == 4 || (settings.cloudMarchRate == 0 && settings.cloudMarchHalfAuto);
      m_impl->gpu.prewarmShaders(cloudRenderPass(settings), cloudHalfMarch, settings.hazeSkyFogLut, settings.cloudSkipUnseenTiles);
    }
  }

  bool RtxNumos::optionsHeldBack() const {
    const Impl& i = *m_impl;
    return i.cloudRenderHeldBack || i.secondaryLutHeldBack || i.fogLightTableHeldBack || i.fogLightTableCheckHeldBack ||
           i.rollNoiseHeldBack || i.skyCellFilterHeldBack || i.cloudHalfHeldBack || i.cloudTilesHeldBack ||
           i.litMediumIntervalHeldBack || i.farLutIntervalHeldBack || i.cloudFogShortcutHeldBack || i.skyFogLutHeldBack || i.skyFogLutCheckHeldBack;
  }

  bool RtxNumos::pipelineReady(RtxContext& ctx, numos::PassId pass) {
    const uint32_t index = uint32_t(pass);
    if (!m_impl->passPipelineReady[index]) {
      const Rc<DxvkShader> shader = m_impl->gpu.shaderFor(index);
      // Without the state cache workers nothing compiles ahead of use, so the dispatch compiles the pipeline itself.
      m_impl->passPipelineReady[index] = shader != nullptr &&
        (!ctx.getCommonObjects()->pipelineManager().hasStateCache() || ctx.isComputeShaderPipelineReady(shader));
    }
    return m_impl->passPipelineReady[index];
  }

  bool RtxNumos::corePipelinesReady(RtxContext& ctx) {
    if (m_impl->corePipelinesReady) {
      return true;
    }
    // Every core pass is asked, so that each one's shader is created and queued for compilation.
    bool ready = true;
    for (uint32_t pass = 0; pass < numos::passCount(); ++pass) {
      if (!isOptionalPass(numos::PassId(pass))) {
        ready = pipelineReady(ctx, numos::PassId(pass)) && ready;
      }
    }
    if (!ready) {
      if (!m_impl->coreWaitLogged) {
        m_impl->coreWaitLogged = true;
        Logger::info("[NUMOS] Its shaders are compiling in the background. Until they are ready, there is no NUMOS sky, sun or moon.");
      }
      return false;
    }
    m_impl->corePipelinesReady = true;
    if (m_impl->coreWaitLogged) {
      Logger::info("[NUMOS] Its shaders are compiled, and it draws the sky from this frame on.");
    }
    return true;
  }

  void RtxNumos::holdBackUncompiledPasses(RtxContext& ctx, numos::Settings& settings) {
    // NUMOS treats a held-back pass as switched off. Without the on-screen cloud pass the directly visible sky has
    // no clouds, and its temporal history restarts when it first runs. Without the dome, reflections and indirect
    // light see a cloudless sky, and the dome is rebuilt whole when it first runs.
    if (!settings.debugDispatchCloudRender) {
      m_impl->cloudRenderHeldBack = false;
    } else {
      const numos::PassId cloudPass = cloudRenderPass(settings);
      const bool renderReady = pipelineReady(ctx, cloudPass);
      const bool denoiseReady = pipelineReady(ctx, numos::PassId::cloud_denoise);
      const bool statisticsReady = pipelineReady(ctx, numos::PassId::cloud_sample_statistics);
      const bool heldBack = !(renderReady && denoiseReady && statisticsReady);
      if (heldBack) {
        settings.cloudRenderRTEnable = false;
        settings.debugDispatchCloudRender = false;
      }
      if (heldBack != m_impl->cloudRenderHeldBack) {
        m_impl->cloudRenderHeldBack = heldBack;
        Logger::info(heldBack
          ? str::format("[NUMOS] The on-screen cloud pass (", numos::passInfo(cloudPass).name,
                        ") is compiling in the background. Until it is ready, the sky shows no clouds.")
          : std::string("[NUMOS] The on-screen cloud pass is compiled, and the sky shows its clouds."));
      }
    }
    if (!settings.cloudSecondaryLutEnable) {
      m_impl->secondaryLutHeldBack = false;
    } else {
      const bool heldBack = !pipelineReady(ctx, numos::PassId::cloud_secondary_lut);
      if (heldBack) {
        settings.cloudSecondaryLutEnable = false;
      }
      if (heldBack != m_impl->secondaryLutHeldBack) {
        m_impl->secondaryLutHeldBack = heldBack;
        Logger::info(heldBack
          ? "[NUMOS] The cloud dome pass (cloud_secondary_lut) is compiling in the background. Until it is ready, reflections show no clouds."
          : "[NUMOS] The cloud dome pass is compiled, and reflections show clouds.");
      }
    }
    // Haze v3 speed-ups (all off by default): until their passes are compiled the haze takes the plain passes, which
    // look the same (fog light table, sky cell filter: within half a percent; noise volume: other wisps of the same kind).
    // An option that is off is not held back, so optionsHeldBack only reports options the settings ask for.
    auto holdBack = [&](bool& setting, bool ready, bool& heldBackState, const char* what) {
      if (!setting) {
        heldBackState = false;
        return;
      }
      const bool heldBack = !ready;
      if (heldBack) {
        setting = false;
      }
      if (heldBack != heldBackState) {
        heldBackState = heldBack;
        Logger::info(str::format("[NUMOS] ", what, heldBack
          ? ": its shaders are compiling in the background. Until they are ready, the haze is drawn without it."
          : ": its shaders are compiled, and the haze uses it from this frame on."));
      }
    };
    holdBack(settings.hazeFogLightTable,
             pipelineReady(ctx, numos::PassId::haze_v3_fog_light_table) &&
             pipelineReady(ctx, numos::PassId::haze_v3_lit_medium_table),
             m_impl->fogLightTableHeldBack, "Fog light table (rtx.atmosphere.hazeFogLightTable)");
    if (!settings.hazeFogLightTable) {
      settings.hazeFogLightTableCheck = false;
    }
    holdBack(settings.hazeFogLightTableCheck, pipelineReady(ctx, numos::PassId::haze_v3_fog_light_table_check),
             m_impl->fogLightTableCheckHeldBack, "Fog light table check (rtx.atmosphere.hazeFogLightTableCheck)");
    // With the table on as well, the noise volume needs the lit medium variant that reads both.
    holdBack(settings.hazeRollNoiseTexture,
             pipelineReady(ctx, numos::PassId::haze_v3_roll_noise_bake) &&
             pipelineReady(ctx, numos::PassId::haze_v3_lit_medium_roll) &&
             (!settings.hazeFogLightTable || pipelineReady(ctx, numos::PassId::haze_v3_lit_medium_table_roll)),
             m_impl->rollNoiseHeldBack, "Rolling fog noise texture (rtx.atmosphere.hazeRollNoiseTexture)");
    holdBack(settings.hazeSkyVisibilityCellFilter, pipelineReady(ctx, numos::PassId::haze_v3_sky_cell_filter),
             m_impl->skyCellFilterHeldBack, "Sky light cell smoothing (rtx.atmosphere.hazeSkyVisibilityCellFilter)");

    // The cloud fog shortcut and the sky fog lookup table are read by composite variants (CompositePass), which are
    // compiled only once an option asks for them. The tables variant is the one the options above leave on.
    // The fog light table does the shortcut's work itself, so the shortcut needs no variant while the table is on.
    {
      RtxNumos::CompositeHaze haze;
      haze.tables = settings.hazeFogLightTable || settings.hazeRollNoiseTexture;
      haze.cloudFogShortcut = !settings.hazeFogLightTable;
      haze.skyFogLut = settings.hazeSkyFogLut;
      holdBack(settings.hazeCloudFogShortcut,
               !haze.cloudFogShortcut || CompositePass::skyProviderVariantReady(ctx, haze),
               m_impl->cloudFogShortcutHeldBack, "Cloud fog shortcut (rtx.atmosphere.hazeCloudFogShortcut)");
      haze.cloudFogShortcut = settings.hazeCloudFogShortcut && !settings.hazeFogLightTable;
      haze.skyFogLut = true;
      holdBack(settings.hazeSkyFogLut,
               pipelineReady(ctx, numos::PassId::haze_v3_sky_fog_lut) && CompositePass::skyProviderVariantReady(ctx, haze),
               m_impl->skyFogLutHeldBack, "Sky fog lookup table (rtx.atmosphere.hazeSkyFogLut)");
    }
    // The check compares the lookup table with the full calculation, so it runs only with the table.
    if (!settings.hazeSkyFogLut) {
      settings.hazeSkyFogLutCheck = false;
    }
    holdBack(settings.hazeSkyFogLutCheck, pipelineReady(ctx, numos::PassId::haze_v3_sky_fog_check),
             m_impl->skyFogLutCheckHeldBack, "Sky fog lookup table check (rtx.atmosphere.hazeSkyFogLutCheck)");
    // Options that are numbers rather than switches: held at their "off" value (Auto without the half march, 1)
    // until their passes are compiled, with the same log lines.
    auto holdBackValue = [&](bool wanted, bool ready, bool& heldBackState, const char* what, const char* drawnAs) {
      const bool heldBack = wanted && !ready;
      if (!wanted) {
        heldBackState = false;
      } else if (heldBack != heldBackState) {
        heldBackState = heldBack;
        Logger::info(str::format("[NUMOS] ", what, heldBack
          ? str::format(": its shaders are compiling in the background. Until they are ready, ", drawnAs, ".")
          : std::string(": its shaders are compiled, and it is used from this frame on.")));
      }
      return heldBack;
    };
    {
      const bool wanted = settings.cloudMarchRate == 4 || (settings.cloudMarchRate == 0 && settings.cloudMarchHalfAuto);
      const bool fast = settings.cloudPerformancePreset == 1;
      const bool ready = wanted &&
        pipelineReady(ctx, fast ? numos::PassId::cloud_render_march_half_fast : numos::PassId::cloud_render_march_half) &&
        pipelineReady(ctx, numos::PassId::cloud_render_rebuild_half) &&
        pipelineReady(ctx, fast ? numos::PassId::cloud_render_fallback_half_fast : numos::PassId::cloud_render_fallback_half);
      if (holdBackValue(wanted, ready, m_impl->cloudHalfHeldBack,
                        "Half-rate clouds (rtx.atmosphere.cloudMarchRate 4 / cloudMarchHalfAuto)",
                        "the clouds use Auto's own rate")) {
        settings.cloudMarchRate = 0;
        settings.cloudMarchHalfAuto = false;
      }
    }
    {
      const bool wanted = settings.cloudSkipUnseenTiles;
      if (holdBackValue(wanted, wanted && pipelineReady(ctx, numos::PassId::cloud_render_tiles), m_impl->cloudTilesHeldBack,
                        "Skipping areas without cloud (rtx.atmosphere.cloudSkipUnseenTiles)",
                        "the clouds are worked out for the whole screen")) {
        settings.cloudSkipUnseenTiles = false;
      }
    }
    if (settings.hazeLitMediumInterval < 2) {
      m_impl->litMediumIntervalHeldBack = false;
    } else {
      // The interval variant of the lit medium pass NUMOS picks this frame (table / noise volume as held back above).
      const numos::PassId litPass = settings.hazeFogLightTable
        ? (settings.hazeRollNoiseTexture ? numos::PassId::haze_v3_lit_medium_table_roll_interval
                                         : numos::PassId::haze_v3_lit_medium_table_interval)
        : (settings.hazeRollNoiseTexture ? numos::PassId::haze_v3_lit_medium_roll_interval
                                         : numos::PassId::haze_v3_lit_medium_interval);
      // NUMOS takes the table variant only once the table is valid (a frame after it turns on), so the plain one is
      // needed as well.
      const numos::PassId plainPass = settings.hazeRollNoiseTexture ? numos::PassId::haze_v3_lit_medium_roll_interval
                                                                    : numos::PassId::haze_v3_lit_medium_interval;
      const bool litReady = pipelineReady(ctx, plainPass) && pipelineReady(ctx, litPass);
      if (holdBackValue(true, litReady, m_impl->litMediumIntervalHeldBack,
                        "Haze light every other frame (rtx.atmosphere.hazeLitMediumInterval)",
                        "every slice is lit every frame")) {
        settings.hazeLitMediumInterval = 1;
      }
    }
    if (settings.aerialPerspectiveFarLutInterval < 2) {
      m_impl->farLutIntervalHeldBack = false;
    } else {
      if (holdBackValue(true, pipelineReady(ctx, numos::PassId::aerial_perspective_far_interval),
                        m_impl->farLutIntervalHeldBack,
                        "Distant air spread over frames (rtx.atmosphere.aerialPerspectiveFarLutInterval)",
                        "the distant air is redone every frame")) {
        settings.aerialPerspectiveFarLutInterval = 1;
      }
    }
  }

  void RtxNumos::loadNightSky() {
    const std::string moonMaps = gameMoonMaps();
    if (m_nightSkyLoaded && moonMaps == m_gameMoonMapsLoaded) {
      return;
    }
    m_nightSkyLoaded = true;
    m_gameMoonMapsLoaded = moonMaps;
    const std::string dir = env::getDllDirectory() + "/numos/nightsky/";
    const std::vector<uint8_t> stars = readFile(dir + "stars.bin");
    const std::vector<uint8_t> milkyWay = readFile(dir + "milkyway.bin");
    const std::vector<uint8_t> starlightLow = readFile(dir + "starlight_low.bin");
    const std::vector<uint8_t> moon = readFile(dir + "moon.bin");
    if (stars.empty() || milkyWay.empty() || starlightLow.empty() || moon.empty()) {
      Logger::warn(str::format("[NUMOS] Night sky data missing or incomplete in ", dir,
                               ": no stars, or a plain moon (deploy the whole build output)."));
    }
    // NUMOS copies the data and streams it to the GPU over the next frames.
    numos::NightSkyAssets assets;
    assets.stars = stars.data();               assets.starsSize = stars.size();
    assets.milkyWay = milkyWay.data();         assets.milkyWaySize = milkyWay.size();
    assets.starlightLow = starlightLow.data(); assets.starlightLowSize = starlightLow.size();
    assets.moon = moon.data();                 assets.moonSize = moon.size();
    std::vector<uint8_t> gameMoons[numos::kMaxMoons];
    if (!moonMaps.empty()) {
      for (uint32_t i = 0; i < numos::kMaxMoons; ++i) {
        gameMoons[i] = readFile(moonMaps + "/moon" + std::to_string(i) + ".bin");
        if (!gameMoons[i].empty()) {
          assets.gameMoons[i] = gameMoons[i].data();
          assets.gameMoonSizes[i] = gameMoons[i].size();
          assets.gameMoonOwnColor[i] = true;
        }
      }
      Logger::info(str::format("[NUMOS] Moon surfaces from ", moonMaps, ": ", gameMoons[0].size(), ", ", gameMoons[1].size(), ", ",
                               gameMoons[2].size(), ", ", gameMoons[3].size(), " bytes"));
    }
    m_impl->renderer.setNightSkyAssets(assets);
  }

  void RtxNumos::readGameFog(RtxContext& ctx, bool cut, numos::FrameInputs& in) {
    numos_game_fog::Smoother& smoother = m_impl->gameFog;
    if (!gameFogInHaze()) {
      smoother = numos_game_fog::Smoother();
      return;
    }
    // SceneManager's fog is the first fog of the frame that no medium replaces, the one Remix's own volumetrics
    // and composite use. A fog dense enough to be underwater keeps its fixed-function look and is left out.
    const FogState& fog = ctx.getSceneManager().getFogState();
    float visibility = 0.0f;
    float color[3] = { 1.0f, 1.0f, 1.0f };
    if (fog.mode != frontend::FogMode::None
        && shouldConvertToPhysicalFog(fog, RtxGlobalVolumetrics::waterFogDensityThreshold())) {
      visibility = numos_game_fog::visibilityWorldUnits(static_cast<uint32_t>(fog.mode), fog.scale, fog.end, fog.density);
      for (int i = 0; i < 3; ++i) {
        color[i] = numos_game_fog::srgbToLinear(fog.color[i]);
      }
    }
    constexpr float kHalfLifeSeconds = 0.25f;
    smoother.update(visibility, color, GlobalTime::get().deltaTime(), kHalfLifeSeconds, cut);
    in.hostFogVisibilityWorldUnits = smoother.visibility();
    in.hostFogColor = numos::Vector3(smoother.color[0], smoother.color[1], smoother.color[2]);
  }

  void RtxNumos::gatherLocalLights(RtxContext& ctx) {
    m_impl->localLights.clear();
    m_impl->shapingJobs.clear();
    // Gobo lights that may get a layer of the haze's light shaping atlas: (importance, local light, light buffer index).
    struct ShapingCandidate {
      float importance;
      size_t localLight;
      uint32_t lightIndex;
    };
    std::vector<ShapingCandidate> shapingCandidates;
    const Vector3 cameraPosition = ctx.getSceneManager().getCamera().getPosition(/*freecam=*/true);
    // The light buffer holds the lights in this order (LightManager::getLinearizedLights).
    const std::vector<RtLight*>& sceneLights = ctx.getSceneManager().getLightManager().getLinearizedLights();
    for (uint32_t lightIndex = 0; lightIndex < sceneLights.size(); ++lightIndex) {
      const RtLight* light = sceneLights[lightIndex];
      if (light == nullptr || std::find(std::begin(m_impl->lights), std::end(m_impl->lights), light) != std::end(m_impl->lights)) {
        continue;  // NUMOS's own lights (the lightning sphere) are not local lights of the scene
      }
      numos::LocalLight l;
      const RtLightShaping* shaping = nullptr;
      switch (light->getType()) {
      case RtLightType::Sphere: {
        const RtSphereLight& s = light->getSphereLight();
        l.type = numos::LocalLight::Type::Sphere;
        l.position = toNumos(s.getPosition());
        l.radiance = toNumos(s.getRadiance() * s.getVolumetricRadianceScale());
        l.radius = s.getRadius();
        shaping = &s.getShaping();
        break;
      }
      case RtLightType::Rect: {
        const RtRectLight& r = light->getRectLight();
        l.type = numos::LocalLight::Type::Rect;
        l.position = toNumos(r.getPosition());
        l.radiance = toNumos(r.getRadiance() * r.getVolumetricRadianceScale());
        const Vector2 d = r.getDimensions();
        l.dimensions = numos::Vector2(d.x, d.y);
        shaping = &r.getShaping();
        break;
      }
      case RtLightType::Disk: {
        const RtDiskLight& d = light->getDiskLight();
        l.type = numos::LocalLight::Type::Disk;
        l.position = toNumos(d.getPosition());
        l.radiance = toNumos(d.getRadiance() * d.getVolumetricRadianceScale());
        const Vector2 h = d.getHalfDimensions();
        l.dimensions = numos::Vector2(h.x, h.y);
        shaping = &d.getShaping();
        break;
      }
      case RtLightType::Cylinder: {
        const RtCylinderLight& c = light->getCylinderLight();
        l.type = numos::LocalLight::Type::Cylinder;
        l.position = toNumos(c.getPosition());
        l.radiance = toNumos(c.getRadiance() * c.getVolumetricRadianceScale());
        l.radius = c.getRadius();
        l.axisLength = c.getAxisLength();
        break;
      }
      default:
        // Distant lights light the air through NUMOS's own sun and sky terms.
        continue;
      }
      // The host calibration (rtx_host_calibration.h), as the light buffer carries it: NUMOS's lamp glow and
      // the scene's light agree.
      l.radiance = l.radiance * HostCalibration::lightScale();
      if (shaping != nullptr && shaping->getEnabled()) {
        l.shaped = true;
        l.shapingDirection = toNumos(shaping->getDirection());
        l.cosConeAngle = shaping->getCosConeAngle();
        l.coneSoftness = shaping->getConeSoftness();
        l.focusExponent = shaping->getFocusExponent();
      }
      if (l.shaped && light->getType() == RtLightType::Sphere && light->isGoboRendered()) {
        // Ranked by the light's intensity at the camera: a bright gobo light nearby shows its shafts the most.
        const Vector3 toCamera = cameraPosition - toRemix(l.position);
        const float radianceLuminance = 0.2126f * l.radiance.x + 0.7152f * l.radiance.y + 0.0722f * l.radiance.z;
        const float importance = radianceLuminance * l.radius * l.radius / std::max(dot(toCamera, toCamera), 1e-4f);
        shapingCandidates.push_back({ importance, m_impl->localLights.size(), lightIndex });
      }
      m_impl->localLights.push_back(l);
    }

    // The haze's light shaping atlas (only while the v3 haze replaces the volumetrics): the most important gobo
    // lights get a layer each, the rest light the haze without their gobo.
    if (!hazeReplacesVolumetrics() || shapingCandidates.empty()) {
      return;
    }
    std::sort(shapingCandidates.begin(), shapingCandidates.end(),
              [](const ShapingCandidate& a, const ShapingCandidate& b) { return a.importance > b.importance; });
    const size_t layerCount = std::min<size_t>(shapingCandidates.size(), HAZE_SHAPING_ATLAS_LAYERS);
    for (size_t layer = 0; layer < layerCount; ++layer) {
      numos::LocalLight& l = m_impl->localLights[shapingCandidates[layer].localLight];
      const Vector3 axis = normalize(toRemix(l.shapingDirection));
      // Any direction perpendicular to the axis: the bake and NUMOS's lookup share it.
      const Vector3 helper = std::abs(axis.y) < 0.9f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
      const Vector3 tangent = normalize(cross(axis, helper));
      // The layer's edge is the cone, with the clamp NUMOS applies (hazeLightShaping in lib/haze_v3_lights.slangh).
      const float c = std::clamp(l.cosConeAngle, 1e-3f, 0.9999f);
      HazeShapingBakeJob job = {};
      job.tangent = tangent;
      job.tanHalfAngle = std::sqrt(1.0f - c * c) / c;
      job.lightIndex = shapingCandidates[layer].lightIndex;
      l.shapingLayer = static_cast<int32_t>(layer);
      l.shapingTangent = toNumos(tangent);
      m_impl->shapingJobs.push_back(job);
    }
  }

  void RtxNumos::bakeShapingAtlas(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput) {
    const uint32_t jobCount = static_cast<uint32_t>(m_impl->shapingJobs.size());
    if (jobCount == 0 || m_impl->shapingAtlasTop == nullptr) {
      return;
    }
    ScopedGpuProfileZone(&ctx, "Haze Shaping Bake");
    if (m_impl->shapingJobBuffer == nullptr) {
      DxvkBufferCreateInfo info;
      info.size = sizeof(HazeShapingBakeJob) * HAZE_SHAPING_ATLAS_LAYERS;
      info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
      info.stages = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
      info.access = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
      m_impl->shapingJobBuffer = ctx.getDevice()->createBuffer(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                               DxvkMemoryStats::Category::RTXBuffer, "NUMOS haze shaping jobs");
    }
    ctx.writeToBuffer(m_impl->shapingJobBuffer, 0, sizeof(HazeShapingBakeJob) * jobCount, m_impl->shapingJobs.data());

    ctx.bindCommonRayTracingResources(rtOutput);
    ctx.bindResourceBuffer(HAZE_SHAPING_BAKE_BINDING_JOBS,
                           DxvkBufferSlice(m_impl->shapingJobBuffer, 0, m_impl->shapingJobBuffer->info().size));
    ctx.bindResourceView(HAZE_SHAPING_BAKE_BINDING_ATLAS_OUTPUT, m_impl->shapingAtlasTop, nullptr);
    HazeShapingBakeArgs args = {};
    args.size = HAZE_SHAPING_ATLAS_SIZE;
    args.jobCount = jobCount;
    ctx.pushConstants(0, sizeof(args), &args);
    ctx.bindShader(VK_SHADER_STAGE_COMPUTE_BIT, HazeShapingBakeShader::getShader());
    ctx.dispatch(HAZE_SHAPING_ATLAS_SIZE / 8, HAZE_SHAPING_ATLAS_SIZE / 8, jobCount);
    // The haze reads the atlas at the mip of its footprint.
    ctx.generateMipmaps(m_impl->shapingAtlas.view, VK_FILTER_LINEAR);
  }

  Vector4 RtxNumos::layerFog() {
    const float range = (layerFogEndMeters() - layerFogStartMeters()) * RtxOptions::getMeterToWorldUnitScale();
    if (!(layerFogMax() > 0.0f) || !std::isfinite(range) || !(range > 0.0f)) {
      return Vector4(0.0f, 0.0f, 1.0f, 0.0f);
    }
    return Vector4(std::max(layerFogStartMeters(), 0.0f) * RtxOptions::getMeterToWorldUnitScale(), 1.0f / range,
                   std::clamp(layerFogPower(), 0.05f, 8.0f), std::min(layerFogMax(), 1.0f));
  }

  SkyPaletteArgs RtxNumos::skyPalette() {
    const auto unit = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f; };
    // Display colours, in linear light with a strongest channel of 1. Black has no hue: white then.
    const auto hue = [&unit](const Vector3& color) {
      const float r = std::pow(unit(color.x), 2.2f), g = std::pow(unit(color.y), 2.2f), b = std::pow(unit(color.z), 2.2f);
      const float top = std::max({ r, g, b });
      return top > 1e-6f ? vec3(r / top, g / top, b / top) : vec3(1.0f, 1.0f, 1.0f);
    };
    SkyPaletteArgs args = {};
    args.amount = visibleToCamera() ? unit(paletteAmount()) : 0.0f;
    args.zenith = hue(paletteZenith());
    args.middle = hue(paletteMiddle());
    args.horizon = hue(paletteHorizon());
    args.clouds = hue(paletteClouds());
    args.haze = paletteHaze().x < 0.0f ? vec3(-1.0f, -1.0f, -1.0f) : hue(paletteHaze());
    args.cloudLimit = std::isfinite(paletteCloudLimit()) ? std::clamp(paletteCloudLimit(), 0.01f, 16.0f) : 1.0f;
    args.cloudCover = unit(paletteCloudCover());
    // A sky four times over the limit is as bright at every contrast.
    constexpr float kLeastRise = 0.25f, kKept = 4.0f;
    args.limitRise = std::isfinite(displayLimitContrast()) ? std::clamp(displayLimitContrast(), kLeastRise, 0.9f) : kLeastRise;
    args.limitBend = std::pow(kKept, (kLeastRise - args.limitRise) / (1.0f - args.limitRise));
    return args;
  }

  void RtxNumos::beginFrame(RtxContext& ctx, RaytraceArgs& constants) {
    constants.skyRadianceUnscale = 1.0f;
    constants.skyArgsProbe = 0u;
    constants.sunReflectionFogPower = std::clamp(sunReflectionFogPower(), 1.0f, 16.0f);
    constants.skyBelowHorizonLight = std::clamp(belowHorizonLight(), 0.0f, 1.0f);
    {
      // __sky.shadeLight = "r g b amount": the colour a game lights its shade with (docs/RemixSkyAPI.md).
      constants.skyShadeColor = vec3(1.0f, 1.0f, 1.0f);
      constants.skyShadeAmount = 0.0f;
      Vector3 color;
      float amount = 0.0f;
      if (gameLightColor("__sky.shadeLight", color, amount)) {
        constants.skyShadeColor = vec3(color.x, color.y, color.z);
        constants.skyShadeAmount = amount;
      }
    }
    constants.skyVisibleToCamera = visibleToCamera() ? 1u : 0u;
    {
      const auto gain = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 16.0f) : 1.0f; };
      const Vector3 display = displayGain();
      constants.skyDisplayGain = vec3(gain(display.x), gain(display.y), gain(display.z));
      constants.waterSkyLight = gain(waterLight());
      constants.waterSkyShade = std::isfinite(waterShade()) ? std::clamp(waterShade(), 0.0f, 1.0f) : 1.0f;
    }
    {
      // Its colours are display colours, so its white sits at a level of the picture, whatever the exposure is.
      // While the sky is shown there is no backdrop, and skyBackdropRadiance holds the sky's own limit instead
      // (rtx.skyProvider.displayLimit, 0 = none; geometry_resolver.slangh and CompositeArgs::skyDisplayLimit).
      const float exposure = PreExposure::trackedExposure();
      const auto toShader = [](const Vector3& c) { return vec3(c.x, c.y, c.z); };
      constants.skyBackdropZenith = toShader(backdropZenith());
      constants.skyBackdropMiddle = toShader(backdropMiddle());
      constants.skyBackdropHorizon = toShader(backdropHorizon());
      constants.skyBackdropRadiance = std::isfinite(exposure) && exposure > 0.0f
        ? std::clamp(visibleToCamera() ? displayLimit() : backdropDisplayLevel(), 0.0f, 16.0f) / exposure * PreExposure::get()
        : 0.0f;
      const float toRadiance = visibleToCamera() && std::isfinite(exposure) && exposure > 0.0f ? PreExposure::get() / exposure : 0.0f;
      const auto least = [toRadiance](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 16.0f) * toRadiance : 0.0f; };
      const Vector3 darkest = displayFloor();
      constants.skyDisplayFloor = vec3(least(darkest.x), least(darkest.y), least(darkest.z));
      constants.skyPalette = skyPalette();
      // An emitter of intensity 1 has the radiance emissiveScale x the pre-exposure.
      const float emitter = RtxOptions::emissiveIntensity() * HostCalibration::emissiveScale() * PreExposure::get();
      const bool layers = !visibleToCamera() && constants.skyBackdropRadiance > 0.0f && emitter > 0.0f;
      constants.skyBackdropLayerDistance = layers
        ? std::max(backdropLayerDistanceMeters(), 0.0f) * RtxOptions::getMeterToWorldUnitScale() : 0.0f;
      constants.skyBackdropLayerGain = layers ? std::min(constants.skyBackdropRadiance / emitter, 16777216.0f) : 1.0f;
    }
    {
      m_glowFog = GlowFog();
      const float exposure = PreExposure::trackedExposure();
      const float unitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
      const float range = (glowFogEndMeters() - glowFogStartMeters()) * unitsPerMeter;
      if (glowFogMax() > 0.0f && range > 0.0f && std::isfinite(exposure) && exposure > 0.0f) {
        // A display colour, so its white sits at a level of the picture, like the backdrop's.
        const float white = std::clamp(glowFogDisplayLevel(), 0.0f, 16.0f) / exposure * PreExposure::get();
        const auto channel = [white](float c) { return std::pow(std::clamp(c, 0.0f, 1.0f), 2.2f) * white; };
        const auto radiance = [&channel](const Vector3& c) { return Vector3(channel(c.x), channel(c.y), channel(c.z)); };
        const Vector3 nearColor = glowFogNearColor();
        m_glowFog.radiance = radiance(glowFogColor());
        m_glowFog.nearRadiance = std::min({ nearColor.x, nearColor.y, nearColor.z }) >= 0.0f ? radiance(nearColor) : m_glowFog.radiance;
        m_glowFog.maxShare = std::clamp(glowFogMax(), 0.0f, 1.0f);
        m_glowFog.start = std::max(glowFogStartMeters(), 0.0f) * unitsPerMeter;
        m_glowFog.inverseRange = 1.0f / range;
        m_glowFog.power = std::clamp(glowFogPower(), 0.05f, 8.0f);
        m_glowFog.displayBlend = glowFogDisplayBlend();
        m_glowFog.cutAtMax = glowFogCutAtMax();
        m_glowFog.surfaceLight = glowFogSurfaceLight() > 0.0f ? std::pow(std::min(glowFogSurfaceLight(), 16.0f), 2.2f) * white : 0.0f;
        // Glowing layers have a level of their own (rtx.hostCalibration.emissiveBlendMinDisplayLevel). The host's fog in their color
        // is multiplied by their picture, a cloud's is about 0.85 (0.7 as light), so they need 1.4 times the level of the fog. While
        // the glowing fog is only a part of the game's (dusk), so is the lift.
        const float whole = layerFog().w;
        const float shown = HostCalibration::emissiveBlendOne(RtxOptions::emissiveIntensity(), exposure) * exposure;
        if (whole > 0.0f && std::isfinite(shown) && shown > 0.0f) {
          const float lift = std::clamp(1.4f * glowFogDisplayLevel() / shown, 1.0f, 8.0f);
          m_glowFog.layerLift = 1.0f + (lift - 1.0f) * std::min(m_glowFog.maxShare / whole, 1.0f);
        }
      }
    }
    constants.indirectHazeWeight = 1.0f;
    if (!m_argsCleared) {
      ctx.clearBuffer(m_argsBuffer, 0, m_argsBuffer->info().size, 0);
      m_argsCleared = true;
    }

    const bool shadersLoaded = active();
    if (!shadersLoaded || !corePipelinesReady(ctx)) {
      if (RtxOptions::skyMode() == SkyMode::Numos) {
        // NUMOS was chosen but cannot run (its shaders did not load or are still compiling): the shaders
        // must not treat the sky as NUMOS's either, or every miss would read args nobody wrote.
        constants.skyMode = 0u;
        if (!shadersLoaded) {
          ONCE(Logger::err("[NUMOS] rtx.skyMode is NUMOS but its shaders did not load; the sky falls back to the skybox."));
        }
      }
      if (m_rendering) {
        dropLights();
        m_rendering = false;
        LightBvh::setSkyProviderRendering(false);
      }
      m_impl->gpu.endFrame();
      return;
    }

    m_postDepthDone = false;
    loadNightSky();
    // The user's settings with the weather presets blended over them (rtx_numos_weather.h). The weather
    // reaches NUMOS inside the settings, so FrameInputs::weather stays null.
    numos::Settings settings = ctx.getCommonObjects()->metaNumosWeather().update(NumosSettings::resolved(),
                                                                                 GlobalTime::get().deltaTime());
    holdBackUncompiledPasses(ctx, settings);
    numos::FrameInputs in;
    readGameLightning(settings, in);
    m_impl->renderer.setSettings(settings);

    Rc<DxvkContext> dxvkCtx = &ctx;
    const uint32_t deviceFrame = ctx.getDevice()->getCurrentFrameId();
    m_impl->gpu.beginFrame(dxvkCtx, deviceFrame);

    SceneManager& scene = ctx.getSceneManager();
    const CameraManager& cameraManager = scene.getCameraManager();
    const RtCamera& camera = scene.getCamera();
    Resources& resources = ctx.getResourceManager();

    in.frameIndex = m_frameIndex;
    in.deltaSeconds = GlobalTime::get().deltaTime();
    in.cameraCut = cameraManager.getLastCameraCutFrameId() + 1u >= deviceFrame;
    if (in.cameraCut) {
      m_lastCameraCutFrame = m_frameIndex;
    }
    in.lastCameraCutFrame = m_lastCameraCutFrame;
    in.worldChanged = worldChangeCount() != m_lastWorldChangeCount;
    m_lastWorldChangeCount = worldChangeCount();
    // The game's interior flag (docs/RemixSkyAPI.md, "Interiors"): the plugin holds the last exterior weather
    // indoors, so this is what tells NUMOS the sky is gone.
    // __sky.interior picks the indoor medium only. __sky.sealed says the plugin verified that no window or door
    // lets daylight in, which takes the sun and the sky out of the haze.
    {
      std::string value;
      in.interior = fork_game_state::GameStateStore::get().tryGet("__sky.interior", value) && value == "1";
      value.clear();
      in.sealed = in.interior && fork_game_state::GameStateStore::get().tryGet("__sky.sealed", value) && value == "1";
    }
    readGameFog(ctx, in.cameraCut || in.worldChanged, in);

    Camera shaderCamera = camera.getShaderConstants(/*freecam=*/true);
    {
      // NUMOS's temporal filters keep an accumulated, jitter-free history and find it through
      // prevWorldToProjectionJittered, which numos::makeCamera builds from the previous view and
      // projection with THIS frame's jitter: a fresh sample's world point then lands on the pixel the
      // history keeps for it (the TAA reprojection of the pixel centre). Remix's Camera puts the
      // previous frame's jitter there (right for its own reprojection of single jittered samples);
      // given to NUMOS it shifts the history by the jitter difference every frame, a bilinear
      // resample that wobbles fine cloud detail and blurs it. Remix jitters a projection by adding
      // the clip-space offset to two of its entries (RtCamera::applyJitterTo), so the difference of
      // this frame's matrices is exactly this frame's jitter.
      const Matrix4d jitter = camera.getViewToProjectionJittered() - camera.getViewToProjection();
      const Matrix4d prevViewToProjectionJittered = camera.getPreviousViewToProjection() + jitter;
      const Matrix4d& prevWorldToView = camera.getPreviousWorldToView(/*freecam=*/true);
      shaderCamera.prevWorldToProjectionJittered = prevViewToProjectionJittered * prevWorldToView;
      shaderCamera.prevProjectionToViewJittered = inverse(prevViewToProjectionJittered);
      shaderCamera.projectionToPrevProjectionJittered = prevViewToProjectionJittered * prevWorldToView
        * camera.getViewToWorld(/*freecam=*/true) * camera.getProjectionToViewJittered();
    }
    std::memcpy(&in.camera, &shaderCamera, sizeof(Camera));
    std::memcpy(in.viewToWorld, &in.camera.viewToWorld, sizeof(in.viewToWorld));
    std::memcpy(in.projectionToView, &in.camera.projectionToView, sizeof(in.projectionToView));
    in.cameraPosition = toNumos(camera.getPosition(/*freecam=*/true));
    in.cameraPositionGame = toNumos(camera.getPosition(/*freecam=*/false));
    in.cameraForward = toNumos(normalize(camera.getDirection(/*freecam=*/true)));

    in.zUp = RtxOptions::zUp();
    in.hostUnitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
    const RenderOrigin& renderOrigin = scene.renderOrigin();
    in.hasWorldOrigin = WorldOrigin::enable() && renderOrigin.valid();
    in.worldOrigin = in.hasWorldOrigin ? toNumos(Vector3(renderOrigin.origin())) : numos::Vector3();

    const VkExtent3D renderExtent = resources.getDownscaleDimensions();
    in.renderWidth = renderExtent.width;
    in.renderHeight = renderExtent.height;
    // The upscaler's output: with the render size it sets NUMOS's automatic cloud march rate.
    const VkExtent3D outputExtent = resources.getTargetDimensions();
    in.outputWidth = outputExtent.width;
    in.outputHeight = outputExtent.height;

    in.opaqueTlas = m_impl->gpu.setExternalAccel(resources.getTLAS(Tlas::Opaque).accelStructure);
    // Water is a translucent instance in the opaque TLAS, so the ground probes stand on its surface, not the bed.
    in.groundSurfaceMask = OBJECT_MASK_TRANSLUCENT;
    in.blueNoise = m_impl->gpu.setExternalView(kBlueNoiseView, resources.getBlueNoiseTexture(dxvkCtx));

    gatherLocalLights(ctx);
    in.localLights = m_impl->localLights.data();
    in.localLightCount = uint32_t(m_impl->localLights.size());
    if (!m_impl->shapingJobs.empty()) {
      if (m_impl->shapingAtlas.image == nullptr) {
        constexpr uint32_t kMips = 8;  // 128 down to 1
        static_assert((1u << (kMips - 1)) == HAZE_SHAPING_ATLAS_SIZE, "the atlas's mip chain does not end at 1x1");
        m_impl->shapingAtlas = Resources::createImageResource(dxvkCtx, "NUMOS haze shaping atlas",
          VkExtent3D { HAZE_SHAPING_ATLAS_SIZE, HAZE_SHAPING_ATLAS_SIZE, 1 }, VK_FORMAT_R16G16B16A16_SFLOAT,
          HAZE_SHAPING_ATLAS_LAYERS, VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D_ARRAY, 0, VK_IMAGE_USAGE_STORAGE_BIT,
          VkClearColorValue { { 1.0f, 1.0f, 1.0f, 1.0f } }, kMips);
        DxvkImageViewCreateInfo top;
        top.type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        top.format = VK_FORMAT_R16G16B16A16_SFLOAT;
        top.usage = VK_IMAGE_USAGE_STORAGE_BIT;
        top.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        top.minLevel = 0;
        top.numLevels = 1;
        top.minLayer = 0;
        top.numLayers = HAZE_SHAPING_ATLAS_LAYERS;
        m_impl->shapingAtlasTop = ctx.getDevice()->createImageView(m_impl->shapingAtlas.image, top);
      }
      in.lightShapingAtlas = m_impl->gpu.setExternalView(kShapingAtlasView, m_impl->shapingAtlas.view);
      in.lightShapingLayers = uint32_t(m_impl->shapingJobs.size());
      in.lightShapingSize = HAZE_SHAPING_ATLAS_SIZE;
    }
    in.hostSkyOverride = scene.getLightManager().getDomeLightArgs().active;
    m_hostSkyOverride = in.hostSkyOverride;
    in.volumetricsHandoffWorldUnits = RtxGlobalVolumetrics::enabledThisFrame()
      ? RtxGlobalVolumetrics::froxelMaxDistanceMeters() * RtxOptions::getMeterToWorldUnitScale() : 0.0f;
    in.hostLocalLightInjection = false;
    // Every reader of apNearScatter under haze v3 goes through NUMOS's helpers (the composite, numosApplyHaze,
    // hazeGlow, the check views, and hazeIntegratedRead in raster_particles_host_air.slangh), so
    // rtx.atmosphere.hazeSunPhasePerPixel may double the volume's depth for the sun's lobes.
    in.hostReadsSunLobe = true;
    in.debugViewActive = ctx.getCommonObjects()->metaDebugView().getDebugViewIndex() != DEBUG_VIEW_DISABLED;
    in.weather = nullptr;

    m_impl->renderer.beginFrame(m_impl->gpu, in);
    ++m_frameIndex;

    const numos::FrameOutputs& out = m_impl->renderer.outputs();
    // A partial write (the buffer has a tail pad): DXVK updates it in place in the command stream,
    // ordered before this frame's readers, instead of renaming it under bindings already taken.
    ctx.writeToBuffer(m_argsBuffer, 0, sizeof(numos::AtmosphereArgs), &out.args);
    syncLights(ctx, out);

    // NUMOS's radiance carries its own pre-exposure R; the renderer's is P (rtx_pre_exposure.h).
    const float radianceScale = out.radianceScale > 0.0f ? out.radianceScale : 1.0f;
    constants.skyRadianceUnscale = PreExposure::get() / radianceScale;
    constants.skyArgsProbe = argsProbe() ? (out.args.cloudRenderFrameIdx | 0x80000000u) : 0u;
    updateIndirectHazeWeight(out.args);
    constants.indirectHazeWeight = m_indirectHazeWeight;
    m_rendering = true;
    LightBvh::setSkyProviderRendering(true);
  }

  // The fog's vertical optical depth is its column from the ground up: fogExtinctionPerKm x fogScaleHeightKm, times the
  // fog's density at the ground over its density at the fog base. A camera above the ground sees less fog than that,
  // so the weight errs towards keeping the fog. An interior's fog is even through the room (scale height 1e4 km), and a
  // test medium is not a height fog, so both keep the full fog in Automatic.
  void RtxNumos::updateIndirectHazeWeight(const numos::AtmosphereArgs& args) {
    const float scaleHeightKm = std::max(args.fogScaleHeightKm, 1e-4f);
    const float groundOverBase = std::exp(std::min(args.fogBaseAltitudeKm / scaleHeightKm, 10.0f));
    const float depth = std::max(args.fogExtinctionPerKm, 0.0f) * scaleHeightKm * groundOverBase;
    m_indirectHazeFogDepth = std::isfinite(depth) ? depth : FLT_MAX;
    switch (indirectHaze()) {
    case IndirectHaze::Off:
      m_indirectHazeWeight = 0.0f;
      break;
    case IndirectHaze::Automatic: {
      if (args.hazeInterior || args.hazeTestMedium) {
        m_indirectHazeWeight = 1.0f;
        break;
      }
      const float minDepth = std::max(indirectHazeMinFogDepth(), 0.0f);
      if (minDepth <= 0.0f) {
        m_indirectHazeWeight = m_indirectHazeFogDepth > 0.0f ? 1.0f : 0.0f;
        break;
      }
      const float t = std::clamp((m_indirectHazeFogDepth - minDepth) / minDepth, 0.0f, 1.0f);
      m_indirectHazeWeight = t * t * (3.0f - 2.0f * t);
      break;
    }
    case IndirectHaze::Full:
    default:
      m_indirectHazeWeight = 1.0f;
      break;
    }
  }

  void RtxNumos::dropLights() {
    for (RtLight*& light : m_impl->lights) {
      if (light != nullptr) {
        light->markForGarbageCollection();
        light = nullptr;
      }
    }
  }

  // The game-reported lightning convention is described in docs/RemixSkyAPI.md, "Lightning from the game".
  void RtxNumos::readGameLightning(numos::Settings& settings, numos::FrameInputs& in) {
    auto& gameState = fork_game_state::GameStateStore::get();
    std::string fromGame;
    if (gameState.tryGet("__sky.lightningFromGame", fromGame) && fromGame == "1") {
      settings.lightningStrikesPerMinute = 0.0f;
    }

    std::string strike;
    if (!gameState.tryGet("__sky.lightningStrike", strike) || strike == m_lastGameStrike) {
      return;
    }
    m_lastGameStrike = strike;

    std::istringstream fields(strike);
    uint64_t count = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    in.lightningStrike = true;
    if (fields >> count >> x >> y >> z) {
      in.lightningStrikeAtPosition = true;
      in.lightningStrikePosition = numos::Vector3(x, y, z);
    }
    static uint32_t s_logged = 0;
    if (s_logged < 8) {
      ++s_logged;
      Logger::info(str::format("[NUMOS] Game lightning strike \"", strike, "\" (lightning ",
                               settings.lightningEnable ? "on" : "off", ")."));
    }
  }

  void RtxNumos::syncLights(RtxContext& ctx, const numos::FrameOutputs& outputs) {
    LightManager& lightManager = ctx.getSceneManager().getLightManager();
    const float invScale = 1.0f / (outputs.radianceScale > 0.0f ? outputs.radianceScale : 1.0f);

    // A capped trace of the flashes, to check them against the game's strikes.
    {
      static bool s_flashOn = false;
      static uint32_t s_flashLogs = 0;
      const numos::EmittedLight& flash = outputs.lights[numos::FrameOutputs::kLightningLight];
      if (flash.active && !s_flashOn && s_flashLogs < 16) {
        ++s_flashLogs;
        Logger::info(str::format("[NUMOS] Lightning flash at (", flash.position.x, ", ", flash.position.y, ", ",
                                 flash.position.z, ")."));
      }
      s_flashOn = flash.active;
    }

    Vector3 sunColor;
    float sunColorAmount = 0.0f;
    gameLightColor("__sky.sunLight", sunColor, sunColorAmount);

    for (uint32_t i = 0; i < std::size(m_impl->lights); ++i) {
      const numos::EmittedLight& emitted = outputs.lights[i];
      RtLight*& slot = m_impl->lights[i];
      Vector3 radiance(std::max(emitted.radiance.x * invScale, 0.0f), std::max(emitted.radiance.y * invScale, 0.0f),
                       std::max(emitted.radiance.z * invScale, 0.0f));
      if (i == numos::FrameOutputs::kSunLight && sunColorAmount > 0.0f) {
        // As bright as before, on surfaces only: the sky, the clouds and the haze have the sun's own colour.
        const float luminance = 0.2126f * radiance.x + 0.7152f * radiance.y + 0.0722f * radiance.z;
        radiance = radiance * (1.0f - sunColorAmount) + sunColor * (luminance * sunColorAmount);
      }

      std::optional<RtLight> light;
      if (emitted.active) {
        if (emitted.type == numos::EmittedLight::Type::Distant) {
          if (auto distant = RtDistantLight::tryCreate(toRemix(emitted.direction),
                                                       std::max(emitted.halfAngle, kMinDistantHalfAngle), radiance)) {
            light.emplace(*distant);
          }
        } else {
          if (auto sphere = RtSphereLight::tryCreate(toRemix(emitted.position), radiance, emitted.radius, RtLightShaping())) {
            light.emplace(*sphere);
          }
        }
      }

      if (!light) {
        if (slot != nullptr) {
          slot->markForGarbageCollection();
          slot = nullptr;
        }
        continue;
      }

      light->isDynamic = true;
      light->isSkyProviderLight = true;  // physical: not scaled by the host calibration
      light->atmosphereCloudShadowed = emitted.cloudShadowed;
      if (slot == nullptr) {
        slot = lightManager.createExternallyTrackedLight(*light);
      } else {
        lightManager.updateExternallyTrackedLight(slot, *light);
      }
    }
  }

  void RtxNumos::dispatchPostDepth(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput) {
    if (!m_rendering) {
      return;
    }
    const numos::GpuHandle linearViewZ = m_impl->gpu.setExternalView(kLinearViewZView, rtOutput.m_primaryLinearViewZ.view);
    // The gobos of this frame's shaped lights, before the haze reads them.
    bakeShapingAtlas(ctx, rtOutput);
    if (RtxPerfLog::splitAtmosphereStages()) {
      ctx.recordGpuStageTiming("NumosShapingBake");
    }
    m_impl->renderer.dispatchPostDepth(m_impl->gpu, linearViewZ, m_missLinearViewZ);
    m_postDepthDone = true;
    // NUMOS republishes its args after the cloud pass (whether it ran, its history state): the
    // composite reads those. Same partial, in-place write as in beginFrame.
    ctx.writeToBuffer(m_argsBuffer, 0, sizeof(numos::AtmosphereArgs), &m_impl->renderer.outputs().args);
    m_impl->gpu.endFrame();
  }

  void RtxNumos::bindCommonResources(RtxContext& ctx) {
    const numos::FrameOutputs* o = outputs();
    Resources& resources = ctx.getResourceManager();
    const Rc<DxvkSampler> fallbackSampler =
      resources.getSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

    auto view = [&](numos::GpuHandle h) { return o ? m_impl->gpu.view(h) : Rc<DxvkImageView>(); };
    auto sampler = [&](numos::GpuHandle h) {
      Rc<DxvkSampler> s = o ? m_impl->gpu.sampler(h) : Rc<DxvkSampler>();
      return s != nullptr ? s : fallbackSampler;
    };
    auto buffer = [&](numos::GpuHandle h) {
      Rc<DxvkBuffer> b = o ? m_impl->gpu.buffer(h) : Rc<DxvkBuffer>();
      return b != nullptr ? DxvkBufferSlice(b) : DxvkBufferSlice();
    };

    ctx.bindResourceBuffer(BINDING_SKY_ARGS, DxvkBufferSlice(m_argsBuffer, 0, sizeof(numos::AtmosphereArgs)));
    ctx.bindResourceView(BINDING_ATMOSPHERE_TRANSMITTANCE_LUT, view(o ? o->transmittanceLut : 0), nullptr);
    ctx.bindResourceView(BINDING_ATMOSPHERE_MULTISCATTERING_LUT, view(o ? o->multiscatteringLut : 0), nullptr);
    ctx.bindResourceView(BINDING_ATMOSPHERE_SKY_VIEW_LUT, view(o ? o->skyViewLut : 0), nullptr);
    ctx.bindResourceSampler(BINDING_ATMOSPHERE_SKY_VIEW_SAMPLER, sampler(o ? o->skyViewSampler : 0));
    ctx.bindResourceView(BINDING_ATMOSPHERE_CLOUD_SKY_TRANSMITTANCE_LUT, view(o ? o->cloudSkyTransmittanceLut : 0), nullptr);
    ctx.bindResourceView(BINDING_ATMOSPHERE_CLOUD_SHADOW_MAP, view(o ? o->cloudShadowMap : 0), nullptr);
    ctx.bindResourceSampler(BINDING_ATMOSPHERE_CLOUD_NOISE_SAMPLER, sampler(o ? o->cloudNoiseSampler : 0));
    ctx.bindResourceView(BINDING_ATMOSPHERE_CLOUD_SECONDARY_LUT, view(o ? o->cloudSecondaryLut : 0), nullptr);
    ctx.bindResourceBuffer(BINDING_NIGHT_SKY_STAR_CELLS, buffer(o ? o->nightSkyStarCells : 0));
    ctx.bindResourceBuffer(BINDING_NIGHT_SKY_STARS, buffer(o ? o->nightSkyStars : 0));
    ctx.bindResourceBuffer(BINDING_NIGHT_SKY_MILKY_WAY, buffer(o ? o->nightSkyMilkyWay : 0));
    ctx.bindResourceView(BINDING_NIGHT_SKY_STARLIGHT_LOW, view(o ? o->nightSkyStarlightLow : 0), nullptr);
    ctx.bindResourceView(BINDING_NIGHT_SKY_MOON, view(o ? o->nightSkyMoon : 0), nullptr);
  }

  bool RtxNumos::publishesHazeTables() const {
    const numos::FrameOutputs* o = outputs();
    return o != nullptr && (o->hazeFogLightTable != 0 || o->hazeRollNoise != 0);
  }

  RtxNumos::CompositeHaze RtxNumos::configuredCompositeHaze() {
    CompositeHaze haze;
    if (hazeReplacesVolumetrics()) {
      const numos::Settings& settings = NumosSettings::resolved();
      haze.tables = settings.hazeFogLightTable || settings.hazeRollNoiseTexture;
      haze.cloudFogShortcut = settings.hazeCloudFogShortcut && !settings.hazeFogLightTable;
      haze.skyFogLut = settings.hazeSkyFogLut;
    } else {
      haze.legacy = true;
    }
    return haze;
  }

  RtxNumos::CompositeHaze RtxNumos::compositeHaze() const {
    CompositeHaze haze;
    const numos::FrameOutputs* o = outputs();
    if (o != nullptr) {
      haze.legacy = o->args.apHazeMode == 0u;
      haze.tables = o->hazeFogLightTable != 0 || o->hazeRollNoise != 0;
      haze.cloudFogShortcut = o->hazeCloudFogShortcut && o->hazeFogLightTable == 0;
      haze.skyFogLut = o->hazeSkyFogLut != 0;
    }
    return haze;
  }

  void RtxNumos::bindCompositeResources(RtxContext& ctx, uint32_t& skyProviderActive, float& skyWorldUnitsPerKm,
                                        float& skyRadianceScale, uint32_t& skyHostSkyOverride,
                                        uint32_t& skyCloudsValid) {
    const numos::FrameOutputs* o = outputs();
    skyProviderActive = o ? 1u : 0u;
    skyWorldUnitsPerKm = o ? o->args.worldUnitsPerKm : 1000.0f * RtxOptions::getMeterToWorldUnitScale();
    // The composite takes the pre-exposed (x P) image into NUMOS's scale (x R) and back.
    skyRadianceScale = (o && o->radianceScale > 0.0f ? o->radianceScale : 1.0f) * PreExposure::inverse();
    skyHostSkyOverride = m_hostSkyOverride ? 1u : 0u;

    Resources& resources = ctx.getResourceManager();
    const Rc<DxvkSampler> fallbackSampler =
      resources.getSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    NumosGpu& gpu = m_impl->gpu;
    auto view = [&](numos::GpuHandle h) { return o ? gpu.view(h) : Rc<DxvkImageView>(); };
    auto sampler = [&](numos::GpuHandle h) {
      Rc<DxvkSampler> s = o ? gpu.sampler(h) : Rc<DxvkSampler>();
      return s != nullptr ? s : fallbackSampler;
    };
    auto buffer = [&](numos::GpuHandle h) {
      Rc<DxvkBuffer> b = o ? gpu.buffer(h) : Rc<DxvkBuffer>();
      return b != nullptr ? DxvkBufferSlice(b) : DxvkBufferSlice();
    };

    ctx.bindResourceBuffer(COMPOSITE_SKY_ARGS, DxvkBufferSlice(m_argsBuffer, 0, sizeof(numos::AtmosphereArgs)));
    const Rc<DxvkImageView> cloudRender = view(o ? o->cloudRender : 0);
    const Rc<DxvkImageView> cloudDepth = view(o ? o->cloudDepth : 0);
    skyCloudsValid = (m_postDepthDone && o && o->args.cloudRenderRTEnable != 0u && cloudRender != nullptr &&
                      cloudDepth != nullptr) ? 1u : 0u;
    ctx.bindResourceView(COMPOSITE_SKY_CLOUD_RENDER_INPUT, cloudRender, nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_CLOUD_DEPTH_INPUT, cloudDepth, nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_AP_NEAR_SCATTER_INPUT, view(o ? o->apNearScatter : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_AP_FAR_SCATTER_INPUT, view(o ? o->apFarScatter : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_AP_FAR_TRANSMITTANCE_INPUT, view(o ? o->apFarTransmittance : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_AP_FROXEL_AUX_INPUT, view(o ? o->apFroxelAux : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_AP_TILE_DEPTH_INPUT, view(o ? o->apTileDepth : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_REFERENCE_INPUT, view(o ? o->hazeReference : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_SHAPING_ATLAS_INPUT, view(o ? o->hazeShapingAtlas : 0), nullptr);
    ctx.bindResourceSampler(COMPOSITE_SKY_HAZE_SHAPING_SAMPLER, sampler(o ? o->hazeShapingSampler : 0));
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_FAR_SUN_INPUT, view(o ? o->hazeFarSun : 0), nullptr);
    ctx.bindResourceBuffer(COMPOSITE_SKY_HAZE_VOLUMES_INPUT, buffer(o ? o->hazeVolumes : 0));
    ctx.bindResourceBuffer(COMPOSITE_SKY_AP_LIGHTS_INPUT, buffer(o ? o->apLights : 0));
    ctx.bindResourceBuffer(COMPOSITE_SKY_AP_LIGHT_CLUSTERS_INPUT, buffer(o ? o->apLightClusters : 0));
    ctx.bindResourceSampler(COMPOSITE_SKY_AP_SAMPLER, sampler(o ? o->linearClampSampler : 0));
    ctx.bindResourceView(COMPOSITE_SKY_TRANSMITTANCE_LUT_INPUT, view(o ? o->transmittanceLut : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_MULTISCATTERING_LUT_INPUT, view(o ? o->multiscatteringLut : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_SKY_VIEW_LUT_INPUT, view(o ? o->skyViewLut : 0), nullptr);
    ctx.bindResourceSampler(COMPOSITE_SKY_SKY_VIEW_SAMPLER, sampler(o ? o->skyViewSampler : 0));
    ctx.bindResourceView(COMPOSITE_SKY_CLOUD_SKY_TRANSMITTANCE_LUT_INPUT, view(o ? o->cloudSkyTransmittanceLut : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_CLOUD_SHADOW_MAP_INPUT, view(o ? o->cloudShadowMap : 0), nullptr);
    ctx.bindResourceSampler(COMPOSITE_SKY_CLOUD_NOISE_SAMPLER, sampler(o ? o->cloudNoiseSampler : 0));
    ctx.bindResourceView(COMPOSITE_SKY_CLOUD_SECONDARY_LUT_INPUT, view(o ? o->cloudSecondaryLut : 0), nullptr);
    ctx.bindResourceBuffer(COMPOSITE_SKY_NIGHT_SKY_STAR_CELLS_INPUT, buffer(o ? o->nightSkyStarCells : 0));
    ctx.bindResourceBuffer(COMPOSITE_SKY_NIGHT_SKY_STARS_INPUT, buffer(o ? o->nightSkyStars : 0));
    ctx.bindResourceBuffer(COMPOSITE_SKY_NIGHT_SKY_MILKY_WAY_INPUT, buffer(o ? o->nightSkyMilkyWay : 0));
    ctx.bindResourceView(COMPOSITE_SKY_NIGHT_SKY_STARLIGHT_LOW_INPUT, view(o ? o->nightSkyStarlightLow : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_NIGHT_SKY_MOON_INPUT, view(o ? o->nightSkyMoon : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_FOG_LIGHT_TABLE_INPUT, view(o ? o->hazeFogLightTable : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_ROLL_NOISE_INPUT, view(o ? o->hazeRollNoise : 0), nullptr);
    // A null view binds the device's 1x1 dummy image, which the reader takes as "no lookup table" (numos_host.slangh).
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_SKY_FOG_LUT_INPUT, view(o ? o->hazeSkyFogLut : 0), nullptr);
  }

}
