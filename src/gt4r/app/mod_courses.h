#pragma once
// Mods' own courses for the app's own course lists (quick race, event creator): each courses/<label>.ini of an enabled
// mod ([course] name, cars), its course file crs/<label> in the mod's files/. The disc's menus do not list them.
#include "base/config.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace gt4r {

struct ModCourse {
    std::string label; // the file's name, without .ini
    std::string name;  // [course] name, else the label
    int cars = 6;      // [course] cars: the most cars on it, the player's included
};

// The enabled mods' courses that have a course file and that `taken` (the disc's) does not have, the first mod giving
// a label winning.
inline std::vector<ModCourse> mod_courses(const gt3r::Vfs& vfs, const std::set<std::string>& taken) {
    std::vector<ModCourse> out;
    std::set<std::string> seen = taken;
    for (const gt3r::ModInfo& m : vfs.mods()) {
        if (!m.active()) continue;
        for (const std::string& file : m.courses) {
            std::string label = file.substr(file.find_last_of("/\\") + 1);
            if (label.size() <= 4) continue;
            label.resize(label.size() - 4);
            if (label.rfind("l_", 0) == 0 || seen.count(label) || !vfs.exists("crs/" + label)) continue;
            const std::optional<gt3r::IniDocument> ini = gt3r::IniDocument::load(file);
            if (!ini) continue;
            ModCourse c;
            c.label = label;
            c.name = ini->get("course", "name").value_or(label);
            if (c.name.empty()) c.name = label;
            if (const std::optional<std::string> n = ini->get("course", "cars")) c.cars = std::clamp(std::atoi(n->c_str()), 1, 6);
            seen.insert(label);
            out.push_back(std::move(c));
        }
    }
    return out;
}

} // namespace gt4r
