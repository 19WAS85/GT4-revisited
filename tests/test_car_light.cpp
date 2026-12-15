// Car-light reflection highlights (race/car_light.*, 0x38F5D0) and gadget shadow light gates (0x3E4968).

#include "test_framework.h"

#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway.h"
#include "gt4r/formats/course/runway_gtrw.h"
#include "gt4r/race/car_light.h"
#include "gt4r/race/gadgets.h"
#include "race/sun_glare.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

using namespace gt4r;

namespace {

Disc* first_us_gt4_disc() {
    for (Disc* d : test::reference_discs())
        if (d->info().serial.rfind("SCUS_973.28", 0) == 0) return d;
    return nullptr;
}

float dir_len(const std::array<float, 3>& d) { return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); }

} // namespace

TEST(car_light_highlights_selection) {
    course::Runway road;
    road.vertices = {
        {{-10.0f, 0.0f, -10.0f}, 0, 255, 127},
        {{10.0f, 0.0f, -10.0f}, 0, 255, 127},
        {{0.0f, 0.0f, 10.0f}, 0, 255, 127},
    };
    road.triangles = {{{0, 1, 2}, 0, 0, 0}};
    road.lamps_per_list = 8;
    // Lamp 0 is non-point (`w = 1`, strongest); lamps 1..7 are point lamps at distances 1..7 m.
    road.lamps.push_back({0, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, false});
    for (int i = 1; i <= 7; ++i)
        road.lamps.push_back({i % 4, {0.0f, -1.0f, 0.0f}, {0.0f, float(i), 0.0f}, true});
    // Place them out of order in the triangle's list to verify strength sorting.
    road.lamp_lists = {7, 2, 0, 5, 1, 6, 3, 4};

    gt3r::race::SunParams env;
    env.has_env = true;
    for (int k = 0; k < 4; ++k) {
        env.lamps[size_t(k)].c0 = 1.0f;
        env.lamps[size_t(k)].c1 = 1.0f;
        env.lamps[size_t(k)].c2 = 0.0f;
        env.lamps[size_t(k)].cutoff = 180.0f;
        env.lamps[size_t(k)].disc_size = 1.5f + 0.5f * float(k);
        env.lamps[size_t(k)].disc_rgba = {0.8f, 0.7f, 0.6f, 1.0f};
    }

    const race::CarLight out = race::car_light(road, env, {0.0f, 0.0f, 0.0f}, 1.0f);
    CHECK(out.own && out.lamps);
    CHECK(out.lights.count == 4);
    CHECK(out.highlight_count == 6);
    for (int i = 0; i < out.highlight_count; ++i) {
        const int lamp_index = i + 1; // lamp 0 skipped (non-point); lamp 7 dropped (7th strongest)
        const float expected_w = 1.0f / (1.0f + float(lamp_index));
        const race::CarLight::Highlight& h = out.highlights[size_t(i)];
        CHECK(std::fabs(h.pos.y - float(lamp_index)) < 1e-5f);
        CHECK(std::fabs(h.alpha - std::sqrt(expected_w)) < 1e-5f);
        CHECK(std::fabs(h.size - env.lamps[size_t(lamp_index % 4)].disc_size) < 1e-5f);
        CHECK(h.type == lamp_index % 4);
    }
}

TEST(car_light_highlights_disc) {
    Disc* disc = first_us_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 US disc (GT4R_DISC)");
    gt3r::Volume& vol = disc->volume();

    for (const char* name : {"crs/route5", "crs/ss_shibuya", "crs/lasvegas"}) {
        const gt3r::Volume::Entry* e = vol.find(name);
        CHECK(e != nullptr);
        if (!e) continue;
        const Bytes data = vol.read(*e);
        const course::CourseFile file = course::CourseFile::parse(data);
        const gt3r::race::SunParams env = gt3r::race::SunParams::from_env0(file.section(data, course::kSlotEnv));
        const std::optional<course::Runway> road = course::course_road(file, data);
        CHECK(road.has_value() && !road->lamps.empty());
        if (!road) continue;

        bool tested = false;
        for (const course::Runway::Triangle& t : road->triangles) {
            if (road->vertices[t.v[0]].a < 0) continue;
            const auto& p0 = road->vertices[t.v[0]].pos;
            const auto& p1 = road->vertices[t.v[1]].pos;
            const auto& p2 = road->vertices[t.v[2]].pos;
            const gt3r::render::Vec3 at{(p0.x + p1.x + p2.x) / 3.0f, (p0.y + p1.y + p2.y) / 3.0f, (p0.z + p1.z + p2.z) / 3.0f};
            const race::CarLight l = race::car_light(*road, env, at, at.y + 0.5f);
            if (l.highlight_count <= 0) continue;
            CHECK(l.highlight_count <= 6);
            CHECK(l.highlights[0].alpha > 0.0f);
            for (int i = 0; i < l.highlight_count; ++i) {
                const race::CarLight::Highlight& h = l.highlights[size_t(i)];
                CHECK(h.type >= 0 && h.type < 4);
                CHECK(h.alpha >= 0.0f && std::isfinite(h.alpha));
                CHECK(h.size > 0.0f);
            }
            tested = true;
            break;
        }
        CHECK(tested);
    }

    // Without course lamps, no highlight discs are emitted.
    if (const gt3r::Volume::Entry* e = vol.find("crs/tsukuba")) {
        const Bytes data = vol.read(*e);
        const course::CourseFile file = course::CourseFile::parse(data);
        const gt3r::race::SunParams env = gt3r::race::SunParams::from_env0(file.section(data, course::kSlotEnv));
        const std::optional<course::Runway> road = course::course_road(file, data);
        CHECK(road.has_value() && road->lamps.empty());
        if (road && !road->checkpoints.empty()) {
            const auto& m = road->checkpoints[0].middle;
            const race::CarLight l = race::car_light(*road, env, {m.x, m.y, m.z}, m.y + 0.5f);
            CHECK(l.highlight_count == 0);
        }
    }
}

TEST(gadget_shadow_env_gates_disc) {
    Disc* disc = first_us_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 US disc (GT4R_DISC)");
    gt3r::Volume& vol = disc->volume();

    // Daytime courses with cones/boards have scene light 0 enabled (Env0 +0x10 bit 11) and non-zero direction.
    for (const char* name : {"crs/tsukuba", "crs/laguna", "crs/infineon"}) {
        const gt3r::Volume::Entry* e = vol.find(name);
        CHECK(e != nullptr);
        if (!e) continue;
        const Bytes data = vol.read(*e);
        const course::CourseFile file = course::CourseFile::parse(data);
        const gt3r::race::SunParams env = gt3r::race::SunParams::from_env0(file.section(data, course::kSlotEnv));
        CHECK((env.scene_light_mask & 1u) != 0);
        CHECK(dir_len(env.scene_light0_dir) > 1e-3f);
        CHECK(env.shadow_factor(1.0f, 1.0f) > 0.0f);
    }

    // Night courses disable scene light 0, so cone shadows must stay off even when gadgets exist.
    for (const char* name : {"crs/route5", "crs/paris_rally", "crs/lasvegas"}) {
        const gt3r::Volume::Entry* e = vol.find(name);
        CHECK(e != nullptr);
        if (!e) continue;
        const Bytes data = vol.read(*e);
        const course::CourseFile file = course::CourseFile::parse(data);
        const gt3r::race::SunParams env = gt3r::race::SunParams::from_env0(file.section(data, course::kSlotEnv));
        CHECK((env.scene_light_mask & 1u) == 0);
    }
}
