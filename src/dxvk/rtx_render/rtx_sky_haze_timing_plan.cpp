#include "rtx_sky_haze_timing_plan.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <mutex>

#include "rtx_option.h"
#include "rtx_option_layer.h"
#include "rtx_option_manager.h"
#include "../../util/util_string.h"

namespace dxvk {
  namespace sky_haze_timing {

    namespace {
      constexpr const char* kAtmosphere = "rtx.atmosphere.";

      std::pair<std::string, std::string> atmosphere(const char* name, const char* value) {
        return { std::string(kAtmosphere) + name, value };
      }

      // The haze settings planned for the next release (froxel grid, sun shadow map, sky light cells), with every
      // newer speed-up explicitly off, so a player who already turned one on still gets a clean baseline.
      Overrides plannedSet() {
        return {
          atmosphere("hazeMode", "1"),
          atmosphere("aerialPerspectiveFroxelSizePixels", "6"),
          atmosphere("aerialPerspectiveFroxelDepthSlices", "160"),
          atmosphere("aerialPerspectiveFroxelLinearDepthMeters", "8"),
          atmosphere("aerialPerspectiveFroxelMaxColumns", "320"),
          atmosphere("hazeSunShadowMap", "2"),
          atmosphere("hazeSunShadowMapResolution", "1024"),
          atmosphere("hazeSunShadowMapFrames", "8"),
          atmosphere("hazeSunShadowMapSamples", "1"),
          atmosphere("hazeSunShadowMapRayMeters", "0"),
          atmosphere("hazeSkyVisibilityCellPixels", "12"),
          atmosphere("hazeSkyVisibilitySlices", "96"),
          atmosphere("hazeFarSunInterval", "2"),
          atmosphere("hazeRollSkipThinFog", "True"),
          atmosphere("hazeSunPhasePerPixel", "True"),
          atmosphere("hazeFogLightTable", "False"),
          atmosphere("hazeFogLightTableCheck", "False"),
          atmosphere("hazeRollNoiseTexture", "False"),
          atmosphere("hazeSkyVisibilityCellFilter", "False"),
          atmosphere("hazeLitMediumInterval", "1"),
          atmosphere("aerialPerspectiveFarLutInterval", "1"),
          atmosphere("hazeCloudFogShortcut", "False"),
          atmosphere("hazeSkyFogLut", "False"),
          atmosphere("hazeSkyFogLutSize", "512"),
          atmosphere("hazeSkyFogLutCheck", "False"),
        };
      }

      Overrides with(Overrides base, std::initializer_list<std::pair<std::string, std::string>> more) {
        for (const auto& entry : more) {
          base.push_back(entry);
        }
        return base;
      }

      std::string fixed(double value, int decimals) {
        char text[64];
        std::snprintf(text, sizeof(text), "%.*f", decimals, value);
        return text;
      }

      bool startsWith(const std::string& text, const char* prefix) {
        return text.rfind(prefix, 0) == 0;
      }

      std::string orDash(const std::string& text) {
        return text.empty() ? std::string("-") : text;
      }

      // The sentence about a weather change, empty without one. weatherChangedStep is an index, so it is also the
      // number of the last step before the change.
      std::string weatherSentence(size_t weatherChangedStep) {
        if (weatherChangedStep == kNoStep) {
          return std::string();
        }
        if (weatherChangedStep == 0) {
          return "The weather changed during step 1, so the results are not comparable.";
        }
        return str::format("The weather changed during the test, results after step ", weatherChangedStep, " are not comparable.");
      }

      std::string cameraSentence(size_t cameraMovedStep) {
        if (cameraMovedStep == kNoStep) {
          return std::string();
        }
        return str::format("The camera moved during step ", cameraMovedStep + 1, ", so the results ",
                           cameraMovedStep == 0 ? "" : "from that step on ", "can't be compared. Please run the test again.");
      }

      std::string startSentence(const RunResult& result) {
        return result.neverStill ? "The test did not start because the camera kept moving. Stand still and run it again."
                                 : std::string();
      }

      std::string signedMs(double ms) {
        return str::format(ms < 0.0 ? "" : "+", fixed(ms, 2));
      }

      // CSV fields are written without quotes, so commas in names become semicolons.
      std::string csvSafe(std::string text) {
        std::replace(text.begin(), text.end(), ',', ';');
        return text;
      }
    }

    std::vector<Step> buildSteps() {
      const Overrides planned = plannedSet();
      const Overrides table = with(planned, { atmosphere("hazeFogLightTable", "True") });
      const Overrides noise = with(table, { atmosphere("hazeRollNoiseTexture", "True") });
      const Overrides cells = with(noise, { atmosphere("hazeSkyVisibilityCellFilter", "True") });
      const std::initializer_list<std::pair<std::string, std::string>> skyFog = {
        atmosphere("hazeCloudFogShortcut", "True"),
        atmosphere("hazeSkyFogLut", "True"),
      };
      return {
        { "Your settings", {} },
        { "Planned haze settings", planned },
        { "Planned + fog light table", table },
        { "Planned + fog light table + stored fog pattern", noise },
        { "Planned + table + pattern + smooth sky cells", cells },
        // With the fog light table on, the cloud fog shortcut is already part of the table. The next step measures it
        // without the table.
        { "Step 5 + cloud fog shortcut + sky fog lookup table", with(cells, skyFog) },
        { "Planned + cloud fog shortcut + sky fog lookup table", with(planned, skyFog) },
        { "Step 5 + half-rate clouds", with(cells, { atmosphere("cloudMarchRate", "4") }) },
        { "Step 5 + haze light every other frame", with(cells, { atmosphere("hazeLitMediumInterval", "2") }) },
        { "Your settings again", {} },
      };
    }

    std::vector<Step> buildFrameCostSteps() {
      // What the measured changes are compared with. It pins every option a step changes to its normal value, so a
      // player who already uses one still gets a clean baseline. The light cache's block size stays the player's.
      const Overrides base = {
        { "rtx.frameGenerationType", "0" },
        { "rtx.shadowRays.firstHitPrimaryNee", "False" },
        { "rtx.ptPerformance.indirectAlphaAsOpaque", "False" },
        { "rtx.opacityMicromap.enableBinding", "True" },
        { "rtx.enableAlphaTest", "True" },
        // The cache's update rate follows the scene; held, the steps differ in one thing only.
        { "rtx.ptPerformance.cacheUpdateAdaptive", "False" },
        { "rtx.ptPerformance.cacheUpdateInterval", "1" },
        // Baked cutout maps that no object uses for a while are deleted, and two of the steps stop using them for
        // longer than that. Baking them again takes minutes and would slow every later step.
        { "rtx.vramBudget.idleMicromapFrames", "0" },
        { "rtx.vramBudget.drainSparseChunks", "False" },
      };
      const auto change = [&](const char* name, const char* option, const char* value, Needs needs) {
        return Step { name, with(base, { { option, value } }), false, needs };
      };
      const auto baseline = [&](const char* name) { return Step { name, base, true }; };
      return {
        { "Your settings", {} },
        baseline("Frame Generation off (baseline)"),
        change("Shadow rays stop at the first thing they hit", "rtx.shadowRays.firstHitPrimaryNee", "True", Needs::RayReconstruction),
        baseline("Baseline again"),
        change("Leaves and fences solid for indirect light", "rtx.ptPerformance.indirectAlphaAsOpaque", "True", Needs::PerformanceMode),
        baseline("Baseline again"),
        change("Light cache updated in 16 pixel blocks", "rtx.sharc.updateTileSize", "16", Needs::LightCache),
        change("Light cache updated in 8 pixel blocks", "rtx.sharc.updateTileSize", "8", Needs::LightCache),
        baseline("Baseline again"),
        change("Stored cutout maps not used", "rtx.opacityMicromap.enableBinding", "False", Needs::CutoutMaps),
        baseline("Baseline again"),
        change("Leaves and fences hidden", "rtx.enableAlphaTest", "False", Needs::Nothing),
        // Also puts the cutout maps back in use before the options that keep them alive go away.
        baseline("Baseline again"),
        { "Your settings again", {} },
      };
    }

    TestPlan makePlan(TestKind kind) {
      TestPlan plan;
      plan.kind = kind;
      plan.stageTiming = stageTimingOverrides();
      if (kind == TestKind::FrameCost) {
        plan.title = "Frame cost test";
        plan.tag = "[FrameCostTest]";
        plan.csvTag = "[FrameCostTestCsv]";
        plan.steps = buildFrameCostSteps();
        // The figures settle within two of the log's 300 frame windows after a change.
        plan.durations.warmupFrames = 600;
        plan.durations.maxWarmupSeconds = 10.0;
        plan.stageTiming.emplace_back("rtx.profile.splitGBufferStages", "True");
        // Selecting DLSS Frame Generation again sets this in the user layer.
        plan.alsoRestore = { "rtx.reflexMode" };
        plan.allStages = true;
      } else {
        plan.title = "Sky and haze timing test";
        plan.tag = "[SkyHazeTest]";
        plan.csvTag = "[SkyHazeTestCsv]";
        plan.steps = buildSteps();
      }
      return plan;
    }

    CameraChange cameraChange(const CameraView& from, const CameraView& to) {
      const double* a = from.direction;
      const double* b = to.direction;
      const double offset[3] = { to.position[0] - from.position[0], to.position[1] - from.position[1], to.position[2] - from.position[2] };
      const double cross[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
      CameraChange change;
      change.distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
      // Exact for small angles too, where the arc cosine of a dot product of floats is not.
      change.degrees = std::atan2(std::sqrt(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]),
                                  a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) * (180.0 / 3.14159265358979323846);
      return change;
    }

    bool cameraMoved(const CameraChange& change, double unitsPerMeter) {
      return change.distance > kCameraMovedMeters * unitsPerMeter || change.degrees > kCameraTurnedDegrees;
    }

    void StillCamera::start() {
      *this = StillCamera();
    }

    bool StillCamera::update(const CameraView& now, double frameSeconds, double unitsPerMeter) {
      // Rests this long before the seconds of movement start over. A slow turn passes the limit only every few frames.
      constexpr double kRestSeconds = 0.5;
      const bool still = m_hasReference && !cameraMoved(cameraChange(m_reference, now), unitsPerMeter);
      if (!still) {
        m_reference = now;
        m_still = 0.0;
      } else {
        m_still += frameSeconds;
      }
      m_hasReference = true;
      m_moving = m_still >= kRestSeconds ? 0.0 : m_moving + frameSeconds;
      m_waited += m_releaseInput ? frameSeconds : 0.0;
      m_releaseInput = m_releaseInput || m_moving >= kReleaseInputSeconds;
      return still;
    }

    const Overrides& stageTimingOverrides() {
      static const Overrides kOverrides = {
        { "rtx.profile.serializeGpuStageTimestamps", "True" },
        { "rtx.profile.splitAtmosphereStages", "True" },
      };
      return kOverrides;
    }

    Sequencer::Sequencer(size_t stepCount, const Durations& durations)
      : m_stepCount(stepCount), m_d(durations) { }

    void Sequencer::start() {
      m_phase = Phase::StartDelay;
      m_step = 0;
      m_cancelRequested = false;
      m_cancelled = false;
      m_time = 0.0;
      m_frames = 0;
      m_frameMs.clear();
    }

    void Sequencer::cancel() {
      if (active() && m_phase != Phase::Restoring) {
        m_cancelRequested = true;
      }
    }

    void Sequencer::restored() {
      if (m_phase == Phase::Restoring) {
        m_phase = Phase::Done;
      }
    }

    double Sequencer::secondsLeftInStep() const {
      const double stage = m_d.stageSeconds;
      // With a frame count, the longest the warm-up can take, and then what the frames so far say.
      double warmup = std::max(m_d.warmupSeconds, m_d.warmupFrames > 0 ? m_d.maxWarmupSeconds : 0.0);
      if (m_phase == Phase::Warmup && m_d.warmupFrames > 0 && m_frames > 0) {
        warmup = std::clamp(m_time / m_frames * m_d.warmupFrames, m_d.warmupSeconds, warmup);
      }
      switch (m_phase) {
      case Phase::StartDelay:
      case Phase::WaitReady:
        return warmup + m_d.frameSeconds + stage;
      case Phase::Warmup:
        return std::max(warmup - m_time, 0.0) + m_d.frameSeconds + stage;
      case Phase::FrameTime:
        return std::max(m_d.frameSeconds - m_time, 0.0) + stage;
      case Phase::Settle:
        return stage;
      case Phase::StageTime:
        return std::max(stage - m_time, 0.0);
      default:
        return 0.0;
      }
    }

    Action Sequencer::nextStep() {
      ++m_step;
      m_time = 0.0;
      m_frames = 0;
      if (m_step >= m_stepCount) {
        m_phase = Phase::Restoring;
        return Action::Restore;
      }
      m_phase = Phase::WaitReady;
      m_compileWait = 0.0;
      m_frameMs.clear();
      return Action::ApplyStep;
    }

    Action Sequencer::tick(double frameSeconds, bool rayTraced, bool ready, bool cameraStill) {
      if (m_phase == Phase::Idle || m_phase == Phase::Done) {
        return Action::None;
      }
      if (m_phase == Phase::Restoring) {
        return Action::None;
      }
      if (m_cancelRequested) {
        m_cancelRequested = false;
        m_cancelled = true;
        m_phase = Phase::Restoring;
        return Action::Restore;
      }

      // Only ray traced frames count toward a phase, so a pause menu or a loading screen does not use it up.
      const double counted = rayTraced ? std::min(std::max(frameSeconds, 0.0), m_d.maxFrameSeconds) : 0.0;

      switch (m_phase) {
      case Phase::StartDelay:
        m_time = cameraStill ? m_time + counted : 0.0;
        if (m_time >= m_d.startDelaySeconds) {
          m_step = 0;
          m_time = 0.0;
          m_frames = 0;
          m_compileWait = 0.0;
          m_frameMs.clear();
          m_phase = Phase::WaitReady;
          return Action::ApplyStep;
        }
        return Action::None;
      case Phase::WaitReady:
        // The ready flag of the frame that applied the step is not trusted: the options take effect after it.
        m_compileWait += std::max(frameSeconds, 0.0);
        m_frames = (rayTraced && ready) ? m_frames + 1 : 0;
        if (m_frames > m_d.stableFramesForReady) {
          m_phase = Phase::Warmup;
          m_time = 0.0;
          m_frames = 0;
        } else if (m_compileWait > m_d.readyTimeoutSeconds) {
          m_phase = Phase::StepDone;
          return Action::SkipStep;
        }
        return Action::None;
      case Phase::Warmup:
        m_time += counted;
        m_frames += rayTraced ? 1u : 0u;
        if (m_time >= m_d.warmupSeconds && (m_frames >= m_d.warmupFrames || m_time >= m_d.maxWarmupSeconds)) {
          m_phase = Phase::FrameTime;
          m_time = 0.0;
        }
        return Action::None;
      case Phase::FrameTime:
        if (rayTraced) {
          m_time += counted;
          m_frameMs.push_back(static_cast<float>(frameSeconds * 1000.0));
        }
        if (m_time >= m_d.frameSeconds) {
          m_phase = Phase::Settle;
          m_frames = 0;
          return Action::ApplyStageTiming;
        }
        return Action::None;
      case Phase::Settle:
        m_frames += rayTraced ? 1u : 0u;
        if (m_frames >= m_d.settleFrames) {
          m_phase = Phase::StageTime;
          m_time = 0.0;
          return Action::BeginStageSamples;
        }
        return Action::None;
      case Phase::StageTime:
        m_time += counted;
        if (m_time >= m_d.stageSeconds) {
          m_phase = Phase::Drain;
          m_frames = 0;
          return Action::EndStageSamples;
        }
        return Action::None;
      case Phase::Drain:
        ++m_frames;
        if (m_frames >= m_d.drainFrames) {
          m_phase = Phase::StepDone;
          return Action::WriteStep;
        }
        return Action::None;
      case Phase::StepDone:
        return nextStep();
      default:
        return Action::None;
      }
    }

    void StageStats::clear() {
      m_stages.clear();
      m_measuredSumMs = 0.0;
      m_samples = 0;
    }

    void StageStats::add(const char* const* labels, const double* ms, uint32_t count, double measuredMs) {
      for (uint32_t i = 0; i < count; ++i) {
        const char* label = labels[i] != nullptr ? labels[i] : "";
        auto it = std::find_if(m_stages.begin(), m_stages.end(), [&](const Entry& e) { return e.label == label; });
        if (it == m_stages.end()) {
          m_stages.push_back({ label, ms[i] });
        } else {
          it->sumMs += ms[i];
        }
      }
      m_measuredSumMs += measuredMs;
      ++m_samples;
    }

    double StageStats::totalMs() const {
      return m_samples > 0 ? m_measuredSumMs / m_samples : 0.0;
    }

    double StageStats::stageMs(const std::string& label) const {
      if (m_samples == 0) {
        return 0.0;
      }
      for (const Entry& e : m_stages) {
        if (e.label == label) {
          return e.sumMs / m_samples;
        }
      }
      return 0.0;
    }

    double StageStats::prefixMs(const char* prefix) const {
      double sum = 0.0;
      for (const Entry& e : m_stages) {
        sum += startsWith(e.label, prefix) ? e.sumMs : 0.0;
      }
      return m_samples > 0 ? sum / m_samples : 0.0;
    }

    bool isSkyHazeStage(const std::string& label) {
      return startsWith(label, "Numos") || label == "CloudScreen" || label == "AtmosphereFinish";
    }

    bool isCloudStage(const std::string& label) {
      return startsWith(label, "Numos") && label.find("Cloud") != std::string::npos;
    }

    bool isHazeStage(const std::string& label) {
      return startsWith(label, "NumosHaze") || startsWith(label, "NumosAP") || startsWith(label, "NumosAerialPerspective");
    }

    std::string StageStats::formatStages(bool allStages) const {
      std::vector<std::pair<std::string, double>> shown;
      for (const Entry& e : m_stages) {
        const double ms = m_samples > 0 ? e.sumMs / m_samples : 0.0;
        if (allStages ? ms >= kShownStageMs : isSkyHazeStage(e.label) || e.label == "Composition") {
          shown.emplace_back(e.label, ms);
        }
      }
      std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
      std::string text;
      for (const auto& [label, ms] : shown) {
        text += str::format(text.empty() ? "" : " ", label, "=", fixed(ms, 3));
      }
      return text.empty() ? std::string("none") : text;
    }

    double StageStats::skyHazeMs() const {
      double sum = 0.0;
      for (const Entry& e : m_stages) {
        sum += isSkyHazeStage(e.label) ? e.sumMs : 0.0;
      }
      return m_samples > 0 ? sum / m_samples : 0.0;
    }

    double StageStats::cloudMs() const {
      double sum = 0.0;
      for (const Entry& e : m_stages) {
        sum += isCloudStage(e.label) ? e.sumMs : 0.0;
      }
      return m_samples > 0 ? sum / m_samples : 0.0;
    }

    double StageStats::hazeMs() const {
      double sum = 0.0;
      for (const Entry& e : m_stages) {
        sum += isHazeStage(e.label) ? e.sumMs : 0.0;
      }
      return m_samples > 0 ? sum / m_samples : 0.0;
    }

    FrameFigures frameFigures(const std::vector<float>& frameMs) {
      FrameFigures f;
      f.frames = static_cast<uint32_t>(frameMs.size());
      if (frameMs.empty()) {
        return f;
      }
      double sum = 0.0;
      for (const float ms : frameMs) {
        sum += ms;
      }
      f.avgMs = sum / frameMs.size();
      std::vector<float> sorted = frameMs;
      std::sort(sorted.begin(), sorted.end());
      const size_t middle = sorted.size() / 2;
      f.medianMs = sorted.size() % 2 == 1 ? sorted[middle] : 0.5 * (double(sorted[middle - 1]) + sorted[middle]);
      const size_t rank = static_cast<size_t>(std::ceil(0.95 * static_cast<double>(sorted.size())));
      f.p95Ms = sorted[std::clamp<size_t>(rank, 1, sorted.size()) - 1];
      return f;
    }

    float hourFromSunRotation(float rotationDeg) {
      const float wrapped = std::fmod(rotationDeg, 360.0f);
      return (wrapped < 0.0f ? wrapped + 360.0f : wrapped) / 15.0f;
    }

    bool sameWeather(const SceneInfo& a, const SceneInfo& b) {
      return a.weather == b.weather && a.preset == b.preset;
    }

    std::string csvHeader() {
      return "step,name,frame_ms_avg,frame_ms_p95,frames,gpu_ms_total,sky_haze_ms,cloud_ms,haze_ms,composition_ms,"
             "gpu_samples,compile_wait_s,render,output,upscaler,quality,weather,preset,time_of_day_h,"
             "sun_elevation_deg,sun_rotation_deg,weather_changed,"
             "frame_ms_median,gbuffer_ms,direct_ms,indirect_ms,cache_update_ms,camera_x,camera_y,camera_z,"
             "camera_dir_x,camera_dir_y,camera_dir_z,camera_moved,camera_moved_units,camera_turned_deg,no_effect";
    }

    std::vector<std::string> formatStepLines(const TestPlan& plan, size_t stepIndex, const FrameFigures& frames,
                                             const StageStats& stages, double compileWaitSeconds, const SceneInfo& scene) {
      const Step& step = plan.steps[stepIndex];
      const size_t n = stepIndex + 1;
      const std::string render = str::format(scene.renderWidth, "x", scene.renderHeight);
      const std::string output = str::format(scene.outputWidth, "x", scene.outputHeight);
      const double* position = scene.camera.position;
      const double* direction = scene.camera.direction;
      std::vector<std::string> lines;
      lines.push_back(str::format(
        plan.tag, " step ", n, "/", plan.steps.size(), " \"", step.name, "\": frame ms avg ", fixed(frames.avgMs, 2),
        " p95 ", fixed(frames.p95Ms, 2), " median ", fixed(frames.medianMs, 2), " (", frames.frames, " frames), GPU ms ",
        fixed(stages.totalMs(), 2),
        " (", stages.samples(), " samples), sky+haze ", fixed(stages.skyHazeMs(), 3), " clouds ", fixed(stages.cloudMs(), 3),
        " haze ", fixed(stages.hazeMs(), 3), ", render ", render, " output ", output, " upscaler ", scene.upscaler,
        " quality ", scene.quality, ", weather ", orDash(scene.weather), " preset ", orDash(scene.preset),
        scene.weatherChanged ? str::format(" (WEATHER CHANGED: step 1 started with ", orDash(scene.firstWeather), " preset ",
                                           orDash(scene.firstPreset), ", so this step is not comparable)") : std::string(),
        ", time ", fixed(scene.timeOfDayHours, 2), scene.timeCycle ? " h (sky clock)" : " h (from the sun's direction)",
        ", sun elevation ", fixed(scene.sunElevationDeg, 1), " rotation ", fixed(scene.sunRotationDeg, 1),
        ", camera ", fixed(position[0], 1), " ", fixed(position[1], 1), " ", fixed(position[2], 1),
        " looking ", fixed(direction[0], 3), " ", fixed(direction[1], 3), " ", fixed(direction[2], 3),
        scene.cameraMoved ? str::format(" (CAMERA MOVED: up to ", fixed(scene.cameraFarthest.distance, 1), " units and ",
                                        fixed(scene.cameraFarthest.degrees, 1),
                                        " degrees away from step 1, so this step is not comparable)") : std::string(),
        scene.noEffect.empty() ? std::string() : str::format(" (NO EFFECT: ", scene.noEffect, ")"),
        ", compile wait ", fixed(compileWaitSeconds, 1), " s"));
      lines.push_back(str::format(plan.tag, " step ", n, " stages: ", stages.formatStages(plan.allStages)));
      std::string options;
      for (const auto& [name, value] : step.overrides) {
        options += str::format(options.empty() ? "" : " ", name.substr(startsWith(name, kAtmosphere) ? 15 : 0), "=", value);
      }
      lines.push_back(str::format(plan.tag, " step ", n, " options: ", options.empty() ? std::string("your own") : options));
      lines.push_back(str::format(
        plan.csvTag, " ", n, ",", csvSafe(step.name), ",", fixed(frames.avgMs, 2), ",", fixed(frames.p95Ms, 2), ",", frames.frames,
        ",", fixed(stages.totalMs(), 3), ",", fixed(stages.skyHazeMs(), 3), ",", fixed(stages.cloudMs(), 3), ",",
        fixed(stages.hazeMs(), 3), ",", fixed(stages.stageMs("Composition"), 3), ",", stages.samples(), ",",
        fixed(compileWaitSeconds, 1), ",", render, ",", output, ",", csvSafe(scene.upscaler), ",", csvSafe(scene.quality), ",",
        csvSafe(scene.weather), ",", csvSafe(scene.preset), ",", fixed(scene.timeOfDayHours, 2), ",",
        fixed(scene.sunElevationDeg, 1), ",", fixed(scene.sunRotationDeg, 1), ",", scene.weatherChanged ? 1 : 0, ",",
        fixed(frames.medianMs, 2), ",", fixed(stages.prefixMs("GBuffer"), 3), ",", fixed(stages.prefixMs("DirectIntegration"), 3), ",",
        fixed(stages.prefixMs("Indirect"), 3), ",", fixed(stages.prefixMs("IndirectSharc"), 3), ",",
        fixed(position[0], 1), ",", fixed(position[1], 1), ",", fixed(position[2], 1), ",",
        fixed(direction[0], 3), ",", fixed(direction[1], 3), ",", fixed(direction[2], 3), ",", scene.cameraMoved ? 1 : 0, ",",
        fixed(scene.cameraFarthest.distance, 1), ",", fixed(scene.cameraFarthest.degrees, 1), ",", csvSafe(scene.noEffect)));
      return lines;
    }

    std::vector<std::string> compareWithBaselines(const TestPlan& plan, const RunResult& result) {
      std::vector<std::string> lines;
      const std::vector<StepResult>& steps = result.steps;
      const auto isBaseline = [&](const StepResult& r) { return plan.steps[r.step].baseline; };
      if (std::none_of(steps.begin(), steps.end(), isBaseline)) {
        return lines;
      }
      for (size_t i = 0; i < steps.size(); ++i) {
        const StepResult& r = steps[i];
        if (isBaseline(r)) {
          continue;
        }
        const std::string head = str::format("step ", r.step + 1, " \"", plan.steps[r.step].name, "\": ");
        if (!r.comparable) {
          lines.push_back(head + "not compared, the camera or the weather had changed");
          continue;
        }
        // Only the baselines right beside the step count: one farther away was measured much earlier or later.
        const auto usable = [&](size_t index) {
          return index < steps.size() && isBaseline(steps[index]) && steps[index].comparable &&
                 (steps[index].step + 1 == r.step || r.step + 1 == steps[index].step);
        };
        const StepResult* before = i > 0 && usable(i - 1) ? &steps[i - 1] : nullptr;
        const StepResult* after = usable(i + 1) ? &steps[i + 1] : nullptr;
        if (before == nullptr && after == nullptr) {
          lines.push_back(head + "not compared, no baseline was measured beside it");
          continue;
        }
        const StepResult& first = before != nullptr ? *before : *after;
        const StepResult& last = after != nullptr ? *after : *before;
        const double frame = r.frameMedianMs - 0.5 * (first.frameMedianMs + last.frameMedianMs);
        const double gpu = r.gpuMs - 0.5 * (first.gpuMs + last.gpuMs);
        std::string line = str::format(head, "median frame ", signedMs(frame), " ms, GPU ", signedMs(gpu), " ms against ");
        if (before != nullptr && after != nullptr) {
          const double frameSpread = std::abs(first.frameMedianMs - last.frameMedianMs);
          const double gpuSpread = std::abs(first.gpuMs - last.gpuMs);
          line += str::format("steps ", first.step + 1, " and ", last.step + 1, ", which differ by ", fixed(frameSpread, 2),
                              " ms (GPU ", fixed(gpuSpread, 2), ")");
          if (frameSpread > kBaselineSpreadMs || gpuSpread > kBaselineSpreadMs) {
            line += str::format(": more than ", fixed(kBaselineSpreadMs, 1), " ms, so repeat the run before trusting this");
          }
        } else {
          line += str::format("step ", first.step + 1, " only");
        }
        if (!r.noEffect.empty()) {
          line += str::format(". NO EFFECT: ", r.noEffect);
        }
        lines.push_back(line);
      }
      return lines;
    }

    std::string formatSummary(const TestPlan& plan, const RunResult& result) {
      std::string text = str::format(plan.tag, " done: ", result.cancelled ? "cancelled, " : "", result.steps.size(), " of ",
                                     plan.steps.size(), " steps measured; frame ms per step:");
      for (const StepResult& r : result.steps) {
        text += str::format(" ", r.step + 1, "=", fixed(r.frameMs, 2));
      }
      text += ".";
      for (const std::string& sentence : { startSentence(result), weatherSentence(result.weatherChangedStep),
                                           cameraSentence(result.cameraMovedStep) }) {
        if (!sentence.empty()) {
          text += str::format(" ", sentence);
        }
      }
      return text;
    }

    std::string resultSentence(const TestPlan& plan, const RunResult& result) {
      if (result.neverStill) {
        return startSentence(result) + " Your settings are back.";
      }
      const std::string name = plan.kind == TestKind::FrameCost ? "The frame cost test" : "The timing test";
      if (result.steps.empty()) {
        return name + (result.cancelled ? " was cancelled before any step was measured. Your settings are back."
                                        : " measured no step. Your settings are back.");
      }
      std::string text = name + (result.cancelled
        ? " was cancelled. Your settings are back. Measured so far, average frame time per step:"
        : " is done and your settings are back. Average frame time per step:");
      for (size_t i = 0; i < result.steps.size(); ++i) {
        text += str::format(i == 0 ? " " : ", ", result.steps[i].step + 1, ": ", fixed(result.steps[i].frameMs, 1), " ms");
      }
      text += str::format(" (", result.steps.size(), " of ", plan.steps.size(), " steps). ");
      for (const std::string& sentence : { weatherSentence(result.weatherChangedStep), cameraSentence(result.cameraMovedStep) }) {
        if (!sentence.empty()) {
          text += sentence + " ";
        }
      }
      text += "Please send remix-dxvk.log from the game folder.";
      return text;
    }

    std::string closingMessage(const RunResult& result) {
      if (result.neverStill) {
        return startSentence(result) + " Your settings are back.";
      }
      const std::string camera = cameraSentence(result.cameraMovedStep);
      if (!camera.empty()) {
        return camera + " Your settings are back.";
      }
      return "Your settings are back. Please send remix-dxvk.log from the game folder.";
    }

    void OptionSession::begin(const std::vector<const RtxOptionLayer*>& snapshotLayers, const RtxOptionLayerKey& key) {
      clear();
      for (const RtxOptionLayer* layer : snapshotLayers) {
        if (layer != nullptr) {
          m_snapshots.push_back(take(layer));
        }
      }
      if (m_layer == nullptr) {
        m_layer = RtxOptionManager::acquireLayer("", key, 1.0f, 0.1f, true, nullptr);
      }
    }

    void OptionSession::apply(const Overrides& overrides) {
      if (m_layer == nullptr) {
        return;
      }
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      for (auto& [hash, option] : RtxOptionImpl::getGlobalOptionMap()) {
        option->disableLayerValue(m_layer);
      }
      Config config;
      for (const auto& [name, value] : overrides) {
        config.setOption(name, value);
        m_touched.insert(name);
      }
      m_layer->setConfig(config);
      m_layer->applyToAllOptions();
      m_layer->onLayerValueChanged();
    }

    std::vector<std::string> OptionSession::valuesInUse(const Overrides& overrides) {
      std::vector<std::string> values;
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      for (const auto& [name, value] : overrides) {
        const RtxOptionImpl* option = RtxOptionImpl::getOptionByFullName(name);
        values.push_back(option != nullptr ? option->getResolvedValueAsString() : std::string());
      }
      return values;
    }

    std::vector<std::string> OptionSession::overruled() const {
      std::vector<std::string> lines;
      if (m_layer == nullptr) {
        return lines;
      }
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      for (const auto& [hash, option] : RtxOptionImpl::getGlobalOptionMap()) {
        const GenericValue* value = touched(*option) ? option->getGenericValue(m_layer) : nullptr;
        if (value == nullptr) {
          continue;
        }
        const std::string wanted = option->genericValueToString(*value);
        const std::string used = option->getResolvedValueAsString();
        if (wanted != used) {
          lines.push_back(str::format(option->getFullName(), " wanted ", wanted, ", in use ", used));
        }
      }
      std::sort(lines.begin(), lines.end());
      return lines;
    }

    void OptionSession::releaseLayer() {
      if (m_layer == nullptr) {
        return;
      }
      // Releasing the last reference removes the layer's values from every option, which needs the update lock.
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      RtxOptionManager::releaseLayer(m_layer);
      m_layer = nullptr;
    }

    uint32_t OptionSession::restoreSnapshots() {
      uint32_t restored = 0;
      for (const Snapshot& snapshot : m_snapshots) {
        restored += restore(snapshot);
      }
      return restored;
    }

    bool OptionSession::isPlayerSetting(const RtxOptionImpl& option) {
      return (option.getFlags() & static_cast<uint32_t>(RtxOptionFlags::NoSave)) == 0;
    }

    std::vector<std::string> OptionSession::differences() const {
      return describe(true);
    }

    std::vector<std::string> OptionSession::otherChanges() const {
      return describe(false);
    }

    std::vector<std::string> OptionSession::describe(bool wantTouched) const {
      std::vector<std::string> lines;
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      for (const Snapshot& snapshot : m_snapshots) {
        for (const auto& [hash, option] : RtxOptionImpl::getGlobalOptionMap()) {
          if (!isPlayerSetting(*option) || touched(*option) != wantTouched) {
            continue;
          }
          const GenericValue* value = option->getGenericValue(snapshot.layer);
          const std::string current = value != nullptr ? option->genericValueToString(*value) : std::string("(not set)");
          const auto saved = snapshot.values.find(option);
          const std::string before = saved != snapshot.values.end() ? saved->second : std::string("(not set)");
          if (current != before) {
            lines.push_back(str::format(option->getFullName(), " in the ", snapshot.layer->getName(), " layer: ",
                                        wantTouched ? "wanted " : "was ", before, ", is ", current));
          }
        }
      }
      std::sort(lines.begin(), lines.end());
      return lines;
    }

    OptionSession::Snapshot OptionSession::take(const RtxOptionLayer* layer) {
      Snapshot snapshot;
      snapshot.layer = layer;
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      RtxOptionManager::writeOptions(snapshot.config, layer, false);
      for (const auto& [hash, option] : RtxOptionImpl::getGlobalOptionMap()) {
        if (!isPlayerSetting(*option)) {
          continue;
        }
        const GenericValue* value = option->getGenericValue(layer);
        if (value != nullptr) {
          snapshot.values.emplace(option, option->genericValueToString(*value));
        }
      }
      return snapshot;
    }

    uint32_t OptionSession::restore(const Snapshot& snapshot) const {
      uint32_t changed = 0;
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());

      // Only values that differ are rewritten, so untouched values keep their exact bits.
      for (const auto& [hash, option] : RtxOptionImpl::getGlobalOptionMap()) {
        if (!isPlayerSetting(*option) || !touched(*option)) {
          continue;
        }
        const GenericValue* value = option->getGenericValue(snapshot.layer);
        const auto saved = snapshot.values.find(option);
        if (saved == snapshot.values.end()) {
          if (value != nullptr) {
            option->disableLayerValue(snapshot.layer);
            ++changed;
          }
          continue;
        }
        if (value != nullptr && option->genericValueToString(*value) == saved->second) {
          continue;
        }
        option->readOption(snapshot.config, snapshot.layer);
        ++changed;
      }
      if (changed > 0) {
        snapshot.layer->onLayerValueChanged();
      }
      return changed;
    }
  }
}
