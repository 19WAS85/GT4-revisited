// The movies' sound: one track of a movie that holds two (gt4r/formats/movie_tracks.h), on a
// made-up stream and on the opening of GT4R_DISC.

#include "test_framework.h"

#include "gt4r/formats/movie_tracks.h"
#include "gt4r/video/menu_movie_player.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>

#include <cmath>
#include <cstring>

using namespace gt4r;

namespace {

// A private stream 1 packet: MPEG-2 PES header with a PTS, the sound header FF A1 00 <track>, `payload`.
void put_sound_packet(Bytes& b, u8 track, size_t payload, u8 fill) {
    const size_t len = 3 + 5 + 4 + payload;
    const u8 head[] = {0, 0, 1, 0xBD, u8(len >> 8), u8(len), 0x81, 0x80, 5, 0x21, 0, 1, 0, 1, 0xFF, 0xA1, 0, track};
    b.insert(b.end(), head, head + sizeof head);
    b.insert(b.end(), payload, fill);
}

// Sample-to-sample change over level, mean of the sides: music ~0.05-0.3, noise ~1.4.
double roughness(const std::vector<s16>& pcm, u32 channels) {
    double sum = 0;
    for (u32 c = 0; c < channels; ++c) {
        double e = 0, d = 0;
        for (size_t i = c; i < pcm.size(); i += channels) {
            e += double(pcm[i]) * pcm[i];
            if (i >= channels) d += std::pow(double(pcm[i]) - pcm[i - channels], 2);
        }
        sum += e > 0 ? std::sqrt(d / e) : 0;
    }
    return sum / channels;
}

std::vector<s16> first_seconds(gt3r::video::Movie& m, double seconds) {
    const u32 rate = m.info().audio_rate, channels = m.info().audio_channels;
    std::vector<s16> pcm(size_t(seconds * rate) * channels);
    const size_t got = m.read_audio(pcm.data(), pcm.size() / channels);
    pcm.resize(got * channels);
    return pcm;
}

} // namespace

TEST(movie_sound_tracks_filtered) {
    // Track 1, track 2, track 1, a packet split over two reads.
    Bytes file;
    put_sound_packet(file, 1, 40, 0x11);
    put_sound_packet(file, 2, 40, 0x22);
    put_sound_packet(file, 1, 40, 0x33);
    put_sound_packet(file, 2, 40, 0x44);
    const size_t second = 18 + 40, fourth = 3 * second; // where the packets start
    auto read = [&file](u64 at, void* out, size_t len) { std::memcpy(out, file.data() + at, len); };
    auto filtered = first_sound_track_only(read, file.size());
    Bytes got(file.size());
    // The fourth packet's start code in one read, its header in the next.
    filtered(0, got.data(), fourth + 4);
    filtered(fourth + 4, got.data() + fourth + 4, file.size() - fourth - 4);
    CHECK(got[3] == 0xBD);              // track 1 (the first): kept
    CHECK(got[second + 3] == 0xBE);     // track 2: padding
    CHECK(got[2 * second + 3] == 0xBD); // track 1
    CHECK(got[fourth + 3] == 0xBE);     // track 2, its sound header past the read's end
    // The rest untouched.
    for (size_t i : {size_t(0), second, 2 * second, fourth}) got[i + 3] = file[i + 3];
    CHECK(got == file);
}

TEST(movie_opening_sound_one_track) {
    if (test::discs().empty()) SKIP("no disc");
    bool tried = false;
    for (const auto& disc : test::discs()) {
        gt3r::Vfs vfs(&disc->volume());
        const std::string path = "mpeg/main/opening_us.pss";
        if (!vfs.exists(path)) continue;
        tried = true;
        // The opening's two tracks, 1 and 2, are ADPCM streams of 48 kHz stereo, 200.6 s each.
        auto m = open_movie(vfs, path);
        CHECK(m->info().has_audio && m->info().audio_rate == 48000 && m->info().audio_channels == 2);
        CHECK(std::fabs(m->info().audio_seconds - 200.6) < 0.1);
        const std::vector<s16> pcm = first_seconds(*m, 10);
        CHECK(pcm.size() == 10u * 48000 * 2);
        const double rough = roughness(pcm, 2);
        // Both tracks together through the engine's own reader: noise.
        auto both = gt3r::video::open_movie(vfs, path);
        const double rough_both = roughness(first_seconds(*both, 10), 2);
        std::printf("  opening's sound, first 10 s: roughness %.3f (both tracks at once %.3f)\n", rough, rough_both);
        CHECK(rough < 0.1);
        CHECK(rough_both > 0.3);
    }
    if (!tried) SKIP("no GT4 disc");
}

TEST(movie_unweave_fields_and_deinterlace) {
    // 16x16 woven-interlaced frame: static upper half (rows 0..3 = 40, rows 4..7 = 100) and moving
    // lower half where the even field holds a bright bar (220) shifted right between fields and the
    // odd field holds it at the next position.
    auto make_woven = [](int x_even, int x_odd) {
        gt3r::video::Frame f;
        f.width = 16;
        f.height = 16;
        f.y.assign(16 * 16, 20);
        f.u.assign(8 * 8, 128);
        f.v.assign(8 * 8, 128);
        for (int r = 0; r < 8; ++r) std::fill_n(f.y.data() + size_t(r) * 16, 16, u8(r < 4 ? 40 : 100));
        for (int r = 8; r < 16; ++r) {
            const int x = (r & 1) ? x_odd : x_even;
            for (int c = x; c < x + 4 && c < 16; ++c) f.y[size_t(r) * 16 + size_t(c)] = 220;
        }
        for (int r = 0; r < 8; ++r) {
            std::fill_n(f.u.data() + size_t(r) * 8, 8, u8((r & 1) ? 150 : 100));
            std::fill_n(f.v.data() + size_t(r) * 8, 8, u8((r & 1) ? 160 : 90));
        }
        return f;
    };
    gt3r::video::Frame p, c, n, out;
    video::unweave_fields(make_woven(0, 2), p);
    video::unweave_fields(make_woven(4, 6), c);
    video::unweave_fields(make_woven(8, 10), n);

    // Unweave places even rows in the top half and odd rows in the bottom half (Y, U, V).
    CHECK(c.y[0] == 40 && c.y[2 * 16] == 100 && c.y[8 * 16] == 40 && c.y[10 * 16] == 100);
    CHECK(c.y[4 * 16 + 4] == 220 && c.y[4 * 16 + 8] == 20);   // even field bar at x=4..7
    CHECK(c.y[12 * 16 + 8] == 220 && c.y[12 * 16 + 4] == 20); // odd field bar at x=6..9
    CHECK(c.u[0] == 100 && c.u[4 * 8] == 150);
    CHECK(c.v[0] == 90 && c.v[4 * 8] == 160);

    gt3r::video::deinterlace_fields(p, c, n, out);
    CHECK(out.fields_stacked && out.width == 16 && out.height == 32);
    // Static upper half weaves both fields back sharp across the row 3/4 step edge.
    CHECK(out.y[3 * 16 + 4] == 40 && out.y[4 * 16 + 4] == 100);
    CHECK(out.y[(16 + 3) * 16 + 4] == 40 && out.y[(16 + 4) * 16 + 4] == 100);
    // Moving lower half produces two distinct temporal fields: bar at x=4..7 in field 0, x=6..9 in field 1.
    CHECK(out.y[10 * 16 + 4] == 220 && out.y[11 * 16 + 4] == 220);
    CHECK(out.y[10 * 16 + 8] == 20 && out.y[11 * 16 + 8] == 20);
    CHECK(out.y[(16 + 10) * 16 + 8] == 220 && out.y[(16 + 11) * 16 + 8] == 220);
    CHECK(out.y[(16 + 10) * 16 + 4] == 20 && out.y[(16 + 11) * 16 + 4] == 20);
}

TEST(movie_effective_frame_rate) {
    gt3r::video::MovieInfo hsr;
    hsr.width = 640;
    hsr.height = 448;
    hsr.frame_rate = 25.0;
    hsr.has_audio = false;
    // US NTSC silent 640x448 stamped 25 fps (highspeedring.pss) plays at 30000/1001 fps.
    CHECK(std::fabs(video::effective_frame_rate(hsr, "main") - 30000.0 / 1001.0) < 0.01);
    // PAL root keeps 25 fps.
    CHECK(std::fabs(video::effective_frame_rate(hsr, "main_pal") - 25.0) < 0.01);
    // Audio-bearing movies never override their stream rate.
    hsr.has_audio = true;
    CHECK(std::fabs(video::effective_frame_rate(hsr, "main") - 25.0) < 0.01);
    // Standard NTSC preview keeps 29.97 fps.
    gt3r::video::MovieInfo ntsc;
    ntsc.width = 640;
    ntsc.height = 448;
    ntsc.frame_rate = 30000.0 / 1001.0;
    CHECK(std::fabs(video::effective_frame_rate(ntsc, "main") - 30000.0 / 1001.0) < 0.01);
}

TEST(movie_menu_player_field_rate) {
    if (test::discs().empty()) SKIP("no disc");
    bool tried = false;
    SDL_Surface* surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    CHECK(renderer != nullptr);
    if (!renderer) {
        if (surface) SDL_DestroySurface(surface);
        return;
    }
    for (const auto& disc : test::discs()) {
        gt3r::Vfs vfs(&disc->volume());
        if (!vfs.exists("mpeg/main/highspeedring.pss")) continue;
        tried = true;

        struct Case {
            const char* path;
            video::FieldMode mode;
            double expect_rate;
        };
        const Case cases[] = {
            {"mpeg/main/highspeedring.pss", video::FieldMode::Stacked, 30000.0 / 1001.0},
            {"mpeg/main/grandvalley.pss", video::FieldMode::Stacked, 30000.0 / 1001.0},
            {"mpeg/main/mini.pss", video::FieldMode::Stacked, 30000.0 / 1001.0},
            {"mpeg/main/opening_us.pss", video::FieldMode::Stacked, 30000.0 / 1001.0},
            {"mpeg/main/category.pss", video::FieldMode::Woven, 30000.0 / 1001.0},
        };
        for (const Case& c : cases) {
            if (!vfs.exists(c.path)) continue;
            auto m = open_movie(vfs, c.path);
            const double rate = video::effective_frame_rate(m->info(), "main");
            CHECK(std::fabs(rate - c.expect_rate) < 0.05);

            video::MenuMoviePlayer p;
            u64 now = 1'000'000'000;
            p.set_time_source([&now] { return now; });
            p.start(std::move(m), {c.mode, false, 0.0f, rate});
            CHECK(p.field_split());
            CHECK(p.wait_for_frame(5.0));

            int first_fields = 0, second_fields = 0, frames_uploaded = 0;
            for (int k = 0; k < 30; ++k) {
                now = 1'000'000'000 + u64(std::llround((0.0005 + k / 60.0) * 1e9));
                p.wait_for_frame(2.0);
                if (p.update(renderer)) ++frames_uploaded;
                CHECK(p.texture() != nullptr);
                float tw = 0, th = 0;
                SDL_GetTextureSize(p.texture(), &tw, &th);
                CHECK(int(th) == 896);
                SDL_FRect src{}, dst{};
                p.picture_rects(SDL_FRect{0, 0, 640, 448}, src, dst);
                CHECK(int(src.h) == 448);
                if (p.second_field()) {
                    CHECK(int(src.y) == 448);
                    ++second_fields;
                } else {
                    CHECK(int(src.y) == 0);
                    ++first_fields;
                }
            }
            std::printf("  %s: %.2f fps, %d frames, %d first + %d second fields in 30 refreshes\n", c.path, p.frame_rate(), frames_uploaded,
                        first_fields, second_fields);
            CHECK(frames_uploaded >= 14);
            CHECK(first_fields >= 13 && second_fields >= 13);
        }

        // Woven category.pss: unweaving + deinterlace_fields removes interlace combing in the
        // top-left quadrant (frame 30).
        auto cat = open_movie(vfs, "mpeg/main/category.pss");
        gt3r::video::Frame prev, cur, next;
        for (int i = 0; i <= 31; ++i) {
            prev = std::move(cur);
            cur = std::move(next);
            CHECK(cat->next_frame(next));
        }
        auto quad_row_diff = [](const u8* y, int w, int y0, int y1, int x0, int x1) {
            double s = 0;
            size_t cnt = 0;
            for (int r = y0; r < y1 - 1; ++r) {
                for (int x = x0; x < x1; ++x) {
                    s += std::abs(int(y[size_t(r) * w + x]) - int(y[size_t(r + 1) * w + x]));
                    ++cnt;
                }
            }
            return s / double(cnt);
        };
        const double raw_diff = quad_row_diff(cur.y.data(), cur.width, 10, 170, 20, 210);
        gt3r::video::Frame up, uc, un, deint;
        video::unweave_fields(prev, up);
        video::unweave_fields(cur, uc);
        video::unweave_fields(next, un);
        gt3r::video::deinterlace_fields(up, uc, un, deint);
        const double deint_diff = quad_row_diff(deint.y.data(), deint.width, 10, 170, 20, 210);
        std::printf("  category.pss frame 30 top-left row diff: raw %.2f -> deinterlaced %.2f\n", raw_diff, deint_diff);
        CHECK(deint_diff < raw_diff * 0.75);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    if (!tried) SKIP("no GT4 disc");
}
