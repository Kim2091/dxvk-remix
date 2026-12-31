#include "rtx_fork_light_bvh.h"
#include "rtx_host_calibration.h"
#include "rtx_pre_exposure.h"
#include "rtx_numos.h"
#include "rtx_numos_features.h"
#include "rtx_numos_game_fog.h"
#include "rtx_numos_gobo_slots.h"
#include "rtx_numos_sun.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_map>

#include <glm/gtc/packing.hpp>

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
    numos::Vector3 toNumos(const vec3& v) { return numos::Vector3(v.x, v.y, v.z); }

    numos::LensGeometry toNumosLens(const LensArgs& lens) {
      numos::LensGeometry geometry;
      geometry.eyepieceCenter = toNumos(lens.eyepieceCenter);
      geometry.eyepieceRadius = lens.eyepieceRadius;
      // The clouds know circles and rectangles. A binocular eyepiece is sent as the rectangle around both circles,
      // whose corners lie outside the eyepiece where the image is not magnified.
      if (lens.aperture == lensApertureRectangle) {
        geometry.apertureAspect = lens.apertureAspect;
      } else if (lens.aperture == lensApertureBinocular) {
        geometry.apertureAspect = lens.apertureAspect + 1.0f;
      } else {
        geometry.apertureAspect = 0.0f;
      }
      geometry.axis = toNumos(lens.axis);
      geometry.right = toNumos(lens.right);
      geometry.up = toNumos(lens.up);
      geometry.objectiveCenter = toNumos(lens.objectiveCenter);
      geometry.magnification = lens.magnification;
      return geometry;
    }

    // The lenses the primary rays were remapped by this frame (RaytraceArgs::lenses), by slot. Pass-through
    // lenses leave camera rays unchanged, so the clouds see past them.
    void setNumosLenses(numos::FrameInputs& in, const RaytraceArgs& constants) {
      static_assert(numos::kMaxLenses == kMaxLenses, "NUMOS and the runtime must have the same lens slots.");
      for (uint32_t slot = 0; slot < kMaxLenses; ++slot) {
        const LensArgs& current = constants.lenses[slot];
        const LensArgs& previous = constants.lenses[kMaxLenses + slot];
        numos::Lens& lens = in.lenses[slot];
        lens.active = ((constants.lensMask >> slot) & 1u) != 0u && (current.flags & lensFlagPassThrough) == 0u;
        lens.previousActive = ((constants.previousLensMask >> slot) & 1u) != 0u && (previous.flags & lensFlagPassThrough) == 0u;
        lens.historyValid = lens.active && lens.previousActive && (current.flags & lensFlagDiscardHistory) == 0u;
        if (lens.active) {
          lens.current = toNumosLens(current);
        }
        if (lens.previousActive) {
          lens.previous = toNumosLens(previous);
        }
      }
    }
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

    // NUMOS has a copy of Remix's Camera up to its flags, and does not read what comes after them.
    static_assert(offsetof(Camera, previousCameraPositionDelta) == sizeof(numos::Camera), "Remix's Camera and NUMOS's copy of it differ");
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
      return numos_features::usesFastCloudMarch(settings) ? numos::PassId::cloud_render_fast : numos::PassId::cloud_render;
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
        return true;
      default:
        return numos_features::isFeaturePass(pass);
      }
    }

    // Whether a frame with these settings can dispatch the pass.
    bool canDispatch(numos::PassId pass, const numos::Settings& settings) {
      switch (pass) {
      case numos::PassId::cloud_render:
      case numos::PassId::cloud_render_fast:
      case numos::PassId::cloud_render_reference:
        return pass == cloudRenderPass(settings);
      default:
        return !numos_features::isFeaturePass(pass) || numos_features::needsPass(pass, settings);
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
    // The fog of the zones that count this frame (ZoneManager::appendFogVolumes).
    std::vector<numos::FogVolume> fogVolumes;
    numos_game_fog::Smoother gameFog;
    // The haze's light shaping atlas: this frame's bake jobs, the atlas (all mips) and its top mip for the bake.
    // Lights keep their layer from frame to frame (rtx_numos_gobo_slots.h).
    std::vector<HazeShapingBakeJob> shapingJobs;
    numos_gobo_slots::Slots shapingSlots { HAZE_SHAPING_ATLAS_LAYERS };
    uint32_t shapingLayerCount = 0;  // layers up to the last one in use
    Resources::Resource shapingAtlas;
    Rc<DxvkImageView> shapingAtlasTop;
    // The atlas with only its first 8, 16, ... layers, so that mips are drawn for the layers in use only.
    static constexpr uint32_t kShapingLayerStep = 8;
    static_assert(HAZE_SHAPING_ATLAS_LAYERS % kShapingLayerStep == 0, "the layer steps do not end at the atlas's last layer");
    Rc<DxvkImageView> shapingAtlasSteps[HAZE_SHAPING_ATLAS_LAYERS / kShapingLayerStep];
    Rc<DxvkBuffer> shapingJobBuffer;

    // The average color of each gobo, read back from its layer's last mip. A light that gets no layer is dimmed by it.
    struct GoboLight {
      uint32_t identity;
      XXH64_hash_t texture;
    };
    struct GoboAverage {
      XXH64_hash_t texture = 0;
      Vector3 color { 1.0f, 1.0f, 1.0f };
      uint32_t frame = 0;
    };
    struct GoboReadback {
      Rc<DxvkBuffer> buffer;
      std::vector<GoboLight> layers;  // empty = nothing pending
    };
    std::vector<GoboLight> shapingLayerLights;  // by layer, the lights baked this frame. Identity 0 = none.
    bool measureGobos = false;
    std::unordered_map<uint32_t, GoboAverage> goboAverages;
    GoboReadback goboReadbacks[kMaxFramesInFlight + 1];

    void collectGoboAverages(uint32_t frame);
    Vector3 goboAverage(const GoboLight& light) const;
    RtLight* lights[numos::kMaxMoons + 2] = {};

    // Per pass, whether RtxNumos::pipelineReady found its pipeline compiled. A compiled pipeline stays compiled.
    std::vector<bool> passPipelineReady = std::vector<bool>(numos::passCount(), false);
    bool corePipelinesReady = false;
    bool coreWaitLogged = false;
    bool cloudRenderHeldBack = false;
    bool secondaryLutHeldBack = false;
    bool hazeModeHeldBack = false;
    bool featureHeldBack[numos_features::kFeatureCount] = {};
    // Per variant, whether the composite's pipeline was found compiled.
    bool compositeReady[uint32_t(numos_features::CompositeHaze::Count)] = {};

    explicit Impl(DxvkDevice* device) : gpu(device, env::getDllDirectory() + "/numos/spirv") { }
  };

  void RtxNumos::Impl::collectGoboAverages(const uint32_t frame) {
    for (GoboReadback& readback : goboReadbacks) {
      if (readback.layers.empty() || readback.buffer->isInUse(DxvkAccess::Read)) {
        continue;
      }
      const uint16_t* pTexels = static_cast<const uint16_t*>(readback.buffer->mapPtr(0));
      for (size_t layer = 0; layer < readback.layers.size(); ++layer) {
        const GoboLight& light = readback.layers[layer];
        if (light.identity == kInvalidLightIdentity) {
          continue;
        }
        const uint16_t* pTexel = pTexels + layer * 4;
        const Vector3 color(glm::unpackHalf1x16(pTexel[0]), glm::unpackHalf1x16(pTexel[1]), glm::unpackHalf1x16(pTexel[2]));
        if (std::isfinite(color.x) && std::isfinite(color.y) && std::isfinite(color.z)) {
          goboAverages[light.identity] = { light.texture, color, frame };
        }
      }
      readback.layers.clear();
    }

    // Lights come and go: forget those not measured for a while.
    if (goboAverages.size() > 1024) {
      for (auto it = goboAverages.begin(); it != goboAverages.end();) {
        it = frame - it->second.frame > 3600 ? goboAverages.erase(it) : std::next(it);
      }
    }
  }

  Vector3 RtxNumos::Impl::goboAverage(const GoboLight& light) const {
    const auto found = goboAverages.find(light.identity);
    if (found != goboAverages.end()) {
      return found->second.color;
    }
    // A light that never had a layer: another light with the same gobo is close, and white is what it had before.
    if (light.texture != kEmptyHash) {
      for (const auto& pair : goboAverages) {
        if (pair.second.texture == light.texture) {
          return pair.second.color;
        }
      }
    }
    return Vector3(1.0f, 1.0f, 1.0f);
  }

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

  numos_features::CompositeHaze RtxNumos::configuredCompositeHaze() {
    return numos_features::compositeHaze(NumosSettings::resolved());
  }

  void RtxNumos::prewarmShaders() {
    if (RtxOptions::skyMode() != SkyMode::Numos) {
      return;
    }
    const numos::Settings& settings = NumosSettings::resolved();
    for (uint32_t pass = 0; pass < numos::passCount(); ++pass) {
      if (canDispatch(numos::PassId(pass), settings)) {
        m_impl->gpu.shaderFor(pass);
      }
    }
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

  bool RtxNumos::compositeReady(RtxContext& ctx, numos_features::CompositeHaze haze) {
    bool& ready = m_impl->compositeReady[uint32_t(haze)];
    ready = ready || CompositePass::skyVariantReady(ctx, haze);
    return ready;
  }

  bool RtxNumos::corePipelinesReady(RtxContext& ctx) {
    if (m_impl->corePipelinesReady) {
      return true;
    }
    // Every core pass is asked, so that each one's shader is created and queued for compilation.
    // From here on one variant of the composite is always compiled (holdBackUncompiledPasses).
    bool ready = compositeReady(ctx, configuredCompositeHaze());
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
    if (settings.debugDispatchCloudRender) {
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
    if (settings.cloudSecondaryLutEnable) {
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

    // The composite's variant is asked for before the features below, so that it compiles beside their passes.
    const numos_features::CompositeHaze compositeHaze = numos_features::compositeHaze(settings);
    const bool isCompositeReady = compositeReady(ctx, compositeHaze);
    m_compositeHaze = numos_features::compositeStandIn(compositeHaze, m_impl->compositeReady);
    // Without a stand-in only the Legacy variant is compiled, so the haze stays Legacy.
    const bool hazeModeHeldBack = m_compositeHaze == numos_features::CompositeHaze::Count;
    if (hazeModeHeldBack) {
      settings.hazeMode = 0;
      m_compositeHaze = numos_features::CompositeHaze::Legacy;
    }
    if (hazeModeHeldBack != m_impl->hazeModeHeldBack) {
      m_impl->hazeModeHeldBack = hazeModeHeldBack;
      Logger::info(hazeModeHeldBack
        ? "[NUMOS] rtx.atmosphere.hazeMode: its shader is compiling in the background. Until it is ready, the haze stays Legacy."
        : "[NUMOS] rtx.atmosphere.hazeMode: its shader is compiled, and the haze uses it from this frame on.");
    }

    // The features that are off by default. Without its passes a feature stays off, and NUMOS renders at the full cost.
    for (uint32_t i = 0; i < numos_features::kFeatureCount; ++i) {
      const numos_features::Feature feature = numos_features::Feature(i);
      if (!numos_features::isOn(feature, settings)) {
        m_impl->featureHeldBack[i] = false;
        continue;
      }
      // Every pass is asked, so that all of them are queued for compilation together.
      bool ready = isCompositeReady || !numos_features::needsCompositeVariant(feature);
      numos_features::forEachPass(feature, settings, [&](numos::PassId pass) { ready = pipelineReady(ctx, pass) && ready; });
      const bool heldBack = !ready;
      if (heldBack) {
        numos_features::switchOff(feature, settings);
      }
      if (heldBack != m_impl->featureHeldBack[i]) {
        m_impl->featureHeldBack[i] = heldBack;
        Logger::info(str::format("[NUMOS] ", numos_features::optionName(feature), heldBack
          ? ": its shaders are compiling in the background. Until they are ready, the sky is drawn without it."
          : ": its shaders are compiled, and the sky uses it from this frame on."));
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
    m_impl->shapingLayerLights.clear();
    m_impl->shapingLayerCount = 0;
    m_impl->measureGobos = false;
    // Gobo lights that may get a layer of the haze's light shaping atlas.
    struct ShapingCandidate {
      size_t localLight;
      uint32_t lightIndex;  // in the light buffer
      Impl::GoboLight gobo;
    };
    std::vector<ShapingCandidate> shapingCandidates;
    std::vector<numos_gobo_slots::Candidate> slotCandidates;
    const RtCamera& camera = ctx.getSceneManager().getCamera();
    const Vector3 cameraPosition = camera.getPosition(/*freecam=*/true);
    const float lightCutoff = NumosSettings::resolved().aerialPerspectiveLocalLightCutoff;
    numos_gobo_slots::ViewPlanes viewPlanes;
    {
      const Vector2 corners[4] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
      float rays[4][3];
      for (int i = 0; i < 4; ++i) {
        const Vector4d view = camera.getProjectionToView(/*freecam=*/true) * Vector4d(corners[i].x, corners[i].y, 1.0, 1.0);
        const Vector4d world = camera.getViewToWorld(/*freecam=*/true) * Vector4d(view.x, view.y, view.z, 0.0);
        const Vector3 ray = normalize(Vector3(float(world.x), float(world.y), float(world.z)));
        rays[i][0] = ray.x;
        rays[i][1] = ray.y;
        rays[i][2] = ray.z;
      }
      viewPlanes = numos_gobo_slots::ViewPlanes::fromCorners(rays);
    }
    const std::vector<RtLight*>& sceneLights = ctx.getSceneManager().getLightManager().getLinearizedLights();
    for (const RtLight* light : sceneLights) {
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
      // The light buffer is sorted by light type and leaves out lights that are off, so a light's place in it is
      // its own buffer index, not its place in this list. A light that is off has no index and no glow.
      const RtLightGobo* gobo = light->getGobo();
      if (gobo != nullptr && l.shaped && light->getType() == RtLightType::Sphere && light->getBufferIdx() != kNewLightIdx
          && LightManager::enableGobos()) {
        // Only lights whose glow reaches the view count. The reach is a little wider than NUMOS's own test.
        const Vector3 fromCamera = toRemix(l.position) - cameraPosition;
        const float relative[3] = { fromCamera.x, fromCamera.y, fromCamera.z };
        const float peakRadiance = std::max({ l.radiance.x, l.radiance.y, l.radiance.z });
        const float reach = 1.05f * numos_gobo_slots::influenceRadius(peakRadiance, l.radius, lightCutoff);
        if (peakRadiance > 0.0f && viewPlanes.touches(relative, reach)) {
          // Ranked by the light's intensity at the camera: a bright gobo light nearby shows its shafts the most.
          const float radianceLuminance = 0.2126f * l.radiance.x + 0.7152f * l.radiance.y + 0.0722f * l.radiance.z;
          const float importance = radianceLuminance * l.radius * l.radius / std::max(dot(fromCamera, fromCamera), 1e-4f);
          const XXH64_hash_t texture = gobo->texture.isValid() ? gobo->texture.getImageHash() : gobo->textureHash;
          shapingCandidates.push_back({ m_impl->localLights.size(), light->getBufferIdx(), { light->getStableIdentity(), texture } });
          slotCandidates.push_back({ light->getStableIdentity(), importance, light->isGoboRendered() });
        }
      }
      m_impl->localLights.push_back(l);
    }

    // The haze's light shaping atlas (only while the v3 haze replaces the volumetrics): the most important gobo
    // lights get a layer each, the rest light the haze without their pattern, dimmed by its average color.
    if (!hazeReplacesVolumetrics()) {
      m_impl->shapingSlots.clear();
      return;
    }
    const uint32_t frame = ctx.getDevice()->getCurrentFrameId();
    m_impl->collectGoboAverages(frame);
    const std::vector<numos_gobo_slots::Assignment> assignments = m_impl->shapingSlots.update(slotCandidates);
    m_impl->shapingLayerCount = m_impl->shapingSlots.layerCount();
    m_impl->shapingLayerLights.assign(m_impl->shapingLayerCount, Impl::GoboLight { kInvalidLightIdentity, kEmptyHash });
    // The averages are only needed once lights go without a layer, so they are measured shortly before that.
    m_impl->measureGobos = shapingCandidates.size() > HAZE_SHAPING_ATLAS_LAYERS / 2;
    if (shapingCandidates.size() > HAZE_SHAPING_ATLAS_LAYERS) {
      ONCE(Logger::info(str::format("[NUMOS] ", shapingCandidates.size(), " lights with a gobo reach the view, and the haze can "
                                    "draw the pattern of ", HAZE_SHAPING_ATLAS_LAYERS, ". The others only get its average brightness.")));
    }
    for (size_t i = 0; i < shapingCandidates.size(); ++i) {
      const int32_t layer = assignments[i].layer;
      numos::LocalLight& l = m_impl->localLights[shapingCandidates[i].localLight];
      if (layer < 0) {
        // A gobo that is not loaded is missing on the surfaces too, so its light stays as it is.
        if (slotCandidates[i].ready) {
          const Vector3 average = m_impl->goboAverage(shapingCandidates[i].gobo);
          l.radiance = numos::Vector3(l.radiance.x * average.x, l.radiance.y * average.y, l.radiance.z * average.z);
        }
        continue;
      }
      const Vector3 axis = normalize(toRemix(l.shapingDirection));
      // Any direction perpendicular to the axis: the bake and NUMOS's lookup share it.
      const Vector3 helper = std::abs(axis.y) < 0.9f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
      const Vector3 tangent = normalize(cross(axis, helper));
      // The layer's edge is the cone, with the clamp NUMOS applies (hazeLightShaping in lib/haze_v3_lights.slangh).
      const float c = std::clamp(l.cosConeAngle, 1e-3f, 0.9999f);
      l.shapingLayer = layer;
      l.shapingTangent = toNumos(tangent);
      if (!assignments[i].bake) {
        ONCE(Logger::info("[NUMOS] A light's gobo was missing for a frame. The haze keeps its last pattern for a moment."));
        continue;
      }
      HazeShapingBakeJob job = {};
      job.tangent = tangent;
      job.tanHalfAngle = std::sqrt(1.0f - c * c) / c;
      job.lightIndex = shapingCandidates[i].lightIndex;
      job.layer = static_cast<uint32_t>(layer);
      m_impl->shapingJobs.push_back(job);
      m_impl->shapingLayerLights[layer] = shapingCandidates[i].gobo;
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
    ctx.generateMipmaps(m_impl->shapingAtlasSteps[(m_impl->shapingLayerCount - 1) / Impl::kShapingLayerStep], VK_FILTER_LINEAR);

    // The last mip is each gobo's average color (Impl::collectGoboAverages).
    if (m_impl->measureGobos) {
      for (Impl::GoboReadback& readback : m_impl->goboReadbacks) {
        if (!readback.layers.empty()) {
          continue;
        }
        if (readback.buffer == nullptr) {
          DxvkBufferCreateInfo info;
          info.size = HAZE_SHAPING_ATLAS_LAYERS * 4 * sizeof(uint16_t);
          info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
          info.stages = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT;
          info.access = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_HOST_READ_BIT;
          readback.buffer = ctx.getDevice()->createBuffer(info,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
            DxvkMemoryStats::Category::RTXBuffer, "NUMOS gobo average readback");
        }
        VkImageSubresourceLayers lastMip = {};
        lastMip.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        lastMip.mipLevel = m_impl->shapingAtlas.image->info().mipLevels - 1;
        lastMip.baseArrayLayer = 0;
        lastMip.layerCount = m_impl->shapingLayerCount;
        ctx.copyImageToBuffer(readback.buffer, 0, 0, 0, m_impl->shapingAtlas.image, lastMip, VkOffset3D { 0, 0, 0 }, VkExtent3D { 1, 1, 1 });
        readback.layers = m_impl->shapingLayerLights;
        break;
      }
    }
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
    constants.waterSkyLight = std::isfinite(waterLight()) ? std::clamp(waterLight(), 0.0f, 16.0f) : 1.0f;
    constants.waterSkyShade = std::isfinite(waterShade()) ? std::clamp(waterShade(), 0.0f, 1.0f) : 1.0f;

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
      constants.skyPalette = skyPalette();
      // The limit, the floor and the backdrop's white sit at a level of the picture, whatever the exposure is.
      const float exposure = PreExposure::trackedExposure();
      const float toRadiance = std::isfinite(exposure) && exposure > 0.0f ? PreExposure::get() / exposure : 0.0f;
      const auto level = [toRadiance](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 16.0f) * toRadiance : 0.0f; };
      const auto toShader = [](const Vector3& c) { return vec3(c.x, c.y, c.z); };
      const Vector3 darkest = displayFloor();
      constants.skyDisplayLimit = visibleToCamera() ? level(displayLimit()) : 0.0f;
      constants.skyDisplayFloor = visibleToCamera() ? vec3(level(darkest.x), level(darkest.y), level(darkest.z)) : vec3(0.0f, 0.0f, 0.0f);
      constants.skyBackdropZenith = toShader(backdropZenith());
      constants.skyBackdropMiddle = toShader(backdropMiddle());
      constants.skyBackdropHorizon = toShader(backdropHorizon());
      constants.skyBackdropRadiance = visibleToCamera() ? 0.0f : level(backdropDisplayLevel());
      // An emitter of intensity 1 has the radiance emissiveScale x the pre-exposure. The layers belong to the backdrop, which
      // only the sky provider shows.
      const float emitter = RtxOptions::emissiveIntensity() * HostCalibration::emissiveScale() * PreExposure::get();
      const bool layers = RtxOptions::skyMode() == SkyMode::Numos && constants.skyBackdropRadiance > 0.0f && emitter > 0.0f;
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
        // Glowing layers have a level of their own (rtx.hostCalibration.emissiveBlend*). The host's fog in their color is multiplied
        // by their picture, a cloud's is about 0.85 (0.7 as light), so they need 1.4 times the level of the fog. While the
        // glowing fog is only a part of the game's (dusk), so is the lift.
        const float whole = layerFog().w;
        const float shown = HostCalibration::emissiveBlendShown(RtxOptions::emissiveIntensity(),
          RtxOptions::emissiveBlendOverrideEmissiveIntensity(), exposure);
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
    m_gameSkyState = GameSkyState();
    m_gameSkyState.set = m_gameSky.has_value();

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
    // NUMOS builds its sun shadow map over several frames around a render position, so a map from before a shift of the
    // render origin would be read at the wrong place. One frame without it makes NUMOS start a new one.
    const Vector3d renderToCacheOffset = ctx.getSceneManager().renderOrigin().renderToCacheOffset();
    if (renderToCacheOffset != m_lastRenderToCacheOffset) {
      m_lastRenderToCacheOffset = renderToCacheOffset;
      numos_features::switchOff(numos_features::Feature::SunShadowMap, settings);
    }
    numos::FrameInputs in;
    readGameLightning(settings, in);
    // The game's sky places NUMOS's sun in this frame's settings only. The time cycle, when on, keeps the sun. The
    // game's sky never scales the sun's or the sky's light.
    NumosSunAngles sun;
    if (m_gameSky.has_value() && !settings.timeCycleEnable &&
        numosSunAngles(m_gameSky->towardSun, RtxOptions::zUp(), settings.flipUpAxis, sun)) {
      settings.sunElevation = sun.elevationDeg;
      settings.sunRotation = sun.rotationDeg;
      m_gameSkyState.applied = true;
      m_gameSkyState.elevationDeg = sun.elevationDeg;
      m_gameSkyState.rotationDeg = sun.rotationDeg;
      m_gameSkyState.clockRunning = m_gameSky->clockRunning;
      if (m_gameSky->timeOfDayHours.has_value()) {
        settings.timeOfDayHours = *m_gameSky->timeOfDayHours;
        m_gameSkyState.timeOfDayHours = m_gameSky->timeOfDayHours;
      }
      NumosSunAngles moon;
      if (m_gameSky->moonIsDominant && m_gameSky->towardMoon.has_value() &&
          numosSunAngles(*m_gameSky->towardMoon, RtxOptions::zUp(), settings.flipUpAxis, moon)) {
        settings.moons[0].enabled = true;
        settings.moons[0].elevation = moon.elevationDeg;
        settings.moons[0].rotation = moon.rotationDeg;
        m_gameSkyState.moonApplied = true;
        m_gameSkyState.moonElevationDeg = moon.elevationDeg;
        m_gameSkyState.moonRotationDeg = moon.rotationDeg;
      }
    }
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
    // The game's interior flag (docs/RemixSkyAPI.md, "Interiors"): a game plugin may hold the last exterior weather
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
    std::memcpy(&in.camera, &shaderCamera, sizeof(numos::Camera));
    std::memcpy(in.viewToWorld, &in.camera.viewToWorld, sizeof(in.viewToWorld));
    std::memcpy(in.projectionToView, &in.camera.projectionToView, sizeof(in.projectionToView));
    in.cameraPosition = toNumos(camera.getPosition(/*freecam=*/true));
    in.cameraPositionGame = toNumos(camera.getPosition(/*freecam=*/false));
    in.cameraForward = toNumos(normalize(camera.getDirection(/*freecam=*/true)));

    in.zUp = RtxOptions::zUp();
    in.hostUnitsPerMeter = RtxOptions::getMeterToWorldUnitScale();
    // The clouds stay in place when the render origin moves, also for a host that never tells its absolute origin.
    const Vector3d renderToWorld = scene.worldOrigin().value_or(scene.renderOrigin().renderToCacheOffset());
    in.hasWorldOrigin = !(renderToWorld == Vector3d(0.0));
    in.worldOrigin = toNumos(Vector3 { renderToWorld });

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
    if (m_impl->shapingLayerCount > 0) {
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
        DxvkImageViewCreateInfo step = m_impl->shapingAtlas.view->info();
        for (uint32_t i = 0; i < std::size(m_impl->shapingAtlasSteps); ++i) {
          step.numLayers = (i + 1) * Impl::kShapingLayerStep;
          m_impl->shapingAtlasSteps[i] = ctx.getDevice()->createImageView(m_impl->shapingAtlas.image, step);
        }
      }
      in.lightShapingAtlas = m_impl->gpu.setExternalView(kShapingAtlasView, m_impl->shapingAtlas.view);
      in.lightShapingLayers = m_impl->shapingLayerCount;
      in.lightShapingSize = HAZE_SHAPING_ATLAS_SIZE;
    }
    in.hostSkyOverride = scene.getLightManager().getDomeLightArgs().active;
    m_hostSkyOverride = in.hostSkyOverride;
    in.volumetricsHandoffWorldUnits = RtxGlobalVolumetrics::enabledThisFrame()
      ? RtxGlobalVolumetrics::froxelMaxDistanceMeters() * RtxOptions::getMeterToWorldUnitScale() : 0.0f;
    in.hostLocalLightInjection = false;
    in.debugViewActive = ctx.getCommonObjects()->metaDebugView().getDebugViewIndex() != DEBUG_VIEW_DISABLED;
    setNumosLenses(in, constants);
    in.weather = nullptr;
    // Every reader of FrameOutputs::apNearScatter goes through NUMOS's helpers, so the volume may hold the sun's lobes
    // in a second half (rtx.atmosphere.hazeSunPhasePerPixel).
    in.hostReadsSunLobe = true;

    m_impl->fogVolumes.clear();
    scene.getZoneManager().appendFogVolumes(m_impl->fogVolumes);
    in.fogVolumes = m_impl->fogVolumes.data();
    in.fogVolumeCount = uint32_t(m_impl->fogVolumes.size());

    m_impl->renderer.beginFrame(m_impl->gpu, in);
    ++m_frameIndex;

    const numos::FrameOutputs& out = m_impl->renderer.outputs();
    scene.getZoneManager().setFogStats({ out.fogVolumesOffered, out.fogVolumesInView, out.fogVolumesUsed,
                                         out.fogVolumeBlocksOverCap });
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

      if (logLights() && i != numos::FrameOutputs::kLightningLight && (emitted.active || m_impl->lights[i] != nullptr)) {
        const bool sun = i == numos::FrameOutputs::kSunLight;
        Logger::info(str::format("[NumosLight] frame ", ctx.getDevice()->getCurrentFrameId(), " ", sun ? "sun" : "moon",
                                 " light ", i, " active ", emitted.active, " toward (", -emitted.direction.x, ", ",
                                 -emitted.direction.y, ", ", -emitted.direction.z, ") radiance (", radiance.x, ", ", radiance.y,
                                 ", ", radiance.z, ") cloud shadowed ", emitted.cloudShadowed));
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
    if (RtxPerfLog::splitSkyStages()) {
      ctx.recordGpuStageTiming("Sky.ShapingBake");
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
    ctx.bindResourceBuffer(COMPOSITE_SKY_HAZE_VOLUME_MASK_INPUT, buffer(o ? o->hazeVolumeMask : 0));
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_FOG_LIGHT_TABLE_INPUT, view(o ? o->hazeFogLightTable : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_ROLL_NOISE_INPUT, view(o ? o->hazeRollNoise : 0), nullptr);
    ctx.bindResourceView(COMPOSITE_SKY_HAZE_SKY_FOG_LUT_INPUT, view(o ? o->hazeSkyFogLut : 0), nullptr);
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
  }

}
