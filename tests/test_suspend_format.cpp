// The suspend checkpoint's format core (docs/formats/suspend.md): the GT4ESNAP codec's round-trips and rejections,
// the GT4SUSP1 container's assembly and strict parse, and — with the disc — a live race's capture encoded, parsed and
// installed into a copy, going on bit for bit as the race it left (the same equality test_replay_keyframes proves for
// the value copy).

#include "net_machines.h"

#include "gt4r/race/suspend_checkpoint.h"
#include "gt4r/sim/suspend_snapshot.h"

#include <cstring>

using namespace gt4r;
using namespace gt4r::test::net;

namespace {

race::CarState synthetic_published_state(size_t car) {
    race::CarState v;
    const float at = float(car) * 0.25f;
    v.position = {1.25f + at, -2.5f - at, 3.75f + at};
    v.right = {0.5f + at, 0.25f, -0.75f};
    v.up = {0.125f, 0.875f + at, 0.375f};
    v.forward = {-0.5f, 0.25f + at, 0.625f};
    v.velocity = {4.5f + at, -1.5f, 22.5f + at};
    v.speed = 31.5f + at, v.engine_rpm = 6123.0f + at;
    v.gear = 4;
    v.clutch_closed = true;
    v.throttle = 0.75f, v.brake = 0.25f, v.steer = -0.5f;
    v.brake_lamps = true, v.reverse_lamps = true;
    for (size_t k = 0; k < 4; ++k) {
        race::WheelState& w = v.wheels[k];
        const float q = float(k) * 0.5f + at;
        w.center = {2.0f + q, 0.4f + q, -3.0f - q};
        w.steer = 0.1f + q, w.spin = 1.1f + q, w.spin_rate = 20.0f + q, w.travel = 0.03f + q;
        w.slip = 0.2f + q * 0.01f, w.slip_angle = 0.02f + q, w.slip_ratio = 0.03f + q;
        w.slip_speed = 0.7f + q, w.brake_heat = 100.0f + q;
        w.on_ground = true;
        w.ground = -0.4f + q;
        w.ground_given = true;
        w.surface = u8(3 + k), w.material = u8(5 + k);
        w.smoke = 0.4f + q * 0.01f;
    }
    for (size_t k = 0; k < 4; ++k) v.flaps[k] = 0.2f + float(k) + at, v.speed_parts[k] = 0.6f + float(k) + at;
    v.course_v = 123.5f + at;
    v.lap = 2 + int(car);
    v.contact = 0.5f;
    v.contact_kind = 2;
    v.contact_car = 1;
    v.wall_hit = 0.6f, v.car_hit = 0.7f;
    v.landed = true;
    v.body_placed = true;
    v.ground_drop = 0.108f;
    v.jolt = true;
    v.jolt_forward = -0.2f, v.jolt_side = 0.3f;
    v.nod_given = true;
    v.nod = 0.04f;
    v.accel_side = 2.5f, v.accel_up = -3.5f;
    v.rolling = true;
    return v;
}

sim::suspend::RaceSnapshot synthetic_snapshot() {
    sim::suspend::RaceSnapshot s;
    s.global.steps = 1234, s.global.run_steps = 1300;
    s.global.countdown = 0, s.global.holding = 0;
    s.global.random_state = 0x874D50, s.global.rng_r = 42;
    s.global.gt4_rules = 1, s.global.crossings_set = 1;
    s.global.aid_lap_length_bits = 0x44998877;
    s.cars.resize(2);
    for (size_t i = 0; i < 2; ++i) {
        sim::suspend::CarSnapshot& c = s.cars[i];
        c.car.heading = gt3r::ee::F(1.5f);
        c.car.pedal = {};
        c.x.feel.view.jolt = 7;
        c.x.feel.pad = {3, 4};
        c.x.force.out = 0x80;
        c.checkpoint = 100 + int(i);
        c.has_v = 1, c.last_v = 22.5f;
        c.wheel_options = {1, 1};
        c.block.base = 0x01000000;
        c.block.bytes[0x10] = u8(0x40 + i);
        c.body.car = int(i);
        c.body.cx = gt3r::ee::F(10.0f);
        c.mail.pit = {1, 0, 0, 0};
        c.start_counter = u32(i);
        c.equipment.bytes[0] = 9;
        c.published = synthetic_published_state(i);
    }
    s.flow.cars.resize(2);
    s.flow.cars[0].counter = 1, s.flow.cars[1].counter = 1;
    s.flow.cars[0].best_lap_ms = 61234;
    s.flow.order = {0, 1};
    s.flow.clock_running = 1;
    s.world.pace_kmh = {80.0f, 80.0f};
    return s;
}

// Every byte the codec wrote, compared whole: the round-trip is the exact inverse.
void check_roundtrip(const sim::suspend::RaceSnapshot& s) {
    const u64 tick = 1234;
    const u64 hash = sim::suspend::snapshot_hash(s);
    const Bytes encoded = sim::suspend::encode_snapshot(s, tick, hash, 0);
    sim::suspend::SnapshotPackage parsed = sim::suspend::parse_snapshot(ByteSpan(encoded.data(), encoded.size()));
    CHECK(parsed.checkpoint_tick == tick);
    CHECK(parsed.race_hash == hash);
    CHECK(parsed.car_count == s.cars.size());
    // The hash is over the canonical sections: a parsed snapshot hashes the same only if every byte survived.
    CHECK(sim::suspend::snapshot_hash(parsed.state) == hash);
    const Bytes again = sim::suspend::encode_snapshot(parsed.state, tick, hash, 0);
    CHECK(again == encoded);
}

} // namespace

TEST(suspend_snapshot_roundtrip) {
    const sim::suspend::RaceSnapshot s = synthetic_snapshot();
    check_roundtrip(s);
    sim::suspend::RaceSnapshot changed = s;
    changed.cars[0].published.course_v += 1.0f;
    CHECK(sim::suspend::snapshot_hash(changed) != sim::suspend::snapshot_hash(s));
}

TEST(suspend_snapshot_rejects_corruption) {
    const sim::suspend::RaceSnapshot s = synthetic_snapshot();
    const u64 hash = sim::suspend::snapshot_hash(s);
    Bytes encoded = sim::suspend::encode_snapshot(s, 1234, hash, 0);
    // A flipped bit in the framing (schema, counts, a section's tag/schema/reserved/length) never parses. The tick
    // and hash fields of the header are data — the container's cross-checks (GCTX against GSNP) and the restore's
    // reconstruction hash catch their corruption; corruption
    // inside the opaque payload is the container CRC's, and the race hash's at restore — the codec's strictness is
    // structural.
    for (size_t at : {size_t(8), size_t(12), size_t(32), size_t(40), size_t(44), size_t(48), size_t(52)}) {
        bool threw = false;
        Bytes copy = encoded;
        copy[at] ^= 0xFF;
        try {
            sim::suspend::parse_snapshot(ByteSpan(copy.data(), copy.size()));
        } catch (const gt3r::FormatError&) {
            threw = true;
        }
        CHECK(threw);
    }
    // Truncation is never a valid snapshot.
    for (size_t n : {size_t(0), size_t(8), size_t(20), encoded.size() / 2, encoded.size() - 1}) {
        bool cut = false;
        try {
            sim::suspend::parse_snapshot(ByteSpan(encoded.data(), n));
        } catch (const gt3r::FormatError&) {
            cut = true;
        }
        CHECK(cut);
    }
    // A foreign magic is not a snapshot.
    Bytes alien = encoded;
    alien[0] = 'X';
    bool magic = false;
    try {
        sim::suspend::parse_snapshot(ByteSpan(alien.data(), alien.size()));
    } catch (const gt3r::FormatError&) {
        magic = true;
    }
    CHECK(magic);
}

TEST(suspend_launch_shell_roundtrip) {
    sim::suspend::LaunchShell shell;
    shell.sequence = "championship";
    shell.course = "tsukuba";
    shell.car = "rx7_r_br_01";
    shell.entries = {"rx7_r_br_01", "skyline_cp_02"};
    shell.entry_paints = {3, -1};
    shell.grid_slots = {1, 0};
    shell.player_slot = 1;
    shell.laps = 5;
    shell.bspec_book[7] = 42;
    shell.career_linked = 1;
    shell.base_career_sha256[0] = 0xAB;
    const Bytes encoded = sim::suspend::encode_launch_shell(shell);
    const sim::suspend::LaunchShell parsed = sim::suspend::parse_launch_shell(ByteSpan(encoded.data(), encoded.size()));
    CHECK(parsed.sequence == shell.sequence);
    CHECK(parsed.course == shell.course);
    CHECK(parsed.entries == shell.entries);
    CHECK(parsed.entry_paints == shell.entry_paints);
    CHECK(parsed.grid_slots == shell.grid_slots);
    CHECK(parsed.player_slot == shell.player_slot);
    CHECK(parsed.laps == shell.laps);
    CHECK(parsed.bspec_book[7] == 42);
    CHECK(parsed.career_linked == 1);
    CHECK(parsed.base_career_sha256[0] == 0xAB);
    CHECK(sim::suspend::encode_launch_shell(parsed) == encoded);
}

TEST(suspend_checkpoint_container) {
    const sim::suspend::RaceSnapshot s = synthetic_snapshot();
    race::suspend::WriteMetadata meta;
    meta.step_count = 1234;
    meta.run_id = "test-run-1";
    meta.display = "Tsukuba - lap 2";
    meta.launch.sequence = "single_race";
    meta.launch.course = "tsukuba";
    meta.launch.entries = {"a", "b"};
    const Bytes record(200, 0x5A);
    const Bytes file = race::suspend::write_checkpoint(s, 1234, ByteSpan(record.data(), record.size()), meta, 3,
                                                       gt3r::sim::exact::suspend::Compression::Zstd);
    race::suspend::Checkpoint parsed = race::suspend::parse_checkpoint(ByteSpan(file.data(), file.size()));
    CHECK(parsed.run_id == "test-run-1");
    CHECK(parsed.display == "Tsukuba - lap 2");
    CHECK(parsed.record == record);
    CHECK(parsed.context.checkpoint_hash == sim::suspend::snapshot_hash(s));
    CHECK(parsed.snapshot.car_count == 2);
    CHECK(parsed.launch.course == "tsukuba");
    // Corruption anywhere in the compressed payload is caught by the container's integrity checks.
    bool threw = false;
    Bytes bad = file;
    bad[bad.size() / 2] ^= 0x40;
    try {
        race::suspend::parse_checkpoint(ByteSpan(bad.data(), bad.size()));
    } catch (const gt3r::FormatError&) {
        threw = true;
    }
    CHECK(threw);
    // The probe reads the small chunks of a sound file.
    const gt3r::race::suspend::CheckpointProbe probe = race::suspend::probe_checkpoint(ByteSpan(file.data(), file.size()));
    CHECK(probe.state == gt3r::race::suspend::CheckpointFileState::StructurallyValid);
    CHECK(probe.context.has_value());
    CHECK(probe.context->checkpoint_hash == sim::suspend::snapshot_hash(s));
}

// The live equality: a race captured, encoded, parsed and installed into its own copy goes on exactly as the race did.
TEST(suspend_live_capture_install) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    World w(*disc, "tsukuba");
    if (!w.road) SKIP("no Tsukuba road on this disc");
    const std::vector<std::string> labels(6, "rx7_r_br_01");
    const std::vector<sim::Entry> e = w.entries(labels);
    const std::vector<size_t> computer{0, 1, 2, 3, 4, 5};
    std::unique_ptr<sim::Session> s = w.session(e);
    std::unique_ptr<sim::ai::Field> field = sim::ai::Field::open(*disc, "tsukuba", *s, computer);
    race::FlowSetup setup;
    setup.start = race::StartType::None, setup.laps = 2, setup.lap_length = w.road->length;
    race::RaceFlow flow(setup, s->cars());
    std::vector<race::CarInput> none(6);
    auto step = [&]() {
        field->step(*s, none);
        flow.step(s->cars());
    };
    for (u32 k = 0; k < 30; ++k) {
        field->step(*s, none, -1, 30 - k);
        flow.step(s->cars());
    }
    for (int k = 0; k < 300; ++k) step();

    // Capture, encode, parse: the snapshot's hash survives the codec exactly.
    const sim::suspend::RaceSnapshot snap = sim::suspend::capture_snapshot(*s, field.get(), nullptr, flow);
    const u64 hash = sim::suspend::snapshot_hash(snap);
    const Bytes encoded = sim::suspend::encode_snapshot(snap, 330, hash, 0);
    sim::suspend::SnapshotPackage parsed = sim::suspend::parse_snapshot(ByteSpan(encoded.data(), encoded.size()));
    CHECK(sim::suspend::snapshot_hash(parsed.state) == hash);

    // The replay keyframe's own proof shape: run on from here and remember where the race went, put the snapshot
    // back into the race's own objects, run again — the same road bit for bit.
    for (int k = 0; k < 900; ++k) step();
    std::vector<race::CarState> went(s->cars().begin(), s->cars().end());
    const sim::suspend::RaceSnapshot reference = sim::suspend::capture_snapshot(*s, field.get(), nullptr, flow);

    install_snapshot(*s, field.get(), nullptr, flow, parsed.state);
    // The whole deterministic state is back: a capture now hashes as the checkpoint's snapshot did.
    CHECK(sim::suspend::snapshot_hash(sim::suspend::capture_snapshot(*s, field.get(), nullptr, flow)) == hash);
    for (int k = 0; k < 900; ++k) step();
    for (size_t i = 0; i < 6; ++i) {
        const race::CarState& x = went[i];
        const race::CarState& y = s->cars()[i];
        CHECK(std::memcmp(&x.position, &y.position, sizeof x.position) == 0);
        CHECK(std::memcmp(&x.right, &y.right, sizeof x.right) == 0);
        CHECK(std::memcmp(&x.up, &y.up, sizeof x.up) == 0);
    }
    // The re-captured hash after the run is the uninterrupted race's: every deterministic byte installed.
    const sim::suspend::RaceSnapshot again = sim::suspend::capture_snapshot(*s, field.get(), nullptr, flow);
    CHECK(sim::suspend::snapshot_hash(again) == sim::suspend::snapshot_hash(reference));
}
