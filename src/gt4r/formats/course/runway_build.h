#pragma once

// A course's road (RNW4, docs/formats/course.md "Road") made again around a road of another shape: the vertices and
// triangles a RoadMesh holds (course_glb.h's rnw4_road_mesh order: the road's own vertices first, its own triangles
// first). Everything else the road holds stays as it is (the header's values, the start grid, the checkpoints, the
// lamps, the gadgets, the walls and their lookups, the pit stops, the sections). Rebuilt from the road:
//
// - the vertices in the RoadMesh's order: a vertex of the road keeps its +0x0C (the lamp list on the night courses), a
//   new one takes the nearest original vertex's;
// - the triangles in the RoadMesh's order: a triangle of the road (the same corners) keeps +0x06 bits 5-7 and +0x08 (its
//   run of the wall lookups), a new one takes the nearest original triangle's;
// - the bounds (the vertices' own), the lookup tree and its clusters by the rule the disc's trees follow (rnw4_tree);
// - each cluster's checkpoint list: the original cluster's list when the cluster's cell, its triangles and their shapes
//   are the original's (and the triangles' order in it); else the lists of the original clusters whose cells overlap its
//   cell, and every checkpoint whose stretch to the next one overlaps one of its triangles seen from above, with the
//   stretches before and after it;
// - the checkpoint lookups: the original table when every list is the original's; else the checkpoints in order, then
//   each list that is no run of them, unless the table holds it already.

#include "gt4r/base/types.h"

#include "formats/course/road_glb.h"

#include <array>
#include <vector>

namespace gt4r::course {

// The lookup tree of a road (docs/formats/course.md "The tree"): each node splits the triangles' box along the axis
// where their bounding boxes reach furthest (z, then y, then x on a tie), at the 64th of the cell nearest below the
// middle of the triangles' centres (the mean of the two middle ones, each held inside the cell); a triangle goes to
// each side its box reaches (left: its least value below the split, right: its greatest at or above it). The tree is as
// deep as it takes for the clusters to hold 30 triangles or fewer on average (at most 15 levels).
struct Rnw4Tree {
    Bytes nodes; // depth first, the left subtree first
    u32 depth = 0;
    std::vector<std::vector<u16>> clusters; // leaves left to right: triangles, ordered by centre along the last split
    std::vector<std::array<double, 6>> cells; // each leaf's box: min x, y, z, max x, y, z
};
// `positions`: x, y, z per vertex; `triangles`: corner indices. `min`, `max`: the box the root splits.
Rnw4Tree rnw4_tree(const std::vector<std::array<float, 3>>& positions, const std::vector<std::array<u32, 3>>& triangles,
                   const std::array<float, 3>& min, const std::array<float, 3>& max);

struct Rnw4BuildReport {
    bool tree_as_original = false; // the rebuilt tree's bytes are the original's
    size_t clusters = 0;           // in the road made
    size_t clusters_kept = 0;      // whose triangles, order and checkpoint list are the original's
    size_t new_vertices = 0, new_triangles = 0, removed_triangles = 0;
};
struct Rnw4BuildOptions {
    // Every cluster taken as changed (the list rule measured on a road of its own shape).
    bool every_cluster_changed = false;
};

// The RNW4 road `original` made again around `road`. Throws FormatError when the road is malformed or holds more than
// its records allow (65,535 vertices, triangles, checkpoint lookups or triangles in a cluster).
Bytes rnw4_build(ByteSpan original, const gt3r::course::RoadMesh& road, Rnw4BuildReport* report = nullptr,
                 const Rnw4BuildOptions& options = {});

} // namespace gt4r::course
