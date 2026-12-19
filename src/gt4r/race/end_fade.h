#pragma once

// The fade to black at a run's end (docs/formats/race_flow.md "The end's fade").

#include <algorithm>

namespace gt4r::race {

inline constexpr float kEndFadeSeconds = 0.5f; // race +0xCF44, set by every sequence

// How much black covers the picture `seconds` into the fade, 0 to 1. The program's level (+0xCF3C) falls evenly from 1 to 0
// and the picture is drawn at its square (0x342B28).
inline float end_fade_cover(float seconds) {
    const float level = 1 - std::clamp(seconds / kEndFadeSeconds, 0.0f, 1.0f);
    return 1 - level * level;
}

} // namespace gt4r::race
