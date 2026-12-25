#include "gt4r/settings/gt_mode.h"

#include "base/config.h"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace gt4r::settings {

namespace {
constexpr const char* kSection = "gtmode";
} // namespace

GtMode GtMode::load(const gt3r::IniDocument& config) {
    GtMode g;
    const std::string opponents = config.get(kSection, "opponents").value_or("");
    char* end = nullptr;
    const long parsed = std::strtol(opponents.c_str(), &end, 10);
    if (end != opponents.c_str() && *end == '\0')
        g.opponents = int(std::clamp<long>(parsed, kMinOpponents, kMaxOpponents));
    if (const auto t = tire_wear_setting_from_key(config.get(kSection, "tire_wear").value_or(""))) g.tire_wear = *t;
    if (const auto f = fuel_usage_setting_from_key(config.get(kSection, "fuel_usage").value_or(""))) g.fuel_usage = *f;
    return g;
}

void GtMode::save(gt3r::IniDocument& config) const {
    config.set(kSection, "opponents", std::to_string(std::clamp(opponents, kMinOpponents, kMaxOpponents)));
    config.set(kSection, "tire_wear", tire_wear_key(tire_wear));
    config.set(kSection, "fuel_usage", fuel_usage_key(fuel_usage));
}

bool is_gt_mode_race(bool quick_race, bool from_menus, std::string_view sequence) {
    return !quick_race && from_menus && (sequence == "solo_event" || sequence == "championship");
}

TireWearSetting gt_mode_tire_wear(const GtMode& settings, bool gt_mode_race, TireWearSetting own_choice) {
    return gt_mode_race ? settings.tire_wear : own_choice;
}

FuelUsageSetting gt_mode_fuel_usage(const GtMode& settings, bool gt_mode_race, FuelUsageSetting own_choice) {
    return gt_mode_race ? settings.fuel_usage : own_choice;
}

} // namespace gt4r::settings
