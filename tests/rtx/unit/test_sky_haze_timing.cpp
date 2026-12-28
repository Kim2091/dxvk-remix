// Checks the timing tests' plans (src/dxvk/rtx_render/rtx_sky_haze_timing_plan.h) offline:
// - the step list: 10 steps, the player's settings first and last, every option it sets is a NUMOS setting, each step
//   adds what its name says;
// - the frame cost list: the player's settings first and last, every change one option away from the baseline steps
//   beside it, nothing that deletes baked cutout maps or lowers a sample count;
// - the camera check: still, moved, turned, and the start that waits for a still camera;
// - the comparison with the baselines, and what the texts say when the camera moved;
// - the sequence: start delay, compile wait, warm-up, frame time, stage timestamps, one write per step, the restore;
//   a step that never gets ready is skipped; cancel restores at once and measures nothing more;
// - the stage figures and the log lines;
// - the option layer round trip: the test's layer overrides the user and quality layers, and after the restore every
//   value of both layers is back, also one a change callback wrote meanwhile; a value the game drives (NoSave) is
//   neither copied nor put back, and the remaining differences name the option and both values.

#include <cmath>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#include "../../../src/dxvk/rtx_render/rtx_option.h"
#include "../../../src/dxvk/rtx_render/rtx_option_layer.h"
#include "../../../src/dxvk/rtx_render/rtx_option_manager.h"
#include "../../../src/dxvk/rtx_render/rtx_sky_haze_timing_plan.h"
#include "../../../src/util/config/config.h"
#include <numos/settings.h>

#include "../../test_utils.h"

namespace dxvk {
  // Logger needed by some shared code used in this Unit Test.
  Logger Logger::s_instance("test_sky_haze_timing.log");

namespace sky_haze_timing_test {

  using namespace sky_haze_timing;

  int g_failures = 0;

  void check(bool ok, const std::string& what) {
    if (!ok) {
      std::cout << "FAIL: " << what << std::endl;
      ++g_failures;
    }
  }

  std::map<std::string, std::string> resolve(const Overrides& overrides) {
    std::map<std::string, std::string> values;
    for (const auto& [name, value] : overrides) {
      values[name] = value;
    }
    return values;
  }

  void testSteps() {
    const std::vector<Step> steps = buildSteps();
    check(steps.size() == 10, "10 steps");
    check(steps.front().overrides.empty() && steps.back().overrides.empty(), "steps 1 and 10 are the player's settings");
    for (const Step& step : steps) {
      check(!step.name.empty() && step.name.find(',') == std::string::npos, "step names are set and have no comma: " + step.name);
      for (const auto& [name, value] : step.overrides) {
        check(numos::findSetting(name) != nullptr, "step option is a NUMOS setting: " + name);
      }
    }
    const auto planned = resolve(steps[1].overrides);
    check(planned.at("rtx.atmosphere.aerialPerspectiveFroxelSizePixels") == "6", "planned: 6 px froxels");
    check(planned.at("rtx.atmosphere.aerialPerspectiveFroxelDepthSlices") == "160", "planned: 160 slices");
    check(planned.at("rtx.atmosphere.hazeSunShadowMap") == "2", "planned: sun shadow map 2");
    check(planned.at("rtx.atmosphere.hazeSkyVisibilityCellPixels") == "12", "planned: sky cells 12 px");
    check(planned.at("rtx.atmosphere.hazeFogLightTable") == "False", "planned: no fog light table");
    check(planned.count("rtx.atmosphere.cloudMarchRate") == 0, "planned: the player's cloud rate");
    check(planned.at("rtx.atmosphere.hazeCloudFogShortcut") == "False", "planned: no cloud fog shortcut");
    check(planned.at("rtx.atmosphere.hazeSkyFogLut") == "False", "planned: no sky fog lookup table");

    const char* added[] = { "hazeFogLightTable", "hazeRollNoiseTexture", "hazeSkyVisibilityCellFilter" };
    for (size_t i = 0; i < 3; ++i) {
      const auto values = resolve(steps[2 + i].overrides);
      for (size_t j = 0; j < 3; ++j) {
        const std::string key = std::string("rtx.atmosphere.") + added[j];
        check(values.at(key) == (j <= i ? "True" : "False"), "step " + std::to_string(3 + i) + ": " + key);
      }
    }
    const auto skyFog = resolve(steps[5].overrides);
    check(skyFog.at("rtx.atmosphere.hazeSkyVisibilityCellFilter") == "True", "step 6 builds on step 5");
    check(skyFog.at("rtx.atmosphere.hazeCloudFogShortcut") == "True", "step 6: cloud fog shortcut (the later value wins)");
    check(skyFog.at("rtx.atmosphere.hazeSkyFogLut") == "True", "step 6: sky fog lookup table");
    const auto skyFogPlanned = resolve(steps[6].overrides);
    check(skyFogPlanned.at("rtx.atmosphere.hazeFogLightTable") == "False", "step 7: without the fog light table");
    check(skyFogPlanned.at("rtx.atmosphere.hazeCloudFogShortcut") == "True", "step 7: cloud fog shortcut");
    check(skyFogPlanned.at("rtx.atmosphere.hazeSkyFogLut") == "True", "step 7: sky fog lookup table");
    const auto half = resolve(steps[7].overrides);
    check(half.at("rtx.atmosphere.cloudMarchRate") == "4", "step 8: half-rate clouds");
    check(half.at("rtx.atmosphere.hazeSkyVisibilityCellFilter") == "True", "step 8 builds on step 5");
    check(half.at("rtx.atmosphere.hazeSkyFogLut") == "False", "step 8: no sky fog lookup table");
    const auto interval = resolve(steps[8].overrides);
    check(interval.at("rtx.atmosphere.hazeLitMediumInterval") == "2", "step 9: lit medium interval 2 (the later value wins)");
    check(interval.count("rtx.atmosphere.cloudMarchRate") == 0, "step 9: the player's cloud rate");
  }

  void testFrameCostSteps() {
    const TestPlan plan = makePlan(TestKind::FrameCost);
    const std::vector<Step>& steps = plan.steps;
    check(steps.size() == 14, "14 frame cost steps");
    check(steps.front().overrides.empty() && steps.back().overrides.empty(), "the first and last step are the player's settings");
    check(plan.tag == "[FrameCostTest]" && plan.csvTag == "[FrameCostTestCsv]" && plan.allStages, "frame cost labels");
    const auto base = resolve(steps[1].overrides);
    check(steps[1].baseline && base.at("rtx.frameGenerationType") == "0", "step 2 is the baseline with Frame Generation off");
    check(base.at("rtx.vramBudget.idleMicromapFrames") == "0" && base.at("rtx.vramBudget.drainSparseChunks") == "False",
          "baked cutout maps are kept while a step does not use them");
    std::map<std::string, std::vector<std::string>> changes;
    for (size_t i = 0; i < steps.size(); ++i) {
      const Step& step = steps[i];
      const std::string at = "frame cost step " + std::to_string(i + 1);
      check(!step.name.empty() && step.name.find(',') == std::string::npos, at + ": name set and without a comma");
      for (const auto& [name, value] : step.overrides) {
        // Changing how the cutout maps are built deletes the baked ones, and no step may lower a sample count.
        check(name.find("opacityMicromap.") == std::string::npos || name == "rtx.opacityMicromap.enableBinding",
              at + ": must not change how cutout maps are built: " + name);
        check(name.find("Samples") == std::string::npos && name.find("rtx.atmosphere.") == std::string::npos,
              at + ": must not change the sky: " + name);
      }
      if (i == 0 || i + 1 == steps.size()) {
        check(!step.baseline, at + ": not a baseline");
        continue;
      }
      const auto values = resolve(step.overrides);
      size_t different = 0;
      for (const auto& [name, value] : values) {
        if (base.count(name) == 0 || base.at(name) != value) {
          ++different;
          changes[name].push_back(value);
        }
      }
      check(values.size() >= base.size(), at + ": has the whole base");
      check(different == (step.baseline ? 0u : 1u), at + ": baselines are equal, other steps differ in one option");
      check(step.baseline || steps[i - 1].baseline || steps[i + 1].baseline, at + ": has a baseline beside it");
    }
    check(changes.size() == 5, "five options are measured");
    check(changes["rtx.sharc.updateTileSize"] == std::vector<std::string>({ "16", "8" }), "light cache blocks 16 and 8");
    check(changes["rtx.shadowRays.firstHitPrimaryNee"] == std::vector<std::string>({ "True" }), "first-hit shadow rays");
    check(changes["rtx.ptPerformance.indirectAlphaAsOpaque"] == std::vector<std::string>({ "True" }), "solid cutouts for indirect light");
    check(changes["rtx.opacityMicromap.enableBinding"] == std::vector<std::string>({ "False" }), "cutout maps not used");
    check(changes["rtx.enableAlphaTest"] == std::vector<std::string>({ "False" }), "cutouts hidden");
    check(steps[steps.size() - 2].baseline, "a baseline uses the cutout maps again before the player's settings return");

    // The warm-up lasts 600 frames, at least 3 s and at most 10 s.
    for (const auto& [frameSeconds, seconds] : { std::pair<double, double>{ 1.0 / 100.0, 6.0 }, { 1.0 / 400.0, 3.0 }, { 1.0 / 20.0, 10.0 } }) {
      Sequencer s(steps.size(), plan.durations);
      s.start();
      for (int i = 0; i < 100000 && s.phase() != Phase::Warmup; ++i) {
        s.tick(frameSeconds, true, true);
      }
      double warmup = 0.0;
      for (int i = 0; i < 100000 && s.phase() == Phase::Warmup; ++i) {
        s.tick(frameSeconds, true, true);
        warmup += frameSeconds;
      }
      check(std::abs(warmup - seconds) < 0.11, "warm-up of " + std::to_string(seconds) + " s, got " + std::to_string(warmup));
    }
  }

  CameraView view(double x, double degrees) {
    const double radians = degrees * 3.14159265358979 / 180.0;
    return { { 50000.0 + x, -80000.0, 1200.0 }, { std::sin(radians), std::cos(radians), 0.0 } };
  }

  void testCamera() {
    constexpr double kFallout4 = 70.0;  // world units per metre
    const CameraView start = view(0.0, 0.0);
    check(!cameraMoved(cameraChange(start, start), kFallout4), "the same view has not moved");
    check(!cameraMoved(cameraChange(start, view(0.1, 0.06)), kFallout4), "standing still in Fallout 4");
    check(cameraMoved(cameraChange(start, view(4.0, 0.0)), kFallout4), "moved by 4 units");
    check(cameraMoved(cameraChange(start, view(0.0, 0.6)), kFallout4), "turned by 0.6 degrees");
    check(cameraMoved(cameraChange(start, view(0.0, 180.0)), kFallout4), "turned around");
    const CameraChange change = cameraChange(start, view(300.0, 76.0));
    check(std::abs(change.distance - 300.0) < 1e-6 && std::abs(change.degrees - 76.0) < 1e-6, "distance and angle");

    constexpr double kFrame = 1.0 / 60.0;
    StillCamera still;
    still.start();
    check(!still.update(start, kFrame, kFallout4), "nothing to compare the first frame with");
    for (int i = 0; i < 600; ++i) {
      check(still.update(start, kFrame, kFallout4), "a still camera stays still");
    }
    check(!still.releaseInput() && !still.gaveUp(), "a still camera keeps the input held");

    // The idle camera turns 4.6 degrees per second.
    StillCamera idle;
    idle.start();
    double degrees = 0.0;
    int frames = 0;
    while (!idle.releaseInput() && frames < 600) {
      idle.update(view(0.0, degrees), kFrame, kFallout4);
      degrees += 4.6 * kFrame;
      ++frames;
    }
    check(frames >= 58 && frames <= 62, "the input comes back after a second, frames " + std::to_string(frames));
    StillCamera rests = idle;
    int stillFrames = 0;
    for (int i = 0; i < 120; ++i) {
      stillFrames += rests.update(view(0.0, degrees), kFrame, kFallout4) ? 1 : 0;
    }
    check(stillFrames >= 119 && !rests.gaveUp(), "a camera that comes to rest counts as still");
    for (int i = 0; i < 60 * 61; ++i) {
      idle.update(view(0.0, degrees), kFrame, kFallout4);
      degrees += 4.6 * kFrame;
    }
    check(idle.gaveUp(), "gives up after a minute");

    // The start delay begins again when the camera moves.
    Sequencer s(2);
    s.start();
    for (int i = 0; i < 1000; ++i) {
      check(s.tick(kFrame, true, true, i % 100 != 99) == Action::None, "no start while the camera moves");
    }
    int delay = 0;
    while (delay < 1000 && s.tick(kFrame, true, true, true) != Action::ApplyStep) {
      ++delay;
    }
    check(delay > 0 && delay <= 121, "starts once the camera is still");
  }

  void testComparison() {
    const TestPlan plan = makePlan(TestKind::FrameCost);
    RunResult run;
    run.steps = {
      { 0, 17.0, 17.0, 16.0 }, { 1, 16.0, 16.0, 15.0 }, { 2, 15.75, 15.75, 14.75 }, { 3, 16.1, 16.1, 15.1 },
      { 4, 15.0, 15.0, 14.0, true, "path tracing performance mode is off" }, { 5, 16.5, 16.5, 15.1 },
      { 6, 16.0, 16.0, 15.0, false }, { 7, 16.0, 16.0, 15.0 },
    };
    const std::vector<std::string> lines = compareWithBaselines(plan, run);
    check(lines.size() == 5, "a line per step that is no baseline");
    check(lines[0].find("step 1 ") == 0 && lines[0].find("+1.00 ms") != std::string::npos &&
          lines[0].find("step 2 only") != std::string::npos, "your settings against step 2: " + lines[0]);
    check(lines[1].find("median frame -0.30 ms, GPU -0.30 ms against steps 2 and 4") != std::string::npos &&
          lines[1].find("repeat") == std::string::npos, "against the mean of both baselines: " + lines[1]);
    check(lines[2].find("repeat the run") != std::string::npos && lines[2].find("NO EFFECT: path tracing") != std::string::npos,
          "baselines too far apart, and no effect: " + lines[2]);
    check(lines[3].find("not compared, the camera or the weather had changed") != std::string::npos, "moved step: " + lines[3]);
    check(lines[4].find("no baseline was measured beside it") != std::string::npos, "no baseline: " + lines[4]);
    check(compareWithBaselines(makePlan(TestKind::SkyHaze), run).empty(), "the sky and haze test has no baselines");

    check(closingMessage(run) == "Your settings are back. Please send remix-dxvk.log from the game folder.", "closing message");
    run.cameraMovedStep = 6;
    const std::string moved = "The camera moved during step 7, so the results from that step on can't be compared. Please run the test again.";
    check(closingMessage(run).find(moved) == 0 && resultSentence(plan, run).find(moved) != std::string::npos &&
          formatSummary(plan, run).find(moved) != std::string::npos, "every text says that the camera moved");
    run.cameraMovedStep = 0;
    check(closingMessage(run).find("during step 1, so the results can't be compared") != std::string::npos, "moved in step 1");
    RunResult never;
    never.neverStill = never.cancelled = true;
    check(closingMessage(never).find("kept moving") != std::string::npos &&
          resultSentence(plan, never).find("kept moving") != std::string::npos, "a run that never started says why");
  }

  // Runs ticks of 1/60 s until the action shows up, or fails after maxFrames.
  Action runUntil(Sequencer& s, Action wanted, bool ready, uint32_t maxFrames, uint32_t* frames = nullptr) {
    for (uint32_t i = 0; i < maxFrames; ++i) {
      const Action a = s.tick(1.0 / 60.0, true, ready);
      if (a == wanted) {
        if (frames != nullptr) {
          *frames = i + 1;
        }
        return a;
      }
    }
    return Action::None;
  }

  void testSequence() {
    Durations d;
    Sequencer s(3, d);
    check(s.tick(1.0 / 60.0, true, true) == Action::None && !s.active(), "idle before start");
    s.start();
    check(s.active() && s.phase() == Phase::StartDelay, "start delay");

    // Non ray traced frames (a menu, a loading screen) do not count toward the delay.
    for (int i = 0; i < 600; ++i) {
      check(s.tick(1.0 / 60.0, false, true) == Action::None, "no step while nothing is ray traced");
    }
    uint32_t frames = 0;
    check(runUntil(s, Action::ApplyStep, true, 1000, &frames) == Action::ApplyStep && s.step() == 0, "step 1 applied");
    check(std::abs(int(frames) - 120) <= 1, "2 s start delay");

    // Not ready: the step waits.
    for (int i = 0; i < 300; ++i) {
      s.tick(1.0 / 60.0, true, false);
    }
    check(s.phase() == Phase::WaitReady, "waits while shaders compile");
    check(s.compileWaitSeconds() > 4.9, "compile wait counted");

    std::vector<Action> seen;
    for (int i = 0; i < 2000 && seen.size() < 4; ++i) {
      const Action a = s.tick(1.0 / 60.0, true, true);
      if (a != Action::None) {
        seen.push_back(a);
      }
      if (s.phase() == Phase::FrameTime) {
        check(!s.wantsStageTimestamps(), "no GPU timestamps during the frame time");
      }
    }
    check(seen.size() == 4 && seen[0] == Action::ApplyStageTiming && seen[1] == Action::BeginStageSamples &&
          seen[2] == Action::EndStageSamples && seen[3] == Action::WriteStep, "frame time, stage timing, write");
    check(s.step() == 0, "step() names the written step");
    const size_t frameCount = s.frameMs().size();
    check(frameCount >= 299 && frameCount <= 301, "5 s of frames at 60 fps");
    check(s.tick(1.0 / 60.0, true, true) == Action::ApplyStep && s.step() == 1, "step 2 applied");
    check(s.frameMs().empty(), "frame times cleared for the next step");

    // Step 2 never gets ready: skipped after the timeout.
    check(runUntil(s, Action::SkipStep, false, 60 * 130) == Action::SkipStep && s.step() == 1, "step 2 skipped after 120 s");
    check(s.tick(1.0 / 60.0, true, true) == Action::ApplyStep && s.step() == 2, "step 3 applied");
    check(runUntil(s, Action::WriteStep, true, 3000) == Action::WriteStep, "step 3 written");
    check(s.tick(1.0 / 60.0, true, true) == Action::Restore && s.phase() == Phase::Restoring, "restore after the last step");
    check(s.tick(1.0 / 60.0, true, true) == Action::None, "nothing while restoring");
    s.restored();
    check(!s.active() && !s.cancelled() && s.phase() == Phase::Done, "done");

    // Cancel in the middle of a measurement: restore at the next tick, no write.
    Sequencer c(8, d);
    c.start();
    runUntil(c, Action::ApplyStep, true, 1000);
    runUntil(c, Action::ApplyStageTiming, true, 3000);
    c.cancel();
    check(c.tick(1.0 / 60.0, true, true) == Action::Restore && c.cancelled(), "cancel restores at once");
    for (int i = 0; i < 2000; ++i) {
      check(c.tick(1.0 / 60.0, true, true) == Action::None, "nothing measured after cancel");
    }
    c.restored();
    check(!c.active() && c.cancelled(), "cancelled run ends");

    // Cancel during the start delay.
    Sequencer e(8, d);
    e.start();
    e.cancel();
    check(e.tick(1.0 / 60.0, true, true) == Action::Restore, "cancel in the start delay restores");
    e.restored();
    check(!e.active(), "ends");
  }

  void testStages() {
    StageStats st;
    const char* labels[] = { "GBuffer", "NumosCloudCellMarch", "NumosHazeV3LitMedium", "NumosOther", "NumosAPFroxelLighting",
                             "NumosOther", "CloudScreen", "Composition" };
    const double ms1[] = { 2.0, 1.0, 0.5, 0.1, 0.4, 0.1, 0.0, 0.8 };
    const double ms2[] = { 2.0, 3.0, 0.5, 0.1, 0.4, 0.1, 0.0, 0.8 };
    st.add(labels, ms1, 8, 10.0);
    st.add(labels, ms2, 8, 12.0);
    check(st.samples() == 2, "two samples");
    check(std::abs(st.totalMs() - 11.0) < 1e-9, "total average");
    check(std::abs(st.stageMs("NumosCloudCellMarch") - 2.0) < 1e-9, "stage average");
    check(std::abs(st.stageMs("NumosOther") - 0.2) < 1e-9, "repeated labels add up");
    check(std::abs(st.cloudMs() - 2.0) < 1e-9, "cloud sum");
    check(std::abs(st.hazeMs() - 0.9) < 1e-9, "haze sum");
    check(std::abs(st.skyHazeMs() - 3.1) < 1e-9, "sky and haze sum leaves out other stages and the composition");
    const std::string text = st.formatStages();
    check(text.rfind("NumosCloudCellMarch=2.000", 0) == 0, "largest stage first: " + text);
    check(text.find("GBuffer") == std::string::npos && text.find("Composition=0.800") != std::string::npos, "shown stages: " + text);

    const FrameFigures f = frameFigures({ 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f,
                                          10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 10.0f, 30.0f });
    check(f.frames == 20 && std::abs(f.avgMs - 11.0) < 1e-6 && std::abs(f.p95Ms - 10.0) < 1e-6, "frame figures");

    check(std::abs(st.prefixMs("NumosHaze") - 0.5) < 1e-9, "sum over a label prefix");
    const std::string all = st.formatStages(true);
    check(all.find("GBuffer=2.000") != std::string::npos && all.find("CloudScreen") == std::string::npos,
          "all stages but the tiny ones: " + all);
    check(std::abs(f.medianMs - 10.0) < 1e-6 && std::abs(frameFigures({ 4.0f, 1.0f, 2.0f, 3.0f }).medianMs - 2.5) < 1e-6, "median");

    const TestPlan plan = makePlan(TestKind::SkyHaze);
    TestPlan eight = plan;
    eight.steps.resize(8);
    SceneInfo scene;
    scene.renderWidth = 1280;
    scene.renderHeight = 720;
    scene.outputWidth = 2560;
    scene.outputHeight = 1440;
    scene.upscaler = "DLSS";
    scene.quality = "Balanced";
    const auto lines = formatStepLines(eight, 2, f, st, 1.5, scene);
    check(lines.size() == 4, "four lines per step");
    check(lines[0].rfind("[SkyHazeTest] step 3/8 ", 0) == 0, "step line: " + lines[0]);
    check(lines[1].rfind("[SkyHazeTest] step 3 stages: ", 0) == 0, "stage line");
    check(lines[2].find("hazeFogLightTable=True") != std::string::npos, "options line");
    size_t commas = 0;
    for (const char ch : lines[3]) {
      commas += ch == ',' ? 1 : 0;
    }
    size_t headerCommas = 0;
    for (const char ch : csvHeader()) {
      headerCommas += ch == ',' ? 1 : 0;
    }
    check(lines[3].rfind("[SkyHazeTestCsv] 3,", 0) == 0 && commas == headerCommas, "CSV row matches the header: " + lines[3]);
    const std::string stillEnd = ",0,10.00,2.000,0.000,0.000,0.000,0.0,0.0,0.0,0.000,0.000,0.000,0,0.0,0.0,";
    check(lines[3].size() > stillEnd.size() && lines[3].compare(lines[3].size() - stillEnd.size(), stillEnd.size(), stillEnd) == 0,
          "no weather or camera change in the CSV: " + lines[3]);
    check(lines[0].find("CAMERA MOVED") == std::string::npos && lines[0].find("NO EFFECT") == std::string::npos, "nothing to flag");
    SceneInfo turned = scene;
    turned.cameraMoved = true;
    turned.cameraFarthest = { 300.04, 76.0 };
    turned.noEffect = "off, here";
    const auto turnedLines = formatStepLines(eight, 2, f, st, 1.5, turned);
    check(turnedLines[0].find("(CAMERA MOVED: up to 300.0 units and 76.0 degrees away from step 1, so this step is not comparable)") !=
          std::string::npos && turnedLines[0].find("(NO EFFECT: off, here)") != std::string::npos, "flags: " + turnedLines[0]);
    const std::string turnedEnd = ",1,300.0,76.0,off; here";
    check(turnedLines[3].compare(turnedLines[3].size() - turnedEnd.size(), turnedEnd.size(), turnedEnd) == 0,
          "flags in the CSV: " + turnedLines[3]);
    check(lines[0].find("WEATHER CHANGED") == std::string::npos, "no weather change on the step line");

    // The hour from the sun's direction, as Fallout 4's plugin sends it (rotation = hour / 24 * 360).
    check(std::abs(hourFromSunRotation(180.0f) - 12.0f) < 1e-4f, "noon");
    check(std::abs(hourFromSunRotation(352.5f) - 23.5f) < 1e-4f, "half past eleven at night");
    check(std::abs(hourFromSunRotation(390.0f) - 2.0f) < 1e-4f, "a rotation past a full turn wraps");
    check(std::abs(hourFromSunRotation(-30.0f) - 22.0f) < 1e-4f, "a negative rotation wraps");

    // A night step whose weather differs from step 1's.
    SceneInfo night = scene;
    night.weather = "0002b52a";
    night.preset = "Fog, thick";
    night.sunRotationDeg = 352.5f;
    night.sunElevationDeg = -82.5f;
    night.timeOfDayHours = hourFromSunRotation(night.sunRotationDeg);
    SceneInfo first = night;
    first.preset = "Clear";
    check(sameWeather(night, night) && !sameWeather(night, first), "a preset change counts as a weather change");
    night.weatherChanged = true;
    night.firstWeather = first.weather;
    night.firstPreset = first.preset;
    const auto nightLines = formatStepLines(plan, 7, f, st, 0.0, night);
    check(nightLines[0].find("time 23.50 h (from the sun's direction)") != std::string::npos, "the real hour: " + nightLines[0]);
    check(nightLines[0].find("WEATHER CHANGED: step 1 started with 0002b52a preset Clear") != std::string::npos,
          "the step line names the change: " + nightLines[0]);
    check(nightLines[3].find(",Fog; thick,23.50,-82.5,352.5,1,") != std::string::npos,
          "the CSV row has the hour, the sun and the change: " + nightLines[3]);
    night.timeCycle = true;
    check(formatStepLines(plan, 7, f, st, 0.0, night)[0].find("23.50 h (sky clock)") != std::string::npos, "the sky's own clock");

    RunResult measured;
    measured.steps = { { 0, 12.0 }, { 7, 9.0 } };
    RunResult changedLate = measured;
    changedLate.weatherChangedStep = 7;
    RunResult changedFirst = measured;
    changedFirst.weatherChangedStep = 0;
    const std::string changedText = "The weather changed during the test, results after step 7 are not comparable.";
    check(resultSentence(plan, changedLate).find(changedText) != std::string::npos, "the menu names the last comparable step");
    check(formatSummary(plan, changedLate).find(changedText) != std::string::npos, "so does the last log line");
    check(resultSentence(plan, changedFirst).find("changed during step 1,") != std::string::npos, "a change in step 1");
    check(resultSentence(plan, measured).find("weather") == std::string::npos &&
          formatSummary(plan, measured).find("weather") == std::string::npos, "nothing about the weather without a change");

    RunResult stopped;
    stopped.steps = { { 0, 12.34 }, { 1, 11.0 } };
    stopped.cancelled = true;
    const std::string sentence = resultSentence(eight, stopped);
    check(sentence.find("cancelled") != std::string::npos && sentence.find("1: 12.3 ms") != std::string::npos &&
          sentence.find("remix-dxvk.log") != std::string::npos, "result sentence: " + sentence);
  }

  class TestOptions {
  public:
    RTX_OPTION("rtx.test.skyHazeTiming", int32_t, userValue, 1, "Test option the user layer sets.");
    RTX_OPTION("rtx.test.skyHazeTiming", int32_t, qualityValue, 2, "Test option the quality layer sets.");
    RTX_OPTION("rtx.test.skyHazeTiming", int32_t, untouched, 3, "Test option no layer sets.");
    RTX_OPTION("rtx.test.skyHazeTiming", float, sunFromGame, 0.0f,
               "Test option the game writes into the user layer while the test runs, like rtx.atmosphere.sunElevation.");
    RTX_OPTION_FLAG("rtx.test.skyHazeTiming", float, gameDriven, -1.0f, RtxOptionFlags::NoSave,
                    "Test option the game sets every frame, like rtx.weather.gameWeatherBlend.");
  };

  void testOptionRoundTrip() {
    RtxOptionLayer::initializeSystemLayers();
    RtxOptionImpl::setInitialized(true);
    RtxOptionManager::markOptionsWithCallbacksDirty();
    RtxOptionManager::applyPendingValues(nullptr, true);

    const RtxOptionLayer* user = RtxOptionLayer::getUserLayer();
    const RtxOptionLayer* quality = RtxOptionLayer::getQualityLayer();
    check(user != nullptr && quality != nullptr, "system layers");
    if (user == nullptr || quality == nullptr) {
      return;
    }
    TestOptions::userValue.setDeferred(10, user);
    TestOptions::qualityValue.setDeferred(20, quality);
    TestOptions::gameDriven.setDeferred(0.25f, user);
    TestOptions::sunFromGame.setDeferred(30.0f, user);
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(TestOptions::userValue() == 10 && TestOptions::qualityValue() == 20, "player's values");

    OptionSession session;
    session.begin({ user, quality });
    check(session.hasLayer(), "the test's layer");
    session.apply({ { "rtx.test.skyHazeTiming.userValue", "100" }, { "rtx.test.skyHazeTiming.qualityValue", "200" },
                    { "rtx.test.skyHazeTiming.untouched", "300" } });
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(TestOptions::userValue() == 100 && TestOptions::qualityValue() == 200 && TestOptions::untouched() == 300,
          "the test's layer overrides the user and quality layers");

    check(session.overruled().empty(), "every value of the test is in use");
    check(OptionSession::valuesInUse({ { "rtx.test.skyHazeTiming.userValue", "" }, { "rtx.test.skyHazeTiming.untouched", "" } }) ==
          std::vector<std::string>({ "100", "300" }), "values in use");
    // A layer above the test's: the same priority, and a name that sorts before it.
    RtxOptionLayer* above = RtxOptionManager::acquireLayer("", { kLayerKey.priority, "Above The Test" }, 1.0f, 0.1f, true, nullptr);
    TestOptions::userValue.setDeferred(1000, above);
    RtxOptionManager::applyPendingValues(nullptr, false);
    const std::vector<std::string> overruled = session.overruled();
    check(overruled.size() == 1 && overruled[0] == "rtx.test.skyHazeTiming.userValue wanted 100, in use 1000",
          "an overruled value is named: " + (overruled.empty() ? std::string("none") : overruled[0]));
    {
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      RtxOptionManager::releaseLayer(above);
    }
    RtxOptionManager::applyPendingValues(nullptr, false);

    // A later apply replaces the values: an option the new set leaves out goes back to the player's value.
    session.apply({ { "rtx.test.skyHazeTiming.userValue", "101" } });
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(TestOptions::userValue() == 101 && TestOptions::qualityValue() == 20 && TestOptions::untouched() == 3,
          "apply replaces the previous step's values");

    // A change callback writing the user layer meanwhile, and the quality layer losing a value.
    TestOptions::userValue.setDeferred(55, user);
    TestOptions::untouched.setDeferred(77, user);
    TestOptions::gameDriven.setDeferred(0.5f, user);
    TestOptions::sunFromGame.setDeferred(31.0f, user);
    {
      std::lock_guard<std::mutex> lock(RtxOptionImpl::getUpdateMutex());
      RtxOptionImpl::getOptionByFullName("rtx.test.skyHazeTiming.qualityValue")->disableLayerValue(quality);
    }
    RtxOptionManager::applyPendingValues(nullptr, false);

    session.releaseLayer();
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(!session.hasLayer(), "layer released");
    const std::vector<std::string> differing = session.differences();
    bool named = false;
    for (const std::string& line : differing) {
      named = named || (line.find("rtx.test.skyHazeTiming.userValue") != std::string::npos &&
                        line.find("wanted 10") != std::string::npos && line.find("is 55") != std::string::npos);
      check(line.find("gameDriven") == std::string::npos, "a value the game drives is not a difference: " + line);
    }
    check(differing.size() == 3 && named, "three differences, each with the option and both values");
    const std::vector<std::string> others = session.otherChanges();
    check(others.size() == 1 && others[0].find("rtx.test.skyHazeTiming.sunFromGame") != std::string::npos,
          "a value only the game changed is listed apart");
    const uint32_t restored = session.restoreSnapshots();
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(restored == 3, "three values put back, got " + std::to_string(restored));
    check(session.restoreSnapshots() == 0, "nothing left to restore");
    check(session.differences().empty(), "no differences left");
    check(TestOptions::gameDriven() == 0.5f, "the game's latest value stays, it is not put back to the copy");
    check(TestOptions::sunFromGame() == 31.0f, "the sun the game set stays, the test never set it");
    // An option the test never set, but that follows one it did.
    session.alsoRestore("rtx.test.skyHazeTiming.sunFromGame");
    check(session.differences().size() == 1 && session.restoreSnapshots() == 1, "an option that follows is restored when asked for");
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(TestOptions::sunFromGame() == 30.0f, "it is back at the copied value");
    session.clear();
    RtxOptionManager::applyPendingValues(nullptr, false);
    check(TestOptions::userValue() == 10 && TestOptions::qualityValue() == 20 && TestOptions::untouched() == 3,
          "the player's values are back exactly");
    check(RtxOptionImpl::getOptionByFullName("rtx.test.skyHazeTiming.untouched")->getGenericValue(user) == nullptr,
          "a value the user layer did not have is removed again");
  }

  void runAllTests() {
    testSteps();
    testFrameCostSteps();
    testSequence();
    testCamera();
    testStages();
    testComparison();
    testOptionRoundTrip();
  }
}
}

int main() {
  try {
    dxvk::sky_haze_timing_test::runAllTests();
  } catch (const dxvk::DxvkError& e) {
    std::cout << "FAIL: exception " << e.message() << std::endl;
    return 1;
  } catch (const std::exception& e) {
    std::cout << "FAIL: exception " << e.what() << std::endl;
    return 1;
  }
  if (dxvk::sky_haze_timing_test::g_failures != 0) {
    std::cout << dxvk::sky_haze_timing_test::g_failures << " checks failed" << std::endl;
    return 1;
  }
  std::cout << "All sky and haze timing checks passed" << std::endl;
  return 0;
}
