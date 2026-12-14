// A bound clutch pedal (PadFrame::clutch, kPadClutch): the clutch request it gives (rules_input.h pad_clutch), the clutch
// state it sets (rules_drive.h brakes_and_clutch) only on a driveline whose clutch it works, and a recording that keeps it
// (the frame's +0x1F written and read again through a saved demonstration).

#include "test_framework.h"

#include "gt4r/formats/replay/demonstration.h"
#include "gt4r/sim/program.h"
#include "gt4r/sim/rules_drive.h"
#include "gt4r/sim/rules_input.h"

using namespace gt4r;
namespace rules = gt4r::sim::rules;
namespace ex = gt3r::sim::exact;

namespace {

using gt3r::ee::F;

rules::PadFrame clutch_frame(u8 pressed) {
    rules::PadFrame f;
    f.flags = rules::kPadClutch;
    f.clutch = pressed;
    return f;
}

ex::Car manual_car() {
    ex::Car c{};
    c.pedal_style = 1; // (the player's car: control 0, driver kind 0)
    return c;
}

// The clutch state after the pedal's request (`pressed` 0 .. 255) on a driveline of `d`, the clutch locked before.
u8 clutch_after(u8 pressed, const rules::DrivelineBlock& d) {
    ex::Car c = manual_car();
    c.clutch = 1;
    rules::pad_clutch(c, clutch_frame(pressed), 1, rules::clutch_pedal_works(d));
    rules::DriveExtra x;
    x.d = d;
    rules::brakes_and_clutch(c, x, rules::WheelLayout{});
    return c.clutch;
}

Disc* gt4_disc() {
    for (Disc* d : test::reference_discs())
        if (d->info().game == Game::GT4 && sim::Program::load(*d).known()) return d;
    return nullptr;
}

} // namespace

TEST(clutch_pedal_request) {
    ex::Car c = manual_car();
    rules::pad_clutch(c, clutch_frame(255), 1, true);
    CHECK(c.pedal.on == 1 && c.pedal.engage == F() && c.clutch_req == F());
    c = manual_car();
    rules::pad_clutch(c, clutch_frame(0), 1, true);
    CHECK(c.pedal.on == 1 && c.pedal.engage == F(1.0f));
    // Not the driveline's clutch, or another pedal style: the pedal is not taken.
    c = manual_car();
    rules::pad_clutch(c, clutch_frame(255), 1, false);
    CHECK(c.pedal.on == 0);
    c = manual_car();
    rules::pad_clutch(c, clutch_frame(255), 0, true);
    CHECK(c.pedal.on == 0);
}

TEST(clutch_pedal_states) {
    const rules::DrivelineBlock manual;
    CHECK(rules::clutch_pedal_works(manual));
    CHECK(clutch_after(255, manual) == 0); // pressed home: open
    CHECK(clutch_after(128, manual) == 2); // part way: slipping
    CHECK(clutch_after(0, manual) == 1);   // let out: as without the pedal (locked stays locked)
    // A stepless box, layout 7's motors and an electric car keep their own clutch.
    rules::DrivelineBlock stepless, motors, electric;
    stepless.kind = 1, motors.layout = 7, electric.x13 = 4;
    for (const rules::DrivelineBlock& d : {stepless, motors, electric}) {
        CHECK(!rules::clutch_pedal_works(d));
        CHECK(clutch_after(255, d) == 1);
    }
}

TEST(clutch_pedal_frame_bytes) {
    rules::PadFrame f = clutch_frame(0xA5);
    f.count = 6, f.buttons[4] = 3; // (a B-spec command's mail beside it)
    u8 b[32] = {};
    f.to_bytes(b);
    CHECK(b[3] == 16 && b[0x1F] == 0xA5 && b[0x14] == 3);
    const rules::PadFrame g = rules::PadFrame::from_bytes(b);
    CHECK(g.clutch == 0xA5 && (g.flags & rules::kPadClutch) && g.buttons[4] == 3);
    // Without the pedal the count is the mail's.
    rules::PadFrame h;
    h.count = 4;
    h.to_bytes(b);
    CHECK(b[3] == 4);
}

TEST(clutch_pedal_kept_in_a_saved_demonstration) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const sim::Program program = sim::Program::load(*disc);
    std::optional<replay::Demonstration> d;
    for (const std::string& n : disc->volume().list_dir("replay/license")) {
        if (const gt3r::Volume::Entry* e = disc->volume().find("replay/license/" + n)) d = replay::Demonstration::parse(disc->volume().read(*e), program);
        if (d && !d->streams.empty()) break;
    }
    CHECK(d && !d->streams.empty());
    if (!d || d->streams.empty()) return;
    // Three frames: the pedal let out, pressed part way, pressed home.
    std::vector<replay::PadRecord> frames(3);
    const u8 pressed[3] = {0, 0x80, 0xFF};
    for (size_t k = 0; k < frames.size(); ++k) {
        rules::PadFrame f = clutch_frame(pressed[k]);
        f.flags |= 2, f.throttle = 4096;
        f.to_bytes(frames[k].bytes.data());
    }
    replay::ControlStream& s = d->streams[0];
    s.frames = frames, s.last = frames.back();
    const Bytes file = d->encode(program);
    const auto e = replay::Demonstration::parse(file, program);
    CHECK(e && !e->streams.empty() && e->streams[0].frames.size() == 3);
    if (!e || e->streams.empty() || e->streams[0].frames.size() != 3) return;
    for (size_t k = 0; k < 3; ++k) {
        const rules::PadFrame f = rules::PadFrame::from_bytes(e->streams[0].frames[k].bytes.data());
        CHECK((f.flags & rules::kPadClutch) && f.clutch == pressed[k] && f.throttle == 4096);
    }
}
