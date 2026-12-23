#pragma once

// The race's first picture and the end of a replay (docs/formats/race_flow.md).

#include <algorithm>

namespace gt4r::race {

// The preceding picture is black when a race starts. Its weight falls evenly, drawn at its square.
inline constexpr float kRaceDissolveSeconds = 0.5f;
inline float start_cover(float elapsed, float seconds = kRaceDissolveSeconds) {
    const float left = std::clamp(1 - elapsed / seconds, 0.0f, 1.0f);
    return left * left;
}

// The last second of a recording, or half a second from Start. The replay keeps moving under the fade.
inline float replay_end_cover(float seconds_left) {
    const float level = std::clamp(seconds_left, 0.0f, 1.0f);
    return 1 - level * level * level;
}

class ReplayExit {
public:
    void begin() { left_ = kSeconds; }
    bool active() const { return left_ >= 0; }
    float cover() const { return active() ? replay_end_cover(float(left_ / kSeconds)) : 0; }

    // Leave on the update after showing black, even when the last frame took a long time.
    bool advance(double dt) {
        if (!active()) return false;
        if (left_ <= 1e-9) {
            left_ = -1;
            return true;
        }
        left_ = std::max(0.0, left_ - dt);
        return false;
    }

private:
    static constexpr double kSeconds = 0.5;
    double left_ = -1;
};

} // namespace gt4r::race
