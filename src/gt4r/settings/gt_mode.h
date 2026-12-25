#pragma once

// The Gran Turismo mode settings ([gtmode] in config.ini): the Settings page changes them for the races started from the
// game's menus, and the race screen reads them when a GT Mode race starts (app/screen_race.cpp).
//
//   [gtmode]
//   opponents = 5            ; 5 .. 31: the opponents a GT Mode single race fields (5 shows as Default; a mod event with more keeps its own)
//   laps_multiplier = default ; default | 2x | 4x | 8x: multiplies a GT Mode event race's laps; endurance events keep theirs
//   tire_wear = default      ; default | 1x | 2x | 4x: Default keeps the event's own rule (or a mod event's scale)
//   fuel_usage = default     ; default | 1x | 2x | 4x: Default keeps the event's own rule (or a mod event's scale)

#include "gt4r/base/types.h"
#include "gt4r/race/fuel_usage.h"
#include "gt4r/race/tire_wear.h"

#include <optional>
#include <string_view>

namespace gt3r {
class IniDocument;
}

namespace gt4r::settings {

enum class LapsMultiplier : u8 { Default, Two, Four, Eight };

// The choices in display and key order.
constexpr LapsMultiplier kLapsMultiplierChoices[4] = {LapsMultiplier::Default, LapsMultiplier::Two, LapsMultiplier::Four,
                                                      LapsMultiplier::Eight};

// The player-facing label ("Default", "2x", "4x", "8x").
const char* laps_multiplier_label(LapsMultiplier m);
// The stored key ("default", "2x", "4x", "8x").
const char* laps_multiplier_key(LapsMultiplier m);
// By a stored key, trimmed and case-insensitive; none for anything else.
std::optional<LapsMultiplier> laps_multiplier_from_key(std::string_view text);
// The factor: 1 for Default, 2, 4, 8 for the others.
int laps_multiplier_value(LapsMultiplier m);

struct GtMode {
    static constexpr int kMinOpponents = 5;  // the original six-car field: five opponents and the player
    static constexpr int kMaxOpponents = 31; // the engine's 32 cars
    int opponents = kMinOpponents;
    LapsMultiplier laps_multiplier = LapsMultiplier::Default;
    TireWearSetting tire_wear = TireWearSetting::Default;
    FuelUsageSetting fuel_usage = FuelUsageSetting::Default;

    static GtMode load(const gt3r::IniDocument& config);
    void save(gt3r::IniDocument& config) const;
};

// Whether a race is one of Gran Turismo mode's event races started from the game's menus: its single events and
// championships, never Quick Race's copy of them, Arcade, the tests, free runs or practice.
bool is_gt_mode_race(bool quick_race, bool from_menus, std::string_view sequence);

// The choice a race requests before a mod event's own scale applies: the GT Mode setting on a GT Mode race, else the
// race's own choice (Quick Race's).
TireWearSetting gt_mode_tire_wear(const GtMode& settings, bool gt_mode_race, TireWearSetting own_choice);
FuelUsageSetting gt_mode_fuel_usage(const GtMode& settings, bool gt_mode_race, FuelUsageSetting own_choice);

// The laps a GT Mode race runs: `event_laps` times the setting on a GT Mode race whose event runs laps; an endurance event
// (the "en_" hall codes of the disc and mods) or a race without laps (event_laps 0, such as a time limit's) keeps
// `event_laps`. Any other race is unchanged.
int gt_mode_laps(const GtMode& settings, bool gt_mode_race, std::string_view race_code, int event_laps);

} // namespace gt4r::settings
