#include "gt4r/formats/db/event_paints.h"

#include "base/config.h"
#include "game/data/mod_events.h"
#include "race/custom_paints.h"

#include <algorithm>
#include <set>

namespace gt4r::db {
namespace {

constexpr u32 kFirstHandle = 0x80000000u;

std::string paint_id(const gt3r::race::CustomPaint& p) {
    if (!p.id.empty()) return p.id;
    if (p.file.empty() || p.mod.empty()) return {};
    // A computed color can be a single file instead of a folder.
    return p.mod + "/" + p.file.substr(p.file.find_last_of("/\\") + 1);
}

template<class F>
void each_lineup(EventDefinition& d, F visit) {
    visit("field", d.field);
    if (!d.championship)
        for (size_t i = 0; i < d.races.size(); ++i) visit("race" + std::to_string(i + 1), d.races[i].opponents);
}

// Each race's scale under `key` ([raceN]); a value not a choice warns and stays Default.
template <class Setting>
std::vector<Setting> read_scales(const gt3r::IniDocument& ini, size_t races, const char* key,
                                 std::optional<Setting> (*from_key)(std::string_view), std::vector<std::string>* warnings) {
    std::vector<Setting> out(races, Setting::Default);
    for (size_t k = 0; k < races; ++k) {
        const std::string section = "race" + std::to_string(k + 1);
        const std::optional<std::string> value = ini.get(section, key);
        if (!value || gt3r::trim(*value).empty()) continue;
        if (const std::optional<Setting> setting = from_key(*value)) out[k] = *setting;
        else if (warnings) warnings->push_back("[" + section + "] " + key + ": default, 1x, 2x or 4x, not '" + *value + "'");
    }
    return out;
}

template <class Setting>
void write_scales(gt3r::IniDocument& ini, const std::vector<Setting>& scales, const char* key, const char* (*key_of)(Setting)) {
    for (size_t k = 0; k < scales.size(); ++k)
        if (const std::string section = "race" + std::to_string(k + 1); scales[k] != Setting::Default && ini.find(section))
            ini.set(section, key, key_of(scales[k]));
}

} // namespace

void EventDefinition::erase_race(size_t race) {
    if (race < races.size()) races.erase(races.begin() + long(race));
    if (race < tire_wear.size()) tire_wear.erase(tire_wear.begin() + long(race));
    if (race < fuel_usage.size()) fuel_usage.erase(fuel_usage.begin() + long(race));
}

int EventPaint::pick() const {
    const auto all = gt3r::race::custom_paints();
    const std::string key = gt3r::to_lower(car);
    int n = all->disc_count(key);
    for (const auto& p : all->of(key)) {
        if (p.listed() && !id.empty() && paint_id(p) == id) return n;
        ++n;
    }
    return -1;
}

std::optional<EventPaint> installed_event_paint(const std::string& car, int pick) {
    if (pick < 0) return std::nullopt;
    const auto all = gt3r::race::custom_paints();
    const auto* p = all->at(gt3r::to_lower(car), pick);
    if (!p || !p->listed()) return std::nullopt;
    const std::string id = paint_id(*p);
    if (id.empty()) return std::nullopt;
    return EventPaint{car, id, p->finish};
}

u32 EventDefinition::remember(EventPaint ref) {
    auto i = std::find(liveries.begin(), liveries.end(), ref);
    if (i != liveries.end()) return kFirstHandle + u32(i - liveries.begin());
    liveries.push_back(std::move(ref));
    return kFirstHandle + u32(liveries.size() - 1);
}

u32 EventDefinition::select_paint(const std::string& car, int pick) {
    if (auto ref = installed_event_paint(car, pick)) return remember(std::move(*ref));
    return u32(pick);
}

const EventPaint* EventDefinition::paint(u32 color) const {
    return color >= kFirstHandle && color - kFirstHandle < liveries.size() ? &liveries[color - kFirstHandle] : nullptr;
}

int EventDefinition::pick(u32 color) const {
    if (const auto* ref = paint(color)) {
        const int index = ref->pick();
        return index < 0 ? ref->finish : index;
    }
    return color == 0xFFFFFFFFu ? -1 : int(color);
}

std::optional<EventDefinition> parse_event(std::string_view text, const std::string& id, std::string* error, std::vector<std::string>* warnings) {
    auto base = gt3r::data::parse_mod_event(text, id, error, warnings);
    if (!base) return std::nullopt;
    EventDefinition d(std::move(*base));
    auto ini = gt3r::IniDocument::parse(text);
    ini.drop_value_comments();
    // The shared creator limits new events to ten rounds. GT Mode's disc
    // championships can be longer, so read the remaining rows the same way.
    while (d.races.size() >= size_t(d.kMaxRaces) && d.races.size() < 99) {
        const auto* next = ini.find("race" + std::to_string(d.races.size() + 1));
        if (!next) break;
        gt3r::IniDocument single;
        single.get_or_add("race1").entries = next->entries;
        auto extra = gt3r::data::parse_mod_event(single.serialize(), id, error, warnings);
        if (!extra) return std::nullopt;
        d.limits.time_limits.resize(d.races.size(), 0);
        d.limits.time_limits.push_back(extra->limits.time_limit(0));
        d.races.push_back(std::move(extra->races.front()));
    }
    std::string bad;
    std::set<std::string> seen;
    each_lineup(d, [&](const std::string& section, auto& entries) {
        for (size_t i = 0; i < entries.size(); ++i) {
            auto& c = entries[i];
            const std::string key = section + "." + std::to_string(i + 1);
            const auto value = ini.get("liveries", key);
            if (c.color >= kFirstHandle && c.color != 0xFFFFFFFFu) bad = key + " has an invalid paint number";
            if (!value) continue;
            seen.insert(key);
            const auto split = value->find(',');
            const std::string car(gt3r::trim(value->substr(0, split)));
            const std::string name(gt3r::trim(value->substr(split + 1)));
            if (split == std::string::npos || car.empty() || name.find('/') == std::string::npos ||
                name.front() == '/' || name.back() == '/' || name.find(',') != name.npos || c.color >= 255) {
                bad = "[liveries] " + key + " needs a car, mod/livery and a factory paint in the lineup";
                continue;
            }
            c.color = d.remember({car, name, int(c.color)});
        }
    });
    if (const auto* refs = ini.find("liveries"))
        for (const auto& [key, value] : refs->entries)
            if (!seen.erase(key)) bad = "[liveries] " + key + " needs one corresponding opponent";
    if (!bad.empty()) {
        if (error) *error = bad;
        return std::nullopt;
    }
    d.tire_wear = read_scales(ini, d.races.size(), "tire_wear_scale", tire_wear_setting_from_key, warnings);
    d.fuel_usage = read_scales(ini, d.races.size(), "fuel_usage_scale", fuel_usage_setting_from_key, warnings);
    return d;
}

std::string format_event(const EventDefinition& def) {
    EventDefinition d = def;
    gt3r::IniDocument refs;
    each_lineup(d, [&](const std::string& section, auto& entries) {
        for (size_t i = 0; i < entries.size(); ++i)
            if (const auto* p = d.paint(entries[i].color)) {
                refs.set("liveries", section + "." + std::to_string(i + 1), p->car + ", " + p->id);
                entries[i].color = u32(p->finish);
            }
    });
    std::string text = gt3r::data::format_mod_event(d);
    const auto forced = [](const auto& scales) { return std::any_of(scales.begin(), scales.end(), [](auto s) { return s != decltype(s)::Default; }); };
    if (forced(d.tire_wear) || forced(d.fuel_usage)) {
        gt3r::IniDocument ini = gt3r::IniDocument::parse(text);
        write_scales(ini, d.tire_wear, "tire_wear_scale", tire_wear_key);
        write_scales(ini, d.fuel_usage, "fuel_usage_scale", fuel_usage_key);
        text = ini.serialize();
    }
    if (!refs.sections().empty()) text += "\n" + refs.serialize();
    return text;
}

} // namespace gt4r::db
