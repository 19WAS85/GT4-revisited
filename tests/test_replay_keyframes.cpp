// A replay keyframe's race (app/race_world.h RaceWorld::save_state): the session and its computer drivers copied as they
// stand and put back into the race's own objects later go on exactly as the race did from there.

#include "net_machines.h"

#include <cstdio>
#include <cstring>

using namespace gt4r;
using namespace gt4r::test::net;

namespace {

// Each car's place and pose, bit for bit.
bool same_cars(std::span<const race::CarState> a, std::span<const race::CarState> b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const race::CarState &x = a[i], &y = b[i];
        if (std::memcmp(&x.position, &y.position, sizeof x.position) != 0 || std::memcmp(&x.right, &y.right, sizeof x.right) != 0 ||
            std::memcmp(&x.up, &y.up, sizeof x.up) != 0)
            return false;
    }
    return true;
}

} // namespace

TEST(replay_keyframe_session_and_field_put_back) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    World w(*disc, "tsukuba");
    if (!w.road) SKIP("no Tsukuba road on this disc");
    const std::vector<std::string> labels(6, "rx7_r_br_01");
    const std::vector<sim::Entry> e = w.entries(labels);
    const std::vector<size_t> computer{0, 1, 2, 3, 4, 5};
    std::unique_ptr<sim::Session> s = w.session(e);
    std::unique_ptr<sim::ai::Field> field = sim::ai::Field::open(*disc, "tsukuba", *s, computer);
    std::vector<race::CarInput> none(6);
    auto step = [&](u32 count) { field->step(*s, none, -1, count); };
    for (u32 k = 0; k < 30; ++k) step(30 - k);
    for (int k = 0; k < 600; ++k) step(0);

    // The keyframe: copies of the race as it stands.
    const sim::Session kept_session = *s;
    const sim::ai::Field kept_field = *field;
    const sim::Session* const session_at = s.get();
    std::printf("  a keyframe's session %zu + %zu bytes, field %zu + %zu bytes\n", sizeof(sim::Session), kept_session.heap_bytes(),
                sizeof(sim::ai::Field), kept_field.heap_bytes());

    // The race on from there: each step's cars.
    std::vector<std::vector<race::CarState>> after;
    for (int k = 0; k < 900; ++k) {
        step(0);
        after.emplace_back(s->cars().begin(), s->cars().end());
    }

    // Put back into the race's own objects (their addresses kept), then run again with the same inputs.
    *s = kept_session;
    *field = kept_field;
    CHECK(s.get() == session_at);
    int first_apart = -1;
    for (int k = 0; k < 900; ++k) {
        step(0);
        if (first_apart < 0 && !same_cars(after[size_t(k)], s->cars())) first_apart = k;
    }
    std::printf("  put back after 900 steps: first step apart %d (-1: none)\n", first_apart);
    CHECK(first_apart < 0);
}
