// Adaptive standing start grid layout on the real courses: geometry, surfaces, walls and original places. Disc data needed.
#include "test_framework.h"
#include "gt4r/disc/disc.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway_gtrw.h"
#include "gt4r/formats/db/specdb.h"
#include "gt4r/race/start_rule.h"
#include "gt4r/sim/ai/run.h"
#include "gt4r/sim/ground.h"
#include "gt4r/sim/start_grid.h"
#include <cmath>
using namespace gt4r;

namespace {
bool paved(float m) { return m == 0 || m == 1 || (m >= 7 && m <= 12); }
bool same_surface(int m, int start) { return paved(float(start)) ? paved(float(m)) : m == start; }
}

TEST(start_grid_layout_all_courses_disc) {
    Disc* disc = nullptr;
    for (Disc* d : test::reference_discs()) if (d->info().game == Game::GT4 && sim::Program::load(*d).known()) disc = d;
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    db::SpecDb db = sim::ai::open_specdb(*disc);
    gt3r::Volume* vol = &disc->volume();
    const db::Labels* labels = db.labels("COURSE");
    CHECK(labels != nullptr);
    if (!labels) return;
    for (const auto& [label, id] : labels->entries) {
        if (!vol->find("crs/" + label) || !vol->find("crs/" + label + ".ad")) continue;
        const race::CourseStart cs = race::course_start(db, label);
        if (cs.rolling) continue;
        const Bytes data = vol->read(*vol->find("crs/" + label));
        const course::CourseFile file = course::CourseFile::parse(data);
        const std::optional<course::Runway> road = course::course_road(file, data);
        if (!road || road->grid.empty()) continue;
        sim::RoadGround ground(*road);
        sim::GroundHit start_hit;
        int start_material = 0;
        bool have_start = false;
        for (const auto& p : road->grid)
            if (ground.at_place(p.pos, start_hit)) { start_material = start_hit.material; have_start = true; break; }
        if (!have_start) continue;
        const sim::StartGridResult grid = sim::build_start_grid(
            {&ground, &*road, start_material, cs.way, 32, 1.05f, 4.80f});
        CHECK(grid.places.size() >= road->grid.size() && grid.places.size() <= 32);
        for (size_t i = 0; i < road->grid.size() && i < grid.places.size(); ++i) {
            CHECK(grid.places[i].pos.x == road->grid[i].pos.x && grid.places[i].pos.y == road->grid[i].pos.y &&
                  grid.places[i].pos.z == road->grid[i].pos.z && grid.places[i].heading == road->grid[i].heading);
        }
        if (cs.way == 2) CHECK(grid.places.size() == road->grid.size());
        for (size_t i = road->grid.size(); i < grid.places.size(); ++i) {
            const course::Runway::Place& p = grid.places[i];
            sim::GroundHit h;
            CHECK(ground.at_place(p.pos, h));
            CHECK(same_surface(h.material, start_material));
            CHECK(std::fabs(h.point.y - p.pos.y) < 0.25f);
            sim::RoadGround::WallHit wall;
            CHECK(!ground.nearest_wall(p.pos, 1.05f + sim::kGridWallMargin, wall));
            float v = 0;
            CHECK(ground.distance_along(p.pos, v));
            course::Vec3 mid;
            float width = 0;
            CHECK(ground.road_middle(v, start_material, p.pos, mid, &width));
            CHECK(width >= 2.0f * (1.05f + sim::kGridWallMargin));
            float prev_v = 0;
            if (i > 0 && ground.distance_along(grid.places[i - 1].pos, prev_v) && cs.way == 1)
                CHECK(v <= prev_v + 1e-3f); // no wrap on a no-lap course
            if (i >= road->grid.size())
                for (size_t j = 0; j < i; ++j) {
                    const course::Vec3 q = grid.places[j].pos;
                    CHECK(std::hypot(p.pos.x - q.x, p.pos.z - q.z) >= 2.1f + sim::kGridLaneMargin - 0.05f);
                }
        }
    }
}

// A course whose road behind the start cannot hold 32 cars safely: the safe places stop short of the request.
TEST(start_grid_capacity_limited_course_disc) {
    Disc* disc = nullptr;
    for (Disc* d : test::reference_discs()) if (d->info().game == Game::GT4 && sim::Program::load(*d).known()) disc = d;
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const gt3r::Volume::Entry* file = disc->volume().find("crs/trialmt");
    if (!file) SKIP("no trialmt");
    const Bytes data = disc->volume().read(*file);
    const course::CourseFile parsed = course::CourseFile::parse(data);
    const auto road = course::course_road(parsed, data);
    CHECK(road.has_value());
    if (!road) return;
    sim::RoadGround ground(*road);
    sim::GroundHit start_hit;
    int material = 0;
    bool have = false;
    for (const auto& p : road->grid) if (ground.at_place(p.pos, start_hit)) { material = start_hit.material; have = true; break; }
    CHECK(have);
    if (!have) return;
    const sim::StartGridResult grid = sim::build_start_grid(
        {&ground, &*road, material, 0, 32, sim::kGridCapacityCarHalfWidth, sim::kGridCapacityCarLength});
    CHECK(grid.places.size() >= road->grid.size());
    CHECK(grid.places.size() < 32); // the road behind the start narrows before 32 places fit
}

TEST(start_grid_fit_keeps_player_and_drops_rear) {
    const int places[] = {3, 5, 0, 1, 4, 2};
    const sim::StartGridFit fit = sim::fit_start_grid(places, 4);
    CHECK((fit.entries == std::vector<size_t>{0, 2, 3, 5}));
    CHECK((fit.places == std::vector<int>{3, 0, 1, 2}));
    const int pole[] = {5, 0, 1, 2, 3, 4};
    const sim::StartGridFit far = sim::fit_start_grid(pole, 3);
    CHECK((far.entries == std::vector<size_t>{0, 1, 2}));
    CHECK((far.places == std::vector<int>{2, 0, 1}));
    CHECK(sim::fit_start_grid(pole, 6).entries.size() == 6);
    CHECK(sim::fit_start_grid(pole, 6).places == std::vector<int>({5, 0, 1, 2, 3, 4}));
    CHECK(sim::fit_start_grid(pole, 0).entries.empty());
    const int simple[] = {2, 0, 1};
    const sim::StartGridFit same = sim::fit_start_grid(simple, 3);
    CHECK((same.entries == std::vector<size_t>{0, 1, 2}));
    CHECK((same.places == std::vector<int>{2, 0, 1}));
}
