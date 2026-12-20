#include "gt4r/sim/suspend_chunks.h"

namespace gt4r::sim::suspend {
namespace {

void need(bool ok, const char* message) {
    if (!ok) throw FormatError(message);
}

using xs::Reader;
using xs::Writer;

constexpr size_t kMaxEntries = 32;
constexpr size_t kMaxLapRows = 65536;
constexpr size_t kMaxBlobBytes = 1 << 20;

void validate_launch_shell(const LaunchShell& v) {
    need(v.entries.size() <= kMaxEntries, "GLCH entries over cap");
    need(v.entry_paints.size() == v.entries.size() || v.entry_paints.empty(), "GLCH entry paints do not match the entries");
    need(v.entry_enemies.size() == v.entries.size() || v.entry_enemies.empty(), "GLCH entry enemies do not match the entries");
    need(v.entry_equipment.size() == v.entries.size() || v.entry_equipment.empty(), "GLCH entry equipment does not match the entries");
    need(v.entry_wings.size() == v.entries.size() || v.entry_wings.empty(), "GLCH entry wings do not match the entries");
    need(v.entry_wheels.size() == v.entries.size() || v.entry_wheels.empty(), "GLCH entry wheels do not match the entries");
    need(v.entry_conditions.size() == v.entries.size() || v.entry_conditions.empty(), "GLCH entry conditions do not match the entries");
    need(v.grid_slots.size() <= kMaxEntries, "GLCH grid slots over cap");
    need(v.start_delays.size() <= kMaxEntries, "GLCH start delays over cap");
    need(v.computer_player <= 1 && v.is_quick_race <= 1 && v.qualify <= 1 && v.spectator <= 1, "invalid GLCH launch switch");
    need(v.hand_over_step >= -1, "invalid GLCH hand-over step");
    need(v.player_was_held <= 1, "invalid GLCH held byte");
    need(v.bspec_start_valid <= 1, "invalid GLCH bspec start flag");
    need(v.machine_line <= 1 && v.wrong_way <= 1, "invalid GLCH shell switch");
    need(v.laps_ms.size() <= kMaxLapRows, "GLCH lap rows over cap");
    need(v.career_linked <= 1 && v.base_save_existed <= 1, "invalid GLCH career switch");
    need(v.save_layout <= 1, "invalid GLCH save layout");
    need(v.series_entrants.size() <= kMaxEntries, "GLCH series entrants over cap");
    need(v.series_entrant_paints.size() == v.series_entrants.size() || v.series_entrant_paints.empty(),
         "GLCH series entrant paints do not match entrants");
    need(v.series_entrant_points.size() == v.series_entrants.size() || v.series_entrant_points.empty(),
         "GLCH series entrant points do not match entrants");
    need(v.license_open <= 1, "invalid GLCH license open byte");
    need(v.bspec_course_known <= 1, "invalid GLCH bspec course byte");
}

void strings(Writer& w, const std::vector<std::string>& v, size_t maximum) {
    need(v.size() <= maximum, "GLCH string rows over cap");
    w.u32v(u32(v.size()));
    for (const std::string& s : v) w.str32(s);
}
std::vector<std::string> strings(Reader& r, size_t maximum) {
    const u32 n = r.u32v();
    need(n <= maximum, "GLCH string rows over cap");
    std::vector<std::string> out;
    out.reserve(n);
    for (u32 k = 0; k < n; ++k) out.push_back(r.str32());
    return out;
}

void ints(Writer& w, const std::vector<s32>& v, size_t maximum) {
    need(v.size() <= maximum, "GLCH int rows over cap");
    w.u32v(u32(v.size()));
    for (s32 x : v) w.s32v(x);
}
std::vector<s32> ints(Reader& r, size_t maximum) {
    const u32 n = r.u32v();
    need(n <= maximum, "GLCH int rows over cap");
    std::vector<s32> out;
    out.reserve(n);
    for (u32 k = 0; k < n; ++k) out.push_back(r.s32v());
    return out;
}

void uints(Writer& w, const std::vector<u32>& v, size_t maximum) {
    need(v.size() <= maximum, "GLCH u32 rows over cap");
    w.u32v(u32(v.size()));
    for (u32 x : v) w.u32v(x);
}
std::vector<u32> uints(Reader& r, size_t maximum) {
    const u32 n = r.u32v();
    need(n <= maximum, "GLCH u32 rows over cap");
    std::vector<u32> out;
    out.reserve(n);
    for (u32 k = 0; k < n; ++k) out.push_back(r.u32v());
    return out;
}

void blobs(Writer& w, const std::vector<Bytes>& v, size_t rows) {
    need(v.size() <= rows, "GLCH byte rows over cap");
    w.u32v(u32(v.size()));
    for (const Bytes& b : v) w.bytes32(b, kMaxBlobBytes);
}
std::vector<Bytes> blobs(Reader& r, size_t rows) {
    const u32 n = r.u32v();
    need(n <= rows, "GLCH byte rows over cap");
    std::vector<Bytes> out;
    out.reserve(n);
    for (u32 k = 0; k < n; ++k) out.push_back(r.bytes32(kMaxBlobBytes));
    return out;
}

void fixed_bytes(Writer& w, const void* data, size_t n) { w.bytes(ByteSpan(static_cast<const u8*>(data), n)); }

} // namespace

Bytes encode_launch_shell(const LaunchShell& v) {
    validate_launch_shell(v);
    Writer w;
    // The launch.
    w.str32(v.sequence), w.str32(v.course), w.str32(v.race), w.str32(v.game), w.str32(v.car);
    w.s32v(v.paint), w.s32v(v.laps);
    w.str32(v.difficulty);
    w.s32v(v.enemy_level), w.s32v(v.max_entry), w.s32v(v.overwrite_enemy_num);
    w.s32v(v.assist_type), w.s32v(v.assist_asm), w.s32v(v.assist_tcs);
    w.s32v(v.manual), w.s32v(v.vibration), w.s32v(v.tire);
    w.str32(v.tire_type);
    strings(w, v.entries, kMaxEntries);
    ints(w, v.entry_paints, kMaxEntries);
    strings(w, v.entry_enemies, kMaxEntries);
    w.str32(v.car_enemy);
    w.s32v(v.garage_slot);
    blobs(w, v.entry_equipment, kMaxEntries);
    strings(w, v.entry_wings, kMaxEntries);
    strings(w, v.entry_wheels, kMaxEntries);
    blobs(w, v.entry_conditions, kMaxEntries);
    ints(w, v.grid_slots, kMaxEntries);
    w.s32v(v.player_slot);
    w.u8v(v.computer_player), w.u8v(v.is_quick_race), w.u8v(v.qualify), w.u8v(v.spectator);
    w.s32v(v.license_section);
    for (s32 t : v.license_targets) w.s32v(t);
    w.s32v(v.machine_test);
    ints(w, v.start_delays, kMaxEntries);
    w.s32v(v.limit_minutes);
    // The screen's shell.
    w.u32v(v.shown_steps), w.u32v(v.ran_steps), w.s32v(v.hand_over_step);
    w.u8v(v.player_was_held);
    w.u64v(v.distance_bits), w.u64v(v.bspec_distance_bits);
    w.s32v(v.bspec_pace);
    w.u32v(v.overtake_steps);
    w.u32v(v.bspec_start_valid);
    fixed_bytes(w, v.bspec_start.data(), v.bspec_start.size());
    w.u32v(v.top_speed_bits);
    w.u64v(v.license_line_bits);
    w.u32v(v.machine_speed_bits);
    w.u8v(v.machine_line), w.u8v(v.wrong_way);
    w.u32v(v.cones_met);
    uints(w, v.laps_ms, kMaxLapRows);
    w.u32v(v.lap_begin_step), w.u32v(v.best_lap_begin), w.u32v(v.best_lap_end), w.u32v(v.lap_first);
    w.u64v(u64(v.best_run_ms)), w.u64v(u64(v.ghost_ms));
    w.u64v(u64(v.session_best_lap_ms)), w.u64v(u64(v.session_fastest_lap_ms));
    // The saved game the race belongs to.
    w.u8v(v.career_linked), w.u8v(v.base_save_existed), w.u8v(v.save_layout);
    w.str32(v.save_card_id);
    w.u32v(v.garage_key), w.u32v(v.garage_serial);
    fixed_bytes(w, v.base_career_sha256.data(), v.base_career_sha256.size());
    fixed_bytes(w, v.capture_live_career_sha256.data(), v.capture_live_career_sha256.size());
    w.bytes32(v.career_delta, kMaxBlobBytes);
    w.str32(v.series_label);
    w.s32v(v.series_races_run), w.s32v(v.series_race_count);
    strings(w, v.series_entrants, kMaxEntries);
    ints(w, v.series_entrant_paints, kMaxEntries);
    ints(w, v.series_entrant_points, kMaxEntries);
    w.str32(v.suspended_racecode);
    w.s32v(v.suspended), w.s32v(v.suspended_session);
    w.bytes32(v.championship_rest, kMaxBlobBytes);
    w.s32v(v.session_best_place);
    w.str32(v.session_sequence);
    w.u8v(v.license_open);
    w.u32v(v.license_day_type), w.u32v(v.license_day_word), w.u64v(v.license_day_code);
    w.s32v(v.license_best);
    w.s32v(v.session_course_kind);
    w.u64v(v.session_course_code);
    for (u16 x : v.bspec_book) w.u16v(x);
    fixed_bytes(w, v.bspec_course_marks.data(), v.bspec_course_marks.size());
    w.u8v(v.bspec_course_known);
    w.bytes32(v.quick_work, kMaxBlobBytes);
    return w.finish();
}

LaunchShell parse_launch_shell(ByteSpan bytes) {
    Reader r(bytes);
    LaunchShell v;
    // The launch.
    v.sequence = r.str32(), v.course = r.str32(), v.race = r.str32(), v.game = r.str32(), v.car = r.str32();
    v.paint = r.s32v(), v.laps = r.s32v();
    v.difficulty = r.str32();
    v.enemy_level = r.s32v(), v.max_entry = r.s32v(), v.overwrite_enemy_num = r.s32v();
    v.assist_type = r.s32v(), v.assist_asm = r.s32v(), v.assist_tcs = r.s32v();
    v.manual = r.s32v(), v.vibration = r.s32v(), v.tire = r.s32v();
    v.tire_type = r.str32();
    v.entries = strings(r, kMaxEntries);
    v.entry_paints = ints(r, kMaxEntries);
    v.entry_enemies = strings(r, kMaxEntries);
    v.car_enemy = r.str32();
    v.garage_slot = r.s32v();
    v.entry_equipment = blobs(r, kMaxEntries);
    v.entry_wings = strings(r, kMaxEntries);
    v.entry_wheels = strings(r, kMaxEntries);
    v.entry_conditions = blobs(r, kMaxEntries);
    v.grid_slots = ints(r, kMaxEntries);
    v.player_slot = r.s32v();
    v.computer_player = r.u8v(), v.is_quick_race = r.u8v(), v.qualify = r.u8v(), v.spectator = r.u8v();
    need(v.computer_player <= 1 && v.is_quick_race <= 1 && v.qualify <= 1 && v.spectator <= 1, "invalid GLCH launch switch");
    v.license_section = r.s32v();
    for (s32& t : v.license_targets) t = r.s32v();
    v.machine_test = r.s32v();
    v.start_delays = ints(r, kMaxEntries);
    v.limit_minutes = r.s32v();
    // The screen's shell.
    v.shown_steps = r.u32v(), v.ran_steps = r.u32v(), v.hand_over_step = r.s32v();
    v.player_was_held = r.u8v();
    need(v.player_was_held <= 1, "invalid GLCH held byte");
    v.distance_bits = r.u64v(), v.bspec_distance_bits = r.u64v();
    v.bspec_pace = r.s32v();
    v.overtake_steps = r.u32v();
    v.bspec_start_valid = r.u32v();
    need(v.bspec_start_valid <= 1, "invalid GLCH bspec start flag");
    {
        const Bytes b = r.bytes(v.bspec_start.size());
        std::copy(b.begin(), b.end(), v.bspec_start.begin());
    }
    v.top_speed_bits = r.u32v();
    v.license_line_bits = r.u64v();
    v.machine_speed_bits = r.u32v();
    v.machine_line = r.u8v(), v.wrong_way = r.u8v();
    v.cones_met = r.u32v();
    v.laps_ms = uints(r, kMaxLapRows);
    v.lap_begin_step = r.u32v(), v.best_lap_begin = r.u32v(), v.best_lap_end = r.u32v(), v.lap_first = r.u32v();
    v.best_run_ms = s64(r.u64v()), v.ghost_ms = s64(r.u64v());
    v.session_best_lap_ms = s64(r.u64v()), v.session_fastest_lap_ms = s64(r.u64v());
    // The saved game the race belongs to.
    v.career_linked = r.u8v(), v.base_save_existed = r.u8v(), v.save_layout = r.u8v();
    need(v.career_linked <= 1 && v.base_save_existed <= 1, "invalid GLCH career switch");
    need(v.save_layout <= 1, "invalid GLCH save layout");
    v.save_card_id = r.str32();
    v.garage_key = r.u32v(), v.garage_serial = r.u32v();
    {
        const Bytes b = r.bytes(v.base_career_sha256.size());
        std::copy(b.begin(), b.end(), v.base_career_sha256.begin());
        const Bytes c = r.bytes(v.capture_live_career_sha256.size());
        std::copy(c.begin(), c.end(), v.capture_live_career_sha256.begin());
    }
    v.career_delta = r.bytes32(kMaxBlobBytes);
    v.series_label = r.str32();
    v.series_races_run = r.s32v(), v.series_race_count = r.s32v();
    v.series_entrants = strings(r, kMaxEntries);
    v.series_entrant_paints = ints(r, kMaxEntries);
    v.series_entrant_points = ints(r, kMaxEntries);
    v.suspended_racecode = r.str32();
    v.suspended = r.s32v(), v.suspended_session = r.s32v();
    v.championship_rest = r.bytes32(kMaxBlobBytes);
    v.session_best_place = r.s32v();
    v.session_sequence = r.str32();
    v.license_open = r.u8v();
    need(v.license_open <= 1, "invalid GLCH license open byte");
    v.license_day_type = r.u32v(), v.license_day_word = r.u32v(), v.license_day_code = r.u64v();
    v.license_best = r.s32v();
    v.session_course_kind = r.s32v();
    v.session_course_code = r.u64v();
    for (u16& x : v.bspec_book) x = r.u16v();
    {
        const Bytes b = r.bytes(v.bspec_course_marks.size());
        std::copy(b.begin(), b.end(), v.bspec_course_marks.begin());
    }
    v.bspec_course_known = r.u8v();
    need(v.bspec_course_known <= 1, "invalid GLCH bspec course byte");
    v.quick_work = r.bytes32(kMaxBlobBytes);
    r.require_done("GLCH");
    validate_launch_shell(v);
    return v;
}

} // namespace gt4r::sim::suspend
