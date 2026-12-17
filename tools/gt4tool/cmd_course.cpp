// gt4tool course-glb / course-import: a course file as a .glb and back (src/gt4r/formats/course/course_glb.h,
// docs/formats/course.md "The course as a .glb").
//
//   gt4tool course-glb <disc> <course> <out.glb> [nomodels] [notextures]   the course `crs/<course>` as a .glb
//   gt4tool course-import <course.glb> <out>                                the course file the .glb holds, its road
//                                                                            layer's surfaces and light values in it

#include "gt4r/disc/disc.h"
#include "gt4r/formats/course/course_glb.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace gt4r::tool {

namespace {

bool save(const std::string& path, const Bytes& data) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(f);
}

} // namespace

int cmd_course_glb(Disc& disc, const std::vector<std::string>& a) {
    const std::string path = a[0].find('/') == std::string::npos ? "crs/" + a[0] : a[0];
    const gt3r::Volume::Entry* e = disc.volume().find(path);
    if (!e) {
        std::fprintf(stderr, "error: no such course: %s\n", path.c_str());
        return 1;
    }
    course::CourseGlbOptions o;
    for (size_t i = 2; i < a.size(); ++i) {
        if (a[i] == "nomodels") o.models = false;
        else if (a[i] == "notextures") o.textures = false;
        else return std::fprintf(stderr, "error: unknown option %s\n", a[i].c_str()), 1;
    }
    const Bytes glb = course::export_course_glb(disc.volume().read(*e), path.substr(path.rfind('/') + 1), o);
    if (!save(a[1], glb)) return std::fprintf(stderr, "error: cannot write %s\n", a[1].c_str()), 1;
    std::printf("%s: %zu bytes\n", a[1].c_str(), glb.size());
    return 0;
}

// The commands that take no disc; -1 when the arguments are none of them.
int course_main(int argc, char** argv) {
    if (argc < 2 || std::strcmp(argv[1], "course-import") != 0) return -1;
    if (argc != 4) {
        std::fprintf(stderr, "usage: gt4tool course-import <course.glb> <out>\n");
        return 2;
    }
    try {
        std::ifstream f(argv[2], std::ios::binary);
        if (!f) return std::fprintf(stderr, "error: cannot read %s\n", argv[2]), 1;
        const Bytes glb((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const Bytes out = course::import_course_glb(glb);
        if (!save(argv[3], out)) return std::fprintf(stderr, "error: cannot write %s\n", argv[3]), 1;
        std::printf("%s: %zu bytes\n", argv[3], out.size());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}

} // namespace gt4r::tool
