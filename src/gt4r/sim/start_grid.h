#pragma once

// Adaptive standing start grid: continues a course's original grid behind its last row on the drivable
// surface, clear of walls and other cars (docs/superpowers/specs/2026-12-25-adaptive-start-grid-design.md).

#include "gt4r/formats/course/runway.h"

#include <cstddef>
#include <span>
#include <vector>

namespace gt4r::sim {

class RoadGround;

inline constexpr float kGridWallMargin = 0.35f;
inline constexpr float kGridLaneMargin = 0.35f;
inline constexpr float kGridRowGap = 0.50f;
inline constexpr float kGridCapacityCarHalfWidth = 1.10f;
inline constexpr float kGridCapacityCarLength = 5.50f;

struct StartGridRequest {
    const RoadGround* ground = nullptr;
    const course::Runway* road = nullptr;
    int material = 0;       // start surface material
    int way = 0;            // COURSE +0x12: 0 lap, 1 no lap, 2 no distance
    int needed = 0;         // total places wanted (original + extension)
    float car_half_width = 1.0f;
    float car_length = 4.5f;
};

struct StartGridResult {
    std::vector<course::Runway::Place> places; // original grid followed by validated extension
};

StartGridResult build_start_grid(const StartGridRequest& request);

// Which entries of a standing field fit in `capacity` safe grid places, and their new places.
struct StartGridFit {
    std::vector<size_t> entries; // kept original entry indices, ascending; entry 0 (player) first
    std::vector<int> places;     // new grid place per kept entry in the same order, distinct in 0 .. entries.size()-1
};
StartGridFit fit_start_grid(std::span<const int> grid_places, int capacity);

} // namespace gt4r::sim
