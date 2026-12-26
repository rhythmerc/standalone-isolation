#include "formats/lights.h"

#include <cstring>

namespace iso {

Light make_light(const std::array<float, 16>& transform, const uint8_t* constants, const Material* material) {
    auto number = [&](size_t at) { float f; std::memcpy(&f, &constants[at], 4); return f; };
    Light l;
    l.position = {transform[12], transform[13], transform[14]};
    for (size_t a = 0; a < 3; a++) l.axis[a] = {transform[a * 4], transform[a * 4 + 1], transform[a * 4 + 2]};
    l.color = {number(0), number(4), number(8)};
    l.defocus = number(16); l.begin = number(20); l.near = number(24); l.softness = number(28);
    l.bias = number(32); l.outer = number(36); l.inner = number(40); l.radius = number(44); l.end = number(52); l.aspect = number(84); l.gloss = number(88);
    l.visibility = constants[96] / 255.0f;
    l.bounce = 4 * (constants[98] / 255.0f) * (constants[98] / 255.0f);
    l.type = constants[99];
    std::memcpy(&l.features, &constants[102], 2);
    if ((l.features & Light::Gobo) && l.type == Light::Spot && material && !material->textures.empty()) l.gobo = material->textures[0];
    return l;
}

std::vector<Light> level_lights(const Level& level, const Materials& materials) {
    constexpr int kDeferredLights = 27; // the shader family
    std::vector<Light> lights;
    for (const Placement& p : level.placements) {
        if (p.count <= 0 || (p.cull & 4)) continue;
        const Renderable& r = level.renderables.at(size_t(p.first));
        const int shader = materials.materials.at(size_t(r.material)).shader;
        if (materials.shaders.at(size_t(shader)).family != kDeferredLights) continue;
        lights.push_back(make_light(p.transform, p.constants.data(), &materials.materials[size_t(r.material)]));
    }
    return lights;
}

} // namespace iso
