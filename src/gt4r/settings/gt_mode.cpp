#include "gt4r/settings/gt_mode.h"

#include "base/config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <string>

namespace gt4r::settings {

namespace {
constexpr const char* kSection = "gtmode";
constexpr const char* kLapsLabels[4] = {"Default", "2x", "4x", "8x"};
constexpr const char* kLapsKeys[4] = {"default", "2x", "4x", "8x"};
constexpr int kLapsValues[4] = {1, 2, 4, 8};
} // namespace

const char* laps_multiplier_label(LapsMultiplier m) { return kLapsLabels[size_t(m)]; }

const char* laps_multiplier_key(LapsMultiplier m) { return kLapsKeys[size_t(m)]; }

std::optional<LapsMultiplier> laps_multiplier_from_key(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    if (text.empty()) return std::nullopt;
    for (size_t i = 0; i < std::size(kLapsKeys); ++i) {
        const std::string_view key = kLapsKeys[i];
        if (key.size() != text.size()) continue;
        bool equal = true;
        for (size_t j = 0; j < key.size(); ++j)
            if (std::tolower(static_cast<unsigned char>(text[j])) != key[j]) equal = false;
        if (equal) return kLapsMultiplierChoices[i];
    }
    return std::nullopt;
}

int laps_multiplier_value(LapsMultiplier m) { return kLapsValues[size_t(m)]; }

GtMode GtMode::load(const gt3r::IniDocument& config) {
    GtMode g;
    const std::string opponents = config.get(kSection, "opponents").value_or("");
    char* end = nullptr;
    const long parsed = std::strtol(opponents.c_str(), &end, 10);
    if (end != opponents.c_str() && *end == '\0')
        g.opponents = int(std::clamp<long>(parsed, kMinOpponents, kMaxOpponents));
    const std::string grid = config.get(kSection, "starting_grid").value_or("");
    char* grid_end = nullptr;
    const long grid_place = std::strtol(grid.c_str(), &grid_end, 10);
    if (grid_end != grid.c_str() && *grid_end == '\0' && grid_place > 0) g.starting_grid = int(std::clamp<long>(grid_place, 1, kMaxRaceCars));
    if (const auto l = laps_multiplier_from_key(config.get(kSection, "laps_multiplier").value_or(""))) g.laps_multiplier = *l;
    if (const auto t = tire_wear_setting_from_key(config.get(kSection, "tire_wear").value_or(""))) g.tire_wear = *t;
    if (const auto f = fuel_usage_setting_from_key(config.get(kSection, "fuel_usage").value_or(""))) g.fuel_usage = *f;
    return g;
}

void GtMode::save(gt3r::IniDocument& config) const {
    config.set(kSection, "opponents", std::to_string(std::clamp(opponents, kMinOpponents, kMaxOpponents)));
    config.set(kSection, "starting_grid", starting_grid > 0 ? std::to_string(std::clamp(starting_grid, 1, kMaxRaceCars)) : "default");
    config.set(kSection, "laps_multiplier", laps_multiplier_key(laps_multiplier));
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

int gt_mode_laps(const GtMode& settings, bool gt_mode_race, std::string_view race_code, int event_laps) {
    if (event_laps <= 0) return event_laps;
    if (!gt_mode_race || settings.laps_multiplier == LapsMultiplier::Default) return event_laps;
    if (race_code.rfind("en_", 0) == 0) return event_laps; // (the Endurance hall's races, disc or mod)
    return event_laps * laps_multiplier_value(settings.laps_multiplier);
}

int gt_mode_player_place(const GtMode& settings, bool gt_mode_race, int cars) {
    if (!gt_mode_race || cars <= 0) return -1;
    if (settings.starting_grid <= 0) return cars - 1; // Default: last
    return std::clamp(settings.starting_grid - 1, 0, cars - 1);
}

std::vector<int> grid_slots_with_player(const std::vector<int>& base, int place) {
    if (base.empty()) return {};
    const size_t n = base.size();
    const int mine = std::clamp(place, 0, int(n) - 1);
    std::vector<size_t> order;
    for (size_t i = 1; i < n; ++i) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return base[a] < base[b]; });
    std::vector<int> out(n, 0);
    out[0] = mine;
    int next = 0;
    for (size_t i : order) {
        if (next == mine) ++next;
        out[i] = next++;
    }
    return out;
}

} // namespace gt4r::settings
