// Mod makers (formats/db/mod_makers.*): the maker file, its numbers after the program's lists, its cars, and its dealer on its
// country's page of Gran Turismo mode with its pictures and name.

#include "test_framework.h"
#include "menu_run_flow.h"

#include "gt4r/formats/db/mod_cars.h"
#include "gt4r/formats/db/mod_makers.h"
#include "gt4r/menu/car_database.h"
#include "gt4r/menu/game_internal.h"
#include "gt4r/menu/program_tables.h"
#include "gt4r/menu/runtime.h"
#include "gt4r/menu/save_editor.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <algorithm>
#include <filesystem>

using namespace gt4r;

namespace {

// The file written in a mod's folder (<tmp>/gt4r_test_mod_makers/<sub>/<name>), "<mod>\t<path>" as the file layer lists it.
std::string write_file(const std::string& sub, const std::string& name, const std::string& text) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt4r_test_mod_makers" / sub;
    std::filesystem::create_directories(dir);
    const std::string path = (dir / name).string();
    gt3r::write_host_file(path, ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
    return "maker_mod\t" + path + "\n";
}

const char* const kMaker = "[maker]\nname = Voltra\ncountry = US\nicon = images/voltra_icon.png\nlogo = images/voltra_logo.png\n";
const char* const kCar = "[car]\nlabel = voltra_one_26\nname = Voltra One `26\nmaker = Voltra\nyear = 2026\nprice = 45000\ndonor = impreza_wrx_sti_00\n";

// A PNG of w x h (one color) in the mod's images/.
void write_png(const std::string& name, u32 w, u32 h) {
    const Bytes png = gt3r::encode_png(w, h, std::vector<u32>(size_t(w) * h, 0xFFC85A14u));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt4r_test_mod_makers" / "images";
    std::filesystem::create_directories(dir);
    gt3r::write_host_file((dir / name).string(), ByteSpan(png));
}

std::string the_list() {
    write_png("voltra_icon.png", 128, 84), write_png("voltra_logo.png", 378, 135);
    return write_file("makers", "voltra.ini", kMaker) + write_file("cars", "voltra_one_26.ini", kCar);
}

// A tuner of no country with no cars of its own, and a car of the disc's donor under its brand.
const char* const kTuner = "[maker]\nname = Turbotek\nkind = tuner\nicon = images/turbotek_icon.png\nlogo = images/turbotek_logo.png\n"
                           "shop = images/turbotek_shop.png\n";
const char* const kTunerCar = "[car]\nlabel = turbotek_wrx_26\nname = Turbotek WRX `26\nmaker = Turbotek\nyear = 2026\nprice = 52000\n"
                              "donor = impreza_wrx_sti_00\n";
std::string tuner_list() {
    write_png("turbotek_icon.png", 128, 84), write_png("turbotek_logo.png", 378, 135), write_png("turbotek_shop.png", 242, 480);
    return the_list() + write_file("makers", "turbotek.ini", kTuner) + write_file("cars", "turbotek_wrx_26.ini", kTunerCar);
}

menu::Runtime::Config menus_config(Disc& d) {
    menu::Runtime::Config config;
    config.language = "US";
    config.list = [&d](const std::string& folder) {
        std::vector<std::string> out;
        for (const gt3r::Volume::Entry& e : d.volume().entries()) {
            if (e.path.compare(0, folder.size(), folder) != 0) continue;
            const size_t slash = e.path.find('/', folder.size());
            std::string name = e.path.substr(folder.size(), slash == std::string::npos ? slash : slash + 1 - folder.size());
            if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(std::move(name));
        }
        return out;
    };
    config.program = [&d] { return d.read_program(); };
    // The disc's zone, product and language (as the app's menus: EU_carlist on the European disc).
    config.region = d.info().region, config.product = d.info().product;
    if (const std::vector<std::string> langs = menu::project_languages(config.list, "boot"); !langs.empty() && std::find(langs.begin(), langs.end(), config.language) == langs.end())
        config.language = std::find(langs.begin(), langs.end(), d.info().language) != langs.end() ? d.info().language : langs[0];
    return config;
}
menu::FileReader reader(Disc& d, const std::string& list) {
    return [&d, list](const std::string& path) -> std::optional<Bytes> {
        if (path == "mods/.cars") return Bytes(list.begin(), list.end());
        const gt3r::Volume::Entry* e = d.volume().find(path);
        return e ? std::optional<Bytes>(d.volume().read(*e)) : std::nullopt;
    };
}
std::unique_ptr<menu::Runtime> menus_with(Disc& d, const std::string& list) { return std::make_unique<menu::Runtime>(reader(d, list), menus_config(d)); }

} // namespace

TEST(mod_maker_file) {
    std::string error;
    std::optional<db::ModMakerDef> m = db::parse_mod_maker(kMaker, "Voltra", &error);
    CHECK(m && m->key == "voltra" && m->name == "Voltra" && m->country == "US" && m->icon == "images/voltra_icon.png");
    m = db::parse_mod_maker("[maker]\nname = Tesla\nregion = gr\n", "tesla", &error); // (GT3 Revisited's regions)
    CHECK(m && m->country == "DE");
    CHECK(!db::parse_mod_maker("[maker]\nname = X\n", "x", &error) && error.find("country") != std::string::npos);
    CHECK(!db::parse_mod_maker("[maker]\ncountry = US\n", "x", &error));
    CHECK(!db::parse_mod_maker(kMaker, "bad key!", &error));
    // Numbered after the program's lists; a key of the game's own makers is none.
    const std::map<int, std::string> makers = {{0, "nothing"}, {3, "alfaromeo"}, {78, "au_ford"}}, tuners = {{3, "alfaromeo"}, {96, "proto"}},
                                       countries = {{2, "JP"}, {3, "US"}};
    const std::string list = the_list() + write_file("makers", "alfaromeo.ini", "[maker]\nname = Alfa\ncountry = IT\n") + write_file("makers", "kia.ini", "[maker]\nname = Kia\ncountry = KR\n");
    const db::ModMakers mm = db::ModMakers::read(list, makers, tuners, countries);
    CHECK(mm.makers().size() == 1 && mm.statuses().size() == 3);
    if (!mm.makers().empty()) {
        const db::ModMakerDef& v = mm.makers()[0];
        CHECK(v.key == "voltra" && v.maker == 79 && v.tuner == 97 && v.country_number == 3);
        CHECK(mm.named("VOLTRA") == &v && mm.by_maker(79) == &v);
        const std::optional<db::ModCars::Picture> icon = mm.picture("image/piece/tuner_logo2/voltra.png"), logo = mm.picture("piece/tuner_logo/voltra.img");
        CHECK(icon && logo && icon->png.size() > 20 && icon->png.compare(icon->png.size() - 22, 22, "images/voltra_icon.png") == 0 && logo->png.find("voltra_logo") != std::string::npos);
        CHECK(!mm.picture("piece/tuner_logo/toyota.img"));
        // The tune shop's left picture: no `shop`, the disc's plain one.
        const std::optional<db::ModCars::Picture> shop = mm.picture("/piece/tuneshop_left/voltra.img");
        CHECK(shop && shop->png.empty() && shop->disc == db::ModMakers::kPlainShop);
    }
    // A tuner: no country needed, a brand number only, its `shop` at the plain picture's size.
    m = db::parse_mod_maker(kTuner, "turbotek", &error);
    CHECK(m && m->tuner_kind && m->country.empty() && m->shop == "images/turbotek_shop.png");
    CHECK(!db::parse_mod_maker("[maker]\nname = X\nkind = garage\n", "x", &error) && error.find("kind") != std::string::npos);
    const db::ModMakers mt = db::ModMakers::read(tuner_list(), makers, tuners, countries);
    const db::ModMakerDef* t = mt.by_key("turbotek");
    CHECK(mt.makers().size() == 2 && t && t->tuner_kind && t->maker == -1 && t->tuner == 98 && t->country_number == -1);
    CHECK(mt.by_maker(-1) == nullptr && mt.by_key("voltra") && mt.by_key("voltra")->maker == 79);
    const std::optional<db::ModCars::Picture> shop = mt.picture("/piece/tuneshop_left/turbotek.img");
    CHECK(shop && shop->disc == db::ModMakers::kPlainShop && shop->png.find("turbotek_shop.png") != std::string::npos);
    CHECK(!mt.picture("image/piece/tuneshop_left/turbotek.png"));
}

// Windows' mod files: the file layer lists them with backslashes ("<mods>\\<mod>\\makers\\<file>"), read alike.
TEST(mod_files_with_backslashes) {
    CHECK(db::mod_file_in("C:\\Users\\p\\mods\\voltra\\makers\\voltra.ini", "makers") && db::mod_file_in("C:\\mods\\v/cars\\one.ini", "cars"));
    CHECK(!db::mod_file_in("C:\\mods\\v\\events\\cup.ini", "cars") && !db::mod_file_in("C:\\mods\\mycars\\one.ini", "cars"));
    CHECK(db::mod_file_name_at("C:\\mods\\v\\cars\\one.ini") == 15 && db::mod_file_name_at("one.ini") == 0);
    CHECK(db::mod_folder_of("C:\\mods\\v\\cars\\one.ini", "cars") == "C:\\mods\\v\\" && db::mod_folder_of("/m/v/makers/x.ini", "makers") == "/m/v/");
    CHECK(db::mod_folder_of("C:\\mods\\v\\one.ini", "cars") == "C:\\mods\\v\\");
    db::ModCarDef car;
    car.file = "D:\\GT4R\\mods\\voltra\\cars\\voltra_one_26.ini";
    CHECK(car.folder() == "D:\\GT4R\\mods\\voltra\\");
    // A maker file named so is one (its status kept, named by its key) though not read here; a car's file is passed over.
    const db::ModMakers mm = db::ModMakers::read("m\tD:\\GT4R\\mods\\m\\makers\\Kia.INI\nm\tD:\\GT4R\\mods\\m\\cars\\k.ini\n", {}, {}, {});
    CHECK(mm.makers().empty() && mm.statuses().size() == 1 && mm.statuses()[0].key == "kia" && !mm.statuses()[0].error.empty());
}

// The maker's car is its car (its maker, brand and country), at its dealer on the USA page, the dealer's page with its logo,
// its car for sale there; the pages and the app name it.
TEST(disc_mod_maker_dealer) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("no Gran Turismo 4 disc");
    std::unique_ptr<menu::Runtime> rt = menus_with(*disc, the_list());
    auto press = [&](std::initializer_list<menu::Key> keys) {
        for (menu::Key k : keys) rt->key(k), rt->settle();
    };
    auto page = [&] { return rt->current_page() ? rt->current_page()->name : std::string(); };
    auto focus = [&] { return rt->focused() ? rt->focused()->name : std::string(); };
    menu::GameState& game = rt->game();
    game.card.has_game_data = true, game.username = "Player", game.money = 500000;
    rt->boot();
    rt->start_project(rt->first_project());
    rt->settle();
    if (page() == "MovieRoot") press({menu::Key::Start});
    CHECK(rt->finished() && rt->advance());
    rt->settle();
    press({menu::Key::Down, menu::Key::Accept});
    CHECK(rt->finished() && rt->wanted_project() == "gtmode" && rt->advance());
    rt->settle();
    // The car's row: the maker's numbers and country.
    menu::Database& d = menu::natives_of(*rt)->db();
    const db::ModMakerDef* v = d.db ? d.db->mod_makers().by_key("voltra") : nullptr;
    CHECK(v != nullptr);
    if (!v) return;
    const ByteSpan row = d.car_row("voltra_one_26");
    CHECK(row.size() > 0x10 && row[0x0F] == v->maker && row[0x10] == v->tuner && v->country_number >= 0 && row[0x0E] == v->country_number);
    CHECK(d.names.makers[v->maker] == "voltra" && d.names.tuners[v->tuner] == "voltra");
    std::printf("  voltra: maker %d, tuner %d, country %d\n", v->maker, v->tuner, v->country_number);
    // The USA page lists it after the disc's dealers.
    const script::Value usa = rt->vm().lookup("GTmodeProject::NationData::usa_dealers");
    CHECK(usa.items() && !usa.items()->empty() && usa.items()->back().as_string() == "voltra");
    const script::Value list = rt->vm().lookup("GTmodeProject::NewCarData::voltra_carlist");
    CHECK(list.items() && list.items()->size() == 1 && (*list.items())[0].as_string() == "voltra_one_26");
    rt->set_focus(*rt->current_page(), rt->current_page()->child("ScrollWindow")->child("clip")->child("space")->child("DealerUSA"));
    press({menu::Key::Accept});
    CHECK(page() == "NationRoot");
    std::shared_ptr<menu::LiveWidget> item;
    std::function<void(menu::LiveWidget&)> find = [&](menu::LiveWidget& w) {
        for (const auto& c : w.children) {
            if (item) return;
            if (c->name == "voltra") item = c;
            else find(*c);
        }
    };
    find(*rt->current_page());
    CHECK(item != nullptr);
    if (!item) return;
    const std::shared_ptr<menu::LiveWidget> title = item->child("title");
    CHECK(title && title->get("image_path").to_string() == "image/piece/tuner_logo2/voltra.png");
    rt->set_focus(*rt->current_page(), item);
    press({menu::Key::Accept});
    const std::shared_ptr<menu::LiveWidget> new_cars = page() == "DealerRoot" ? rt->current_page()->child("New") : nullptr;
    CHECK(new_cars && new_cars->shown()); // (its new cars offered; the European and Japanese pages focus another button first)
    if (new_cars) rt->set_focus(*rt->current_page(), new_cars), rt->settle();
    const std::shared_ptr<menu::LiveWidget> logo = rt->current_page()->child("Logo");
    CHECK(logo && logo->get("image_path").to_string() == "piece/tuner_logo/voltra.img");
    const std::optional<db::ModPicture> p = d.db->mod_picture("piece/tuner_logo/voltra.img");
    CHECK(p && p->png.find("voltra_logo.png") != std::string::npos);
    press({menu::Key::Accept});
    CHECK(page() == "BuyCarRoot");
    // The pages' and the app's name of the maker (the car picker's and the save editor's makers).
    CHECK(rt->translate(rt->vm().lookup("GTmodeProject::NationRoot"), "TunerName", "voltra") == "Voltra");
    menu::SaveEditor editor(reader(*disc, the_list()), menus_config(*disc));
    editor.start(menu::GameState{});
    const auto car = std::find_if(editor.cars().begin(), editor.cars().end(), [](const menu::SaveEditor::CarKind& k) { return k.label == "voltra_one_26"; });
    CHECK(car != editor.cars().end() && car->maker == "Voltra" && car->maker_key == "voltra");
    const menu::CarDatabase cdb(reader(*disc, the_list()), menus_config(*disc));
    const menu::CarDatabase::Car* c = cdb.car("voltra_one_26");
    CHECK(c && c->maker == "Voltra");
    if (c) std::printf("  the Car database: %s, %s, %s\n", c->name.c_str(), c->maker.c_str(), c->country.c_str());
    bool clean = true;
    for (const std::string& line : rt->log())
        if (line.find("script error") != std::string::npos) clean = false, std::printf("  %s\n", line.c_str());
    CHECK(clean);
}

// Arcade's makers' page: the maker's button (its own picture, at half its size as the page puts every maker's) on its
// country's row, and its car on the car page behind it.
TEST(disc_mod_maker_arcade) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("no Gran Turismo 4 disc");
    std::unique_ptr<menu::Runtime> rt = menus_with(*disc, the_list());
    auto press = [&](std::initializer_list<menu::Key> keys) {
        for (menu::Key k : keys) rt->key(k), rt->settle();
    };
    auto page = [&] { return rt->current_page() ? rt->current_page()->name : std::string(); };
    rt->game().card.has_game_data = true, rt->game().username = "Player";
    rt->boot();
    rt->start_project(rt->first_project());
    rt->settle();
    if (page() == "MovieRoot") press({menu::Key::Start});
    CHECK(rt->finished() && rt->advance());
    rt->settle();
    press({menu::Key::Accept}); // Arcade: single race
    press({menu::Key::Accept}); // a category
    press({menu::Key::Accept}); // its first course
    if (page() == "CourseRoot") press({menu::Key::Accept}); // (its direction)
    CHECK(page() == "MakerRoot");
    if (page() != "MakerRoot") return;
    const script::Value usa = rt->vm().lookup("ArcadeProject::MakerData::usa_makers");
    CHECK(usa.items() && !usa.items()->empty() && usa.items()->back().as_string() == "voltra");
    const std::shared_ptr<menu::LiveWidget> space = rt->current_page()->child("ScrollWindow")->child("clip")->child("space");
    std::shared_ptr<menu::LiveWidget> item;
    for (const auto& c : space->children)
        if (c->name == "voltra") item = c;
    CHECK(item != nullptr);
    if (!item) return;
    const std::shared_ptr<menu::LiveWidget> bg = item->child("bg");
    std::printf("  voltra's button: %.0f x %.0f at (%.0f, %.0f), %s\n", item->get("w").as_float(), item->get("h").as_float(), item->get("x").as_float(),
                item->get("y").as_float(), bg ? bg->data.text("image_path").c_str() : "-");
    CHECK(bg && bg->data.text("image_path") == "image/piece/tuner_logo2/voltra.png");
    CHECK(item->get("w").as_float() == 64.0f && item->get("h").as_float() == 42.0f); // (its 128 x 84 picture, halved)
    rt->set_focus(*rt->current_page(), item);
    press({menu::Key::Accept});
    CHECK(page() == "CarRoot");
    const std::shared_ptr<menu::LiveWidget> car_page = rt->open_pages().back();
    const std::shared_ptr<menu::LiveWidget> face = car_page ? car_page->child("CarFace") : nullptr;
    CHECK(face && face->data.text("car_code") == "voltra_one_26");
    bool clean = true;
    for (const std::string& line : rt->log())
        if (line.find("script error") != std::string::npos) clean = false, std::printf("  %s\n", line.c_str());
    CHECK(clean);
}

// A mod tuner: its button in the Tuners hall (the mod's icon; listed with no cars of its own: an empty list of complete
// cars), its tune shop straight from the hall (the mod's picture down its left side); a car under its brand: the donor's
// maker, the tuner's brand.
TEST(disc_mod_tuner_hall) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("no Gran Turismo 4 disc");
    std::unique_ptr<menu::Runtime> rt = menus_with(*disc, tuner_list());
    auto press = [&](std::initializer_list<menu::Key> keys) {
        for (menu::Key k : keys) rt->key(k), rt->settle();
    };
    auto page = [&] { return rt->current_page() ? rt->current_page()->name : std::string(); };
    menu::GameState& game = rt->game();
    game.card.has_game_data = true, game.username = "Player", game.money = 500000;
    rt->boot();
    rt->start_project(rt->first_project());
    rt->settle();
    if (page() == "MovieRoot") press({menu::Key::Start});
    CHECK(rt->finished() && rt->advance());
    rt->settle();
    press({menu::Key::Down, menu::Key::Accept});
    CHECK(rt->finished() && rt->wanted_project() == "gtmode" && rt->advance());
    rt->settle();
    menu::Database& d = menu::natives_of(*rt)->db();
    const db::ModMakerDef* t = d.db ? d.db->mod_makers().by_key("turbotek") : nullptr;
    CHECK(t != nullptr && t->tuner_kind);
    if (!t) return;
    // Its car: the donor's maker, the tuner's brand.
    const ByteSpan row = d.car_row("turbotek_wrx_26"), donor = d.car_row("impreza_wrx_sti_00");
    CHECK(row.size() > 0x10 && donor.size() > 0x10 && row[0x0F] == donor[0x0F] && row[0x10] == t->tuner);
    CHECK(d.names.tuners[t->tuner] == "turbotek");
    const script::Value hall = rt->vm().lookup("GTmodeProject::NationData::tuners_dealers");
    CHECK(hall.items() && !hall.items()->empty() && hall.items()->back().as_string() == "turbotek");
    CHECK(rt->vm().lookup("GTmodeProject::NationData::turbotek").to_string() == rt->vm().lookup("GTmodeProject::NationData::tuner_hall").to_string());
    const script::Value complete = rt->vm().lookup("GTmodeProject::CompleteCarData::turbotek_carlist");
    CHECK(complete.items() && complete.items()->empty());
    // The Tuners hall from the map.
    rt->set_focus(*rt->current_page(), rt->current_page()->child("ScrollWindow")->child("clip")->child("space")->child("TunerCar"));
    press({menu::Key::Accept});
    CHECK(page() == "NationRoot");
    std::shared_ptr<menu::LiveWidget> item, disc_item;
    std::function<void(menu::LiveWidget&)> find = [&](menu::LiveWidget& w) {
        for (const auto& c : w.children) {
            if (c->name == "turbotek" && !item) item = c;
            else if (c->name == "hks" && !disc_item) disc_item = c;
            else find(*c);
        }
    };
    find(*rt->current_page());
    CHECK(item != nullptr && disc_item != nullptr);
    if (!item) return;
    const std::shared_ptr<menu::LiveWidget> title = item->child("title");
    CHECK(title && title->get("image_path").to_string() == "image/piece/tuner_logo2/turbotek.png");
    if (disc_item && disc_item->child("title"))
        std::printf("  the hall's buttons: hks %.0f x %.0f, turbotek %.0f x %.0f\n", disc_item->child("title")->get("w").as_float(),
                    disc_item->child("title")->get("h").as_float(), title->get("w").as_float(), title->get("h").as_float());
    // A tuner of the hall opens its tune shop (NationRoot: the nation `tuners`).
    rt->set_focus(*rt->current_page(), item);
    press({menu::Key::Accept});
    CHECK(page() == "TuningRoot");
    std::shared_ptr<menu::LiveWidget> left;
    std::function<void(menu::LiveWidget&)> find_left = [&](menu::LiveWidget& w) {
        for (const auto& c : w.children) {
            if (left) return;
            if (c->get("image_path").to_string().find("tuneshop_left/") != std::string::npos) left = c;
            else find_left(*c);
        }
    };
    if (rt->current_page()) find_left(*rt->current_page());
    CHECK(left && left->get("image_path").to_string() == "/piece/tuneshop_left/turbotek.img");
    const std::optional<db::ModPicture> p = d.db->mod_picture("/piece/tuneshop_left/turbotek.img");
    CHECK(p && p->png.find("turbotek_shop.png") != std::string::npos);
    bool clean = true;
    for (const std::string& line : rt->log())
        if (line.find("script error") != std::string::npos) clean = false, std::printf("  %s\n", line.c_str());
    CHECK(clean);
}
