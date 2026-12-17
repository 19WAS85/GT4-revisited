// The device test, GT4's side (the engine's render/device_test.h; docs/ARCHITECTURE.md "Device test"): the scene, the
// settings it may lower and how they change live, the copy of the game that runs it, and the Automatic settings its
// result sets.

#include "gt4r/app/app.h"
#include "gt4r_version.h"

#include "base/log.h"
#include "platform/render_scale.h"
#include "render/device_test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace gt4r {

namespace {

namespace dt = gt3r::render::device_test;

// The scene: Tsukuba in the wet with six cars, the computer driving, held five seconds after the start with the field
// ahead in the chase view and their spray behind them; no display. Prologue has no wet Tsukuba: its dry one, the heaviest
// of its courses measured.
constexpr const char* kScene = "course=tsukuba_wet,cars=6,drive=auto,view=chase,skip=300,hold=1,hud=0";
constexpr const char* kPrologueScene = "course=tsukuba,cars=6,drive=auto,view=chase,skip=300,hold=1,hud=0";

std::string result_path(const std::string& data_dir) { return data_dir + "device_test.ini"; }

// GT4's settings, best first, and the order they come down in: the tire spray's and smoke's picture at a quarter of the
// view's size (the GPU's), anti-aliasing at 2x, the game's own car models in place of every car's nearest (the CPU's and
// the GPU's), then no anti-aliasing. `ray_tracing`: the device runs the optional passes (Vulkan, Metal): the best mix has
// the default lighting and no ray tracing, and when it holds 60 frames a second Full lighting with each ray tracing tier
// is tried, the highest first (races and replays alike draw them: race/replay_effects.h).
dt::Plan gt4_plan(float top_scale, float preferred_scale, float auto_scale, bool ray_tracing) {
    dt::Plan p;
    p.best = {{"msaa", "4"}, {"car_detail", "full"}, {"smoke_picture", "full"}};
    p.levers = {{"smoke_picture", "smaller", false}, {"msaa", "2", false}, {"car_detail", "original", true}, {"msaa", "1", false}};
    if (ray_tracing) {
        p.best.emplace_back("lighting_shading", "original");
        p.best.emplace_back("ray_tracing", "off");
        for (const char* tier : {"full", "standard", "shadows"})
            p.trials.push_back({std::string("ray tracing ") + tier, {{"lighting_shading", "full"}, {"ray_tracing", tier}}});
    }
    p.top_scale = top_scale;
    p.floor_scale = gt3r::platform::kMinRenderScale;
    p.preferred_scale = preferred_scale;
    p.auto_scale = auto_scale;
    return p;
}

int area_lines(int pw, int ph) { return int(std::lround(std::min(double(ph), pw * 9.0 / 16.0))); }

} // namespace

bool App::device_test_args(const std::vector<std::string>& args) {
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--device-test") device_test_file_ = args[i + 1];
        if (args[i] == "--device-test-size") std::sscanf(args[i + 1].c_str(), "%dx%d", &device_test_w_, &device_test_h_);
        if (args[i] == "--device-test-at") device_test_at_ = std::sscanf(args[i + 1].c_str(), "%d,%d", &device_test_x_, &device_test_y_) == 2;
    }
    if (device_test_file_.empty()) return false;
    // (a scripted race: the disc's own scene is set as the disc opens, device_test_scene)
    if (const char* env = SDL_getenv("GT4R_RACE"); !env || !*env) SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_RACE", kScene, true);
    else device_test_scene_given_ = true;
    return true;
}

void App::device_test_scene() {
    // The scene, unless a run asks for another (GT4R_RACE in the environment, for measuring other courses).
    if (device_test_scene_given_) return;
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_RACE", db() && db()->prologue() ? kPrologueScene : kScene, true);
}

void App::device_test_setup() {
    if (!gpu_) {
        LOG_WARN("Device test: no 3D renderer");
        quit_ = true;
        return;
    }
    // The game's window size: the picture's cost depends on it (computers; a phone's test fills the screen as the game). The
    // copy's window, shown, covers the game's.
    if (device_test_w_ > 0 && device_test_h_ > 0 && !gt3r::platform::is_mobile()) {
        const float d = SDL_GetWindowPixelDensity(window_);
        SDL_SetWindowSize(window_, int(std::lround(device_test_w_ / std::max(d, 0.1f))), int(std::lround(device_test_h_ / std::max(d, 0.1f))));
        if (device_test_at_) SDL_SetWindowPosition(window_, device_test_x_, device_test_y_);
        SDL_SyncWindow(window_);
    }
    SDL_SetWindowTitle(window_, "GT4 Revisited: performance benchmark");
    gpu_->keep_msaa_pipelines(true);
    // Ray tracing is tried where the passes run (Vulkan, Metal): the race's models keep their triangles for it, and the passes'
    // pipelines are built from the start (GT4R_DEVICE_TEST_RT=0 leaves it out).
    const char* rt = SDL_getenv("GT4R_DEVICE_TEST_RT");
    device_test_rt_ = gpu_->cinema_supported() && !(rt && std::string_view(rt) == "0");
    if (device_test_rt_) gpu_->prepare_cinema();
    start_ = "race";
}

void App::device_test_ready(double sim_ms) {
    if (!device_testing() || device_runner_ || !gpu_) return;
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    // The top: the screen's full resolution (on phones and tablets up to dynamic resolution's ceiling); the levers are pulled
    // until the scale reaches 720 lines of the game area or 70% of the top.
    const float top = gt3r::platform::is_mobile() ? gt3r::platform::dynamic_ceiling(pw, ph) : 1.0f;
    const float preferred = std::min(top, std::max(dt::lines_to_scale(720, pw, ph), 0.7f * top));
    dt::Values unsafe;
    if (std::optional<gt3r::IniDocument> doc = gt3r::IniDocument::load(device_test_file_)) {
        const dt::FileState old = dt::read_file(*doc);
        if (old.device == device_text_) unsafe = old.unsafe;
    }
    dynamic_on_ = false;
    gpu_->set_render_ceiling(top); // (the targets sized once for every scale tried)
    // (where Automatic 3D resolution starts without a result: a device that misses 60 frames a second keeps it)
    dt::Plan plan = gt4_plan(top, preferred, gt3r::platform::auto_render_scale(pw, ph, gt3r::platform::is_mobile()), device_test_rt_);
    // (an MSAA level the GPU does not offer is not tried: Mali's 2x is its 4x)
    std::vector<std::string> levels;
    for (int l : gpu_->msaa_levels()) levels.push_back(std::to_string(l));
    dt::keep_offered(plan, "msaa", levels);
    // GT4R_DEVICE_TEST_TARGET=<ms> (checks): another frame time to aim for, so a fast computer goes through the whole search.
    if (const char* t = SDL_getenv("GT4R_DEVICE_TEST_TARGET"); t && std::atof(t) > 0) plan.target_ms = std::atof(t);
    dt::Search search(std::move(plan), unsafe);
    device_runner_ = std::make_unique<dt::Runner>(std::move(search), device_test_file_, device_text_, GT4R_VERSION, unsafe, area_lines(pw, ph),
                                                  [this](const dt::Values& values, float scale) {
                                                      device_trying_ = values;
                                                      if (gpu_->msaa() != msaa()) apply_msaa(msaa());
                                                      gpu_->set_render_scale(scale);
                                                  });
    // The held race leaves out its simulation: a step a frame at 60 frames a second.
    device_runner_->set_extra_cpu_ms(sim_ms);
    // A ray tracing trial's frames: those the passes traced (their trees built).
    device_rt_seen_ = gpu_->ray_traced_frames();
    device_runner_->set_drawn([this] {
        const Uint64 n = gpu_->ray_traced_frames();
        const bool traced = n != device_rt_seen_;
        device_rt_seen_ = n;
        return traced;
    });
    // The frames overlap as in the game, their GPU times from fences (GpuContext::time_frames; not OpenGL ES).
    // GT4R_DEVICE_TEST_WAIT=1 (checks): each frame waited for instead, as on OpenGL ES.
    const char* wait = SDL_getenv("GT4R_DEVICE_TEST_WAIT");
    gpu_->time_frames(!(wait && std::string_view(wait) == "1"));
    LOG_INFO("Device test: scene ready (%dx%d pixels, race step %.2f ms); top %d%%, preferred %d%%", pw, ph, sim_ms, int(std::lround(top * 100)),
             int(std::lround(preferred * 100)));
}

void App::device_test_frame(double cpu_ms, double gpu_ms) {
    if (!device_runner_ || !gpu_) return;
    const Uint64 serial = gpu_->frame_serial();
    const bool done = device_runner_->frame(serial, cpu_ms);
    if (gpu_->timing_frames())
        for (const gt3r::render::GpuContext::GpuFrameTime& t : gpu_->gpu_frame_times()) device_runner_->gpu_time(t.serial, t.ms);
    else device_runner_->gpu_time(serial, gpu_ms); // (read back before it was shown)
    if (done || device_runner_->done()) quit_ = true;
}

void App::start_device_test() {
    if (!disc_ || device_testing() || device_launcher_.state() == dt::Launcher::State::Running) return;
    // The copy is shown (over the game's window on a computer), unless the game itself has no window.
    std::vector<std::string> args{config_.get("game", "disc").value_or(""), run_.windowless ? "--headless" : "--visible", "--pace", "off"};
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    args.push_back("--device-test-size");
    args.push_back(std::to_string(pw) + "x" + std::to_string(ph));
    if (int x = 0, y = 0; !gt3r::platform::is_mobile() && SDL_GetWindowPosition(window_, &x, &y)) {
        args.push_back("--device-test-at");
        args.push_back(std::to_string(x) + "," + std::to_string(y));
    }
    device_launcher_.start(std::move(args), result_path(data_dir_));
}

void App::poll_device_test() {
    using S = dt::Launcher::State;
    if (device_launcher_.state() != S::Running) return;
    const S now = device_launcher_.poll();
    if (now == S::Failed) {
        std::string unsafe;
        for (const auto& [k, v] : device_launcher_.file_state().unsafe) unsafe += (unsafe.empty() ? "" : ", ") + k + " " + v;
        LOG_WARN("Performance benchmark: could not finish (%d restarts)%s%s", device_launcher_.restarts(), unsafe.empty() ? "" : "; unsafe: ",
                 unsafe.c_str());
    }
    if (now != S::Done) return;
    load_device_result();
    apply_device_result();
    // The result in the game's log (the copy's own log, gt4r-device-test.log, has every sample).
    if (const dt::FileState* f = device_test_result()) {
        const dt::Result& r = *f->result;
        std::string values;
        for (const auto& [k, v] : r.values) values += (values.empty() ? "" : ", ") + k + " " + v + (config_.get("video", k) ? " (set by hand: kept)" : "");
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        const auto scales = dt::result_scales(*f, device_text_, pw, ph);
        char reach[64] = "";
        if (r.misses_60) std::snprintf(reach, sizeof reach, ", 60 fps out of reach (settles at %s)", settings::percent(r.lands).c_str());
        LOG_INFO("Performance benchmark: %s, %.1f s, %d samples; %.1f ms a frame (%s-bound)%s; %s; 3D %s, dynamic resolution's lowest %s",
                 device_text_.c_str(), f->seconds, r.samples, r.frame_ms, r.gpu_bound ? "GPU" : "CPU", reach,
                 values.c_str(), settings::percent(scales ? scales->first : r.scale).c_str(), settings::percent(scales ? scales->second : r.floor).c_str());
    }
}

App::DeviceTestStatus App::device_test_status() const {
    DeviceTestStatus s;
    using S = dt::Launcher::State;
    const dt::FileState& f = device_launcher_.state() == S::Idle ? device_result_ : device_launcher_.file_state();
    switch (device_launcher_.state()) {
    case S::Running:
        s.running = true;
        break;
    case S::Failed: s.failed = true; break;
    case S::Done:
    case S::Idle:
        if (f.status == dt::FileState::Status::Done && f.result && f.device == device_text_) {
            s.done = true;
            int pw = 0, ph = 0;
            SDL_GetWindowSizeInPixels(window_, &pw, &ph);
            const auto scales = dt::result_scales(f, device_text_, pw, ph);
            char b[160];
            if (f.result->misses_60) std::snprintf(b, sizeof b, "Tested %d fps", int(std::lround(1000.0 / std::max(f.result->stats.frame_avg, 1e-3))));
            else std::snprintf(b, sizeof b, "3D %d%%", scales ? int(std::lround(scales->first * 100)) : 100);
            s.text = b;
        }
        break;
    }
    return s;
}

const dt::FileState* App::device_test_result() const {
    const dt::FileState& f = device_result_;
    return f.status == dt::FileState::Status::Done && f.result && f.device == device_text_ ? &f : nullptr;
}

std::string App::device_test_gpu() const {
    const size_t colon = device_text_.find(": ");
    return colon == std::string::npos ? device_text_ : device_text_.substr(colon + 2);
}

void App::load_device_result() {
    device_result_ = {};
    if (std::optional<gt3r::IniDocument> doc = gt3r::IniDocument::load(result_path(data_dir_))) device_result_ = dt::read_file(*doc);
}

std::optional<std::string> App::device_value(const std::string& key) const {
    if (device_testing()) {
        for (const auto& [k, v] : device_trying_)
            if (k == key) return v;
        return std::nullopt;
    }
    if (config_.get("video", key)) return std::nullopt; // chosen by hand
    return dt::result_value(device_result_, device_text_, key);
}

int App::msaa() const {
    if (const auto v = device_value("msaa")) return std::clamp(std::atoi(v->c_str()), 1, 8);
    return video_.msaa;
}

settings::CarDetail App::car_detail() const {
    if (const auto v = device_value("car_detail"))
        if (const auto d = gt3r::render::parse_car_detail(*v)) return *d;
    return video_.car_detail;
}

race::ReplayEffectSettings App::effect_settings() const {
    race::ReplayEffectSettings s = race::ReplayEffectSettings::load(config_);
    using L = race::ReplayEffectSettings::LightingShading;
    using R = race::ReplayEffectSettings::RayTracing;
    if (const auto v = device_value("lighting_shading")) s.lighting_shading = *v == "full" ? L::Full : *v == "hdr" ? L::Hdr : L::Original;
    if (const auto v = device_value("ray_tracing"))
        s.ray_tracing = *v == "full" ? R::Full : *v == "standard" ? R::Standard : *v == "shadows" ? R::Shadows : R::Off;
    return s;
}

bool App::smaller_smoke() const {
    if (video_.smoke_picture == settings::SmokePicture::Automatic)
        if (const auto v = device_value("smoke_picture")) return *v == "smaller";
    return settings::smaller_smoke(video_.smoke_picture, gt3r::platform::is_mobile());
}

void App::apply_msaa(int samples) {
    if (!gpu_ || gpu_->msaa() == samples) return;
    gt4_pipelines_.stop(); // (the sample count is part of every pipeline)
    gpu_->set_msaa(samples);
    gt4_pipelines_.start(*gpu_);
}

// After a test: its choices take effect now (MSAA, the 3D scale; car detail and the smoke's picture at the next picture;
// lighting and ray tracing as the next race starts).
void App::apply_device_result() {
    if (!gpu_ || device_testing()) return;
    prepare_rendering_passes();
    apply_msaa(msaa());
    reset_dynamic_scale();
    log_display();
}

} // namespace gt4r
