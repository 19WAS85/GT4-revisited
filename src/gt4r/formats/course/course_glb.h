#pragma once

// A course file as one .glb and back (docs/formats/course.md "The course as a .glb"): every section carried as it is,
// the model sets as layers to look at, and the road's triangles as the layer "road" (the shared engine's
// formats/course/road_glb.h), whose surfaces and light values an import writes back into the road section.

#include "gt4r/base/types.h"
#include "gt4r/formats/course/course_file.h"

#include "formats/course/road_glb.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gt4r::course {

// The names of the road's surfaces (docs/formats/course.md "Road"): material 0 "tarmac", the others by number;
// flags bit 0 "pit", bit 1 "wet", bit 5 "leaves", the others "0x<bit>".
const gt3r::course::RoadSurfaceNames& gt4_road_surfaces();

// An RNW4 road's triangles: its vertices in order, each with +0x0E and +0x0F (the sun's and the sky's light on the
// road) as its two light values; its triangles in order, each with +0x06 bits 0-4 as the material and +0x07 as the
// flags, all in segment 0. Throws FormatError on a malformed road.
gt3r::course::RoadMesh rnw4_road_mesh(ByteSpan rnw4);
// The road with another RoadMesh's materials, flags and light values written into it, every other byte (+0x06 bits
// 5-7 among them) as it was. Throws FormatError when the counts differ or a value does not fit its byte (a material
// over 31, flags or a light value over 255).
Bytes rnw4_with_road_mesh(ByteSpan rnw4, const gt3r::course::RoadMesh& road);
// The road section of a course file (RNW4 in slot 55, or a Prologue course's GTRW in slot 28) with what a course
// .glb's road layer holds; as it is when the file has no road layer. When the layer's triangles are the road's own, their
// surfaces and light values are written in place; when it reshapes the road, the section is made again around the
// layer's road (runway_build.h's rnw4_build; the shared engine's gtrw_build for GTRW).
Bytes road_from_glb(ByteSpan glb, ByteSpan road);

// A course file from its sections, in the order they go into the file, behind a table of `slots` offsets (64, or a
// Prologue course's 48). Each section starts where the one before ends (the sections carry their own padding).
Bytes write_course_file(const std::vector<std::pair<int, Bytes>>& sections, int slots = kSlotCount);

struct CourseGlbOptions {
    bool models = true;   // the model sets as layers (without: only the sections and the road layer)
    bool textures = true; // the models' textures
    // The course's drivers' file (crs/<name>.ad): carried as the blob "drivers", its lines in the layout layer.
    ByteSpan drivers;
};
// The course file as a .glb: its sections in the root node "course data" ("table": the offsets table, then "slot
// <n>" in the file's order), the road layer, and with `models` a layer per model set ("scenery", "sky"...: the
// layers are for looking at; an import takes the model sets from the sections).
Bytes export_course_glb(ByteSpan course, const std::string& name, const CourseGlbOptions& opt = {});
// The course file a .glb export_course_glb wrote holds: its sections, the road section with the road layer's
// surfaces and light values, or made again around the layer's road when it reshapes it. Throws FormatError when the
// file is no course .glb.
Bytes import_course_glb(ByteSpan glb);
// The course file and its drivers' file: the .glb's "drivers" blob (else `drivers`, the file beside it), with the layout
// layer's AI lines; no drivers' file when there is neither. The road section (RNW4) with the layout layer's walls, places
// and checkpoints (runway_layout.h); a Prologue course's road (GTRW, slot 28) and lines (slot 31) by the shared engine's
// layout rules (its road_layout.h).
struct CourseGlbFiles {
    Bytes course;
    std::optional<Bytes> drivers;
};
CourseGlbFiles import_course_glb_files(ByteSpan glb, std::optional<ByteSpan> drivers = std::nullopt);

} // namespace gt4r::course
