#pragma once

// Mod events: championships and races the mods add to Gran Turismo mode, mods/<id>/events/*.ini in GT3 Revisited's format
// (docs/PLAYING.md "Mod events"). The file layer lists the files (gt3r::Vfs::kModCarsList); gt3r::data::parse_mod_event reads
// them.
//
// What the database adds: a RACE row for each race, cloned from a base race of the disc (the file's `base` when the disc has
// it, else a default race: the Clubman Cup's, the GT All Stars', the disc's first Endurance race run over laps, or the Sunday
// Cup's) with the
// course, laps, field size, prizes, entry rules and the drivers' pace, tire wear and catch-up written over it, labelled
// `<series>_<count><round>` (`<series>_00NN` for single races, `<series>_<CC>NN` with its own `<series>_<CC>00` for a
// championship of `CC` races, as `race_util.ad` and `series_race_count` read the count from those two digits), and the race's
// pool of opponents (RACES/<35><row>, entries of ENEMY_CARS rows): the race's own lineup, else the file's [field]; a car
// label there is the car as sold (an ENEMY_CARS row of the car and its own DEFAULT_PARTS set, no settings), an ENEMY_CARS
// label that opponent of the disc, `tune:<name>` the car with the parts the [tune:<name>] section names (a DEFAULT_PARTS set
// of its own); without any, the base race's pool. The menus list the series on a league page (menu/mod_event_lists.cpp).

#include "game/data/mod_event_def.h"
#include "gt4r/formats/db/specdb.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gt4r::db {

// What a file sets in this game's RACE rows that GT3 Revisited's format has no key for (docs/formats/database.md "RACE"): the
// entry limits the event page checks (`getViolatedRegulatoin`) and each race's time limit.
//   [entry] tires = any | standard | sports | dirt | snow  (+0x4A: 0 any, 1 standard tires, 2 standard or sports, 3 dirt,
//           4 snow; without the key, each race's course's: dirt tires on a dirt course, snow tires on a snow course, as the
//           disc's rally races there ask, else any)
//           years = 1970-1979 | -1979 | 1990-       (+0x38 / +0x3A, the model years)
//           min_power = <PS>                          (+0x92, in 10 PS)
//           max_weight = <kg>                         (+0x94, in 10 kg)
//           max_length = <mm>                         (+0x95, in 100 mm)
//           country = japan | usa | uk | italy | france | germany | europe  (+0x96, 1 .. 7)
//   [raceN] time_limit = <minutes>                    (+0x18; the race then has no laps, +0x43 0, as the disc's timed races)
struct ModEventLimits {
    int tires = -1; // -1: the course's (no key)
    int year_from = 0, year_to = 0, min_power = 0, max_weight = 0, max_length = 0, country = 0;
    std::vector<int> time_limits; // by race, minutes (0 or missing: the race runs its laps)
    int time_limit(size_t race) const { return race < time_limits.size() ? time_limits[race] : 0; }
    bool any_entry() const { return tires >= 0 || year_from || year_to || min_power || max_weight || max_length || country; }
};
constexpr int kModMaxTimeLimit = 1440; // minutes: the disc's longest (its 24-hour races)
extern const char* const kModEventTires[5];     // "", "standard", "sports", "dirt", "snow"
extern const char* const kModEventCountries[8]; // "", "japan", "usa", "uk", "italy", "france", "germany", "europe"

// A file of GT3 Revisited's format with this game's own keys.
struct ModEventFile : gt3r::data::ModEventDef {
    ModEventLimits limits;
};
// The file read (GT3 Revisited's reader, then the keys above; a value it does not take is left out with a warning).
std::optional<ModEventFile> parse_mod_event_file(std::string_view text, const std::string& id, std::string* error,
                                                 std::vector<std::string>* warnings = nullptr);
// The file written: GT3 Revisited's keys, then the ones above that are set.
std::string format_mod_event_file(const ModEventFile& file);

enum class ModEventHall { Beginner, Professional, Extreme, Japanese, American, European, Endurance, Rally, Dealer };
ModEventHall mod_event_hall(const std::string& league);
// Where the event is listed, as the menus name it ("European Events"; a dealer's "One-make: Ford" with `maker`, the maker's name
// as the disc gives it, else its key).
std::string mod_event_destination(const std::string& league, const std::string& maker = {});
std::string mod_event_list(const std::string& league);
// A one-make league's dealer key, lower-case ("dealer:Ford": "ford"); "" for any other league.
std::string mod_event_dealer(const std::string& league);

struct ModEventStatus {
    std::string mod, file, series, error; // error empty: loaded
    std::vector<std::string> warnings;
    bool loaded() const { return error.empty(); }
};

struct ModEventSeries {
    std::string series, mod, title, description;
    std::string league;              // the file's league page ("r/beginner/beginner"), as written
    std::string item;                // the code the league's list gets: the championship's, else the first race's
    std::string picture, icon;       // host PNG paths (optional): flyer (640x285) and league ticket (296x132)
    std::string flyer_disc;          // stand-in disc flyer ("piece/event_flyer/am_sunday.img") for size and fallback
    std::vector<std::string> races;  // the race codes, in order
    bool championship = false;
    std::vector<int> points;         // a championship's points by place (1st first); empty: the program's
    std::vector<std::pair<std::string, int>> prize_cars; // GENERIC_CAR label, paint (-1: any): the first given for a win
};

// What a race of a mod event asks of the race itself beyond its RACE row.
struct ModRaceRules {
    int start = -1; // -1 the course's start, 0 a standing start, 1 a rolling start
    int grid = 0;   // 0 the game's grid; 1 the opponents in their pool's order from the front
    int place = 0;  // 0 the player behind the opponents; 1 on pole
};

class ModEvents {
public:
    // The series of the files the list names ("<mod id>\t<host path>" lines); `db` is read for the base races, courses and
    // ENEMY_CARS rows.
    static ModEvents build(SpecDb& db, std::string_view list);

    const std::vector<ModEventSeries>& series() const { return series_; }
    const std::vector<ModEventStatus>& statuses() const { return statuses_; }
    bool empty() const { return series_.empty(); }

    void extend(const std::string& table, Table& t) const;
    void extend(const std::string& table, Labels& l) const;
    std::optional<Bytes> race_file(u32 race_row) const;
    std::optional<ModPicture> picture(std::string_view path) const;
    // A race code's (a race's or its championship's) series and rules; none for a code not of a mod event.
    const ModEventSeries* series_of(const std::string& code) const;
    const ModRaceRules* rules(const std::string& race) const;

private:
    std::vector<ModEventSeries> series_;
    std::vector<ModEventStatus> statuses_;
    std::vector<std::pair<u32, Bytes>> rows_;
    std::vector<std::pair<u32, Bytes>> allow_rows_, enemy_rows_, parts_rows_;
    std::vector<std::pair<std::string, u32>> labels_, enemy_labels_, parts_labels_;
    std::map<u32, Bytes> pools_;
    std::map<std::string, ModRaceRules> rules_;
};

// What the Event creator (app/screen_event_creator.cpp) writes and offers.

// For Dealer append the dealer key to "dealer:".
const char* mod_event_league(ModEventHall h);
// A file name made from a title: lower-case letters, digits and '_', at most 32 ("event" for none).
std::string mod_event_id(const std::string& title);

// The tune shops' parts a tune may name, by category in the shops' order: each item ("nat_2", "tir_r3") and its stage's name.
struct ModTuneCategory {
    std::string name;                                       // "NA tuning"
    std::vector<std::pair<std::string, std::string>> items; // item, stage ("Stage 2", "Racing R3")
};
const std::vector<ModTuneCategory>& mod_tune_categories();
// Whether car `car` (a GENERIC_CAR label) has the part the item names (its CARS file lists it; tires front and rear).
bool mod_tune_item_fits(SpecDb& db, const std::string& car, const std::string& item);

// A PNG scaled to cover w x h (cropped to its shape, centered) and written as a PNG; nullopt when it is not a PNG read here.
std::optional<Bytes> mod_event_picture(ByteSpan png, int w, int h, std::string* error = nullptr);
constexpr int kModEventPictureW = 640, kModEventPictureH = 285; // the banner, as the event's page shows it
constexpr int kModEventIconW = 296, kModEventIconH = 132;       // the ticket, as the hall's page shows it

// The event as a mod of its own, a .zip the Mods page installs: <id>/mod.ini, <id>/events/<id>.ini and its pictures
// (<id>/pictures/<id>.png, <id>_icon.png) when given.
Bytes mod_event_zip(ModEventFile def, const std::string& id, const std::optional<Bytes>& picture,
                    const std::optional<Bytes>& icon);

// The events of a mod's folder (<dir>/events/*.ini) that read, by title; those that do not go to *failed ("<file>: <why>").
std::vector<ModEventFile> read_mod_event_folder(const std::string& dir, std::vector<std::string>* failed = nullptr);

} // namespace gt4r::db
