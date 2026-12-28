#include "rtx_sky_haze_timing.h"

#include <algorithm>
#include <cmath>
#include <exception>

#include <windows.h>
#include <winver.h>

#include <numos/renderer.h>
#include <version.h>
#include "rtx_context.h"
#include "rtx_dlss.h"
#include "rtx_fork_game_state.h"
#include "rtx_numos.h"
#include "rtx_numos_settings.h"
#include "rtx_numos_weather.h"
#include "rtx_option_layer.h"
#include "rtx_options.h"
#include "rtx_pt_performance.h"
#include "rtx_ray_reconstruction.h"
#include "rtx_sharc.h"
#include "rtx_utils.h"
#include "../dxvk_device.h"
#include "../dxvk_instance.h"
#include "../../util/log/log.h"
#include "../../util/util_env.h"
#include "../../util/util_string.h"

// GetFileVersionInfoW and VerQueryValueW read the game's version for the log header.
#pragma comment(lib, "version.lib")

namespace dxvk {

  namespace {
    // The run's messages stay on the HUD this long once it has ended.
    constexpr double kEndMessageSeconds = 30.0;

    // The restore runs over this many frames at most, so values that change callbacks write back get restored again.
    constexpr uint32_t kMaxRestoreFrames = 5;

    std::string gameVersion() {
      wchar_t path[MAX_PATH] = {};
      if (GetModuleFileNameW(nullptr, path, MAX_PATH) == 0) {
        return "unknown";
      }
      DWORD handle = 0;
      const DWORD size = GetFileVersionInfoSizeW(path, &handle);
      if (size == 0) {
        return "unknown";
      }
      std::vector<uint8_t> info(size);
      VS_FIXEDFILEINFO* fixed = nullptr;
      UINT fixedSize = 0;
      if (!GetFileVersionInfoW(path, 0, size, info.data()) ||
          !VerQueryValueW(info.data(), L"\\", reinterpret_cast<void**>(&fixed), &fixedSize) || fixed == nullptr) {
        return "unknown";
      }
      return str::format(HIWORD(fixed->dwFileVersionMS), ".", LOWORD(fixed->dwFileVersionMS), ".",
                         HIWORD(fixed->dwFileVersionLS), ".", LOWORD(fixed->dwFileVersionLS));
    }

    std::string driverVersion(const VkPhysicalDeviceProperties& props) {
      const uint32_t v = props.driverVersion;
      if (props.vendorID == 0x10DE) {
        return str::format((v >> 22) & 0x3ff, ".", (v >> 14) & 0xff);
      }
      return str::format(VK_API_VERSION_MAJOR(v), ".", VK_API_VERSION_MINOR(v), ".", VK_API_VERSION_PATCH(v));
    }

    const char* upscalerName(UpscalerType type) {
      switch (type) {
      case UpscalerType::None: return "None";
      case UpscalerType::DLSS: return "DLSS";
      case UpscalerType::NIS: return "NIS";
      case UpscalerType::TAAU: return "TAAU";
      case UpscalerType::XeSS: return "XeSS";
      case UpscalerType::FSR: return "FSR";
      }
      return "Unknown";
    }

    std::string formatSeconds(double seconds) {
      return str::format(static_cast<int>(std::ceil(std::max(seconds, 0.0))), " s");
    }

    // The game's own camera, also while the free camera is on. The view matrix has no upscaler jitter in it.
    sky_haze_timing::CameraView cameraView(RtxContext& ctx) {
      const RtCamera& camera = ctx.getSceneManager().getCamera();
      const Vector3 position = camera.getPosition(false);
      const Vector3 direction = camera.getDirection(false);
      return { { position.x, position.y, position.z }, { direction.x, direction.y, direction.z } };
    }

    double unitsPerMeter() {
      return RtxOptions::getMeterToWorldUnitScale();
    }
  }

  RtxSkyHazeTiming::RtxSkyHazeTiming(DxvkDevice* device)
    : CommonDeviceObject(device)
    , m_plan(sky_haze_timing::makePlan(sky_haze_timing::TestKind::SkyHaze))
    , m_sequencer(m_plan.steps.size(), m_plan.durations) {
  }

  RtxSkyHazeTiming::~RtxSkyHazeTiming() {
    // The game value outlives the device.
    if (m_sequencer.active()) {
      fork_game_state::GameStateStore::get().set(kRunningGameValue, "0");
    }
  }

  void RtxSkyHazeTiming::requestStart(sky_haze_timing::TestKind kind) {
    if (m_active.exchange(true)) {
      return;
    }
    m_requestedKind = kind;
    m_holdsInput = true;
    m_startRequested = true;
  }

  void RtxSkyHazeTiming::requestCancel() {
    m_cancelRequested = true;
  }

  void RtxSkyHazeTiming::onFrameEnd(RtxContext& ctx, bool cameraValid, bool rayTracedThisFrame) {
    const Clock::time_point now = Clock::now();
    const double frameSeconds = std::chrono::duration<double>(now - m_lastFrame).count();
    m_lastFrame = now;

    if (m_startRequested.exchange(false) && !m_sequencer.active()) {
      begin(ctx);
    }
    if (!m_sequencer.active()) {
      m_active = m_startRequested.load();
      return;
    }

    // Esc cancels. The key is read directly, since the game's input is held while the test runs.
    const bool escapeDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if (escapeDown && !m_escapeDown) {
      m_cancelRequested = true;
    }
    m_escapeDown = escapeDown;
    if (m_cancelRequested.exchange(false)) {
      Logger::info(str::format(m_plan.tag, " Cancelled. Restoring your settings."));
      m_sequencer.cancel();
    }

    try {
      if (m_sequencer.phase() == sky_haze_timing::Phase::Restoring && m_restoreFrame > 0) {
        // The first restore frame removed the layer. Its change callbacks ran in that frame's option update and may
        // have written the user or quality layer, so the copies are put back from the next frame on.
        const std::vector<std::string> differing = m_session.differences();
        if (!differing.empty() && m_restoreFrame > kMaxRestoreFrames) {
          Logger::warn(str::format(m_plan.tag, " ", differing.size(), " option values still differed after ", kMaxRestoreFrames,
                                   " restore frames; something else writes them every frame:"));
          for (const std::string& line : differing) {
            Logger::warn(str::format(m_plan.tag, "   ", line));
          }
        }
        if (differing.empty() || m_restoreFrame > kMaxRestoreFrames) {
          for (const std::string& line : m_session.otherChanges()) {
            Logger::info(str::format(m_plan.tag, " Changed by the game or its weather during the test, left as it is: ", line));
          }
          m_session.clear();
          m_sequencer.restored();
          finish(ctx);
          return;
        }
        const uint32_t restored = m_session.restoreSnapshots();
        Logger::info(str::format(m_plan.tag, " Restored ", restored, " option values in the user and quality layers."));
        ++m_restoreFrame;
        return;
      }

      const bool rayTraced = cameraValid && rayTracedThisFrame;
      const bool cameraStill = m_sequencer.phase() != sky_haze_timing::Phase::StartDelay ||
                               waitForStillCamera(ctx, frameSeconds, rayTraced);
      watchWeather(ctx);
      if (rayTraced) {
        watchCamera(ctx);
      }

      const bool ready = ctx.getCommonObjects()->pipelineManager().remixShaderCompilationCount() == 0 &&
                         ctx.getCommonObjects()->pipelineManager().backgroundShaderCompilationCount() == 0 &&
                         !ctx.getCommonObjects()->metaNumos().optionsHeldBack();
      switch (m_sequencer.tick(frameSeconds, rayTraced, ready, cameraStill)) {
      case sky_haze_timing::Action::ApplyStep:
        applyStep();
        m_weatherChangedInStep = false;
        m_cameraMovedInStep = false;
        m_cameraFarthest = {};
        m_holdsInput = true;
        break;
      case sky_haze_timing::Action::ApplyStageTiming: {
        sky_haze_timing::Overrides overrides = m_plan.steps[m_sequencer.step()].overrides;
        for (const auto& entry : m_plan.stageTiming) {
          overrides.push_back(entry);
        }
        m_session.apply(overrides);
        break;
      }
      case sky_haze_timing::Action::BeginStageSamples:
        m_stages.clear();
        m_stageFirstFrameId = m_device->getCurrentFrameId();
        m_stageEndFrameId = UINT32_MAX;
        break;
      case sky_haze_timing::Action::EndStageSamples:
        m_stageEndFrameId = m_device->getCurrentFrameId();
        break;
      case sky_haze_timing::Action::WriteStep:
        writeStep(ctx);
        break;
      case sky_haze_timing::Action::SkipStep:
        Logger::warn(str::format(m_plan.tag, " step ", m_sequencer.step() + 1, "/", m_plan.steps.size(), " \"",
                                 m_plan.steps[m_sequencer.step()].name, "\" skipped: its shaders did not finish compiling, or no ray traced frame, within 120 s."));
        break;
      case sky_haze_timing::Action::Restore:
        m_session.releaseLayer();
        m_restoreFrame = 1;
        setHud(m_plan.title, "Restoring your settings");
        break;
      default:
        break;
      }
    } catch (const std::exception& e) {
      Logger::err(str::format(m_plan.tag, " Unexpected error: ", e.what(), ". Stopping and restoring your settings."));
      m_session.releaseLayer();
      m_session.restoreSnapshots();
      m_session.clear();
      m_sequencer.cancel();
      m_sequencer.tick(0.0, false, false);
      m_sequencer.restored();
      finish(ctx);
      return;
    }

    if (m_sequencer.active() && m_sequencer.phase() != sky_haze_timing::Phase::Restoring) {
      if (m_stillCamera.releaseInput() && m_sequencer.phase() == sky_haze_timing::Phase::StartDelay) {
        setHud(str::format(m_plan.title, ": waiting for the camera to stop"),
               "The camera is moving by itself. Move the mouse a little, then let go. Esc cancels.");
        return;
      }
      const size_t step = std::min(m_sequencer.step(), m_plan.steps.size() - 1);
      const bool waiting = m_sequencer.phase() == sky_haze_timing::Phase::WaitReady ||
                           m_sequencer.phase() == sky_haze_timing::Phase::StartDelay;
      setHud(str::format(m_plan.title, ": step ", step + 1, " of ", m_plan.steps.size(), ": ", m_plan.steps[step].name),
             str::format(waiting ? "waiting for shaders to compile ... " : "measuring ... ",
                         formatSeconds(m_sequencer.secondsLeftInStep()), " left in this step. Don't touch anything. Esc cancels."));
    }
  }

  void RtxSkyHazeTiming::begin(RtxContext& ctx) {
    m_plan = sky_haze_timing::makePlan(m_requestedKind.load());
    m_run = {};
    m_baselineValues.clear();
    m_stages.clear();
    m_firstWeather.reset();
    m_weatherChangedInStep = false;
    m_stillCamera.start();
    m_firstCamera.reset();
    m_cameraMovedInStep = false;
    m_cameraFarthest = {};
    m_escapeDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    m_cancelRequested = false;
    m_session.begin({ RtxOptionLayer::getUserLayer(), RtxOptionLayer::getQualityLayer() });
    for (const std::string& name : m_plan.alsoRestore) {
      m_session.alsoRestore(name);
    }
    m_sequencer = sky_haze_timing::Sequencer(m_plan.steps.size(), m_plan.durations);
    m_sequencer.start();
    fork_game_state::GameStateStore::get().set(kRunningGameValue, "1");
    logHeader(ctx);
    {
      std::lock_guard<std::mutex> lock(m_textMutex);
      m_result.clear();
    }
    setHud(m_plan.title, "Starting. Don't touch anything. Esc cancels.");
  }

  bool RtxSkyHazeTiming::waitForStillCamera(RtxContext& ctx, double frameSeconds, bool cameraValid) {
    if (!cameraValid) {
      return true;
    }
    const bool releasedBefore = m_stillCamera.releaseInput();
    const bool still = m_stillCamera.update(cameraView(ctx), frameSeconds, unitsPerMeter());
    if (m_stillCamera.releaseInput() && !releasedBefore) {
      m_holdsInput = false;
      Logger::warn(str::format(m_plan.tag, " The camera keeps moving before step 1. The game gets its input back until it rests."));
    }
    if (m_stillCamera.gaveUp() && !m_run.neverStill) {
      m_run.neverStill = true;
      Logger::warn(str::format(m_plan.tag, " The camera did not come to rest. Stopping."));
      m_sequencer.cancel();
    }
    return still;
  }

  void RtxSkyHazeTiming::applyStep() {
    const size_t step = m_sequencer.step();
    m_session.apply(m_plan.steps[step].overrides);
    Logger::info(str::format(m_plan.tag, " step ", step + 1, "/", m_plan.steps.size(), " \"", m_plan.steps[step].name, "\" applied."));
  }

  void RtxSkyHazeTiming::onGpuSample(uint32_t frameId, const char* const* labels, const double* ms, uint32_t count, double measuredMs) {
    if (m_sequencer.measuringStages() && frameId >= m_stageFirstFrameId && frameId < m_stageEndFrameId) {
      m_stages.add(labels, ms, count, measuredMs);
    }
  }

  void RtxSkyHazeTiming::writeStep(RtxContext& ctx) {
    const size_t step = m_sequencer.step();
    const sky_haze_timing::Step& plannedStep = m_plan.steps[step];
    const sky_haze_timing::FrameFigures frames = sky_haze_timing::frameFigures(m_sequencer.frameMs());
    if (plannedStep.baseline) {
      m_baselineValues.clear();
      for (const sky_haze_timing::Step& other : m_plan.steps) {
        m_baselineValues.push_back(sky_haze_timing::OptionSession::valuesInUse(other.overrides));
      }
    }
    sky_haze_timing::SceneInfo scene = sceneInfo(ctx);
    scene.noEffect = noEffectReason(ctx, plannedStep);
    for (const std::string& line : sky_haze_timing::formatStepLines(m_plan, step, frames, m_stages,
                                                                    m_sequencer.compileWaitSeconds(), scene)) {
      Logger::info(line);
    }
    for (const std::string& line : m_session.overruled()) {
      Logger::warn(str::format(m_plan.tag, " step ", step + 1, " could not set an option, something else overrides it: ", line));
    }
    m_run.steps.push_back({ step, frames.avgMs, frames.medianMs, m_stages.totalMs(),
                            !scene.weatherChanged && !scene.cameraMoved, scene.noEffect });
  }

  std::string RtxSkyHazeTiming::noEffectReason(RtxContext& ctx, const sky_haze_timing::Step& step) const {
    switch (step.needs) {
    case sky_haze_timing::Needs::RayReconstruction:
      if (ctx.getResourceManager().areNrdDenoisingGuideResourcesAllocated()) {
        return "only works with DLSS Ray Reconstruction";
      }
      break;
    case sky_haze_timing::Needs::PerformanceMode:
      if (!PtPerformance::active()) {
        return "path tracing performance mode is off";
      }
      break;
    case sky_haze_timing::Needs::LightCache:
      if (m_stages.stageMs("IndirectSharcUpdate") <= 0.0) {
        return "the light cache is not running";
      }
      break;
    case sky_haze_timing::Needs::CutoutMaps:
      if (!RtxOptions::getEnableOpacityMicromap()) {
        return "stored cutout maps are off or not supported";
      }
      break;
    case sky_haze_timing::Needs::Nothing:
      break;
    }
    const size_t index = m_sequencer.step();
    if (!step.baseline && !step.overrides.empty() && index < m_baselineValues.size() &&
        sky_haze_timing::OptionSession::valuesInUse(step.overrides) == m_baselineValues[index]) {
      return "the baseline already has this setting";
    }
    return std::string();
  }

  void RtxSkyHazeTiming::finish(RtxContext& ctx) {
    fork_game_state::GameStateStore::get().set(kRunningGameValue, "0");
    const bool cancelled = m_sequencer.cancelled();
    m_run.cancelled = cancelled;
    for (const std::string& line : sky_haze_timing::compareWithBaselines(m_plan, m_run)) {
      Logger::info(str::format(m_plan.tag, " result: ", line));
    }
    Logger::info(sky_haze_timing::formatSummary(m_plan, m_run));
    const std::string result = sky_haze_timing::resultSentence(m_plan, m_run);
    {
      std::lock_guard<std::mutex> lock(m_textMutex);
      m_result = result;
      m_hudText = str::format(m_plan.title, m_run.neverStill ? " did not start" : cancelled ? " cancelled" : " done");
      m_hudSubText = sky_haze_timing::closingMessage(m_run);
      m_hudUntil = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kEndMessageSeconds));
    }
    m_restoreFrame = 0;
    m_active = false;
  }

  void RtxSkyHazeTiming::logHeader(RtxContext& ctx) {
    const VkPhysicalDeviceProperties& props = m_device->adapter()->deviceProperties();
    Logger::info(str::format(m_plan.tag, " start: gpu \"", props.deviceName, "\", driver ", driverVersion(props),
                             ", build ", DXVK_VERSION, remixBuildTag()[0] != '\0' ? str::format(" (", remixBuildTag(), ")") : std::string(),
                             ", game ", env::getExeName(), " ", gameVersion(), ", ", m_plan.steps.size(), " steps"));
    Logger::info(str::format(m_plan.tag, " your settings: frame generation ", static_cast<int>(RtxOptions::frameGenerationType()),
                             " (0 off, 1 DLSS, 2 FSR), performance mode ", PtPerformance::active() ? "on" : "off",
                             ", light cache blocks ", RtxSharc::updateTileSize(), " px, cutout maps ",
                             RtxOptions::getEnableOpacityMicromap() ? "on" : "off", ", ", unitsPerMeter(),
                             " world units per metre"));
    Logger::info(str::format(m_plan.csvTag, " ", sky_haze_timing::csvHeader()));
  }

  sky_haze_timing::SceneInfo RtxSkyHazeTiming::sceneInfo(RtxContext& ctx) const {
    sky_haze_timing::SceneInfo info;
    const VkExtent3D render = ctx.getResourceManager().getDownscaleDimensions();
    const VkExtent3D output = ctx.getResourceManager().getTargetDimensions();
    info.renderWidth = render.width;
    info.renderHeight = render.height;
    info.outputWidth = output.width;
    info.outputHeight = output.height;
    const UpscalerType upscaler = RtxOptions::upscalerType();
    info.upscaler = upscalerName(upscaler);
    if (RtxOptions::isRayReconstructionEnabled()) {
      info.upscaler += "+RR";
    }
    // With ray reconstruction, the DLSS mode is the ray reconstruction's: DLSS itself does not run then.
    if (RtxOptions::isRayReconstructionEnabled()) {
      info.quality = dlssProfileToString(ctx.getCommonObjects()->metaRayReconstruction().getCurrentProfile());
    } else if (upscaler == UpscalerType::DLSS) {
      info.quality = dlssProfileToString(ctx.getCommonObjects()->metaDLSS().getCurrentProfile());
    } else {
      info.quality = "-";
    }
    readWeather(ctx, info);
    info.weatherChanged = m_weatherChangedInStep;
    if (m_firstWeather.has_value()) {
      info.firstWeather = m_firstWeather->weather;
      info.firstPreset = m_firstWeather->preset;
    }
    // The hour and sun the sky draws with. The clock setting is only used while the sky runs its own clock; a game that
    // drives the sun (as Fallout 4 does) leaves it at its default.
    const numos::Settings& settings = NumosSettings::resolved();
    RtxNumos& numosSky = ctx.getCommonObjects()->metaNumos();
    info.timeCycle = settings.timeCycleEnable;
    info.sunElevationDeg = settings.sunElevation;
    info.sunRotationDeg = settings.sunRotation;
    if (info.timeCycle) {
      info.timeOfDayHours = numosSky.renderer().simulationState().timeOfDayHours;
      if (const numos::FrameOutputs* outputs = numosSky.outputs()) {
        const auto& sun = outputs->args.sunDirection;
        info.sunElevationDeg = std::asin(std::clamp(sun.y, -1.0f, 1.0f)) * kRadiansToDegrees;
        info.sunRotationDeg = std::atan2(sun.x, sun.z) * kRadiansToDegrees;
      }
    } else {
      info.timeOfDayHours = sky_haze_timing::hourFromSunRotation(info.sunRotationDeg);
    }
    info.camera = cameraView(ctx);
    info.cameraMoved = m_cameraMovedInStep;
    info.cameraFarthest = m_cameraFarthest;
    return info;
  }

  void RtxSkyHazeTiming::readWeather(RtxContext& ctx, sky_haze_timing::SceneInfo& info) const {
    info.weather = NumosWeather::gameWeather();
    NumosWeather& weather = ctx.getCommonObjects()->metaNumosWeather();
    const NumosWeather::Preset* preset = info.weather.empty() ? nullptr : weather.boundPreset(info.weather);
    info.preset = preset != nullptr ? preset->name : NumosWeather::preset();
  }

  void RtxSkyHazeTiming::watchWeather(RtxContext& ctx) {
    const sky_haze_timing::Phase phase = m_sequencer.phase();
    if (phase == sky_haze_timing::Phase::StartDelay || phase == sky_haze_timing::Phase::Restoring) {
      return;
    }
    sky_haze_timing::SceneInfo now;
    readWeather(ctx, now);
    if (!m_firstWeather.has_value()) {
      m_firstWeather = now;
      return;
    }
    if (sky_haze_timing::sameWeather(now, *m_firstWeather)) {
      return;
    }
    m_weatherChangedInStep = true;
    if (m_run.weatherChangedStep == sky_haze_timing::kNoStep) {
      m_run.weatherChangedStep = m_sequencer.step();
      Logger::warn(str::format(m_plan.tag, " The weather changed during step ", m_run.weatherChangedStep + 1, ": ",
                               m_firstWeather->weather, " (preset ", m_firstWeather->preset, ") -> ", now.weather,
                               " (preset ", now.preset, "). This step and the later ones are not comparable with the earlier ones."));
    }
  }

  void RtxSkyHazeTiming::watchCamera(RtxContext& ctx) {
    const sky_haze_timing::Phase phase = m_sequencer.phase();
    if (phase == sky_haze_timing::Phase::StartDelay || phase == sky_haze_timing::Phase::Restoring ||
        phase == sky_haze_timing::Phase::StepDone) {
      return;
    }
    const sky_haze_timing::CameraView now = cameraView(ctx);
    if (!m_firstCamera.has_value()) {
      m_firstCamera = now;
      return;
    }
    const sky_haze_timing::CameraChange change = sky_haze_timing::cameraChange(*m_firstCamera, now);
    m_cameraFarthest.distance = std::max(m_cameraFarthest.distance, change.distance);
    m_cameraFarthest.degrees = std::max(m_cameraFarthest.degrees, change.degrees);
    if (!sky_haze_timing::cameraMoved(change, unitsPerMeter())) {
      return;
    }
    m_cameraMovedInStep = true;
    if (m_run.cameraMovedStep == sky_haze_timing::kNoStep) {
      m_run.cameraMovedStep = m_sequencer.step();
      Logger::warn(str::format(m_plan.tag, " The camera moved during step ", m_run.cameraMovedStep + 1, ": ", change.distance,
                               " units and ", change.degrees, " degrees away from the start of step 1. Every step it is away in "
                               "is not comparable with the others."));
    }
  }

  void RtxSkyHazeTiming::setHud(const std::string& text, const std::string& subText) {
    std::lock_guard<std::mutex> lock(m_textMutex);
    m_hudText = text;
    m_hudSubText = subText;
    m_hudUntil = Clock::now() + std::chrono::hours(24);
  }

  bool RtxSkyHazeTiming::getHudMessage(std::string& text, std::string& subText) const {
    std::lock_guard<std::mutex> lock(m_textMutex);
    if (m_hudText.empty() || Clock::now() > m_hudUntil) {
      return false;
    }
    text = m_hudText;
    subText = m_hudSubText;
    return true;
  }

  std::string RtxSkyHazeTiming::resultText() const {
    std::lock_guard<std::mutex> lock(m_textMutex);
    return m_result;
  }

}
