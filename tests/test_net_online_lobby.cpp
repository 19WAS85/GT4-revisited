// The app's online lobby on our lobby records (app/screen_online_lobby.cpp, docs/specs/net.md "The app's lobby"): two
// lobbies in one process over the loopback, each player's car in its record, ready at sequence 8, the host's Start wanting
// the race; a garage car of the saved game (menu::garage_choices) travels with its parts and condition.

#include "menu_run_flow.h"

#include "formats/tex1.h"
#include "gt4r/menu/game.h"
#include "gt4r/menu/game_network.h"
#include "gt4r/menu/game_progress.h"
#include "gt4r/menu/save_editor.h"
#include "gt4r/net/lobby.h"
#include "gt4r/sim/ai/run.h"
#include "gt4r/sim/car_spec.h"
#include "gt4r/sim/pit_tires.h"
#include "gt4r/sim/program.h"
#include "net_ports.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <random>
#include <thread>

namespace {

struct Builder {
    db::SpecDb db;
    sim::Program program;
    net::CarBuilder builder;
    explicit Builder(Disc& d)
        : db(sim::ai::open_specdb(d)), program(sim::Program::load(d)), builder(db, program, [&d](const std::string& path) -> std::optional<Bytes> {
              const gt3r::Volume::Entry* e = d.volume().find(path);
              return e ? std::optional<Bytes>(d.volume().read(*e)) : std::nullopt;
          }) {}
    void give(net::Lobby& l) {
        l.digest_car = [this](const net::CarChoice& c) { return builder.digest(c); };
        l.check_car = [this](const net::CarChoice& c, const net::LobbyLimits& limits) { return net::limits_problem(builder, c, limits); };
        l.build_car = [this](const net::CarChoice& c, const std::string&) { return builder.raced(c, 0); };
    }
};

struct Machine {
    gt3r::net::Session session;
    net::Lobby lobby{session};
    Machine() { session.set_disc({"gt4", "another game"}); }
};

bool until(const std::function<void()>& frame, const std::function<bool()>& done) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000 || std::chrono::steady_clock::now() - start < std::chrono::seconds(20); ++i) {
        if (done()) return true;
        frame();
        if (i % 4 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// Our record as the lobby page sends it.
void announce(net::Lobby& l, net::CarChoice c, bool ready, const net::RaceRules* rules = nullptr, const std::string& course = {}) {
    c.digest = l.digest_car(c);
    l.change([&](net::Member& m) {
        m.choice = c, m.sequence = ready ? 8 : 2;
        if (rules) m.rules = *rules, m.course = course;
    });
}

} // namespace

TEST(disc_net_online_lobby_garage_car) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    if (disc->info().game != Game::GT4) SKIP("Prologue has no online races");
    Builder cars(*disc);
    if (!cars.program.known()) SKIP("the disc's program is not known");
    // A saved game with garage cars, and its cars as the lobby takes them.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("gt4r-net-test-lobby-" + std::to_string(std::random_device{}()));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::vector<menu::GarageChoice> garage;
    {
        Flow f(*disc, "US", dir.string());
        menu::ProgressPlan plan = menu::default_progress_plan(*f.rt);
        plan.licenses.clear();
        CHECK(menu::play_progress(*f.rt, plan).ok);
        garage = menu::garage_choices(*f.rt);
        CHECK(f.clean());
    }
    CHECK(!garage.empty());
    if (garage.empty()) return;
    const net::CarChoice mine = garage.front().choice;
    CHECK(mine.garage && !mine.label.empty());
    std::printf("  the garage's first car: %s, paint %d\n", mine.label.c_str(), mine.paint);

    gt3r::net::Session::set_advertise_lan(false);
    Machine one, two;
    cars.give(one.lobby), cars.give(two.lobby);
    std::string error;
    CHECK(test::on_free_port([&](u16 at) { return one.session.host(at, "One", "", 0, &error); }));
    one.lobby.begin("One");
    CHECK(two.session.join("127.0.0.1:" + std::to_string(one.session.port()), "Two", "", 0, &error));
    two.lobby.begin("Two");
    const auto frame = [&] { one.lobby.poll(), two.lobby.poll(); };
    CHECK(until(frame, [&] { return one.lobby.active() && two.lobby.active() && one.lobby.count() == 2; }));
    net::RaceRules rules;
    rules.laps = 1;
    net::CarChoice theirs;
    theirs.label = cars.db.cars().front().label;
    one.lobby.enter_sync(), two.lobby.enter_sync();
    announce(one.lobby, mine, false, &rules, "tsukuba");
    announce(two.lobby, theirs, false);
    // Not ready: the host waits for the guest.
    CHECK(until(frame, [&] { return two.lobby.host_member().course == "tsukuba" && one.lobby.member(1).choice.has_value(); }));
    CHECK(!one.lobby.waiting_for().empty());
    // Ready, then the host's Start.
    announce(two.lobby, theirs, true);
    announce(one.lobby, mine, true, &rules, "tsukuba");
    one.lobby.want_race("tsukuba");
    std::optional<net::OnlineRace> oa, ob;
    CHECK(until(frame, [&] {
        if (!oa) oa = one.lobby.take_race();
        if (!ob) ob = two.lobby.take_race();
        return oa && ob;
    }));
    if (oa && ob && oa->cars.size() == 2 && ob->cars.size() == 2) {
        CHECK(oa->course == "tsukuba" && ob->course == "tsukuba" && ob->rules.laps == 1);
        CHECK(ob->cars[0].label == mine.label && ob->cars[0].condition && *ob->cars[0].condition == mine.condition && ob->cars[0].digest);
        CHECK(ob->cars[0].equipment && oa->cars[0].equipment && ob->cars[0].equipment->bytes == oa->cars[0].equipment->bytes);
        CHECK(ob->cars[1].label == theirs.label && !ob->cars[1].condition);
    }
    // The limits: a garage car as it was bought is let in with "stock cars only", one with another part is not.
    net::CarChoice c = mine;
    c.digest = cars.builder.digest(c);
    net::LobbyLimits limits;
    CHECK(net::limits_problem(cars.builder, c, limits).empty());
    limits.garage_cars = false, limits.stock_settings = true;
    CHECK(net::limits_problem(cars.builder, c, limits).empty());
    sim::Equipment stock;
    CHECK(sim::stock_car(cars.db, cars.program, c.label, stock));
    for (const sim::FittingPart& p : sim::fitting_parts([&](const std::string& path) -> std::optional<Bytes> {
             const gt3r::Volume::Entry* e = disc->volume().find(path);
             return e ? std::optional<Bytes>(disc->volume().read(*e)) : std::nullopt;
         }, cars.db, stock.part(sim::Equipment::Car)))
        if (db::part_table(p.part) == u32(db::PartTable::Muffler) && p.part != stock.part(sim::Equipment::Muffler)) {
            c.equipment.set_part(sim::Equipment::Muffler, p.part);
            c.digest = cars.builder.digest(c);
            CHECK(net::limits_problem(cars.builder, c, limits) == "tuned garage cars are not allowed (stock cars only)");
            break;
        }
    std::filesystem::remove_all(dir);
}

// The host's tire rule (net::LobbyLimits::tires): an arcade car's kinds as raced, the kinds it can be put on, and the rule
// refusing a car whose front or rear tires it does not allow.
TEST(disc_net_online_lobby_tire_rule) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    if (disc->info().game != Game::GT4) SKIP("Prologue has no online races");
    Builder cars(*disc);
    if (!cars.program.known()) SKIP("the disc's program is not known");
    int tried = 0, changed = 0;
    for (const db::CarEntry& e : cars.db.cars()) {
        net::CarChoice c;
        c.label = e.label;
        c.digest = cars.builder.digest(c);
        if (!c.digest) continue;
        if (++tried > 40) break;
        const std::array<int, 2> own = cars.builder.tires(c);
        CHECK(own[0] >= 0 && own[0] < net::kTireKinds && own[1] >= 0 && own[1] < net::kTireKinds);
        const std::vector<int> choices = cars.builder.tire_choices(c);
        CHECK(std::find(choices.begin(), choices.end(), own[0]) != choices.end());
        CHECK(std::is_sorted(choices.begin(), choices.end()));
        net::LobbyLimits limits;
        CHECK(net::limits_problem(cars.builder, c, limits).empty());
        // Only the car's own front kind (and rear kind) allowed: still races; neither: refused.
        limits.tires = u16((1u << own[0]) | (1u << own[1]));
        CHECK(net::limits_problem(cars.builder, c, limits).empty());
        limits.tires = u16(net::kAllTires & ~(1u << own[0]));
        CHECK(net::limits_problem(cars.builder, c, limits) == "its tires are not allowed");
        // Another kind the car has on both axles: chosen, it is what the car races on and what the rule judges.
        for (int k : choices) {
            if (k == own[0] || k == own[1]) continue;
            net::CarChoice d = c;
            d.tire = k;
            d.digest = cars.builder.digest(d);
            const std::array<int, 2> t = cars.builder.tires(d);
            if (t[0] != k || t[1] != k) continue;
            ++changed;
            limits.tires = u16(1u << k);
            CHECK(net::limits_problem(cars.builder, d, limits).empty());
            CHECK(!net::limits_problem(cars.builder, c, limits).empty());
            break;
        }
        // A garage car has the same kinds to choose from, and races on the one put on.
        net::CarChoice g = c;
        g.garage = true;
        CHECK(sim::stock_car(cars.db, cars.program, c.label, g.equipment));
        CHECK(cars.builder.tire_choices(g) == choices);
        CHECK(cars.builder.tires(g) == own);
        CHECK(cars.builder.put_on_tires(g, choices.back()));
        const std::array<int, 2> put = cars.builder.tires(g);
        CHECK(put[0] == choices.back() || put[1] == choices.back());
        for (int k = 0; k < net::kTireKinds; ++k)
            if (std::find(choices.begin(), choices.end(), k) == choices.end()) CHECK(!cars.builder.put_on_tires(g, k));
        CHECK(cars.builder.tires(g) == put);
    }
    std::printf("  %d cars, %d on another kind of tires\n", tried, changed);
    CHECK(tried > 0 && changed > 0);
}

// The host's car rules on every car of the disc: each car is of one type, one drivetrain and one aspiration, as sold it is
// neither tuned nor set up, and a setting changed in the lobby is what the settings rule judges.
TEST(disc_net_online_lobby_car_rules) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    if (disc->info().game != Game::GT4) SKIP("Prologue has no online races");
    Builder cars(*disc);
    if (!cars.program.known()) SKIP("the disc's program is not known");
    int type[5] = {}, drive[6] = {}, aspiration[4] = {}, n = 0, set_up = 0, shod = 0;
    for (const db::CarEntry& e : cars.db.cars()) {
        net::CarChoice c;
        c.label = e.label;
        const net::CarFacts f = cars.builder.facts(c);
        if (!f.known) continue;
        ++n;
        CHECK(f.category >= 0 && f.category < net::kTypeRules && f.aspiration >= 1 && f.aspiration <= net::kAspirationRules);
        CHECK(!f.tuned && !f.settings_changed && !f.mod);
        ++type[f.category + 1], ++drive[f.drive], ++aspiration[f.aspiration];
        net::LobbyLimits limits;
        limits.type = u8(f.category + 1), limits.drive = u8(f.drive), limits.aspiration = u8(f.aspiration);
        limits.garage_cars = false, limits.stock_settings = true, limits.mods = false;
        CHECK(net::facts_problem(f, limits).empty());
        limits.type = u8(limits.type % net::kTypeRules + 1);
        CHECK(!net::facts_problem(f, limits).empty());
        if (n % 9) continue;
        // The car with its equipment, as the lobby sets it up: the same car until a setting is another.
        net::CarChoice d = c;
        const std::optional<sim::Equipment> own = cars.builder.own_settings(c);
        CHECK(own.has_value());
        if (!own) continue;
        d.garage = d.lobby_setup = true, d.equipment = *own, d.condition = net::new_condition();
        d.digest = cars.builder.digest(d);
        CHECK(cars.builder.problem(d).empty() && !cars.builder.facts(d).settings_changed && !cars.builder.facts(d).tuned);
        CHECK(cars.builder.power(d) == cars.builder.power(c));
        d.equipment.set_b(sim::Equipment::Ballast, 20);
        d.digest = cars.builder.digest(d);
        net::LobbyLimits stock;
        CHECK(net::limits_problem(cars.builder, d, stock).empty());
        stock.stock_settings = true;
        CHECK(net::limits_problem(cars.builder, d, stock) == "changed settings are not allowed (stock settings only)");
        ++set_up;
        // Other tires on a car with its equipment.
        for (int k : cars.builder.tire_choices(d)) {
            net::CarChoice t = d;
            CHECK(cars.builder.put_on_tires(t, k));
            t.digest = cars.builder.digest(t);
            CHECK(cars.builder.problem(t).empty());
            shod += cars.builder.tires(t)[0] == k;
        }
    }
    std::printf("  %d cars: %d production, %d race, %d tuned, %d concept; FF %d FR %d 4WD %d MR %d RR %d, none %d; NA %d turbo %d supercharged %d; %d set up, %d tire changes\n", n,
                type[1], type[2], type[3], type[4], drive[1], drive[2], drive[3], drive[4], drive[5], drive[0], aspiration[1], aspiration[2], aspiration[3], set_up, shod);
    CHECK(n > 600 && type[1] && type[2] && type[3] && type[4] && drive[1] && drive[2] && drive[3] && drive[4] && drive[5] && aspiration[2] && aspiration[3] && set_up > 60);
}

// The disc's course logos and car icons for the online picker.
TEST(disc_online_lobby_pictures) {
    int tried = 0;
    for (const std::unique_ptr<Disc>& d : test::discs()) {
        if (d->info().game != Game::GT4) continue; // (Prologue has no online races)
        ++tried;
        const auto read = [&d](const std::string& path) -> std::optional<Bytes> {
            const gt3r::Volume::Entry* e = d->volume().find(path);
            return e ? std::optional<Bytes>(d->volume().read(*e)) : std::nullopt;
        };
        const auto picture = [&](const std::string& path) {
            const std::optional<Bytes> f = read(path);
            return f && gt3r::Tex1::is_tex1(*f) && !gt3r::Tex1::parse(*f).textures.empty();
        };
        menu::SaveEditor editor(read, editor_config(*d));
        editor.start(menu::GameState{});
        int courses = 0, cars = 0, without = 0;
        std::string places;
        for (const menu::SaveEditor::Course& c : editor.courses()) {
            if (!d->volume().find("crs/" + c.label)) continue;
            if (c.photo) {
                places += c.label + " ";
                continue;
            }
            ++courses;
            if (!picture("piece/crs_logo/" + c.label + ".img")) ++without, std::printf("  %s: no logo of %s\n", d->info().serial.c_str(), c.label.c_str());
        }
        for (const menu::SaveEditor::CarKind& k : editor.cars()) {
            ++cars;
            if (!picture("piece/car_mini/" + k.label + ".img")) ++without, std::printf("  %s: no icon of %s\n", d->info().serial.c_str(), k.label.c_str());
        }
        std::printf("  %s: %d courses, %d cars; photo travel's places: %s\n", d->info().serial.c_str(), courses, cars, places.c_str());
        CHECK(courses > 50 && cars > 600);
        CHECK(without == 0);
    }
    if (!tried) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
}
