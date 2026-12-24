// What a level's lights hold: each value's spread by type, and which way spots point.
#include "formats/lights.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

using namespace iso;

int main(int argc, char** argv) try {
    if (argc < 2) return std::fprintf(stderr, "light_check <level folder>\n"), 2;
    const Level level = load_level(argv[1]);
    const std::vector<Light> lights = level_lights(level, load_materials(argv[1]));
    std::map<int, std::vector<const Light*>> types;
    for (const Light& l : lights) types[l.type].push_back(&l);
    std::printf("lights %zu\n", lights.size());
    for (auto& [type, list] : types) {
        std::printf("type %d: %zu\n", type, list.size());
        auto spread = [&](const char* name, auto value) {
            std::vector<float> v;
            for (const Light* l : list) v.push_back(value(*l));
            std::sort(v.begin(), v.end());
            std::printf("  %-10s %9.3f %9.3f %9.3f %9.3f %9.3f\n", name, double(v[0]), double(v[v.size() / 10]), double(v[v.size() / 2]), double(v[v.size() * 9 / 10]), double(v.back()));
        };
        spread("color most", [](const Light& l) { return std::max({l.color[0], l.color[1], l.color[2]}); });
        spread("visibility", [](const Light& l) { return l.visibility; });
        spread("begin", [](const Light& l) { return l.begin; });
        spread("end", [](const Light& l) { return l.end; });
        spread("near", [](const Light& l) { return l.near; });
        spread("defocus", [](const Light& l) { return l.defocus; });
        spread("softness", [](const Light& l) { return l.softness; });
        spread("bias", [](const Light& l) { return l.bias; });
        spread("outer", [](const Light& l) { return l.outer; });
        spread("inner", [](const Light& l) { return l.inner; });
        spread("radius", [](const Light& l) { return l.radius; });
        for (size_t a = 0; a < 3; a++) {
            char name[16];
            std::snprintf(name, sizeof name, "axis %zu len", a);
            spread(name, [a](const Light& l) { return std::hypot(l.axis[a][0], l.axis[a][1], l.axis[a][2]); });
            std::snprintf(name, sizeof name, "axis %zu up", a);
            spread(name, [a](const Light& l) { return l.axis[a][1] / std::max(1e-6f, std::hypot(l.axis[a][0], l.axis[a][1], l.axis[a][2])); });
        }
        std::map<int, size_t> bits;
        for (const Light* l : list) for (int b = 0; b < 16; b++) bits[b] += (l->features >> b) & 1;
        std::printf("  features:");
        for (auto [b, n] : bits) if (n) std::printf(" %d:%zu", b, n);
        std::printf("\n");
    }
} catch (const std::exception& e) {
    return std::fprintf(stderr, "light_check: %s\n", e.what()), 1;
}
