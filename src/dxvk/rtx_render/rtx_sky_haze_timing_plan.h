#pragma once

// The timing tests' plans (sky and haze, frame cost), step sequence, figures and log lines (RtxSkyHazeTiming runs
// them in game). No device types here, so tests/rtx/unit/test_sky_haze_timing.cpp checks the step lists, the sequence
// (including the cancel path), the camera check, the stage figures and the option layer round trip offline.
//
// One run: every step applies its options in a temporary option layer above the user and quality layers, waits
// until the shaders it needs are compiled, warms up, measures the frame time with no GPU timestamps, then turns on
// the per-stage GPU timestamps (serialized, split atmosphere stages) and measures the stages. The last step repeats
// the first (the player's own settings) to show drift. At the end the layer is removed and the user and quality
// layers are put back value by value. Nothing is ever written to user.conf or rtx.conf.

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../util/config/config.h"
#include "rtx_option_constants.h"

namespace dxvk {
  class RtxOptionLayer;
  class RtxOptionImpl;

  namespace sky_haze_timing {

    using Overrides = std::vector<std::pair<std::string, std::string>>;

    // What has to be running for a step's change to do anything. A step without it is still measured, so the step
    // numbers stay the same in every log, but its lines say that it had no effect.
    enum class Needs { Nothing, RayReconstruction, PerformanceMode, LightCache, CutoutMaps };

    struct Step {
      // The step's name in plain language, shown on screen and in the log.
      std::string name;
      // The option values of the step, as option name and value in config file form.
      Overrides overrides;
      // The other steps are compared with the baseline steps next to them (compareWithBaselines).
      bool baseline = false;
      Needs needs = Needs::Nothing;
    };

    // The sky and haze steps (10 steps). The first and the last step are the player's own settings.
    std::vector<Step> buildSteps();

    // The frame cost steps (14 steps). The first and the last step are the player's own settings. All steps between
    // them share one base with Frame Generation off, and each change is measured between two steps of that base.
    std::vector<Step> buildFrameCostSteps();

    // What the stage measurement turns on on top of a step's options.
    const Overrides& stageTimingOverrides();

    // The option layer the test's values live in: the quality layer's priority, and a name that sorts before it,
    // so its values override the quality and the user layer.
    constexpr RtxOptionLayerKey kLayerKey = { kRtxOptionLayerQualityKey.priority, "Automated Sky And Haze Timing" };
    static_assert(kLayerKey.name < kRtxOptionLayerQualityKey.name, "The timing layer must sort before the quality layer.");

    struct Durations {
      double startDelaySeconds = 2.0;    // after the menu closes, before step 1
      double warmupSeconds = 3.0;        // after the step's shaders are compiled
      uint32_t warmupFrames = 0;         // the warm-up also lasts this many frames ...
      double maxWarmupSeconds = 0.0;     // ... but no longer than this
      double frameSeconds = 5.0;         // frame time, no GPU timestamps
      uint32_t settleFrames = 10;        // after the stage timestamps turn on
      double stageSeconds = 8.0;         // per-stage GPU time
      uint32_t drainFrames = 12;         // the GPU timestamps come back about 8 frames late
      uint32_t stableFramesForReady = 3; // ray traced frames in a row with nothing compiling
      double readyTimeoutSeconds = 120.0;
      double maxFrameSeconds = 0.25;     // a hitch counts as this long, so it does not end a phase early
    };

    enum class TestKind { SkyHaze, FrameCost };

    // One of the tests: its steps and how its lines and messages are labelled.
    struct TestPlan {
      TestKind kind = TestKind::SkyHaze;
      std::string title;       // "Sky and haze timing test", on screen
      std::string tag;         // "[SkyHazeTest]"
      std::string csvTag;      // "[SkyHazeTestCsv]"
      std::vector<Step> steps;
      Durations durations;
      Overrides stageTiming;   // on top of a step's options while its stages are measured
      // Options the test does not set itself, but that change when one it sets does. They are put back too.
      std::vector<std::string> alsoRestore;
      bool allStages = false;  // list every stage in the log, not only the sky and haze ones
    };
    TestPlan makePlan(TestKind kind);

    // Where the game's camera is and looks. From the view matrix alone, so the upscaler's jitter is not in it.
    struct CameraView {
      double position[3] = {};
      double direction[3] = {};
    };
    struct CameraChange {
      double distance = 0.0;  // world units
      double degrees = 0.0;
    };
    CameraChange cameraChange(const CameraView& from, const CameraView& to);
    // Farther than this counts as moved. Standing still in Fallout 4 moves the camera by at most 0.1 unit and turns
    // it by nothing that a log with 0.001 resolution shows (breathing and weapon sway move the arms, not the camera).
    // Its idle camera jumps 300 units at once and then turns about 4.6 degrees per second.
    constexpr double kCameraMovedMeters = 0.05;
    constexpr double kCameraTurnedDegrees = 0.5;
    bool cameraMoved(const CameraChange& change, double unitsPerMeter);

    // Decides when the test may start: once the camera has been still for the whole start delay. If it keeps moving
    // while the test holds the game's input, nothing the player does can stop it (Fallout 4's idle camera only leaves
    // on input), so the input is given back until the camera rests.
    class StillCamera {
    public:
      static constexpr double kReleaseInputSeconds = 1.0;
      static constexpr double kGiveUpSeconds = 60.0;

      void start();
      // One frame of the start delay. Returns true when the camera did not move since the last frame that returned false.
      bool update(const CameraView& now, double frameSeconds, double unitsPerMeter);
      // The game should get its input back until the test starts.
      bool releaseInput() const { return m_releaseInput; }
      // The camera never came to rest.
      bool gaveUp() const { return m_releaseInput && m_waited >= kGiveUpSeconds; }

    private:
      bool m_hasReference = false;
      CameraView m_reference;
      double m_moving = 0.0;  // seconds since the start or since the camera last rested, while it moves
      double m_still = 0.0;
      double m_waited = 0.0;  // seconds since the input was given back
      bool m_releaseInput = false;
    };

    // StepDone holds the finished step for one frame, so step() still names it while its WriteStep or SkipStep is handled.
    enum class Phase { Idle, StartDelay, WaitReady, Warmup, FrameTime, Settle, StageTime, Drain, StepDone, Restoring, Done };

    enum class Action {
      None,
      ApplyStep,           // put this step's options in the layer (and nothing for the stage timing)
      ApplyStageTiming,    // add stageTimingOverrides() to the step's options
      BeginStageSamples,   // GPU stage samples count from this frame on
      EndStageSamples,     // GPU stage samples of later frames no longer count
      WriteStep,           // the step is measured: log it (step() is still the measured step)
      SkipStep,            // the step never got ready: log why (step() is still the skipped step)
      Restore,             // remove the layer and put the user's settings back (RtxSkyHazeTiming calls restored())
      Finished             // the run is over (cancelled() says how)
    };

    // The step sequence as a state machine over frames. tick() takes one frame and returns what to do in it.
    class Sequencer {
    public:
      explicit Sequencer(size_t stepCount, const Durations& durations = Durations());

      void start();
      // Ends the run at the next tick: the layer is removed and the settings restored, no further step is measured.
      void cancel();
      // The restore (Action::Restore) has finished.
      void restored();

      // frameSeconds: wall time since the last frame; rayTraced: this frame was ray traced with a valid camera;
      // ready: nothing is compiling and no NUMOS option is held back; cameraStill: the start delay counts only while it
      // is set, and begins again when it is not (StillCamera).
      Action tick(double frameSeconds, bool rayTraced, bool ready, bool cameraStill = true);

      Phase phase() const { return m_phase; }
      bool active() const { return m_phase != Phase::Idle && m_phase != Phase::Done; }
      bool cancelled() const { return m_cancelled; }
      size_t step() const { return m_step; }
      size_t stepCount() const { return m_stepCount; }
      // Frame times (ms) of the step's frame time phase.
      const std::vector<float>& frameMs() const { return m_frameMs; }
      // Seconds the shaders took to compile before the step was ready.
      double compileWaitSeconds() const { return m_compileWait; }
      // An estimate of the seconds left in this step (the compile wait not counted).
      double secondsLeftInStep() const;
      // True while GPU stage samples are collected (stage timing and the drain after it).
      bool measuringStages() const { return m_phase == Phase::StageTime || m_phase == Phase::Drain; }
      // True while every frame should take GPU stage timestamps.
      bool wantsStageTimestamps() const { return m_phase == Phase::Settle || m_phase == Phase::StageTime; }

    private:
      Action nextStep();

      size_t m_stepCount;
      Durations m_d;
      Phase m_phase = Phase::Idle;
      size_t m_step = 0;
      bool m_cancelRequested = false;
      bool m_cancelled = false;
      double m_time = 0.0;
      uint32_t m_frames = 0;
      double m_compileWait = 0.0;
      std::vector<float> m_frameMs;
    };

    // Per-stage GPU time over the stage timing samples.
    class StageStats {
    public:
      void clear();
      void add(const char* const* labels, const double* ms, uint32_t count, double measuredMs);
      uint32_t samples() const { return m_samples; }
      // Average GPU ms per sampled frame of the whole timestamped sequence.
      double totalMs() const;
      // Average ms per sampled frame of one stage (0 when it never ran).
      double stageMs(const std::string& label) const;
      // Average ms per sampled frame of all stages whose label starts with this.
      double prefixMs(const char* prefix) const;
      // The sky and haze stages (NUMOS passes, CloudScreen, AtmosphereFinish), and Composition, as "label=ms"
      // pairs, largest first. With allStages, every stage of at least kShownStageMs instead.
      std::string formatStages(bool allStages = false) const;
      static constexpr double kShownStageMs = 0.05;
      // Sums over the sky and haze stages: all of them, the cloud passes, the haze passes.
      double skyHazeMs() const;
      double cloudMs() const;
      double hazeMs() const;

    private:
      struct Entry { std::string label; double sumMs = 0.0; };
      std::vector<Entry> m_stages;
      double m_measuredSumMs = 0.0;
      uint32_t m_samples = 0;
    };

    // True for the [PerfGpu] labels the test reports.
    bool isSkyHazeStage(const std::string& label);
    bool isCloudStage(const std::string& label);
    bool isHazeStage(const std::string& label);

    struct FrameFigures {
      uint32_t frames = 0;
      double avgMs = 0.0;
      double p95Ms = 0.0;
      double medianMs = 0.0;
    };
    FrameFigures frameFigures(const std::vector<float>& frameMs);

    // What the log records about the scene of a step.
    struct SceneInfo {
      uint32_t renderWidth = 0, renderHeight = 0, outputWidth = 0, outputHeight = 0;
      std::string upscaler;   // "DLSS", "None", ...
      std::string quality;    // the upscaler's quality mode, "-" without one
      std::string weather;    // the game's weather id(s)
      std::string preset;     // the weather preset in use
      // The sky's clock (rtx.atmosphere.timeCycleEnable), in hours. A game that drives the sun sets its angles
      // instead (sunElevation, sunRotation), and the clock is not running then.
      bool timeCycle = false;
      float timeOfDayHours = 0.0f;
      // The sun's elevation and rotation the sky uses, in degrees.
      float sunElevationDeg = 0.0f;
      float sunRotationDeg = 0.0f;
      // Set when the weather or its preset differed, at any time during the step, from the start of step 1;
      // firstWeather and firstPreset then hold the weather of that start.
      bool weatherChanged = false;
      std::string firstWeather;
      std::string firstPreset;
      CameraView camera;
      // Set when the camera was, at any time during the step, away from where it was at the start of step 1
      // (cameraMoved). cameraFarthest holds the largest distance and the largest turn of the step.
      bool cameraMoved = false;
      CameraChange cameraFarthest;
      // Why the step's change did nothing, empty when it did.
      std::string noEffect;
    };

    // The log lines of the measured step stepIndex: "[SkyHazeTest] step ...", "[SkyHazeTest] step N stages: ...",
    // "... options: ..." and one comma-separated "[SkyHazeTestCsv]" row (columns: csvHeader()), with the plan's tags.
    std::vector<std::string> formatStepLines(const TestPlan& plan, size_t stepIndex, const FrameFigures& frames,
                                             const StageStats& stages, double compileWaitSeconds, const SceneInfo& scene);
    std::string csvHeader();
    // The hour of the day a sun rotation stands for (north = 0 h, east = 6 h, south = 12 h), 0 to 24. For games that
    // drive the sun themselves and never give the runtime their clock.
    float hourFromSunRotation(float rotationDeg);
    // Whether two steps saw the same weather and weather preset.
    bool sameWeather(const SceneInfo& a, const SceneInfo& b);
    // Stands for "no step" in RunResult.
    constexpr size_t kNoStep = SIZE_MAX;

    struct StepResult {
      size_t step = 0;            // index
      double frameMs = 0.0;       // average
      double frameMedianMs = 0.0;
      double gpuMs = 0.0;         // with the serialized timestamps
      bool comparable = true;     // the weather and the camera were those of step 1
      std::string noEffect;       // SceneInfo::noEffect
    };

    // What a run measured, for the texts at its end.
    struct RunResult {
      std::vector<StepResult> steps;
      bool cancelled = false;
      size_t weatherChangedStep = kNoStep;  // the first step (index) whose weather differed from step 1's
      size_t cameraMovedStep = kNoStep;     // the first step (index) whose camera differed from step 1's
      bool neverStill = false;              // it did not start because the camera kept moving
    };

    // Each step's frame and GPU time against the baseline steps next to it, one line per step, for a plan with
    // baselines. A step that is not comparable is left out, and says so.
    constexpr double kBaselineSpreadMs = 0.2;
    std::vector<std::string> compareWithBaselines(const TestPlan& plan, const RunResult& result);
    // The final line: per step, its number and frame time, and the steps the weather and the camera changed at.
    std::string formatSummary(const TestPlan& plan, const RunResult& result);
    // The plain sentences the menu shows after a run, and the ones on screen below "... test done".
    std::string resultSentence(const TestPlan& plan, const RunResult& result);
    std::string closingMessage(const RunResult& result);

    // The temporary option layer and the copies of the layers it shadows. Every call that touches option values
    // takes RtxOptionImpl::getUpdateMutex itself.
    class OptionSession {
    public:
      // Copies the given layers (null entries are skipped) and acquires the test's own layer.
      void begin(const std::vector<const RtxOptionLayer*>& snapshotLayers, const RtxOptionLayerKey& key = kLayerKey);
      // Replaces the layer's values with these (in order; a later value of the same option wins).
      // The options it names are the ones the restore checks.
      void apply(const Overrides& overrides);
      // Adds an option to the ones the restore checks, for one the test does not set but that changes with one it does.
      void alsoRestore(const std::string& name) { m_touched.insert(name); }
      // The value in use of each of these options, in the same order.
      static std::vector<std::string> valuesInUse(const Overrides& overrides);
      // One line per value of the test's layer that is not the one in use, because another layer wins. Valid from the
      // second frame after apply().
      std::vector<std::string> overruled() const;
      // Removes the layer; its values leave every option.
      void releaseLayer();
      // Puts back the values of the copied layers that differ from the copy, for the options the test set
      // (option change callbacks may have written them). Other options, such as those the game or its weather write
      // while the test runs, are left as they are. Returns how many values were written.
      // Call again on later frames until it returns 0.
      uint32_t restoreSnapshots();
      // One line per value the restore checks that differs from the copy: the option, the layer, the copied value and
      // the current one.
      std::vector<std::string> differences() const;
      // The same lines for the options the test did not set: values something else changed while it ran.
      std::vector<std::string> otherChanges() const;
      void clear() {
        m_snapshots.clear();
        m_touched.clear();
      }
      bool hasLayer() const { return m_layer != nullptr; }
      const RtxOptionLayer* layer() const { return m_layer; }

    private:
      struct Snapshot {
        const RtxOptionLayer* layer = nullptr;
        Config config;
        std::unordered_map<const RtxOptionImpl*, std::string> values;
      };
      // Options the game or the runtime drive while it runs (NoSave: the game's weather, probes, report files) are
      // live state, not the player's settings. The copy leaves them out, so the restore never puts back a stale value.
      // They are also not in the copied config, which the restore reads from.
      static bool isPlayerSetting(const RtxOptionImpl& option);
      static Snapshot take(const RtxOptionLayer* layer);
      uint32_t restore(const Snapshot& snapshot) const;
      std::vector<std::string> describe(bool touched) const;
      bool touched(const RtxOptionImpl& option) const { return m_touched.count(option.getFullName()) != 0; }

      RtxOptionLayer* m_layer = nullptr;
      std::vector<Snapshot> m_snapshots;
      std::unordered_set<std::string> m_touched;
    };
  }
}
