#include "gt4r/formats/course/runway_build.h"

#include "gt4r/formats/course/runway.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>

namespace gt4r::course {

using gt3r::course::RoadMesh;

namespace {

constexpr double kMeanPerCluster = 30; // the deepest a tree goes: its clusters hold this many triangles or fewer on average
constexpr u32 kMaxDepth = 15;          // (the cluster count is a u16)

struct TreeNode {
    std::array<double, 3> lo, hi;
    std::vector<u32> tris;
};

// The points nearest a place, by a grid of the ground.
class Nearest {
public:
    explicit Nearest(const std::vector<std::array<float, 3>>& points) : points_(points) {
        for (u32 i = 0; i < points_.size(); ++i) {
            const s64 x = cell(points_[i][0]), z = cell(points_[i][2]);
            cells_[key(x, z)].push_back(i);
            x0_ = std::min(x0_, x), x1_ = std::max(x1_, x), z0_ = std::min(z0_, z), z1_ = std::max(z1_, z);
        }
    }
    // The index of the point nearest p (the first of equals); -1 without points.
    int find(const std::array<float, 3>& p) const {
        if (points_.empty()) return -1;
        const s64 cx = std::clamp(cell(p[0]), x0_, x1_), cz = std::clamp(cell(p[2]), z0_, z1_);
        const s64 reach = std::max({cx - x0_, x1_ - cx, cz - z0_, z1_ - cz});
        int best = -1;
        double best_d = 0;
        for (s64 r = 0; r <= reach; ++r) {
            for (s64 z = cz - r; z <= cz + r; ++z)
                for (s64 x = cx - r; x <= cx + r; ++x) {
                    if (std::max(std::llabs(x - cx), std::llabs(z - cz)) != r) continue; // (ring r only)
                    const auto it = cells_.find(key(x, z));
                    if (it == cells_.end()) continue;
                    for (u32 i : it->second) {
                        const double dx = double(points_[i][0]) - p[0], dy = double(points_[i][1]) - p[1], dz = double(points_[i][2]) - p[2];
                        const double dd = dx * dx + dy * dy + dz * dz;
                        if (best < 0 || dd < best_d || (dd == best_d && int(i) < best)) best = int(i), best_d = dd;
                    }
                }
            // Every point not yet seen lies past ring r: at least r cells away in x or z (from p's own cell).
            if (best >= 0 && double(r) * kCell >= std::sqrt(best_d) + kCell) break;
        }
        return best;
    }

private:
    static constexpr double kCell = 16; // metres
    static s64 cell(float v) { return s64(std::floor(double(v) / kCell)); }
    static u64 key(s64 x, s64 z) { return (u64(x) << 32) ^ (u64(z) & 0xFFFFFFFFu); }
    const std::vector<std::array<float, 3>>& points_;
    std::unordered_map<u64, std::vector<u32>> cells_;
    s64 x0_ = INT64_MAX, x1_ = INT64_MIN, z0_ = INT64_MAX, z1_ = INT64_MIN;
};

// Convex polygons in (x, z) overlapping, edges included (separating axes).
bool overlap(const std::vector<std::array<double, 2>>& a, const std::vector<std::array<double, 2>>& b) {
    for (const auto* p : {&a, &b}) {
        const size_t n = p->size();
        if (n < 2) continue;
        for (size_t i = 0; i < n; ++i) {
            const auto &u = (*p)[i], &v = (*p)[(i + 1) % n];
            const double ax = v[1] - u[1], az = u[0] - v[0];
            double amin = 1e300, amax = -1e300, bmin = 1e300, bmax = -1e300;
            for (const auto& q : a) amin = std::min(amin, ax * q[0] + az * q[1]), amax = std::max(amax, ax * q[0] + az * q[1]);
            for (const auto& q : b) bmin = std::min(bmin, ax * q[0] + az * q[1]), bmax = std::max(bmax, ax * q[0] + az * q[1]);
            if (amax < bmin || bmax < amin) return false;
        }
    }
    return true;
}

std::vector<std::array<double, 2>> hull(std::vector<std::array<double, 2>> pts) {
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3) return pts;
    auto cross = [](const std::array<double, 2>& o, const std::array<double, 2>& a, const std::array<double, 2>& b) {
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
    };
    std::vector<std::array<double, 2>> h(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i-- > 0;) {
        while (k >= t && cross(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    h.resize(k - 1);
    return h;
}

// The tree's leaves' cells as it splits a box (double, as rnw4_tree makes them).
std::vector<std::array<double, 6>> leaf_cells(const Bytes& tree, u32 depth, const std::array<double, 3>& min,
                                              const std::array<double, 3>& max) {
    std::vector<std::array<double, 6>> out;
    size_t node = 0;
    auto walk = [&](auto&& self, u32 d, std::array<double, 3> lo, std::array<double, 3> hi) -> void {
        if (d == 0) return out.push_back({lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]});
        const u8 b = node < tree.size() ? tree[node] : 0;
        ++node;
        const u32 axis = std::min<u32>(b >> 6, 2);
        const double s = lo[axis] + (hi[axis] - lo[axis]) * (double(b & 63) + 0.5) / 64;
        std::array<double, 3> h2 = hi, l2 = lo;
        h2[axis] = s, l2[axis] = s;
        self(self, d - 1, lo, h2);
        self(self, d - 1, l2, hi);
    };
    walk(walk, depth, min, max);
    return out;
}

// For each leaf, whether the path to it is the same in two trees of one depth.
std::vector<bool> same_paths(const Bytes& a, const Bytes& b, u32 depth) {
    std::vector<bool> out;
    size_t node = 0;
    auto walk = [&](auto&& self, u32 d, bool same) -> void {
        if (d == 0) return out.push_back(same);
        const bool here = same && node < a.size() && node < b.size() && a[node] == b[node];
        ++node;
        self(self, d - 1, here);
        self(self, d - 1, here);
    };
    walk(walk, depth, true);
    return out;
}

void put16(Bytes& d, size_t o, u32 v) { d[o] = u8(v), d[o + 1] = u8(v >> 8); }
void put32(Bytes& d, size_t o, u32 v) {
    for (size_t k = 0; k < 4; ++k) d[o + k] = u8(v >> (8 * k));
}
void putf(Bytes& d, size_t o, float f) {
    u32 v;
    std::memcpy(&v, &f, 4);
    put32(d, o, v);
}
bool same_bits(float a, float b) { return std::memcmp(&a, &b, 4) == 0; }

u16 count16(size_t n, const char* what) {
    if (n > 0xFFFF) throw FormatError(std::string("RNW4: too many ") + what + " (" + std::to_string(n) + ", at most 65,535)");
    return u16(n);
}

// The header's pointers (docs/formats/course.md "Road"): the lists, grid, checkpoints, checkpoint lookups, lamps, lamp
// numbers, gadgets, vertices, triangles, clusters, tree, wall vertices, wall lookups, pit stops, sections.
constexpr size_t kPointers[] = {0x58, 0x5C, 0x60, 0x64, 0x68, 0x6C, 0x70, 0x74, 0x78, 0x7C, 0x80, 0x84, 0x8C, 0x90, 0x9C};

} // namespace

Rnw4Tree rnw4_tree(const std::vector<std::array<float, 3>>& positions, const std::vector<std::array<u32, 3>>& triangles,
                   const std::array<float, 3>& min, const std::array<float, 3>& max) {
    Rnw4Tree out;
    const size_t nt = triangles.size();
    std::vector<std::array<double, 3>> centre(nt), lo(nt), hi(nt);
    for (size_t t = 0; t < nt; ++t)
        for (size_t a = 0; a < 3; ++a) {
            const double p = positions[triangles[t][0]][a], q = positions[triangles[t][1]][a], r = positions[triangles[t][2]][a];
            centre[t][a] = (p + q + r) / 3;
            lo[t][a] = std::min({p, q, r}), hi[t][a] = std::max({p, q, r});
        }
    std::vector<TreeNode> level(1);
    level[0].lo = {min[0], min[1], min[2]}, level[0].hi = {max[0], max[1], max[2]};
    level[0].tris.resize(nt);
    for (u32 t = 0; t < nt; ++t) level[0].tris[t] = t;
    std::vector<Bytes> bytes; // per level, left to right
    u32 depth = 0;
    for (;; ++depth) {
        size_t total = 0;
        for (const TreeNode& n : level) total += n.tris.size();
        if (depth >= kMaxDepth || (depth >= 1 && double(total) / double(level.size()) <= kMeanPerCluster)) break;
        std::vector<TreeNode> next;
        next.reserve(level.size() * 2);
        Bytes row;
        for (TreeNode& n : level) {
            u32 axis = 0, place = 0;
            if (!n.tris.empty()) {
                double ext[3];
                for (size_t a = 0; a < 3; ++a) {
                    double l = 1e300, h = -1e300;
                    for (u32 t : n.tris) l = std::min(l, lo[t][a]), h = std::max(h, hi[t][a]);
                    ext[a] = h - l;
                }
                axis = ext[2] >= ext[1] && ext[2] >= ext[0] ? 2 : ext[1] >= ext[0] ? 1 : 0;
                std::stable_sort(n.tris.begin(), n.tris.end(), [&](u32 a, u32 b) { return centre[a][axis] < centre[b][axis]; });
                const size_t k = n.tris.size();
                auto held = [&](u32 t) { return std::clamp(centre[t][axis], n.lo[axis], n.hi[axis]); };
                const double mid = (held(n.tris[(k - 1) / 2]) + held(n.tris[k / 2])) / 2, span = n.hi[axis] - n.lo[axis];
                if (span > 0) place = u32(std::clamp(std::floor((mid - n.lo[axis]) / span * 64), 0.0, 63.0));
            }
            row.push_back(u8(axis << 6 | place));
            const double s = n.lo[axis] + (n.hi[axis] - n.lo[axis]) * (double(place) + 0.5) / 64;
            TreeNode left, right;
            left.lo = right.lo = n.lo, left.hi = right.hi = n.hi;
            left.hi[axis] = s, right.lo[axis] = s;
            for (u32 t : n.tris) {
                if (lo[t][axis] < s) left.tris.push_back(t);
                if (hi[t][axis] >= s) right.tris.push_back(t);
            }
            next.push_back(std::move(left)), next.push_back(std::move(right));
        }
        bytes.push_back(std::move(row));
        level = std::move(next);
    }
    out.depth = depth;
    // Depth first, the left subtree first: node i of level d has children 2i and 2i + 1 on level d + 1.
    auto emit = [&](auto&& self, u32 d, size_t i) -> void {
        if (d == depth) return;
        out.nodes.push_back(bytes[d][i]);
        self(self, d + 1, 2 * i);
        self(self, d + 1, 2 * i + 1);
    };
    emit(emit, 0, 0);
    for (TreeNode& n : level) {
        std::vector<u16> c(n.tris.begin(), n.tris.end());
        out.clusters.push_back(std::move(c));
        out.cells.push_back({n.lo[0], n.lo[1], n.lo[2], n.hi[0], n.hi[1], n.hi[2]});
    }
    return out;
}

Bytes rnw4_build(ByteSpan d, const RoadMesh& road, Rnw4BuildReport* report, const Rnw4BuildOptions& options) {
    const Runway orig = Runway::parse(d);
    const size_t size = d.size();
    const u32 nv0 = u32(orig.vertices.size()), nt0 = u32(orig.triangles.size());
    const u32 vertex_at = rd32(d, 0x74), triangle_at = rd32(d, 0x78), tree_at = rd32(d, 0x80), cluster_at = rd32(d, 0x7C);
    const u32 lookup_at = rd32(d, 0x64);
    if (orig.tree.empty() || triangle_at != vertex_at + 0x10 * nv0 || tree_at != triangle_at + 0x0C * nt0 || cluster_at < tree_at + orig.tree.size())
        throw FormatError("RNW4: a layout of the road's tables not known (vertices, triangles, tree, clusters in a row)");
    if (road.vertices.empty() || road.triangles.empty()) throw FormatError("road layer: the road has no triangles");
    count16(road.vertices.size(), "vertices"), count16(road.triangles.size(), "triangles");

    // The vertices: positions, +0x0C, the light bytes.
    std::vector<std::array<float, 3>> pos0(nv0), pos(road.vertices.size());
    for (u32 v = 0; v < nv0; ++v) pos0[v] = {orig.vertices[v].pos.x, orig.vertices[v].pos.y, orig.vertices[v].pos.z};
    for (size_t v = 0; v < road.vertices.size(); ++v) {
        pos[v] = road.vertices[v].pos;
        const auto& l = road.vertices[v].light;
        if (l[0] > 0xFF || l[1] > 0xFF)
            throw FormatError("road layer: vertex " + std::to_string(v) + "'s light values are over 255 (" + std::to_string(l[0]) + ", " +
                              std::to_string(l[1]) + ")");
    }
    const Nearest near_vertex(pos0);
    std::vector<s16> vertex_a(road.vertices.size());
    size_t new_vertices = 0;
    for (size_t v = 0; v < road.vertices.size(); ++v) {
        if (v < nv0) {
            vertex_a[v] = orig.vertices[v].a;
            continue;
        }
        ++new_vertices;
        const int n = near_vertex.find(pos[v]);
        vertex_a[v] = n >= 0 ? orig.vertices[size_t(n)].a : s16(-1);
    }

    // The triangles: each the road's own (by its corners) or new.
    std::map<std::array<u32, 3>, std::vector<u32>> own_by_corners;
    for (u32 t = nt0; t-- > 0;) {
        std::array<u32, 3> k{orig.triangles[t].v[0], orig.triangles[t].v[1], orig.triangles[t].v[2]};
        std::sort(k.begin(), k.end());
        own_by_corners[k].push_back(t); // (last first: taken from the back)
    }
    std::vector<std::array<float, 3>> centre0(nt0);
    for (u32 t = 0; t < nt0; ++t)
        for (size_t a = 0; a < 3; ++a)
            centre0[t][a] = (pos0[orig.triangles[t].v[0]][a] + pos0[orig.triangles[t].v[1]][a] + pos0[orig.triangles[t].v[2]][a]) / 3;
    const Nearest near_triangle(centre0);
    const size_t nt = road.triangles.size();
    std::vector<int> from(nt, -1);
    std::vector<bool> same_shape(nt, false);
    std::vector<std::array<u32, 3>> corners(nt);
    size_t new_triangles = 0;
    for (size_t t = 0; t < nt; ++t) {
        const RoadMesh::Triangle& tri = road.triangles[t];
        if (tri.material > 0x1F || tri.flags > 0xFF)
            throw FormatError("road layer: the surface \"" + gt3r::course::road_surface_name(tri.material, tri.flags, gt3r::course::RoadSurfaceNames{}) +
                              "\" does not fit the road (materials 0 to 31, flags 0x1 to 0x80)");
        for (size_t k = 0; k < 3; ++k) {
            if (tri.v[k] >= road.vertices.size()) throw FormatError("road layer: a triangle's corner out of range");
            corners[t][k] = tri.v[k];
        }
        std::array<u32, 3> k = corners[t];
        std::sort(k.begin(), k.end());
        if (k[2] < nv0)
            if (auto it = own_by_corners.find(k); it != own_by_corners.end() && !it->second.empty()) {
                from[t] = int(it->second.back());
                it->second.pop_back();
                bool same = true;
                for (u32 c : corners[t])
                    for (size_t a = 0; a < 3; ++a) same = same && same_bits(pos[c][a], pos0[c][a]);
                same_shape[t] = same;
            }
        if (from[t] < 0) ++new_triangles;
    }
    size_t kept_triangles = 0;
    for (int f : from) kept_triangles += f >= 0;

    Runway::Triangle blank;
    std::vector<Runway::Triangle> tris(nt);
    for (size_t t = 0; t < nt; ++t) {
        const RoadMesh::Triangle& tri = road.triangles[t];
        int src = from[t];
        if (src < 0) {
            std::array<float, 3> c{};
            for (size_t a = 0; a < 3; ++a) c[a] = (pos[corners[t][0]][a] + pos[corners[t][1]][a] + pos[corners[t][2]][a]) / 3;
            src = near_triangle.find(c);
        }
        const Runway::Triangle& o = src >= 0 ? orig.triangles[size_t(src)] : blank;
        Runway::Triangle& n = tris[t];
        for (size_t k = 0; k < 3; ++k) n.v[k] = u16(corners[t][k]);
        n.bits = u8((o.bits & 0xE0) | tri.material), n.kind = u8(tri.flags), n.flags = o.flags;
    }

    // The bounds and the tree.
    std::array<float, 3> mn{1e30f, 1e30f, 1e30f}, mx{-1e30f, -1e30f, -1e30f};
    for (const auto& p : pos)
        for (size_t a = 0; a < 3; ++a) mn[a] = std::min(mn[a], p[a]), mx[a] = std::max(mx[a], p[a]);
    Rnw4Tree tree = rnw4_tree(pos, corners, mn, mx);
    const size_t nc = tree.clusters.size();
    count16(nc, "clusters");

    // Each cluster: the original's when its cell, its triangles and their shapes are; else made.
    const std::vector<std::array<double, 6>> cells0 =
        leaf_cells(orig.tree, orig.tree_depth, {orig.min.x, orig.min.y, orig.min.z}, {orig.max.x, orig.max.y, orig.max.z});
    const bool same_root = tree.depth == orig.tree_depth && same_bits(mn[0], orig.min.x) && same_bits(mn[1], orig.min.y) &&
                           same_bits(mn[2], orig.min.z) && same_bits(mx[0], orig.max.x) && same_bits(mx[1], orig.max.y) && same_bits(mx[2], orig.max.z);
    const std::vector<bool> path = same_root ? same_paths(tree.nodes, orig.tree, tree.depth) : std::vector<bool>(nc, false);
    std::vector<int> to_new(nt0, -1);
    for (size_t t = 0; t < nt; ++t)
        if (from[t] >= 0) to_new[size_t(from[t])] = int(t);
    auto original_list = [&](size_t c) {
        std::vector<u16> out;
        const Runway::Cluster& o = orig.clusters[c];
        for (u32 k = o.checkpoint_first; k < u32(o.checkpoint_first) + o.checkpoint_count && k < orig.checkpoint_lookup.size(); ++k)
            out.push_back(orig.checkpoint_lookup[k]);
        return out;
    };

    // The checkpoints' stretches seen from above, for the made lists.
    const size_t ncp = orig.checkpoints.size();
    std::vector<std::vector<std::array<double, 2>>> stretch(ncp);
    std::vector<std::array<double, 4>> stretch_box(ncp);
    for (size_t k = 0; k < ncp; ++k) {
        const Runway::Checkpoint &a = orig.checkpoints[k], &b = orig.checkpoints[(k + 1) % ncp];
        stretch[k] = hull({{a.left.x, a.left.z}, {a.right.x, a.right.z}, {b.right.x, b.right.z}, {b.left.x, b.left.z}});
        stretch_box[k] = {1e300, 1e300, -1e300, -1e300};
        for (const auto& p : stretch[k])
            stretch_box[k] = {std::min(stretch_box[k][0], p[0]), std::min(stretch_box[k][1], p[1]), std::max(stretch_box[k][2], p[0]),
                              std::max(stretch_box[k][3], p[1])};
    }

    std::vector<std::vector<u16>> lists(nc);
    std::vector<bool> kept(nc, false);
    size_t clusters_kept = 0;
    for (size_t c = 0; c < nc; ++c) {
        std::vector<u16>& tl = tree.clusters[c];
        if (!options.every_cluster_changed && c < orig.clusters.size() && path[c] && tl.size() == orig.clusters[c].triangles.size()) {
            bool same = true;
            std::vector<u16> mine;
            for (u16 t : tl) {
                if (from[t] < 0 || !same_shape[t]) {
                    same = false;
                    break;
                }
                mine.push_back(u16(from[t]));
            }
            std::vector<u16> theirs = orig.clusters[c].triangles;
            if (same) {
                std::sort(mine.begin(), mine.end());
                std::sort(theirs.begin(), theirs.end());
                same = mine == theirs;
            }
            if (same) {
                for (size_t k = 0; k < tl.size(); ++k) tl[k] = u16(to_new[orig.clusters[c].triangles[k]]);
                lists[c] = original_list(c);
                kept[c] = true;
                ++clusters_kept;
                continue;
            }
        }
        std::set<u16> s;
        const auto& cell = tree.cells[c];
        for (size_t o = 0; o < cells0.size() && o < orig.clusters.size(); ++o) {
            const auto& oc = cells0[o];
            if (cell[0] < oc[3] && oc[0] < cell[3] && cell[2] < oc[5] && oc[2] < cell[5])
                for (u16 k : original_list(o)) s.insert(k);
        }
        if (ncp) {
            for (u16 t : tl) {
                std::vector<std::array<double, 2>> tp;
                double x0 = 1e300, z0 = 1e300, x1 = -1e300, z1 = -1e300;
                for (u32 v : corners[t]) {
                    tp.push_back({pos[v][0], pos[v][2]});
                    x0 = std::min(x0, double(pos[v][0])), x1 = std::max(x1, double(pos[v][0]));
                    z0 = std::min(z0, double(pos[v][2])), z1 = std::max(z1, double(pos[v][2]));
                }
                for (size_t k = 0; k < ncp; ++k) {
                    const auto& b = stretch_box[k];
                    if (x1 < b[0] || b[2] < x0 || z1 < b[1] || b[3] < z0 || !overlap(stretch[k], tp)) continue;
                    s.insert(u16((k + ncp - 1) % ncp)), s.insert(u16(k)), s.insert(u16((k + 1) % ncp));
                }
            }
        }
        lists[c].assign(s.begin(), s.end());
    }

    // The checkpoint lookups.
    std::vector<u16> lookup;
    std::vector<std::pair<u16, u16>> runs(nc); // count, first
    if (clusters_kept == nc && nc == orig.clusters.size()) {
        lookup = orig.checkpoint_lookup;
        for (size_t c = 0; c < nc; ++c) runs[c] = {orig.clusters[c].checkpoint_count, orig.clusters[c].checkpoint_first};
    } else {
        for (size_t k = 0; k < ncp; ++k) lookup.push_back(u16(k));
        for (size_t c = 0; c < nc; ++c) {
            const std::vector<u16>& l = lists[c];
            if (l.empty()) continue;
            bool run = l.back() < ncp;
            for (size_t k = 1; k < l.size() && run; ++k) run = l[k] == l[k - 1] + 1;
            size_t at = run ? l[0] : lookup.size();
            if (!run) {
                const auto it = std::search(lookup.begin(), lookup.end(), l.begin(), l.end());
                at = size_t(it - lookup.begin());
                if (it == lookup.end()) lookup.insert(lookup.end(), l.begin(), l.end());
            }
            runs[c] = {count16(l.size(), "checkpoints in a cluster"), count16(at, "checkpoint lookups")};
        }
        count16(lookup.size(), "checkpoint lookups");
    }

    // The section: the original's tables in their order, those made again in their places, the pointers moved with them.
    std::vector<u32> starts;
    for (size_t p : kPointers)
        if (const u32 v = rd32(d, p); v >= 0xA0 && v <= size) starts.push_back(v);
    starts.push_back(u32(size));
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    auto end_of = [&](u32 s) { return *std::upper_bound(starts.begin(), starts.end(), s); };
    // The cluster region holds the table and the lists.
    {
        const u32 cend = end_of(cluster_at);
        for (size_t c = 0; c < orig.clusters.size(); ++c) {
            const u32 at = rd32(d, cluster_at + 0x10 * c + 8);
            if (!orig.clusters[c].triangles.empty() && (at < cluster_at || at + 2 * orig.clusters[c].triangles.size() > cend))
                throw FormatError("RNW4: a cluster's list outside the clusters' table");
        }
        if (end_of(vertex_at) != triangle_at || end_of(triangle_at) != tree_at || end_of(tree_at) != cluster_at)
            throw FormatError("RNW4: a table between the vertices, triangles, tree and clusters");
    }

    Bytes out(d.begin(), d.begin() + starts.front());
    std::map<u32, u32> moved; // an original region's start -> its start in `out`
    auto pad_to = [&](u32 next_original) {
        while ((out.size() & 15) != (next_original & 15)) out.push_back(0);
    };
    for (size_t r = 0; r + 1 < starts.size(); ++r) {
        const u32 s = starts[r], e = starts[r + 1];
        moved[s] = u32(out.size());
        if (s == lookup_at && rd16(d, 0x3E)) {
            for (u16 v : lookup) out.push_back(u8(v)), out.push_back(u8(v >> 8));
            pad_to(e);
        } else if (s == vertex_at) {
            for (size_t v = 0; v < pos.size(); ++v) {
                const size_t o = out.size();
                out.resize(o + 0x10);
                putf(out, o, pos[v][0]), putf(out, o + 4, pos[v][1]), putf(out, o + 8, pos[v][2]);
                put16(out, o + 12, u16(vertex_a[v]));
                out[o + 14] = u8(road.vertices[v].light[0]), out[o + 15] = u8(road.vertices[v].light[1]);
            }
        } else if (s == triangle_at) {
            for (const Runway::Triangle& t : tris) {
                const size_t o = out.size();
                out.resize(o + 0x0C);
                for (size_t k = 0; k < 3; ++k) put16(out, o + 2 * k, t.v[k]);
                out[o + 6] = t.bits, out[o + 7] = t.kind;
                put32(out, o + 8, t.flags);
            }
        } else if (s == tree_at) {
            out.insert(out.end(), tree.nodes.begin(), tree.nodes.end());
            pad_to(cluster_at);
        } else if (s == cluster_at) {
            const size_t table = out.size();
            out.resize(table + 0x10 * nc, 0);
            for (size_t c = 0; c < nc; ++c) {
                const size_t o = table + 0x10 * c;
                put16(out, o, count16(tree.clusters[c].size(), "triangles in a cluster"));
                put16(out, o + 2, runs[c].first), put16(out, o + 4, runs[c].second);
                put32(out, o + 8, u32(out.size()));
                for (u16 t : tree.clusters[c]) out.push_back(u8(t)), out.push_back(u8(t >> 8));
            }
            pad_to(e);
        } else {
            out.insert(out.end(), d.begin() + s, d.begin() + e);
        }
    }
    moved[u32(size)] = u32(out.size());
    auto remap = [&](u32 v) -> u32 {
        if (v < starts.front()) return v;
        if (v >= size) return u32(out.size()) + (v - u32(size));
        const u32 s = *std::prev(std::upper_bound(starts.begin(), starts.end(), v));
        return moved[s] + (v - s);
    };

    // The header: the counts, the bounds, the pointers; the pointers of the float lists and the sections.
    put32(out, 0x08, remap(rd32(d, 0x08)));
    for (size_t a = 0; a < 3; ++a) putf(out, 0x20 + 4 * a, mn[a]), putf(out, 0x2C + 4 * a, mx[a]);
    put16(out, 0x3E, u16(lookup.size()));
    put16(out, 0x46, u16(pos.size())), put16(out, 0x48, u16(nt)), put16(out, 0x4A, u16(nc)), put16(out, 0x4C, u16(tree.depth));
    for (size_t p : kPointers)
        if (const u32 v = rd32(d, p); v >= 0xA0 && v <= size) put32(out, p, remap(v));
    if (const u32 lists_at = rd32(d, 0x58); lists_at >= 0xA0)
        for (u32 i = 0; i < rd16(d, 0x38) && lists_at + 8 * i + 8 <= size; ++i) {
            const size_t o = moved[lists_at] + 8 * size_t(i) + 4;
            if (const u32 v = rd32(d, lists_at + 8 * i + 4); v >= 0xA0 && v < size) put32(out, o, remap(v));
        }
    if (const u32 sections_at = rd32(d, 0x9C); sections_at >= 0xA0)
        for (u32 i = 0; i < rd16(d, 0x54) && sections_at + 0x20 * i + 0x20 <= size; ++i)
            for (size_t w = 0x10; w < 0x20; w += 4) {
                const size_t o = sections_at + 0x20 * size_t(i) + w;
                if (const u32 v = rd32(d, o); v >= 0xA0 && v < size) put32(out, remap(u32(o)), remap(v));
            }

    if (report) {
        report->tree_as_original = tree.nodes == orig.tree && tree.depth == orig.tree_depth;
        report->clusters = nc, report->clusters_kept = clusters_kept;
        report->new_vertices = new_vertices, report->new_triangles = new_triangles;
        report->removed_triangles = nt0 - kept_triangles;
    }
    return out;
}

} // namespace gt4r::course
