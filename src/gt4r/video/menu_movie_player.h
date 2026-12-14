#pragma once

// Menu movie playback for GT4's MovieFace (mMovieFace / mMoviePS2).
//
// Unlike GT3's standalone movie player, GT4 declares each movie's field layout explicitly via
// MovieFace::interlace (mMoviePS2, 0x1FDC30 / 0x1FD6E0 / 0x1FD860):
//   - interlace = 1 (FieldMode::Stacked): each MPEG frame stacks two half-height fields (top
//     half = first field, bottom half = second field). Many GT4 course previews have black
//     letterbox bars at the top and bottom of each field, so a seam heuristic across row H/2
//     cannot detect them; the face's flag is authoritative.
//   - interlace = 0 (FieldMode::Woven): each MPEG frame is a full-height 640x448/512 picture
//     that the PS2 GS scans out interlaced (even scanlines = first field, odd scanlines =
//     second field). Movies such as category.pss, maker_game.pss and ending_us.pss carry
//     60i/50i woven-interlaced footage; unweaving top-field-first and applying motion-adaptive
//     deinterlacing (gt3r::video::deinterlace_fields) plays them at full field rate without
//     combing while weaving static / progressive content (start_game, PhotoMode) back sharp.

#include "gt4r/base/types.h"
#include "video/field_layout.h"
#include "video/movie.h"
#include "video/movie_player.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_render.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

namespace gt4r::video {

enum class FieldMode {
    Stacked,     // interlace = 1 (or expandAlpha): top half = field 0, bottom half = field 1
    Woven,       // interlace = 0: full-height frame, PS2 TFF interlaced scanout (even = field 0, odd = field 1)
    Progressive, // full-height progressive frame shown as-is
};

// Reorganizes a woven-interlaced YUV 4:2:0 frame (even rows = top field, odd rows = bottom field)
// into stacked-field layout (top half = even rows, bottom half = odd rows) so deinterlace_fields()
// can motion-adaptively reconstruct both full-height fields.
void unweave_fields(const gt3r::video::Frame& in, gt3r::video::Frame& out);

// Effective frame rate for a GT4 menu movie under `root` (MpegRoot: "main", "main_pal", etc.).
// On PS2 (0x1FE018), silent movies advance one frame every two display VSyncs regardless of the
// MPEG-2 sequence header's frame_rate_code. On the US NTSC disc, highspeedring.pss (640x448,
// silent) is stamped 25 fps despite being an NTSC capture; under a non-PAL root it plays at
// 30000/1001 fps like every other NTSC preview.
double effective_frame_rate(const gt3r::video::MovieInfo& info, std::string_view root);

struct MenuMovieOptions {
    FieldMode mode = FieldMode::Stacked;
    bool audio = true;
    float volume = 0.8f;
    double rate_override = 0.0;
};

class MenuMoviePlayer {
public:
    MenuMoviePlayer() = default;
    ~MenuMoviePlayer();
    MenuMoviePlayer(const MenuMoviePlayer&) = delete;
    MenuMoviePlayer& operator=(const MenuMoviePlayer&) = delete;

    void start(std::unique_ptr<gt3r::video::Movie> movie, MenuMovieOptions opts = {});
    void start_loop(std::function<std::unique_ptr<gt3r::video::Movie>()> open, MenuMovieOptions opts = {});
    void stop();
    bool active() const { return worker_.joinable(); }

    bool update(SDL_Renderer* renderer);
    SDL_Texture* texture() const { return texture_; }
    void picture_rects(const SDL_FRect& display, SDL_FRect& src, SDL_FRect& dst) const;
    void draw(SDL_Renderer* renderer, const SDL_FRect& display) const;
    bool field_split() const { return field_split_.load(); }
    bool wait_for_frame(double timeout_seconds);

    void set_paused(bool p);
    bool paused() const { return paused_.load(); }
    void set_volume(float v);
    void set_audio_device(SDL_AudioDeviceID device) { device_ = device; }
    void set_time_source(std::function<u64()> now) { now_ = std::move(now); }
    bool finished() const;

    double position() const { return clock_; }
    double picture_time() const { return shown_time_; }
    double frame_rate() const { return rate_override_ > 0 ? rate_override_ : info_.frame_rate; }
    bool second_field() const;
    const gt3r::video::MovieInfo& info() const { return info_; }

    struct Stats {
        u64 decoded = 0, shown = 0, dropped = 0;
        bool audio = false;
    };
    Stats stats() const;

private:
    void run();
    double audio_clock() const;
    double frame_time(const gt3r::video::Frame& f) const;
    void begin(std::unique_ptr<gt3r::video::Movie> movie, MenuMovieOptions opts);
    gt3r::video::Frame take_free();
    void emit(const gt3r::video::Frame& prev, const gt3r::video::Frame& cur, const gt3r::video::Frame& next);
    bool texture_split() const { return tex_left_split_.value_or(field_split_.load()); }

    std::unique_ptr<gt3r::video::Movie> movie_;
    std::function<std::unique_ptr<gt3r::video::Movie>()> loop_open_;
    gt3r::video::MovieInfo info_;
    MenuMovieOptions opts_;
    double rate_override_ = 0.0;
    std::thread worker_;
    std::atomic<bool> quit_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> video_done_{false};
    std::atomic<bool> audio_done_{false};
    std::atomic<bool> field_split_{false};

    mutable std::mutex mutex_;
    std::deque<gt3r::video::Frame> ready_;
    std::vector<gt3r::video::Frame> free_;
    Stats stats_;

    SDL_AudioStream* audio_ = nullptr;
    SDL_AudioDeviceID device_ = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    std::atomic<u64> audio_frames_put_{0};
    float volume_ = 0.8f;

    SDL_Texture* texture_ = nullptr;
    int tex_w_ = 0, tex_h_ = 0;
    bool tex_stacked_ = false;
    std::optional<bool> tex_left_split_;
    double clock_ = 0;
    double shown_time_ = 0;
    u64 last_ticks_ = 0;
    std::function<u64()> now_;
};

} // namespace gt4r::video
