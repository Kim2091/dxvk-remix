#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rtx_common_object.h"
#include "rtx_sky_haze_timing_plan.h"

namespace dxvk {

  class RtxContext;

  // The timing tests of the user menu, sky and haze or frame cost: one button runs a fixed list of settings, holds the
  // game's input so the view stays still, and logs each step's frame time and per-stage GPU time as [SkyHazeTest] or
  // [FrameCostTest] lines in remix-dxvk.log. The steps, the sequence and the log lines are in
  // rtx_sky_haze_timing_plan.h. While a run is active the game value kRunningGameValue is "1", so a game's plugin can
  // keep the game from moving the camera by itself.
  // Its option values live in a temporary layer, so the player's settings come back exactly and no .conf file is
  // written. A run starts only from the menu.
  class RtxSkyHazeTiming : public CommonDeviceObject {
  public:
    static constexpr const char* kRunningGameValue = "__remix.timing_test.running";

    explicit RtxSkyHazeTiming(DxvkDevice* device);
    ~RtxSkyHazeTiming();

    // Starts a run at the next frame end. Does nothing while one is active. UI thread.
    void requestStart(sky_haze_timing::TestKind kind);
    // Cancels the active run at the next frame end and restores the player's settings. Any thread.
    void requestCancel();

    // True from the start request until the player's settings are restored.
    bool isActive() const { return m_active.load(std::memory_order_relaxed); }
    // The game gets no keyboard or mouse input while a run is active, except before step 1 while the camera keeps
    // moving by itself (StillCamera).
    bool holdsGameInput() const { return isActive() && m_holdsInput.load(std::memory_order_relaxed); }

    // Advances the run. Call once per frame on the CS thread, before RtxOptionManager::applyPendingValues.
    void onFrameEnd(RtxContext& ctx, bool cameraValid, bool rayTracedThisFrame);

    // True while every frame should take GPU stage timestamps. CS thread.
    bool wantsStageTimestamps() const { return m_sequencer.wantsStageTimestamps(); }
    // True while read-back GPU stage samples are wanted. CS thread.
    bool measuringStages() const { return m_sequencer.measuringStages(); }
    // Takes one timestamped frame's stages. CS thread.
    void onGpuSample(uint32_t frameId, const char* const* labels, const double* ms, uint32_t count, double measuredMs);

    // Returns false when there is nothing to show on the HUD.
    bool getHudMessage(std::string& text, std::string& subText) const;
    // The plain sentence about the last run for the menu, empty before the first run.
    std::string resultText() const;

  private:
    void begin(RtxContext& ctx);
    // In the start delay: whether the camera is still, giving the game its input back or giving up when it never is.
    bool waitForStillCamera(RtxContext& ctx, double frameSeconds, bool cameraValid);
    void applyStep();
    void writeStep(RtxContext& ctx);
    void finish(RtxContext& ctx);
    void logHeader(RtxContext& ctx);
    sky_haze_timing::SceneInfo sceneInfo(RtxContext& ctx) const;
    // Fills in the game's weather and the preset bound to it.
    void readWeather(RtxContext& ctx, sky_haze_timing::SceneInfo& info) const;
    // Compares this frame's weather with the weather step 1 started with. Once per frame while steps run.
    void watchWeather(RtxContext& ctx);
    // Compares this frame's camera with the one step 1 started with. Once per ray traced frame while steps run.
    void watchCamera(RtxContext& ctx);
    // Why the change of the step being measured does nothing here, empty when it does something.
    std::string noEffectReason(RtxContext& ctx, const sky_haze_timing::Step& step) const;
    void setHud(const std::string& text, const std::string& subText);

    using Clock = std::chrono::steady_clock;

    std::atomic<bool> m_startRequested { false };
    std::atomic<bool> m_cancelRequested { false };
    std::atomic<bool> m_active { false };

    std::atomic<bool> m_holdsInput { true };
    std::atomic<sky_haze_timing::TestKind> m_requestedKind { sky_haze_timing::TestKind::SkyHaze };

    sky_haze_timing::TestPlan m_plan;
    sky_haze_timing::Sequencer m_sequencer;
    sky_haze_timing::OptionSession m_session;
    sky_haze_timing::StageStats m_stages;
    uint32_t m_stageFirstFrameId = 0;
    uint32_t m_stageEndFrameId = UINT32_MAX;
    sky_haze_timing::RunResult m_run;
    // The values the baseline has for what each step changes, from its last measurement. One list per step.
    std::vector<std::vector<std::string>> m_baselineValues;
    uint32_t m_restoreFrame = 0;
    // The weather step 1 started with, and whether it differed at any time during the current step.
    std::optional<sky_haze_timing::SceneInfo> m_firstWeather;
    bool m_weatherChangedInStep = false;
    // The same for the camera, with the largest change of the current step.
    sky_haze_timing::StillCamera m_stillCamera;
    std::optional<sky_haze_timing::CameraView> m_firstCamera;
    bool m_cameraMovedInStep = false;
    sky_haze_timing::CameraChange m_cameraFarthest;
    bool m_escapeDown = false;
    Clock::time_point m_lastFrame;

    mutable std::mutex m_textMutex;
    std::string m_hudText;
    std::string m_hudSubText;
    Clock::time_point m_hudUntil;
    std::string m_result;
  };

}
