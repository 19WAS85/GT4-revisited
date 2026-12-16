// gt4tool movies: every movie on the disc and what its pictures show of their layout
// (the engine's LayoutSurvey, video/field_layout.h; docs/formats/menu.md "Movies").
//
//   gt4tool movies <disc> [prefix] [max-frames]
//       size, the stream's frame rate and timestamp step, sound, the stream's picture flags,
//       how many frames have a field seam or are combed, and the layout that makes.
//   gt4tool movies <disc> <prefix> <max-frames> <outdir> <frame>
//       also writes that frame of each movie as a PNG (scratch output, outside the repository).

#include "gt4r/disc/disc.h"
#include "gt4r/formats/movie_tracks.h"
#include "video/field_layout.h"
#include "formats/png_writer.h"
#include "video/movie.h"
#include "video/yuv.h"

#include <fstream>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace gt4r::tool {

int cmd_movies(Disc& disc, const std::vector<std::string>& args) {
    const std::string prefix = args.empty() ? "" : args[0];
    const u32 max_frames = args.size() > 1 ? u32(std::atoi(args[1].c_str())) : ~0u;
    const std::string outdir = args.size() > 3 ? args[2] : "";
    const u32 shot = args.size() > 3 ? u32(std::atoi(args[3].c_str())) : 0;
    gt3r::Volume& vol = disc.volume();
    int failed = 0;
    for (const gt3r::Volume::Entry& e : vol.entries()) {
        if (e.path.compare(0, prefix.size(), prefix) != 0) continue;
        if (e.path.size() < 4 || e.path.substr(e.path.size() - 4) != ".pss") continue;
        try {
            const u64 size = e.size;
            gt3r::video::Movie movie(first_sound_track_only([&vol, e](u64 off, void* out, size_t len) {
                                         vol.read_range(e, off, out, len);
                                     }, size),
                                     size);
            movie.set_audio_enabled(false);
            gt3r::video::LayoutSurvey survey;
            gt3r::video::FieldLayoutDetector detector;
            gt3r::video::Frame f;
            while (survey.frames() < max_frames && movie.next_frame(f)) {
                if (!outdir.empty() && survey.frames() == shot) {
                    std::string name = e.path.substr(e.path.rfind('/') + 1);
                    const Bytes png = gt3r::encode_png(f.width, f.height, gt3r::video::frame_to_rgba(f));
                    std::ofstream(outdir + "/" + name + ".png", std::ios::binary)
                        .write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
                }
                survey.add(f);
                detector.add(f);
            }
            const auto& info = movie.info();
            const auto& st = movie.decoder().stats();
            const u64 pics = std::max<u64>(1, st.pictures);
            static const char* const kLayouts[] = {"flat", "field-split", "woven", "progressive"};
            std::printf("%-40s %dx%d %5.2f fps step %5lld %5u frames %-6s detector %-11s seam %u/%u combed %u (first %lld) "
                        "twins %u stacked %u  prog_seq %d prog_frame %3llu%% tff %3llu%% field_pred %3llu%%  measured %s\n",
                        e.path.c_str(), info.width, info.height, info.frame_rate, (long long)survey.pts_step(),
                        survey.frames(), info.has_audio ? "sound" : "silent",
                        detector.field_split() ? "field-split" : "progressive", survey.seam_votes(),
                        survey.measured(), survey.combed(), (long long)survey.first_combed(), survey.twin_halves(), survey.stacked(),
                        int(movie.decoder().sequence().progressive),
                        (unsigned long long)(st.progressive_frames * 100 / pics),
                        (unsigned long long)(st.top_field_first * 100 / pics),
                        (unsigned long long)(st.field_prediction * 100 / pics), kLayouts[int(survey.layout())]);
        } catch (const std::exception& ex) {
            std::printf("%-40s FAILED: %s\n", e.path.c_str(), ex.what());
            ++failed;
        }
    }
    return failed ? 1 : 0;
}

} // namespace gt4r::tool
