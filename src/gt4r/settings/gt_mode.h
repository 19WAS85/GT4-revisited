#pragma once

// The Gran Turismo mode settings ([gtmode] in config.ini): the Settings page changes them for the races started from the
// game's menus, and the race screen reads them when a GT Mode race starts (app/screen_race.cpp).
//
//   [gtmode]
//   opponents = 5            ; 5 .. 31: the opponents a GT Mode single race fields (a mod event with more keeps its own)
//   tire_wear = default      ; default | 1x | 2x | 4x: Default keeps the event's own rule (or a mod event's scale)
//   fuel_usage = default     ; default | 1x | 2x | 4x: Default keeps the event's own rule (or a mod event's scale)

#include "gt4r/race/fuel_usage.h"
#include "gt4r/race/tire_wear.h"

#include <string_view>

namespace gt3r {
class IniDocument;
}

namespace gt4r::settings {

struct GtMode {
    static constexpr int kMinOpponents = 5;  // the original six-car field: five opponents and the player
    static constexpr int kMaxOpponents = 31; // the engine's 32 cars
    int opponents = kMinOpponents;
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

} // namespace gt4r::settings
