#pragma once

// What to ask of Android and SDL for the governor's step, apart from the window so we can test delayed mode changes.

#include "gt4r/settings/run_mode.h"
#include "render/thermal_governor.h"

#include <cmath>

namespace gt4r {

// Both benchmarks can run in a visible window, including the separate process started by Settings.
inline bool thermal_control_allowed(const settings::RunMode& run, bool benchmark, bool device_test) {
    return !run.windowless && !run.scripted && !benchmark && !device_test;
}

struct ThermalPacing {
    float preferred_hz; // 0 leaves the refresh rate to Android
    float limit;        // 0 lets vsync alone pace the game
};

inline ThermalPacing thermal_pacing(const gt3r::render::ThermalGovernor& governor, float top_hz, float hz, bool vsync) {
    const auto& step = governor.current();
    // Leave the starting mode alone. On recovery, release a previous request instead of asking Android to run faster.
    const bool lower = governor.step() > 0 && step.display_hz < top_hz - 0.5f && step.display_hz <= hz + 0.5f;
    const float fps = gt3r::render::thermal_paced_rate(step.fps, hz);
    // A display preference does not limit how fast the game can draw with Lowest input delay.
    const bool paced = vsync && hz > 1 && std::abs(fps - hz) < 0.5f;
    return {lower ? step.display_hz : 0, paced ? 0 : fps};
}

} // namespace gt4r
