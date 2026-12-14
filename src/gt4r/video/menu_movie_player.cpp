#include "gt4r/video/menu_movie_player.h"

#include "base/log.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace gt4r::video {

namespace {

constexpr size_t kMaxQueuedFrames = 6;
constexpr double kAudioLead = 0.25;
constexpr size_t kAudioChunk = 2048;
constexpr double kEarly = 0.002;
constexpr double kNtscFrameRate = 30000.0 / 1001.0;

u64 now_ns(const std::function<u64()>& now) { return now ? now() : SDL_GetTicksNS(); }

void unweave_plane(const std::vector<u8>& in, int w, int h, std::vector<u8>& out) {
    const int half = h / 2;
    out.resize(size_t(w) * size_t(h));
    u8* top = out.data();
    u8* bot = out.data() + size_t(half) * size_t(w);
    for (int r = 0; r < half; ++r) {
        std::memcpy(top + size_t(r) * size_t(w), in.data() + size_t(2 * r) * size_t(w), size_t(w));
        std::memcpy(bot + size_t(r) * size_t(w), in.data() + size_t(2 * r + 1) * size_t(w), size_t(w));
    }
}

} // namespace

void unweave_fields(const gt3r::video::Frame& in, gt3r::video::Frame& out) {
    if (!gt3r::video::can_deinterlace(in)) {
        out = in;
        return;
    }
    unweave_plane(in.y, in.width, in.height, out.y);
    unweave_plane(in.u, in.chroma_width(), in.chroma_height(), out.u);
    unweave_plane(in.v, in.chroma_width(), in.chroma_height(), out.v);
    out.width = in.width;
    out.height = in.height;
    out.pts = in.pts;
    out.type = in.type;
    out.index = in.index;
    out.fields_stacked = false;
}

double effective_frame_rate(const gt3r::video::MovieInfo& info, std::string_view root) {
    if (!info.has_audio && root != "main_pal" && info.height == 448 && info.frame_rate > 0 && info.frame_rate < 27.0)
        return kNtscFrameRate;
    if (info.frame_rate > 0) return info.frame_rate;
    return root == "main_pal" ? 25.0 : kNtscFrameRate;
}

MenuMoviePlayer::~MenuMoviePlayer() {
    stop();
    if (texture_) SDL_DestroyTexture(texture_);
}

void MenuMoviePlayer::start(std::unique_ptr<gt3r::video::Movie> movie, MenuMovieOptions opts) {
    loop_open_ = nullptr;
    begin(std::move(movie), opts);
}

void MenuMoviePlayer::start_loop(std::function<std::unique_ptr<gt3r::video::Movie>()> open, MenuMovieOptions opts) {
    loop_open_ = std::move(open);
    begin(loop_open_(), opts);
}

void MenuMoviePlayer::begin(std::unique_ptr<gt3r::video::Movie> movie, MenuMovieOptions opts) {
    stop();
    movie_ = std::move(movie);
    info_ = movie_->info();
    opts_ = opts;
    rate_override_ = opts.rate_override > 0 && std::abs(opts.rate_override - info_.frame_rate) > 0.05 ? opts.rate_override : 0.0;
    volume_ = opts.volume;
    clock_ = 0.0;
    shown_time_ = 0.0;
    last_ticks_ = now_ns(now_);
    stats_ = {};
    quit_ = false;
    paused_ = false;
    video_done_ = false;
    const bool use_audio = opts.audio && info_.has_audio;
    audio_done_ = !use_audio;
    audio_frames_put_ = 0;
    tex_left_split_ = texture_split();
    field_split_ = (opts_.mode == FieldMode::Stacked || opts_.mode == FieldMode::Woven);
    ready_.clear();

    if (use_audio) {
        SDL_AudioSpec spec{SDL_AUDIO_S16, int(info_.audio_channels), int(info_.audio_rate)};
        audio_ = SDL_OpenAudioDeviceStream(device_, &spec, nullptr, nullptr);
        if (!audio_ && device_ != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
            audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (audio_) {
            SDL_SetAudioStreamGain(audio_, volume_);
            SDL_ResumeAudioStreamDevice(audio_);
        } else {
            LOG_ERROR("Movie audio unavailable: %s", SDL_GetError());
            movie_->set_audio_enabled(false);
            audio_done_ = true;
        }
    } else {
        movie_->set_audio_enabled(false);
    }
    stats_.audio = audio_ != nullptr;
    worker_ = std::thread([this] { run(); });
}

void MenuMoviePlayer::stop() {
    if (worker_.joinable()) {
        quit_ = true;
        worker_.join();
    }
    if (audio_) {
        SDL_DestroyAudioStream(audio_);
        audio_ = nullptr;
    }
    movie_.reset();
    std::lock_guard lock(mutex_);
    for (gt3r::video::Frame& f : ready_) free_.push_back(std::move(f));
    ready_.clear();
}

void MenuMoviePlayer::set_paused(bool p) {
    paused_ = p;
    if (audio_) {
        if (p) SDL_PauseAudioStreamDevice(audio_);
        else SDL_ResumeAudioStreamDevice(audio_);
    }
}

void MenuMoviePlayer::set_volume(float v) {
    volume_ = std::clamp(v, 0.0f, 1.0f);
    if (audio_) SDL_SetAudioStreamGain(audio_, volume_);
}

double MenuMoviePlayer::audio_clock() const {
    const int queued = SDL_GetAudioStreamQueued(audio_);
    const u64 played = audio_frames_put_ - std::min<u64>(audio_frames_put_, u64(std::max(queued, 0)) / (2 * info_.audio_channels));
    const double offset = info_.audio_start_pts >= 0 && info_.start_pts >= 0 ? double(info_.audio_start_pts - info_.start_pts) / 90000.0 : 0.0;
    return offset + double(played) / info_.audio_rate;
}

double MenuMoviePlayer::frame_time(const gt3r::video::Frame& f) const {
    if (rate_override_ > 0) return double(f.index) / rate_override_;
    if (info_.start_pts >= 0 && f.pts >= 0) return double(f.pts - info_.start_pts) / 90000.0;
    const double rate = frame_rate();
    return rate > 0 ? double(f.index) / rate : 0.0;
}

void MenuMoviePlayer::run() {
    const u32 ch = std::max<u32>(1, info_.audio_channels);
    std::vector<s16> pcm(kAudioChunk * ch);
    gt3r::video::Frame prev, pending, scratch;
    while (!quit_) {
        bool worked = false;
        try {
            if (audio_ && !audio_done_) {
                const int queued = SDL_GetAudioStreamQueued(audio_);
                const double queued_s = double(std::max(queued, 0)) / (2.0 * ch * info_.audio_rate);
                if (queued_s < kAudioLead) {
                    const size_t n = movie_->read_audio(pcm.data(), kAudioChunk);
                    if (n == 0) {
                        audio_done_ = true;
                    } else {
                        SDL_PutAudioStreamData(audio_, pcm.data(), int(n * ch * sizeof(s16)));
                        audio_frames_put_ += n;
                    }
                    worked = true;
                }
            }
            bool want_video = false;
            {
                std::lock_guard lock(mutex_);
                want_video = ready_.size() < kMaxQueuedFrames;
            }
            if (!worked && !video_done_ && want_video) {
                gt3r::video::Frame f = take_free();
                const bool got = movie_->next_frame(f);
                if (got && opts_.mode == FieldMode::Woven) {
                    if (gt3r::video::can_deinterlace(f)) {
                        unweave_fields(f, scratch);
                        std::swap(f, scratch);
                    } else {
                        field_split_ = false;
                    }
                }
                if (pending.width > 0) emit(prev, pending, got ? f : pending);
                if (got) {
                    std::lock_guard lock(mutex_);
                    if (!prev.y.empty()) free_.push_back(std::move(prev));
                    prev = std::move(pending);
                    pending = std::move(f);
                } else {
                    video_done_ = true;
                }
                worked = true;
            }
        } catch (const std::exception& e) {
            LOG_ERROR("Movie decode failed: %s", e.what());
            video_done_ = true;
            audio_done_ = true;
        }
        if (video_done_ && audio_done_) break;
        if (!worked) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

gt3r::video::Frame MenuMoviePlayer::take_free() {
    std::lock_guard lock(mutex_);
    if (free_.empty()) return {};
    gt3r::video::Frame f = std::move(free_.back());
    free_.pop_back();
    return f;
}

void MenuMoviePlayer::emit(const gt3r::video::Frame& prev, const gt3r::video::Frame& cur, const gt3r::video::Frame& next) {
    gt3r::video::Frame out = take_free();
    if (field_split_.load() && gt3r::video::can_deinterlace(cur))
        gt3r::video::deinterlace_fields(prev.width > 0 ? prev : cur, cur, next, out);
    else {
        out = cur;
        out.fields_stacked = false;
    }
    std::lock_guard lock(mutex_);
    ++stats_.decoded;
    ready_.push_back(std::move(out));
}

bool MenuMoviePlayer::wait_for_frame(double timeout_seconds) {
    const u64 deadline = SDL_GetTicksNS() + u64(timeout_seconds * 1e9);
    while (SDL_GetTicksNS() < deadline) {
        {
            std::lock_guard lock(mutex_);
            if (!ready_.empty()) return true;
        }
        if (video_done_) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

bool MenuMoviePlayer::finished() const {
    if (!movie_) return true;
    std::lock_guard lock(mutex_);
    const bool audio_drained = audio_done_ && (!audio_ || SDL_GetAudioStreamQueued(audio_) == 0);
    return video_done_ && ready_.empty() && audio_drained;
}

MenuMoviePlayer::Stats MenuMoviePlayer::stats() const {
    std::lock_guard lock(mutex_);
    return stats_;
}

bool MenuMoviePlayer::second_field() const {
    if (!texture_split()) return false;
    const double rate = frame_rate();
    const double period = rate > 0 ? 1.0 / rate : 1.0 / 30.0;
    return clock_ + kEarly - shown_time_ >= period * 0.5;
}

void MenuMoviePlayer::picture_rects(const SDL_FRect& display, SDL_FRect& src, SDL_FRect& dst) const {
    const float w = float(tex_w_), h = float(tex_h_);
    src = {0, 0, w, h};
    dst = display;
    if (!texture_split() || tex_h_ < 4) return;
    if (tex_stacked_) {
        src = {0, second_field() ? h / 2 : 0, w, h / 2};
        return;
    }
    const bool second = second_field();
    const float half = h / 2, row = display.h / h;
    src = {0, (second ? half : 0) + 0.25f, w, half - 0.5f};
    dst = {display.x, display.y + (second ? row : 0), display.w, display.h - row};
}

void MenuMoviePlayer::draw(SDL_Renderer* renderer, const SDL_FRect& display) const {
    if (!texture_) return;
    SDL_FRect src, dst;
    picture_rects(display, src, dst);
    SDL_RenderTexture(renderer, texture_, &src, &dst);
}

bool MenuMoviePlayer::update(SDL_Renderer* renderer) {
    const u64 now = now_ns(now_);
    const double dt = double(now - last_ticks_) / 1e9;
    last_ticks_ = now;
    if (!movie_) return false;
    if (loop_open_ && finished()) {
        try {
            begin(loop_open_(), opts_);
        } catch (const std::exception& e) {
            LOG_ERROR("Cannot restart looping movie: %s", e.what());
            loop_open_ = nullptr;
            return false;
        }
    }

    const bool audio_live = audio_ && !(audio_done_ && SDL_GetAudioStreamQueued(audio_) == 0);
    if (!paused_) {
        const double step = std::min(dt, 0.1);
        clock_ += step;
        if (audio_live) {
            const double err = audio_clock() - clock_;
            clock_ += gt3r::video::audio_clock_correction(err, step);
        }
    }

    gt3r::video::Frame frame;
    bool have = false;
    {
        std::lock_guard lock(mutex_);
        while (!ready_.empty()) {
            const gt3r::video::Frame& f = ready_.front();
            const double t = frame_time(f);
            const bool due = t <= clock_ + kEarly || (stats_.shown == 0 && !have);
            if (!due) break;
            if (have) {
                ++stats_.dropped;
                free_.push_back(std::move(frame));
            }
            frame = std::move(ready_.front());
            ready_.pop_front();
            have = true;
            shown_time_ = t;
            if (stats_.shown == 0) break;
        }
        if (have) ++stats_.shown;
    }
    if (!have) return false;

    if (renderer) {
        if (!texture_ || tex_w_ != frame.width || tex_h_ != frame.height) {
            if (texture_) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, frame.width, frame.height);
            if (!texture_) LOG_ERROR("Cannot create movie texture: %s", SDL_GetError());
            tex_w_ = frame.width;
            tex_h_ = frame.height;
        }
        if (texture_)
            SDL_UpdateYUVTexture(texture_, nullptr, frame.y.data(), frame.width, frame.u.data(), frame.chroma_width(), frame.v.data(),
                                 frame.chroma_width());
    } else {
        tex_w_ = frame.width;
        tex_h_ = frame.height;
    }
    tex_stacked_ = frame.fields_stacked;
    tex_left_split_.reset();
    std::lock_guard lock(mutex_);
    free_.push_back(std::move(frame));
    return true;
}

} // namespace gt4r::video
