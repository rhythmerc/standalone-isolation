#include "formats/lights.h"

#include <cstring>

namespace iso {

std::vector<Light> level_lights(const Level& level, const Materials& materials) {
    constexpr int kDeferredLights = 27; // the shader family
    std::vector<Light> lights;
    for (const Placement& p : level.placements) {
        if (p.count <= 0 || (p.cull & 4)) continue;
        const Renderable& r = level.renderables.at(size_t(p.first));
        const int shader = materials.materials.at(size_t(r.material)).shader;
        if (materials.shaders.at(size_t(shader)).family != kDeferredLights) continue;
        auto number = [&](size_t at) { float f; std::memcpy(&f, &p.constants[at], 4); return f; };
        Light l;
        l.position = {p.transform[12], p.transform[13], p.transform[14]};
        for (size_t a = 0; a < 3; a++) l.axis[a] = {p.transform[a * 4], p.transform[a * 4 + 1], p.transform[a * 4 + 2]};
        l.color = {number(0), number(4), number(8)};
        l.defocus = number(16); l.begin = number(20); l.near = number(24); l.softness = number(28);
        l.bias = number(32); l.outer = number(36); l.inner = number(40); l.radius = number(44); l.end = number(52); l.gloss = number(88);
        l.visibility = p.constants[96] / 255.0f;
        l.type = p.constants[99];
        std::memcpy(&l.features, &p.constants[102], 2);
        lights.push_back(l);
    }
    return lights;
}

} // namespace iso
