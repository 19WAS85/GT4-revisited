// Thermal control on Android phones and tablets ([video] thermal = auto | off). The governor picks the frame rate,
// Android picks the display mode, and SDL holds the game to a whole number of refreshes per frame in that mode.

#include "gt4r/app/app.h"
#include "gt4r/app/thermal_pacing.h"

#include "base/log.h"
#include "platform/display_rate.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace gt4r {

namespace {

constexpr double kPollS = 2;   // the thermal reading's period (Android gives no new headroom within a second)
constexpr int kForecastS = 10; // the headroom forecast this far ahead
constexpr double kTraceS = 30; // a line of the state in the log, during a race

double now_s() { return double(SDL_GetTicksNS()) / 1e9; }

void* android_window(SDL_Window* w) { return w ? SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr) : nullptr; }

} // namespace

void App::thermal_start() {
#if defined(SDL_PLATFORM_ANDROID) && !GT3R_XR
    race_logging_ = thermal_control_allowed(run_, bool(benchmark_), device_testing());
    if (race_logging_) thermal_monitor_.open(); // report the system status even without pacing
    const bool on = video_.thermal && race_logging_;
#else
    constexpr bool on = false;
#endif
    const bool was = std::exchange(thermal_on_, on);
    thermal_hz_asked_ = -1;
    thermal_surface_ = nullptr;
    if (!on) {
        if (was) {
            gt3r::platform::prefer_refresh_hz(0, android_window(window_));
            if (!race_logging_) thermal_monitor_.close();
        }
        LOG_INFO("Thermal governor: off");
        return;
    }
    if (thermal_top_hz_ <= 1) thermal_top_hz_ = float(refresh_rate());
    std::vector<float> rates = gt3r::platform::display_refresh_rates();
    std::erase_if(rates, [&](float hz) { return hz > thermal_top_hz_ + 0.5f; });
    // The active rate can be missing from the reported modes. Until SDL knows it, use the engine's 60 fps fallback.
    if (thermal_top_hz_ > 1) rates.push_back(thermal_top_hz_);
    const double top = gt3r::render::frame_limit_hz(video_.frame_rate_target, thermal_top_hz_);
    auto ladder = gt3r::render::thermal_ladder(std::move(rates), float(top > 0 ? top : thermal_top_hz_));
    if (top <= thermal_top_hz_ && ladder.front().fps < top - 0.5) ladder.insert(ladder.begin(), {float(top), thermal_top_hz_});
    thermal_.reset(std::move(ladder));
    std::string steps;
    for (const gt3r::render::ThermalStep& s : thermal_.ladder()) steps += (steps.empty() ? "" : " | ") + gt3r::render::describe(s);
    const gt3r::render::ThermalTuning& t = thermal_.tuning();
    LOG_INFO("Thermal governor: on; warm at %.2f, hot at %.2f, cool under %.2f (headroom %d s ahead); steps: %s", double(t.warm), double(t.hot),
             double(t.cool), kForecastS, steps.c_str());
    const double now = now_s();
    thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
    thermal_poll_s_ = now + kPollS, thermal_trace_s_ = now + kTraceS;
}

double App::thermal_apply(float hz) {
    // Android may start at 60 Hz and choose a faster mode once the game is visible. Follow it without requesting it.
    if (thermal_.step() == 0 && hz > 1 && hz > thermal_top_hz_ + 0.5f) {
        thermal_top_hz_ = hz;
        thermal_start();
    }
    const ThermalPacing pace = thermal_pacing(thermal_, thermal_top_hz_, hz, video_.vsync);
    if (void* surface = android_window(window_); thermal_resumed_.exchange(false) || pace.preferred_hz != thermal_hz_asked_ || surface != thermal_surface_) {
        thermal_hz_asked_ = pace.preferred_hz;
        thermal_surface_ = surface;
        gt3r::platform::prefer_refresh_hz(pace.preferred_hz, surface);
    }
    return video_.frame_rate_target != gt3r::render::FrameRateTarget::Unlimited && thermal_.step() == 0 ? 0 : pace.limit;
}

void App::thermal_frame(double wall_ms, bool judged) {
    if (!thermal_on_ || unpaced_) return;
    const double now = now_s();
    const float hz = float(refresh_rate());
    // Keep judging races and replays even when Android delays or declines a mode change.
    const bool race = judged && !screens_.empty() && screens_.back()->view_fills_narrow();
    thermal_.frame(now, wall_ms, race, hz);
    const bool poll = now >= thermal_poll_s_;
    if (poll) {
        thermal_poll_s_ = now + kPollS;
        thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
    }
    gt3r::render::ThermalGovernor::Change c;
    const bool changed = thermal_.take_change(c);
    if (changed) {
        char fps[48] = "";
        if (c.fps > 0) std::snprintf(fps, sizeof fps, ", %.1f fps over the last seconds", c.fps);
        LOG_INFO("Thermal: %s -> %s (%s%s; headroom %.2f, status %d %s, %.1f fps shown)", gt3r::render::describe(thermal_.ladder()[c.from]).c_str(),
                 gt3r::render::describe(thermal_.ladder()[c.to]).c_str(), c.why.c_str(), fps, double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), fps_shown_);
    }
    if (poll || changed) apply_frame_limit();
    if (race && now >= thermal_trace_s_) {
        thermal_trace_s_ = now + kTraceS;
        LOG_INFO("Thermal: headroom %.2f, status %d (%s), %s; %.1f fps target, %.1f fps shown, display at %.1f Hz", double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), gt3r::render::heat_word(thermal_.heat()),
                 double(gt3r::render::thermal_paced_rate(thermal_.current().fps, hz)), fps_shown_, double(hz));
    }
}

} // namespace gt4r
