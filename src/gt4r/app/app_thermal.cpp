// The thermal governor in the app ([video] thermal = auto | off; the engine's render/thermal_governor.h), Android only: the
// system's thermal state read every 2 s, a race's frames judged, the step applied (the frame limit and the display mode), a
// log line at each change and every 30 s of a race.
//
// It never draws faster than the game would without it: its first step is the frame limit Limit to 60 fps gives on the
// display's refresh as the game started (120 on a 120 Hz phone with the limit off, 60 with it on). Each step asks for its
// display mode, the first one too while Limit to 60 fps is off: left to the system's choice, a OnePlus Pad 4 and 10T put the
// game's display at 60 Hz, and the governor took those 60 frames for a slow device. With the limit on, the first step leaves
// the display to the system's choice, as before.

#include "gt4r/app/app.h"

#include "base/log.h"
#include "platform/display_rate.h"

#include <cmath>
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

double App::frame_rate_limit() const {
    const double hz = refresh_rate();
    if (!thermal_on_) return settings::limited_rate(hz, video_.limit_60fps);
    const double fps = thermal_.current().fps;
    return hz > 0 && std::abs(fps - hz) < 0.5 ? 0 : fps; // (the display's own rate: every refresh)
}

void App::thermal_start() {
    const bool was = std::exchange(thermal_on_, false);
    bool on = video_.thermal && !run_.windowless && !scripted_ && !benchmark_;
#if !defined(SDL_PLATFORM_ANDROID)
    on = false;
#endif
#if GT3R_XR
    on = on && !xr_; // (a headset paces the frames itself)
#endif
    if (!on) {
        if (was) gt3r::platform::prefer_refresh_hz(0, android_window(window_)), thermal_hz_asked_ = -1; // (the display back to the system's choice)
        LOG_INFO("Thermal governor: off");
        return;
    }
    if (!thermal_monitor_.is_open()) thermal_monitor_.open();
    if (thermal_top_hz_ <= 0) thermal_top_hz_ = float(refresh_rate());
    std::vector<float> rates = gt3r::platform::display_refresh_rates();
    if (thermal_top_hz_ > 0) std::erase_if(rates, [&](float hz) { return hz > thermal_top_hz_ + 0.5f; });
    const double top = settings::limited_rate(thermal_top_hz_, video_.limit_60fps);
    thermal_.reset(gt3r::render::thermal_ladder(rates, float(top > 0 ? top : thermal_top_hz_)));
    thermal_on_ = true;
    std::string steps;
    for (const gt3r::render::ThermalStep& s : thermal_.ladder()) steps += (steps.empty() ? "" : " | ") + gt3r::render::describe(s);
    const gt3r::render::ThermalTuning& t = thermal_.tuning();
    LOG_INFO("Thermal governor: on; warm at %.2f, hot at %.2f, cool under %.2f (headroom %d s ahead); steps: %s", double(t.warm), double(t.hot),
             double(t.cool), kForecastS, steps.c_str());
    const double now = now_s();
    thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
    thermal_poll_s_ = now + kPollS, thermal_trace_s_ = now + kTraceS;
    thermal_hz_asked_ = -1;
    thermal_apply();
}

void App::thermal_apply() {
    if (!thermal_on_) return;
    // The display: the step's own mode (the first step's too, unless Limit to 60 fps leaves it to the system's choice).
    // (asked again for a new surface, after a pause: its vote is the old one's)
    const float hz = thermal_.step() == 0 && video_.limit_60fps ? 0.0f : thermal_.current().display_hz;
    if (void* surface = android_window(window_); hz != thermal_hz_asked_ || surface != thermal_surface_) {
        thermal_hz_asked_ = hz, thermal_surface_ = surface;
        gt3r::platform::prefer_refresh_hz(hz, surface);
    }
    // The frame limit (without apply_frame_limit's start over of the car detail: the same display).
    if (unpaced_) return;
    if (const double rate = frame_rate_limit(); rate != frame_limit_) {
        frame_limit_ = rate;
        if (rate > 0) SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, std::to_string(rate).c_str());
        else SDL_ResetHint(SDL_HINT_MAIN_CALLBACK_RATE);
    }
}

void App::thermal_frame(double wall_ms, bool judged) {
    if (!thermal_on_) return;
    const double now = now_s();
    // (a race's or a replay's view on screen: its frames judged for the frame rate; the menus' never)
    // (frames held back by the display, a refresh under the step's rate, are not the device's slowness: not judged)
    const double hz = refresh_rate();
    const bool display_keeps_up = hz <= 0 || hz + 0.5 >= thermal_.current().fps;
    const bool race = judged && display_keeps_up && !screens_.empty() && screens_.back()->view_fills_narrow();
    thermal_.frame(now, wall_ms, race);
    if (now >= thermal_poll_s_) {
        thermal_poll_s_ = now + kPollS;
        thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
        thermal_apply();
    }
    gt3r::render::ThermalGovernor::Change c;
    if (thermal_.take_change(c)) {
        char fps[48] = "";
        if (c.fps > 0) std::snprintf(fps, sizeof fps, ", %.1f fps over the last seconds", c.fps);
        LOG_INFO("Thermal: %s -> %s (%s%s; headroom %.2f, status %d %s, %.1f fps shown)", gt3r::render::describe(thermal_.ladder()[c.from]).c_str(),
                 gt3r::render::describe(thermal_.ladder()[c.to]).c_str(), c.why.c_str(), fps, double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), fps_shown_);
        thermal_apply();
    }
    if (race && now >= thermal_trace_s_) {
        thermal_trace_s_ = now + kTraceS;
        LOG_INFO("Thermal: headroom %.2f, status %d (%s), %s; %s, %.1f fps shown, display at %.0f Hz", double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), gt3r::render::heat_word(thermal_.heat()),
                 gt3r::render::describe(thermal_.current()).c_str(), fps_shown_, refresh_rate());
    }
}

} // namespace gt4r
