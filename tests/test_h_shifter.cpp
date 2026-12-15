#include "test_framework.h"

#include "gt4r/input/race_input.h"

using namespace gt4r::input;

TEST(h_pattern_gate_steps_one_gear_per_shift) {
    HShifter h;
    RaceInput in;
    in.gear_gates = 1u << 4;
    CHECK(h.apply(in, 1, 6, false).frame.shift == 1);
    CHECK(h.apply(in, 2, 6, false).frame.shift == 0);
    CHECK(h.apply(in, 2, 6, false).frame.shift == 1);
    CHECK(h.apply(in, 3, 6, false).frame.shift == 0);
    CHECK(h.apply(in, 3, 6, false).frame.shift == 1);
    CHECK(h.apply(in, 4, 6, false).frame.shift == 0);
    CHECK(h.apply(in, 4, 6, false).frame.shift == 0);
}

TEST(h_pattern_caps_gate_and_holds_reverse_to_gate) {
    HShifter h;
    RaceInput in;
    in.gear_gates = 1u << 7;
    CHECK(h.apply(in, 1, 4, false).frame.shift == 1);
    CHECK(h.apply(in, 4, 4, false).frame.shift == 0);

    h.reset();
    in = {};
    in.gear_gates = 1;
    in.frame.flags = 2;
    in.frame.throttle = 2048;
    const auto back = h.apply(in, 2, 6, false).frame;
    CHECK(back.throttle == 0 && back.back == 2048);
    CHECK((back.flags & 2) == 0 && (back.flags & 8) != 0);
}

TEST(h_pattern_is_disabled_for_automatic_gearboxes) {
    HShifter h;
    RaceInput in;
    in.gear_gates = 1u << 3;
    CHECK(h.apply(in, 1, 6, true).frame.shift == 0);
}

TEST(h_pattern_reverse_keeps_a_button_throttle_a_button) {
    HShifter h;
    RaceInput in;
    in.gear_gates = 1;
    in.frame.throttle = 1; // (a button: the throttle's analog flag clear)
    const auto back = h.apply(in, 1, 6, false).frame;
    CHECK(back.throttle == 0 && back.back == 1);
    CHECK((back.flags & (2 | 8)) == 0);
}
