// The movies' sound: one track of a movie that holds two (gt4r/formats/movie_tracks.h), on a
// made-up stream and on the opening of GT4R_DISC.

#include "test_framework.h"

#include "gt4r/formats/movie_tracks.h"
#include "gt4r/menu/faces_movie.h"
#include "video/movie_player.h"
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

// The rate a movie face shows pictures at: the program's one picture every second refresh of the
// TV picture, NTSC's or PAL's, whatever the stream says.
TEST(movie_face_frame_rate) {
    CHECK(std::fabs(menu::movie_frame_rate("main") - 30000.0 / 1001.0) < 1e-9);
    CHECK(std::fabs(menu::movie_frame_rate("prologue") - 30000.0 / 1001.0) < 1e-9);
    CHECK(std::fabs(menu::movie_frame_rate("main_pal") - 25.0) < 1e-9);
}

// Menu movies through the engine's player as the faces play them: two fields a frame from the
// first picture (the letterboxed course films and the opening, whose middle rows are flat, too),
// one picture every second refresh at 60 Hz (High Speed Ring's stream says 25 fps), and the
// category page's woven quadrants without combing.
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
        using gt3r::video::FieldLayout;
        struct Case {
            const char* path;
            FieldLayout layout;
        };
        const Case cases[] = {
            {"mpeg/main/highspeedring.pss", FieldLayout::Stacked}, {"mpeg/main/grandvalley.pss", FieldLayout::Stacked},
            {"mpeg/main/mini.pss", FieldLayout::Stacked},         {"mpeg/main/opening_us.pss", FieldLayout::Stacked},
            {"mpeg/main/category.pss", FieldLayout::Woven},
        };
        const double rate = menu::movie_frame_rate("main");
        for (const Case& c : cases) {
            if (!vfs.exists(c.path)) continue;
            gt3r::video::MoviePlayer p;
            u64 now = 1'000'000'000;
            p.set_time_source([&now] { return now; });
            p.set_field_layout(c.layout);
            p.set_frame_rate(rate);
            p.start(open_movie(vfs, c.path), 0.0f);
            CHECK(p.field_split());
            CHECK(p.wait_for_frame(5.0));
            int first_fields = 0, second_fields = 0, uploaded = 0, off = 0;
            for (int k = 0; k < 30; ++k) {
                now = 1'000'000'000 + u64(std::llround((0.0005 + k / 60.0) * 1e9));
                p.wait_for_frame(2.0);
                if (p.update(renderer)) ++uploaded;
                float tw = 0, th = 0;
                SDL_GetTextureSize(p.texture(), &tw, &th);
                SDL_FRect src{}, dst{};
                p.picture_rects(SDL_FRect{0, 0, 640, 448}, src, dst);
                off += int(th) != 896 || int(src.h) != 448 || int(src.y) != (p.second_field() ? 448 : 0);
                (p.second_field() ? second_fields : first_fields)++;
            }
            std::printf("  %s: %.2f fps (stream %.2f), %d pictures, %d first + %d second fields in 30 refreshes\n", c.path,
                        p.frame_rate(), p.info().frame_rate, uploaded, first_fields, second_fields);
            CHECK(off == 0 && uploaded >= 14 && first_fields >= 14 && second_fields >= 14);
        }

        // The category page's quadrants are woven: taken apart and deinterlaced, the rows of the top-left
        // quadrant (frame 30) alternate far less than the frame's own.
        auto cat = open_movie(vfs, "mpeg/main/category.pss");
        gt3r::video::Frame prev, cur, next;
        for (int i = 0; i <= 31; ++i) {
            prev = std::move(cur);
            cur = std::move(next);
            CHECK(cat->next_frame(next));
        }
        gt3r::video::Frame up, uc, un, out;
        gt3r::video::unweave_fields(prev, up);
        gt3r::video::unweave_fields(cur, uc);
        gt3r::video::unweave_fields(next, un);
        gt3r::video::deinterlace_fields(up, uc, un, out);
        gt3r::video::Frame quad = out;
        quad.height = cur.height; // the first field's picture
        const double raw = gt3r::video::weave_ratio(cur, 10, 170), fixed = gt3r::video::weave_ratio(quad, 10, 170);
        std::printf("  category.pss frame 30, top rows: weave ratio %.2f as stored, %.2f deinterlaced\n", raw, fixed);
        CHECK(raw > gt3r::video::LayoutSurvey::kWeaveThreshold && fixed < 1.0);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    if (!tried) SKIP("no GT4 disc");
}
