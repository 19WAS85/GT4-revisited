// The GT Mode settings ([gtmode] in config.ini), which races take them and which choice a race requests; no game data needed.
#include "test_framework.h"

#include "base/config.h"
#include "gt4r/settings/gt_mode.h"

using namespace gt4r;
using namespace gt4r::settings;

TEST(gt_mode_settings_defaults_and_keys) {
    GtMode g;
    CHECK(g.opponents == 5);
    CHECK(g.starting_grid == 0);
    CHECK(g.laps_multiplier == LapsMultiplier::Default);
    CHECK(g.tire_wear == TireWearSetting::Default && g.fuel_usage == FuelUsageSetting::Default);
    gt3r::IniDocument ini;
    g.save(ini);
    CHECK(ini.get("gtmode", "opponents") == std::optional<std::string>("5"));
    CHECK(ini.get("gtmode", "starting_grid") == std::optional<std::string>("default"));
    CHECK(ini.get("gtmode", "laps_multiplier") == std::optional<std::string>("default"));
    CHECK(ini.get("gtmode", "tire_wear") == std::optional<std::string>("default"));
    CHECK(ini.get("gtmode", "fuel_usage") == std::optional<std::string>("default"));
    g.opponents = 31, g.starting_grid = 4, g.laps_multiplier = LapsMultiplier::Eight, g.tire_wear = TireWearSetting::Four, g.fuel_usage = FuelUsageSetting::Two;
    g.save(ini);
    const GtMode back = GtMode::load(ini);
    CHECK(back.opponents == 31 && back.starting_grid == 4 && back.laps_multiplier == LapsMultiplier::Eight && back.tire_wear == TireWearSetting::Four &&
          back.fuel_usage == FuelUsageSetting::Two);
    CHECK(std::string_view(laps_multiplier_label(LapsMultiplier::Default)) == "Default");
    CHECK(std::string_view(laps_multiplier_label(LapsMultiplier::Eight)) == "8x");
}

TEST(gt_mode_settings_clamp_and_fallback) {
    const auto load = [](const char* text) { return GtMode::load(gt3r::IniDocument::parse(text)); };
    CHECK(load("[gtmode]\nopponents = 3\n").opponents == 5);
    CHECK(load("[gtmode]\nopponents = 99\n").opponents == 31);
    CHECK(load("[gtmode]\nopponents = seven\n").opponents == 5);
    CHECK(load("[gtmode]\nopponents = 7x\n").opponents == 5);
    CHECK(load("[gtmode]\nopponents = 12\n").opponents == 12);
    CHECK(load("[gtmode]\nstarting_grid = 5\n").starting_grid == 5);
    CHECK(load("[gtmode]\nstarting_grid = 99\n").starting_grid == 32);
    CHECK(load("[gtmode]\nstarting_grid = 0\n").starting_grid == 0);
    CHECK(load("[gtmode]\nstarting_grid = default\n").starting_grid == 0);
    CHECK(load("[gtmode]\nstarting_grid = pole\n").starting_grid == 0);
    CHECK(load("[gtmode]\nlaps_multiplier = 2x\n").laps_multiplier == LapsMultiplier::Two);
    CHECK(load("[gtmode]\nlaps_multiplier = 4x\n").laps_multiplier == LapsMultiplier::Four);
    CHECK(load("[gtmode]\nlaps_multiplier = 8X\n").laps_multiplier == LapsMultiplier::Eight);
    CHECK(load("[gtmode]\nlaps_multiplier = 3x\n").laps_multiplier == LapsMultiplier::Default);
    CHECK(load("[gtmode]\nlaps_multiplier = 1x\n").laps_multiplier == LapsMultiplier::Default);
    CHECK(load("[gtmode]\ntire_wear = 2x\nfuel_usage = 4x\n").tire_wear == TireWearSetting::Two);
    CHECK(load("[gtmode]\ntire_wear = 2x\nfuel_usage = 4x\n").fuel_usage == FuelUsageSetting::Four);
    CHECK(load("[gtmode]\ntire_wear = 3x\nfuel_usage = off\n").tire_wear == TireWearSetting::Default);
    CHECK(load("[gtmode]\ntire_wear = 3x\nfuel_usage = off\n").fuel_usage == FuelUsageSetting::Default);
    CHECK(load("").opponents == 5 && load("").starting_grid == 0);
}

TEST(gt_mode_laps_multiplier) {
    GtMode g;
    CHECK(gt_mode_laps(g, true, "am_sunday_0001", 3) == 3); // Default keeps the event's laps
    g.laps_multiplier = LapsMultiplier::Two;
    CHECK(gt_mode_laps(g, true, "am_sunday_0001", 3) == 6);
    g.laps_multiplier = LapsMultiplier::Four;
    CHECK(gt_mode_laps(g, true, "am_sunday_0001", 3) == 12);
    g.laps_multiplier = LapsMultiplier::Eight;
    CHECK(gt_mode_laps(g, true, "am_sunday_0001", 3) == 24);
    // Championship rounds, mod events and rally races multiply like the disc's events; other races do not.
    CHECK(gt_mode_laps(g, true, "am_clubman_0501", 2) == 16);
    CHECK(gt_mode_laps(g, true, "am_x_mod_0001", 2) == 16);
    CHECK(gt_mode_laps(g, true, "rh_assisi_e_0001", 2) == 16);
    CHECK(gt_mode_laps(g, false, "am_sunday_0001", 3) == 3);
    // Endurance events (disc or mod) keep their laps, and a race without laps keeps none.
    CHECK(gt_mode_laps(g, true, "en_suzuka_1000km", 172) == 172);
    CHECK(gt_mode_laps(g, true, "en_x_mod_endurance_0001", 20) == 20);
    CHECK(gt_mode_laps(g, true, "en_x_mod_endurance_0001", 0) == 0);
    CHECK(gt_mode_laps(g, true, "ex_mod_24h_0001", 0) == 0);
}

TEST(gt_mode_starting_grid) {
    GtMode g;
    CHECK(gt_mode_player_place(g, false, 6) == -1);
    CHECK(gt_mode_player_place(g, true, 0) == -1);
    CHECK(gt_mode_player_place(g, true, 6) == 5); // Default: last
    g.starting_grid = 1;
    CHECK(gt_mode_player_place(g, true, 6) == 0);
    g.starting_grid = 3;
    CHECK(gt_mode_player_place(g, true, 6) == 2);
    g.starting_grid = 10;
    CHECK(gt_mode_player_place(g, true, 6) == 5); // clamped to the race's cars
    CHECK(gt_mode_player_place(g, true, 32) == 9);
    // Default keeps the player last; a chosen place moves the player and keeps the opponents' order.
    const std::vector<int> last{5, 0, 1, 2, 3, 4};
    CHECK(grid_slots_with_player(last, 5) == last);
    CHECK(grid_slots_with_player(last, 0) == (std::vector<int>{0, 1, 2, 3, 4, 5}));
    CHECK(grid_slots_with_player(last, 2) == (std::vector<int>{2, 0, 1, 3, 4, 5}));
    // A championship's order among the opponents is kept.
    const std::vector<int> picked{5, 2, 0, 1, 3, 4};
    CHECK(grid_slots_with_player(picked, 1) == (std::vector<int>{1, 3, 0, 2, 4, 5}));
    CHECK(grid_slots_with_player({}, 0).empty());
}

TEST(gt_mode_race_predicate) {
    CHECK(is_gt_mode_race(false, true, "solo_event"));
    CHECK(is_gt_mode_race(false, true, "championship"));
    CHECK(!is_gt_mode_race(true, true, "solo_event"));   // Quick Race's copy of the event
    CHECK(!is_gt_mode_race(true, true, "championship"));
    CHECK(!is_gt_mode_race(false, false, "solo_event")); // GT4R_RACE / scripted, no running menus
    CHECK(!is_gt_mode_race(false, true, "single_race"));
    CHECK(!is_gt_mode_race(false, true, "time_trial"));
    CHECK(!is_gt_mode_race(false, true, "license"));
    CHECK(!is_gt_mode_race(false, true, "mission"));
    CHECK(!is_gt_mode_race(false, true, "freerun"));
    CHECK(!is_gt_mode_race(false, true, "practice"));
    CHECK(!is_gt_mode_race(false, true, "photo_drive"));
    CHECK(!is_gt_mode_race(false, true, "machinetest"));
}

TEST(gt_mode_choice_wins_only_on_gt_mode_races) {
    GtMode g;
    g.tire_wear = TireWearSetting::Two, g.fuel_usage = FuelUsageSetting::Four;
    CHECK(gt_mode_tire_wear(g, true, TireWearSetting::One) == TireWearSetting::Two);
    CHECK(gt_mode_fuel_usage(g, true, FuelUsageSetting::One) == FuelUsageSetting::Four);
    CHECK(gt_mode_tire_wear(g, false, TireWearSetting::One) == TireWearSetting::One);
    CHECK(gt_mode_fuel_usage(g, false, FuelUsageSetting::One) == FuelUsageSetting::One);
    // GT Mode's Default keeps the mod event's scale through the existing resolution.
    g.tire_wear = TireWearSetting::Default, g.fuel_usage = FuelUsageSetting::Default;
    CHECK(resolve_tire_wear(gt_mode_tire_wear(g, true, TireWearSetting::Four), TireWearSetting::Two) == TireWearSetting::Two);
    CHECK(resolve_fuel_usage(gt_mode_fuel_usage(g, true, FuelUsageSetting::Four), FuelUsageSetting::One) == FuelUsageSetting::One);
    // A numeric GT Mode choice wins over the mod event's scale.
    g.tire_wear = TireWearSetting::One, g.fuel_usage = FuelUsageSetting::Two;
    CHECK(resolve_tire_wear(gt_mode_tire_wear(g, true, TireWearSetting::Default), TireWearSetting::Four) == TireWearSetting::One);
    CHECK(resolve_fuel_usage(gt_mode_fuel_usage(g, true, FuelUsageSetting::Default), FuelUsageSetting::Four) == FuelUsageSetting::Two);
}
