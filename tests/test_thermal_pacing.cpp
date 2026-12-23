// Android's display preferences and SDL's frame limit, including runs that open a window just to measure the device.

#include "test_framework.h"

#include "gt4r/app/thermal_pacing.h"

using gt3r::render::thermal_ladder;
using gt3r::render::ThermalGovernor;
using gt4r::settings::RunMode;
using gt4r::thermal_pacing;
using gt4r::thermal_control_allowed;

TEST(thermal_control_skips_both_benchmarks) {
    const auto env = [](const char*) -> const char* { return nullptr; };
    const RunMode device = RunMode::of({"--visible", "--pace", "off", "--device-test", "result.ini"}, env);
    const RunMode benchmark = RunMode::of({"--visible", "--benchmark", "race"}, env);
    CHECK(!device.scripted && !benchmark.scripted);
    CHECK(!thermal_control_allowed(device, false, true));
    CHECK(!thermal_control_allowed(benchmark, true, false));
    CHECK(!thermal_control_allowed(RunMode::of({"--visible", "--shot", "picture.png"}, env), false, false));
    CHECK(!thermal_control_allowed(RunMode::of({"--headless"}, env), false, false));
    CHECK(thermal_control_allowed(RunMode::of({}, env), false, false));
}

TEST(thermal_control_leaves_the_starting_refresh_to_android) {
    ThermalGovernor g;
    g.reset(thermal_ladder({120, 90, 60}, 120));
    const auto match = thermal_pacing(g, 120, 120, true);
    CHECK(match.preferred_hz == 0 && match.limit == 0);
    // Android settles at 60 Hz after startup. Do not ask it to speed up.
    const auto stock = thermal_pacing(g, 120, 60, false);
    CHECK(stock.preferred_hz == 0 && stock.limit == 60);
    g.thermal(0, 0.82f, 2);
    CHECK(thermal_pacing(g, 120, 60, true).preferred_hz == 0);
    g.reset(thermal_ladder({120, 90, 60}, 60));
    const auto fixed = thermal_pacing(g, 120, 120, true);
    CHECK(fixed.preferred_hz == 0 && fixed.limit == 60);
}

TEST(thermal_control_follows_the_actual_mode_and_vsync) {
    ThermalGovernor g;
    g.reset(thermal_ladder({120, 90, 60}, 120));
    g.thermal(0, 0.82f, 2);
    // The 90 Hz mode is pending or refused. Draw on every other refresh until Android changes it.
    const auto pending = thermal_pacing(g, 120, 120, true);
    CHECK(pending.preferred_hz == 90 && pending.limit == 60);
    const auto switched = thermal_pacing(g, 120, 90, true);
    CHECK(switched.preferred_hz == 90 && switched.limit == 0);
    const auto immediate = thermal_pacing(g, 120, 90, false);
    CHECK(immediate.preferred_hz == 90 && immediate.limit == 90);
    g.thermal(2, 0.4f, 0);
    g.thermal(22, 0.4f, 0);
    CHECK(g.step() == 0 && thermal_pacing(g, 120, 90, true).preferred_hz == 0);

    g.thermal(24, 0.98f, 3);
    CHECK(thermal_pacing(g, 120, 120, true).limit == 60);
    g.thermal(28, 0.98f, 3);
    CHECK(thermal_pacing(g, 120, 120, true).limit == 40);
    CHECK(thermal_pacing(g, 120, 90, true).limit == 45);
    CHECK(thermal_pacing(g, 120, 0, true).limit == 45);
}
