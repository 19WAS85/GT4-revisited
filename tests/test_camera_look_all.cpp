// The right-stick look in every built-in driving view (race/drive_camera.h): opt-in only, full horizontal yaw, rear-half body hiding
// and look-back precedence. No disc data needed.
#include "test_framework.h"

#include "gt4r/race/drive_camera.h"

#include <cmath>
#include <vector>

using namespace gt4r;
namespace render = gt3r::render;

namespace {

constexpr float kPi = 3.14159265f;

race::CarState level_car() {
    race::CarState s;
    s.position = {0, 0, 0};
    s.forward = {0, 0, 1};
    s.up = {0, 1, 0};
    s.right = {-1, 0, 0};
    return s;
}

// Driver (0), chase (1), bumper (5), Spec II bonnet (6), roof (7) and interior (18); zero local angles so directions are easy to assert.
std::vector<race::CameraMount> places() {
    std::vector<race::CameraMount> m(25);
    m[0].pos = {0, 1.0f, 0.2f}, m[0].zoom = 2.0503f, m[0].flags = 5;
    m[1].pos = {0, 1.7f, 6.0f}, m[1].pitch = 8, m[1].zoom = 2.699f, m[1].flags = 2;
    m[5].pos = {0, 0.5f, -2.0f}, m[5].zoom = 2.0f, m[5].flags = 0xF;
    m[6].pos = {0, 1.1f, -0.2f}, m[6].zoom = 1.74f, m[6].flags = 0xF;
    m[7].pos = {0, 1.5f, 0.0f}, m[7].zoom = 1.8f, m[7].flags = 0xF;
    m[18].pos = {0.3f, 1.1f, -0.1f}, m[18].zoom = 1.8f, m[18].flags = 0xF;
    return m;
}

struct Axes {
    render::Vec3 right, up, ahead;
};

Axes axes(const race::ViewPose& p) {
    return {{p.view.at(0, 0), p.view.at(0, 1), p.view.at(0, 2)}, {p.view.at(1, 0), p.view.at(1, 1), p.view.at(1, 2)},
            {-p.view.at(2, 0), -p.view.at(2, 1), -p.view.at(2, 2)}};
}

bool near3(const render::Vec3& a, const render::Vec3& b) {
    return std::fabs(a.x - b.x) < 1e-4f && std::fabs(a.y - b.y) < 1e-4f && std::fabs(a.z - b.z) < 1e-4f;
}

bool same_pose(const race::ViewPose& a, const race::ViewPose& b) {
    const Axes x = axes(a), y = axes(b);
    return near3(a.eye, b.eye) && near3(x.right, y.right) && near3(x.up, y.up) && near3(x.ahead, y.ahead) &&
           std::fabs(a.fov - b.fov) < 1e-5f && a.body_hidden == b.body_hidden && a.heard_in_car == b.heard_in_car && a.on_board == b.on_board;
}

void spin(race::DriveCamera& cam, const race::CarState& car, float x, float y) {
    cam.set_stick(x, y);
    for (int i = 0; i < 120; ++i) cam.step(car, 1.0f / 60);
}

} // namespace

TEST(camera_look_all_full_turn) {
    const race::CarState car = level_car();
    const std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    struct Dir {
        float x, y, ax, az;
    };
    for (int mount : {5, 6, 7, 18}) {
        race::DriveCamera base;
        base.set_shake(false);
        base.reset(car);
        const race::ViewPose rest = base.pose(car, body, mounts, mount, false);
        for (const Dir& d : {Dir{0, 1, 0, 1}, Dir{1, 0, -1, 0}, Dir{0, -1, 0, -1}, Dir{-1, 0, 1, 0}}) {
            race::DriveCamera cam;
            cam.set_shake(false);
            cam.set_look_all(true);
            cam.reset(car);
            spin(cam, car, d.x, d.y);
            const race::ViewPose p = cam.pose(car, body, mounts, mount, false);
            const Axes a = axes(p);
            CHECK(std::fabs(a.ahead.x - d.ax) < 1e-3f && std::fabs(a.ahead.z - d.az) < 1e-3f && std::fabs(a.ahead.y) < 1e-3f);
            CHECK(near3(p.eye, rest.eye));
            CHECK(p.fov == rest.fov && p.heard_in_car == rest.heard_in_car && p.on_board == rest.on_board);
        }
    }
}

TEST(camera_look_all_off_keeps_built_in_views) {
    const race::CarState car = level_car();
    const std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    for (bool spec_ii : {false, true}) {
        for (int mount : {5, 6, 7, 18}) {
            race::DriveCamera still, turned;
            still.set_shake(false), turned.set_shake(false);
            still.set_spec_ii(spec_ii), turned.set_spec_ii(spec_ii);
            still.reset(car), turned.reset(car);
            still.set_stick(0, 0);
            turned.set_look_all(false), turned.set_stick(1, 0);
            for (int i = 0; i < 120; ++i) still.step(car, 1.0f / 60), turned.step(car, 1.0f / 60);
            CHECK(same_pose(still.pose(car, body, mounts, mount, false), turned.pose(car, body, mounts, mount, false)));
        }
    }
}

TEST(camera_look_all_body_and_look_back) {
    const race::CarState car = level_car();
    const std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    const float s60 = std::sin(60.0f * kPi / 180.0f), c60 = std::cos(60.0f * kPi / 180.0f);
    const float s120 = std::sin(120.0f * kPi / 180.0f), c120 = std::cos(120.0f * kPi / 180.0f);
    for (bool spec_ii : {false, true}) {
        for (int mount : {5, 6, 7, 18}) {
            race::DriveCamera cam;
            cam.set_shake(false);
            cam.set_look_all(true);
            cam.set_spec_ii(spec_ii);
            cam.reset(car);
            spin(cam, car, s60, c60);
            CHECK(!cam.pose(car, body, mounts, mount, false).body_hidden);
            cam.reset(car);
            spin(cam, car, s120, c120);
            CHECK(cam.pose(car, body, mounts, mount, false).body_hidden);
        }
    }
    // Option off: the analog never hides the body on the generic mounts.
    race::DriveCamera off;
    off.set_shake(false);
    off.reset(car);
    spin(off, car, 0, -1);
    CHECK(!off.pose(car, body, mounts, 6, false).body_hidden);
    // Look-back ignores the analog and keeps the legacy rules: Spec II hides 6/7/18, original keeps 6 drawn, neither hides 5.
    for (bool spec_ii : {false, true}) {
        race::DriveCamera with_stick, centered;
        with_stick.set_shake(false), centered.set_shake(false);
        with_stick.set_look_all(true), centered.set_look_all(true);
        with_stick.set_spec_ii(spec_ii), centered.set_spec_ii(spec_ii);
        with_stick.reset(car), centered.reset(car);
        spin(with_stick, car, s120, c120);
        const race::ViewPose back = with_stick.pose(car, body, mounts, 6, true);
        CHECK(same_pose(back, centered.pose(car, body, mounts, 6, true)));
        CHECK(back.body_hidden == spec_ii);
        CHECK(centered.pose(car, body, mounts, 7, true).body_hidden == spec_ii);
        CHECK(centered.pose(car, body, mounts, 18, true).body_hidden == spec_ii);
        CHECK(!centered.pose(car, body, mounts, 5, true).body_hidden);
    }
}

TEST(camera_look_all_leaves_existing_views) {
    const race::CarState car = level_car();
    const std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    for (int mount : {race::DriveCamera::kInCar, race::DriveCamera::kChase, race::DriveCamera::kHighChase}) {
        for (const auto& [sx, sy] : {std::pair{1.0f, 0.0f}, std::pair{0.0f, -1.0f}}) {
            race::DriveCamera a, b;
            a.set_shake(false), b.set_shake(false);
            a.reset(car), b.reset(car);
            a.set_look_all(false), b.set_look_all(true);
            a.set_stick(sx, sy), b.set_stick(sx, sy);
            for (int i = 0; i < 120; ++i) a.step(car, 1.0f / 60), b.step(car, 1.0f / 60);
            CHECK(same_pose(a.pose(car, body, mounts, mount, false), b.pose(car, body, mounts, mount, false)));
        }
    }
    // A car whose in-car place has its body drawn (flags bit 1): the option must not change the in-car view.
    std::vector<race::CameraMount> body_drawn = mounts;
    body_drawn[0].flags = 0xF;
    for (const auto& [sx, sy] : {std::pair{1.0f, 0.0f}, std::pair{0.0f, -1.0f}}) {
        race::DriveCamera a, b;
        a.set_shake(false), b.set_shake(false);
        a.reset(car), b.reset(car);
        a.set_look_all(false), b.set_look_all(true);
        a.set_stick(sx, sy), b.set_stick(sx, sy);
        for (int i = 0; i < 120; ++i) a.step(car, 1.0f / 60), b.step(car, 1.0f / 60);
        CHECK(same_pose(a.pose(car, body, body_drawn, race::DriveCamera::kInCar, false),
                        b.pose(car, body, body_drawn, race::DriveCamera::kInCar, false)));
    }
}

TEST(camera_look_all_car_visible_turns_without_hiding_body) {
    const race::CarState car = level_car();
    const std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    struct Dir {
        float x, y, ax, az;
    };
    for (int mount : {5, 6, 7, 18}) {
        race::DriveCamera base;
        base.set_shake(false);
        base.reset(car);
        const race::ViewPose rest = base.pose(car, body, mounts, mount, false);
        for (const Dir& d : {Dir{0, 1, 0, 1}, Dir{1, 0, -1, 0}, Dir{0, -1, 0, -1}, Dir{-1, 0, 1, 0}}) {
            race::DriveCamera cam;
            cam.set_shake(false);
            cam.set_look_all(true, true);
            cam.reset(car);
            spin(cam, car, d.x, d.y);
            const race::ViewPose p = cam.pose(car, body, mounts, mount, false);
            const Axes a = axes(p);
            CHECK(std::fabs(a.ahead.x - d.ax) < 1e-3f && std::fabs(a.ahead.z - d.az) < 1e-3f && std::fabs(a.ahead.y) < 1e-3f);
            CHECK(!p.body_hidden);
            CHECK(near3(p.eye, rest.eye));
            CHECK(p.fov == rest.fov && p.heard_in_car == rest.heard_in_car && p.on_board == rest.on_board);
        }
    }
}

TEST(camera_look_all_car_visible_keeps_flags_and_look_back) {
    const race::CarState car = level_car();
    std::vector<race::CameraMount> mounts = places();
    const render::Mat4 body;
    // A mount whose flags leave the body undrawn stays hidden in every direction.
    mounts[5].flags = 0x5;
    for (bool spec_ii : {false, true}) {
        race::DriveCamera cam;
        cam.set_shake(false);
        cam.set_look_all(true, true);
        cam.set_spec_ii(spec_ii);
        cam.reset(car);
        spin(cam, car, 0, 1);
        CHECK(cam.pose(car, body, mounts, 5, false).body_hidden);
        cam.reset(car);
        spin(cam, car, 0, -1);
        CHECK(cam.pose(car, body, mounts, 5, false).body_hidden);
    }
    mounts[5].flags = 0xF;
    // Held look-back keeps the legacy rules even with the car kept visible: Spec II hides 6/7/18, original keeps 6 drawn, neither hides 5.
    const float s120 = std::sin(120.0f * kPi / 180.0f), c120 = std::cos(120.0f * kPi / 180.0f);
    for (bool spec_ii : {false, true}) {
        race::DriveCamera with_stick, centered;
        with_stick.set_shake(false), centered.set_shake(false);
        with_stick.set_look_all(true, true), centered.set_look_all(true, true);
        with_stick.set_spec_ii(spec_ii), centered.set_spec_ii(spec_ii);
        with_stick.reset(car), centered.reset(car);
        spin(with_stick, car, s120, c120);
        const race::ViewPose back = with_stick.pose(car, body, mounts, 6, true);
        CHECK(same_pose(back, centered.pose(car, body, mounts, 6, true)));
        CHECK(back.body_hidden == spec_ii);
        CHECK(centered.pose(car, body, mounts, 7, true).body_hidden == spec_ii);
        CHECK(centered.pose(car, body, mounts, 18, true).body_hidden == spec_ii);
        CHECK(!centered.pose(car, body, mounts, 5, true).body_hidden);
    }
    // Option off: keeping the body does not turn the view on its own.
    race::DriveCamera still, off;
    still.set_shake(false), off.set_shake(false);
    still.reset(car), off.reset(car);
    still.set_stick(0, 0);
    off.set_look_all(false, true), off.set_stick(1, 0);
    for (int i = 0; i < 120; ++i) still.step(car, 1.0f / 60), off.step(car, 1.0f / 60);
    CHECK(same_pose(still.pose(car, body, mounts, 6, false), off.pose(car, body, mounts, 6, false)));
}
