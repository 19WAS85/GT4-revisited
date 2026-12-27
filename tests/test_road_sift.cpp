// The road triangles left out of the program's arithmetic (src/gt4r/sim/road_sift.h): never one that the program's side
// tests keep, and the road query answers the same bits with them as with every triangle tested.

#include "test_framework.h"

#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway_gtrw.h"
#include "gt4r/sim/ground.h"
#include "gt4r/sim/road_sift.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <random>
#include <string>
#include <vector>

using namespace gt4r;
using gt3r::ee::F;

namespace {

using Corners = std::vector<std::array<F, 3>>;

Corners corners_of(const course::Runway& r) {
    Corners c;
    for (const course::Runway::Vertex& v : r.vertices) c.push_back({F(v.pos.x), F(v.pos.y), F(v.pos.z)});
    return c;
}

// The three side tests of the program's triangle test (0x3E5FD8), as RoadGround has them.
bool sides_keep(const Corners& c, const course::Runway::Triangle& t, const F a[3], const F d[3]) {
    F p[3][3];
    for (size_t i = 0; i < 3; ++i)
        for (size_t k = 0; k < 3; ++k) p[i][k] = c[t.v[i]][k] - a[k];
    const auto cross = [](F o[3], const F x[3], const F y[3]) {
        o[0] = (x[1] * y[2]) - (x[2] * y[1]), o[1] = (x[2] * y[0]) - (x[0] * y[2]), o[2] = (x[0] * y[1]) - (x[1] * y[0]);
    };
    const auto dot = [](const F x[3], const F y[3]) { return ((x[0] * y[0]) + (x[1] * y[1])) + (x[2] * y[2]); };
    const F zero;
    F n[3];
    cross(n, d, p[0]);
    if (zero < dot(p[1], n) || dot(p[2], n) < zero) return false;
    cross(n, p[1], p[2]);
    return !(zero < dot(d, n));
}

// Every road of the discs of GT4R_DISC, in either format.
template <typename Body>
void each_road(Body body) {
    for (const auto& disc : test::discs())
        for (const gt3r::Volume::Entry& e : disc->volume().entries()) {
            if (e.path.compare(0, 4, "crs/") != 0 || e.path.find('.') != std::string::npos) continue;
            const Bytes data = disc->volume().read(e);
            if (!course::CourseFile::looks_like_course(data)) continue;
            const std::optional<course::Runway> r = course::course_road(course::CourseFile::parse(data), data);
            if (r && !r->triangles.empty()) body(e.path, *r);
        }
}

// The road with a place too far away for any triangle to be left out: every one is tested.
course::Runway all_tested(course::Runway r) {
    r.vertices.push_back({{1e6f, 0, 0}, 0, 0, 0});
    return r;
}

bool same(const sim::GroundHit& a, const sim::GroundHit& b) {
    const auto f = [](float x, float y) { return std::bit_cast<u32>(x) == std::bit_cast<u32>(y); };
    return f(a.point.x, b.point.x) && f(a.point.y, b.point.y) && f(a.point.z, b.point.z) && a.material == b.material && a.flags == b.flags &&
           f(a.attr_a, b.attr_a) && f(a.attr_b, b.attr_b) && f(a.normal.x, b.normal.x) && f(a.normal.y, b.normal.y) &&
           f(a.normal.z, b.normal.z) && f(a.plane_d, b.plane_d) && a.triangle == b.triangle && a.cluster == b.cluster;
}

} // namespace

// Made-up triangles of every size and shape around lines upright and leaning, on roads from 100 m to the largest told: fans
// whose corners stand almost in one line with the line's start, where the program's rounding keeps triangles it does not
// pass through.
TEST(road_sift_keeps_what_the_program_keeps) {
    std::mt19937 rng(20040); // (the engine's own numbers are the same on every platform; the distributions' are not)
    const auto unit = [&] { return float(rng() >> 8) * 0x1p-24f; };
    const auto span = [&](float lo, float hi) { return lo + (hi - lo) * unit(); };
    const auto power = [&](float lo, float hi) { return std::exp2(span(lo, hi)); };
    size_t left_out = 0, wrong = 0, kept_beside = 0, tested = 0;
    for (int round = 0; round < 400; ++round) {
        const float size = power(6, 15.9f), tall = power(0, std::min(9.0f, std::log2(size)));
        const float ax = span(-size, size), az = span(-size, size), ay = span(0, tall);
        course::Runway r;
        r.max.y = tall;
        const auto corner = [&](float x, float z) {
            r.vertices.push_back({{std::clamp(x, -size, size), span(0, tall), std::clamp(z, -size, size)}, 0, 0, 0});
        };
        for (int i = 0; i < 600; ++i) {
            const u16 b = u16(r.vertices.size());
            const float turn = span(0, 6.2831853f), cx = std::cos(turn), cz = std::sin(turn);
            const float from = power(-6, 9), across = (i & 1) ? power(-24, 0) : power(-3, 5);
            for (int j = 0; j < 3; ++j) {
                // Odd: in one line with the start but for a sliver's width; even: any triangle that far away.
                const float along = from + ((i & 1) ? power(-4, 7) : span(-across, across));
                const float off = span(-across, across) * ((i & 1) ? along : 1.0f);
                corner(ax + cx * along - cz * off, az + cz * along + cx * off);
            }
            r.triangles.push_back({{b, u16(b + 1), u16(b + 2)}, 0, 0, 0});
        }
        const Corners c = corners_of(r);
        const sim::RoadSift sift(r);
        for (int i = 0; i < 24; ++i) {
            // The road's own upright lines, the parts of one cut by the tree (a few last places aside), and leaning ones.
            const float drop = -power(-12, std::log2(tall) + 1), lean = i % 3 == 0 ? 0.0f : i % 3 == 1 ? size * 0x1p-23f * span(0, 8) : -drop * power(-14, -3);
            const float way = span(0, 6.2831853f);
            const F a[3] = {F(ax), F(ay), F(az)}, d[3] = {F(lean * std::cos(way)), F(drop), F(lean * std::sin(way))};
            const sim::RoadSift::Line line = sift.line(a, d);
            for (size_t t = 0; t < r.triangles.size(); ++t) {
                const bool out = sift.misses(line, t), keep = sides_keep(c, r.triangles[t], a, d);
                ++tested, left_out += out, wrong += out && keep;
                if (!keep) continue;
                float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
                for (u16 v : r.triangles[t].v) {
                    const course::Vec3& p = r.vertices[v].pos;
                    x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), z0 = std::min(z0, p.z), z1 = std::max(z1, p.z);
                }
                kept_beside += i % 3 == 0 && (x0 > ax || x1 < ax || z0 > az || z1 < az);
            }
        }
    }
    CHECK(wrong == 0);
    CHECK(left_out * 10 > tested);  // (the test is not empty: triangles are left out)
    CHECK(kept_beside > 100);       // (and the program does keep triangles beside an upright line, which must stay)
    if (wrong || left_out * 10 <= tested || kept_beside <= 100)
        std::printf("  %zu tested, %zu left out, %zu of them wrongly, %zu kept beside the line\n", tested, left_out, wrong, kept_beside);
}

// What is not certain is left to the program: a start off the road, a line that is not upright, a road too large.
TEST(road_sift_tells_nothing_uncertain) {
    course::Runway r;
    r.max.y = 10;
    for (const course::Vec3& p : {course::Vec3{10, 0, 10}, course::Vec3{20, 0, 10}, course::Vec3{10, 0, 20}, course::Vec3{100, 0, 100}})
        r.vertices.push_back({p, 0, 0, 0});
    r.triangles.push_back({{0, 1, 2}, 0, 0, 0});
    r.triangles.push_back({{0, 1, 1}, 0, 0, 0}); // (no area)
    r.triangles.push_back({{0, 1, 9}, 0, 0, 0}); // (a corner that is not there)
    const auto told = [](const course::Runway& road, size_t t, std::array<float, 3> a, std::array<float, 3> d) {
        const F fa[3] = {F(a[0]), F(a[1]), F(a[2])}, fd[3] = {F(d[0]), F(d[1]), F(d[2])};
        const sim::RoadSift sift(road);
        return sift.misses(sift.line(fa, fd), t);
    };
    CHECK(told(r, 0, {0, 5, 0}, {0, -5, 0}));
    CHECK(!told(r, 0, {12, 5, 12}, {0, -5, 0}));     // under the start
    CHECK(!told(r, 0, {19, 5, 19}, {0, -5, 0}));     // inside its outline's box
    CHECK(!told(r, 0, {10, 5, 0}, {0, 0, 0}));       // no line
    CHECK(!told(r, 0, {0, 5, 0}, {4, -5, 4}));       // leaning
    CHECK(!told(r, 0, {0, 11, 0}, {0, -5, 0}) && !told(r, 0, {0, -1, 0}, {0, -5, 0})); // above and below the road
    CHECK(!told(r, 0, {-101, 5, 0}, {0, -5, 0}));    // beyond its places
    const float nan = std::bit_cast<float>(0x7FC00000u), inf = std::bit_cast<float>(0x7F800000u);
    for (const float x : {nan, inf, -inf}) {
        CHECK(!told(r, 0, {x, 5, 0}, {0, -5, 0}) && !told(r, 0, {0, x, 0}, {0, -5, 0}) && !told(r, 0, {0, 5, x}, {0, -5, 0}));
        CHECK(!told(r, 0, {0, 5, 0}, {x, -5, 0}) && !told(r, 0, {0, 5, 0}, {0, x, 0}));
        course::Runway odd = r;
        odd.vertices[3].pos.x = x;
        CHECK(!told(odd, 0, {0, 5, 0}, {0, -5, 0}));
    }
    CHECK(!told(r, 1, {0, 5, 0}, {0, -5, 0}) && !told(r, 2, {0, 5, 0}, {0, -5, 0}));
    CHECK(!told(all_tested(r), 0, {0, 5, 0}, {0, -5, 0}));
}

// Every road of the discs: the query's whole answer is the same bits with every triangle tested, over places anywhere on
// the road's ground, at corners, on edges and a last place to either side of them; and most of a cluster's triangles are
// left out.
TEST(disc_road_sift_same_answers) {
    if (test::discs().empty()) SKIP("needs a disc (GT4R_DISC)");
    std::mt19937 rng(97328);
    const auto unit = [&] { return float(rng() >> 8) * 0x1p-24f; };
    size_t roads = 0, asked = 0, met = 0, different = 0, listed = 0, left_out = 0;
    each_road([&](const std::string& path, const course::Runway& r) {
        ++roads;
        const course::Runway full = all_tested(r);
        const sim::RoadGround quick(r), plain(full);
        const sim::RoadSift sift(r);
        const size_t before = different;
        for (int i = 0; i < 1200; ++i) {
            const course::Runway::Triangle& t = r.triangles[rng() % r.triangles.size()];
            const course::Vec3 &v0 = r.vertices[t.v[0]].pos, &v1 = r.vertices[t.v[1]].pos, &v2 = r.vertices[t.v[2]].pos;
            const float s = unit(), q = (1 - s) * unit();
            course::Vec3 p{v0.x + (v1.x - v0.x) * s, 0, v0.z + (v1.z - v0.z) * s}; // on an edge
            if (i % 4 == 0) p = {r.min.x + (r.max.x - r.min.x) * unit(), 0, r.min.z + (r.max.z - r.min.z) * unit()};
            if (i % 4 == 1) p = {v0.x + (v1.x - v0.x) * s + (v2.x - v0.x) * q, 0, v0.z + (v1.z - v0.z) * s + (v2.z - v0.z) * q};
            if (i % 4 == 2) p = v0;
            if (i % 8 > 4) p.x = std::nextafter(p.x, i & 8 ? -1e9f : 1e9f), p.z = std::nextafter(p.z, i & 16 ? -1e9f : 1e9f);
            p.y = i % 3 == 0 ? r.max.y + 1000.0f : i % 3 == 1 ? v0.y + 5.0f : v0.y + unit() * 0.5f;
            sim::GroundHit a, b;
            const bool on = quick.cast_down(p, a), on_plain = plain.cast_down(p, b);
            ++asked, met += on_plain, different += on != on_plain || !same(a, b);
            if (!on || a.cluster < 0) continue;
            const F from[3] = {F(p.x), F(std::min(p.y, r.max.y)), F(p.z)}, down[3] = {F(), F(r.min.y) - from[1], F()};
            const sim::RoadSift::Line line = sift.line(from, down);
            for (u16 k : r.clusters[size_t(a.cluster)].triangles) ++listed, left_out += sift.misses(line, k);
        }
        if (different != before) std::printf("  %s: %zu answers differ\n", path.c_str(), different - before);
    });
    CHECK(roads > 40 && met * 2 > asked);
    CHECK(different == 0);
    CHECK(left_out * 10 > listed * 7);
    std::printf("  %zu roads, %zu places (%zu on the road), %zu of %zu triangles left out\n", roads, asked, met, left_out, listed);
}
