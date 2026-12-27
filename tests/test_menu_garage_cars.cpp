// The garage's car objects (MCarGarage) in a garage of many cars: a page that lists them makes the members of the few it asks
// something of, and a car asked late answers what one asked early does, whatever happened to the garage in between.

#include "menu_run_flow.h"

#include "gt4r/menu/game_internal.h"
#include "gt4r/menu/program_tables.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

using script::Kind;
using script::Value;

namespace {

// Every MCarGarage a script variable reaches.
std::set<const menu::CarObject*> cars_held(Flow& f) {
    std::set<const menu::CarObject*> cars;
    std::set<const script::Heap*> seen;
    std::function<void(const Value&)> visit = [&](const Value& v) {
        if (!v.p || !seen.insert(v.p.get()).second) return;
        if (const auto* car = dynamic_cast<const menu::CarObject*>(v.p.get())) {
            cars.insert(car);
            return;
        }
        if (const std::vector<Value>* items = v.items())
            for (const Value& item : *items) visit(item);
        if (const auto* m = dynamic_cast<const script::Module*>(v.p.get()))
            for (const auto& [name, cell] : m->members)
                if (cell) visit(cell->value);
        if (const auto* i = dynamic_cast<const script::Instance*>(v.p.get()))
            for (const auto& [name, cell] : i->attributes)
                if (cell) visit(cell->value);
    };
    visit(Value::of(Kind::Module, f.rt->vm().root()));
    return cars;
}

size_t made(const std::set<const menu::CarObject*>& cars) {
    return size_t(std::count_if(cars.begin(), cars.end(), [](const menu::CarObject* c) { return c->members_made(); }));
}

void fill_garage(Flow& f, int cars) {
    script::Vm& vm = f.rt->vm();
    menu::Database& d = menu::natives_of(*f.rt)->db();
    const Value garage = vm.attribute(vm.lookup("game"), "garage");
    for (size_t i = 0; f.rt->game().garage_count() < cars && i < d.cars.size(); ++i) {
        const Value add[2] = {Value::string(d.cars[i * 7 % d.cars.size()].label), Value::integer(0)};
        vm.call(vm.attribute(garage, "addNewCar"), add);
    }
}

Value pickup(Flow& f) {
    script::Vm& vm = f.rt->vm();
    const Value all[3] = {Value::string("all"), Value::string("all"), Value::string("all")};
    return vm.call(vm.attribute(vm.attribute(vm.lookup("game"), "garage"), "pickup"), all);
}

const menu::CarObject& object_of(const Value& car) { return dynamic_cast<const menu::CarObject&>(*car.p); }

std::string written(const Value& v) {
    if (const std::vector<Value>* items = v.items()) {
        std::string s = "[";
        for (const Value& item : *items) s += written(item) + " ";
        return s + "]";
    }
    if (const auto* o = v.p ? dynamic_cast<const menu::Object*>(v.p.get()) : nullptr) { // (a paint's color)
        std::string s = "{";
        for (const auto& [name, cell] : o->fields) s += name + "=" + written(o->get(name)) + " ";
        return s + "}";
    }
    return v.to_string();
}

// All a car answers: each attribute, and each method that only reads, with no argument and for every type of part. Line by line.
std::string answers(Flow& f, const Value& car) {
    script::Vm& vm = f.rt->vm();
    vm.attribute(car, "car_code"); // (its members made)
    std::vector<std::string> names;
    for (const auto& [name, cell] : object_of(car).fields) names.push_back(name);
    std::string s;
    for (const std::string& name : names) {
        const Value v = vm.attribute(car, name);
        if (!v.p || v.kind != Kind::Function) {
            s += name + " " + written(v) + "\n";
            continue;
        }
        const auto starts = [&name](const char* with) { return name.rfind(with, 0) == 0; };
        if (name == "getParts" || !(starts("get") || starts("is") || starts("have") || starts("can") || starts("build"))) continue; // (they write)
        s += name + " " + written(vm.call(v, {})) + "\n";
        if (name.find("Parts") == std::string::npos && name.find("Type") == std::string::npos && name.find("Setting") == std::string::npos) continue;
        if (name.find("DTrain") != std::string::npos || name.find("EngineType") != std::string::npos) continue; // (their argument is a format)
        for (int type = 0; type < 32; ++type)
            for (int category = 0; category < 3; ++category) {
                const Value a[2] = {Value::integer(type), Value::integer(category)};
                s += name + " " + std::to_string(type) + " " + std::to_string(category) + " " + written(vm.call(v, a)) + "\n";
            }
    }
    return s;
}

} // namespace

// The Garage page with sixty cars: each has an object, and members only where the page asked for one (its rows in view); its
// sorts ask for none.
TEST(disc_menu_garage_list_makes_members_of_the_cars_it_shows) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    Flow f(*disc);
    CHECK(f.gt_mode_with_a_car(500000));
    if (f.page() != "TopRoot") return;
    fill_garage(f, 60);
    CHECK(f.rt->game().garage_count() == 60);
    f.map_focus("Home");
    f.press({menu::Key::Accept});
    CHECK(f.focus_on("Garage"));
    f.press({menu::Key::Accept});
    CHECK(f.page() == "GarageRoot");
    f.frames(30);
    std::set<const menu::CarObject*> cars = cars_held(f);
    std::printf("  the page opened: %zu of %zu cars with members\n", made(cars), cars.size());
    CHECK(cars.size() >= 60 && made(cars) >= 1 && made(cars) <= 15);
    CHECK(f.clean());

    // Every order over a list of its own.
    script::Vm& vm = f.rt->vm();
    const Value cls = vm.attribute(vm.lookup("menu"), "MCarGarage");
    for (const char* order : {"sortByPower", "sortByWeight", "sortByPWR", "sortByDate", "sortByRideHistory", "sortByAspiration", "sortByName", "sortByPrice",
                              "sortByYear", "sortByCountry", "sortByTuner", "sortByDriveTrain", "sortByColor"}) {
        const Value list = pickup(f);
        CHECK(list.items() && list.items()->size() == 60);
        if (!list.items()) return;
        for (int ascending : {1, 0}) {
            const Value a[2] = {list, Value::integer(ascending)};
            vm.call(vm.attribute(cls, order), a);
        }
        for (const Value& car : *list.items()) CHECK(!object_of(car).members_made());
        // The cars stand in the order of what the scripts are told of them.
        const std::string by = order;
        const char* asks = by == "sortByName" ? "short_name" : by == "sortByAspiration" ? "getAspiration" : by == "sortByDriveTrain" ? "getDTrainType" : nullptr;
        if (!asks) continue;
        std::vector<std::string> keys;
        for (const Value& car : *list.items()) {
            Value v = vm.attribute(car, asks);
            if (v.kind == Kind::Function) v = vm.call(v, {});
            std::string key = v.to_string();
            for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
            keys.push_back(std::move(key));
        }
        CHECK(std::set<std::string>(keys.begin(), keys.end()).size() > 1);
        CHECK(std::is_sorted(keys.rbegin(), keys.rend()));
    }
    // The cars of one drivetrain: those that say so.
    const Value fr[3] = {Value::string("all"), Value::string("all"), Value::string("FR")};
    const Value front_rear = vm.call(vm.attribute(vm.attribute(vm.lookup("game"), "garage"), "pickup"), fr);
    const Value list = pickup(f);
    size_t say_so = 0;
    for (const Value& car : *list.items()) say_so += vm.call(vm.attribute(car, "getDTrainType"), {}).to_string() == "FR";
    CHECK(front_rear.items() && front_rear.items()->size() == say_so && say_so > 0 && say_so < 60);
    CHECK(f.clean());
}

// Two objects of each car made together, one asked for everything at once, the other only after the garage has changed: both
// say the same. What a listed car says is the car as it was listed; the car driven's object follows the garage's record.
TEST(disc_menu_garage_car_asked_late_answers_the_same) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    Flow f(*disc);
    CHECK(f.gt_mode_with_a_car(500000000));
    if (f.page() != "TopRoot") return;
    fill_garage(f, 12);
    menu::GameState& g = f.rt->game();
    script::Vm& vm = f.rt->vm();
    const Value garage = vm.attribute(vm.lookup("game"), "garage");
    const auto ask = [&](const Value& of, const char* method, std::vector<Value> a) { return vm.call(vm.attribute(of, method), a); };
    const auto n = [](s32 v) { return Value::integer(v); };
    ask(garage, "changeRidingCar", {n(3), Value{}}); // (two cars driven, ten never)
    ask(garage, "changeRidingCar", {n(5), Value{}});

    struct Step {
        const char* what;
        bool listed_stay; // the listed cars say afterwards what they said before (not when an option or the objects themselves change)
        bool driven_stays;
        std::function<void(const std::vector<Value>& objects)> run; // `objects`: both of place 2, both of the car driven
    };
    const std::vector<Step> steps = {
        {"nothing", true, true, [](const auto&) {}},
        {"the car sold", true, true, [&](const auto&) { ask(garage, "delCar", {n(2)}); }},
        {"the car sold, another bought in its place", true, true, [&](const auto&) {
             ask(garage, "delCar", {n(2)});
             ask(garage, "addNewCar", {Value::string(g.garage[4].car), n(1)});
         }},
        {"all listed again and sorted", true, true, [&](const auto&) {
             const Value list = pickup(f);
             ask(vm.attribute(vm.lookup("menu"), "MCarGarage"), "sortByName", {list, n(0)});
         }},
        {"the car driven tuned", true, false, [&](const auto&) {
             const Value car = vm.attribute(garage, "riding_car");
             for (int type : {1, 3, 13, 20, 24, 25}) ask(car, "getParts", {n(type), n(1)}), ask(car, "setParts", {n(type), n(1)});
             ask(car, "setBallastSetting", {n(0), n(50)});
         }},
        {"the car driven raced", true, false, [&](const auto&) {
             menu::CarRecord& r = *g.garage[size_t(g.riding_car)].record;
             menu::add_distance(menu::natives_of(*f.rt)->db(), r, 1234567.0f);
             r.set_condition(3, 0.5f);
             ++g.today;
         }},
        // (An object of the car driven is one of its place: the change leaves both on the car they were made for.)
        {"another car driven", true, true, [&](const auto&) { ask(garage, "changeRidingCar", {n(2), Value{}}); }},
        {"that car as sold in another paint", true, false, [&](const auto&) { ask(garage, "setRidingCar", {n(2), Value::string(g.garage[2].car), n(1)}); }},
        {"other units", false, false, [&](const auto&) { g.options["unit_power"] = std::string("KW"), g.options["unit_torque"] = std::string("FTLB"), g.options["unit_velocity"] = std::string("MPH"); }},
        {"the objects given another place's car", false, false, [&](const std::vector<Value>& objects) {
             for (const Value& o : objects) ask(garage, "popGarageCar", {n(7), o});
         }},
    };
    for (const Step& step : steps) {
        if (!g.garage[2].used) ask(garage, "undelCar", {n(2), n(0)});
        const Value early = pickup(f), late = pickup(f);
        const Value driven_early = vm.attribute(garage, "riding_car"), driven_late = vm.attribute(garage, "riding_car");
        CHECK(early.items() && late.items() && early.items()->size() == late.items()->size() && early.items()->size() >= 11);
        if (!early.items() || !late.items()) return;
        const size_t count = early.items()->size();
        std::vector<std::string> before;
        for (const Value& car : *early.items()) before.push_back(answers(f, car));
        const std::string driven_before = answers(f, driven_early);
        for (const Value& car : *late.items()) CHECK(!object_of(car).members_made());
        CHECK(!object_of(driven_late).members_made());
        size_t two = 0;
        while (two < count && object_of((*early.items())[two]).car->garage_slot != 2) ++two;
        CHECK(two < count);
        if (two == count) return;
        step.run({(*early.items())[two], (*late.items())[two], driven_early, driven_late});
        CHECK(!object_of((*late.items())[two]).members_made() && !object_of(driven_late).members_made());
        size_t same = 0, stayed = 0;
        for (size_t i = 0; i < count; ++i) {
            const std::string now = answers(f, (*early.items())[i]);
            same += now == answers(f, (*late.items())[i]);
            stayed += now == before[i];
        }
        const std::string driven_now = answers(f, driven_early);
        const bool driven_same = driven_now == answers(f, driven_late);
        std::printf("  %s: %zu of %zu the same, %zu as listed; the car driven %s, %s\n", step.what, same, count, stayed, driven_same ? "the same" : "DIFFERS",
                    driven_now == driven_before ? "as before" : "changed");
        CHECK(same == count && driven_same);
        CHECK((stayed == count) == step.listed_stay);
        CHECK((driven_now == driven_before) == step.driven_stays);
    }
    CHECK(f.clean());
}

// A car object the menus let go of (the interpreter's end) stays empty: a member asked for then makes none of its own.
TEST(disc_menu_garage_car_let_go_of_has_no_members) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");
    Flow f(*disc);
    CHECK(f.gt_mode_with_a_car(500000));
    if (f.page() != "TopRoot") return;
    const Value car = (*pickup(f).items())[0];
    car.p->clear();
    f.rt->vm().attribute(car, "car_code");
    CHECK(!object_of(car).fields.count("getCarCode"));
}
