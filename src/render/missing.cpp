// What the game shows and we do not draw: docs/RENDERER.md, "What is not drawn". Each thing the game shows is held against what was made for it.

#include "render/chain.h"
#include "render/level_renderer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace iso {
namespace {

// What was looked at. Anything else is news. (The names are CathodeLib's, ShaderTypes.cs.)
struct Known { int family; Missing::State state; const char* what; uint64_t with = 0; }; // with: only if its shader has one of these features; the first that fits counts
constexpr uint64_t kBlack = uint64_t(1) << 63; // (of family 61, no feature of its shader: the color it is given)
constexpr Known kKnown[] = {
    {12, Missing::Settled, "PARTICLE that hangs before the camera, wherever it looks: not in a headset", uint64_t(1) << 9},
    {12, Missing::ToDo, "PARTICLE that bends what is behind it", uint64_t(1) << 22},
    {12, Missing::ToDo, "PARTICLE with a feature particles.cpp does not know"},
    {13, Missing::ToDo, "RIBBON"},
    {24, Missing::ToDo, "SKIN_OCCLUSION, on characters' heads"},
    {30, Missing::ToDo, "DECAL: blood, burns, acid, cracks"},
    {31, Missing::ToDo, "FOGPLANE without a picture"},
    {32, Missing::ToDo, "FOGSPHERE that lamps light"},
    {43, Missing::ToDo, "REFRACTION: bends what is behind it"},
    {51, Missing::ToDo, "EFFECT_OVERLAY: boxes of fog"},
    {52, Missing::ToDo, "TERRAIN"},
    {53, Missing::ToDo, "NONINTERACTIVE_WATER"},
    {55, Missing::ToDo, "PLANET: a planet, its glow and its sun"},
    {61, Missing::Settled, "LIGHT_DECAL, but black: it adds nothing", kBlack},
    {61, Missing::ToDo, "LIGHT_DECAL: a small lamp's light on itself"},
    {62, Missing::ToDo, "VOLUME_LIGHT: a lamp's light in the air"},
    {33, Missing::Settled, "DEBUG: the makers' own"},
    {42, Missing::Settled, "OCCLUSION_CULLING: tells the game what hides what, not seen"},
};

} // namespace

void LevelRenderer::note(const LiveObject& o) {
    if (!o.count || size_t(o.first) + o.count > level_.renderables.size()) return;
    const auto owned = owned_.find(o.id);
    const Place* const place = owned != owned_.end() && owned->second >= 0 ? &places_[size_t(owned->second)] : nullptr;
    const auto figure = figures_.find(o.id);
    const bool special = hazes_.contains(o.id) || emitters_.contains(o.id) || o.type == 0;
    const bool placeless = !place && figure == figures_.end() && !special && o.type != 1 && o.type != 4; // (characters need no place)
    if (!judged_.insert({o.first, o.count, placeless}).second && !count_missing) return;
    const auto drawn = [&](int k) {
        if (special && k == int(o.first)) return true;
        if (figure != figures_.end()) return std::any_of(figure->second.parts.begin(), figure->second.parts.end(), [&](const FigurePart& p) { return p.renderable == k; });
        if (!place) return false;
        return std::any_of(place->parts.begin(), place->parts.end(), [&](int p) { return parts_[size_t(p)].renderable == k; });
    };
    const auto shader = [&](int k) -> const Shader* {
        const Renderable& r = level_.renderables[size_t(k)];
        return r.material < 0 || r.material_source ? nullptr : &materials_.shaders[size_t(materials_.materials[size_t(r.material)].shader)];
    };
    // (its farther shapes count as it does, but not those that only throw shadows or stop bullets)
    for (const Chosen& c : chain(level_, int(o.first), o.count, [](int) { return true; }).parts) {
        if (drawn(c.renderable)) continue;
        const Shader* const s = shader(c.renderable);
        const int family = s ? s->family : -1;
        if (family == 64 && place && std::any_of(visors_.begin(), visors_.end(), [&](const Visor& v) { return v.place == owned->second; })) continue;
        const Renderable& r = level_.renderables[size_t(c.renderable)];
        const std::string model = r.model < 0 ? "(no model)" : r.model_source ? "(a model all levels share)" : level_.submeshes[size_t(r.model)].model;
        uint64_t has = s ? s->features : 0;
        if (float color[3]; family == 61) {
            std::memcpy(color, o.constants, sizeof color);
            if (std::max({color[0], color[1], color[2]}) < 0.01f) has |= kBlack;
        }
        const Known* const known = placeless ? std::end(kKnown) : std::find_if(std::begin(kKnown), std::end(kKnown), [&](const Known& k) { return k.family == family && (!k.with || has & k.with); });
        Missing& m = missing_[{family, placeless ? -1 : int(known - std::begin(kKnown))}];
        if (m.at.empty()) {
            m.family = family, m.placeless = placeless;
            if (known != std::end(kKnown)) m.state = known->state, m.what = known->what;
        }
        const gr::Vec3 at{o.rows[3], o.rows[7], o.rows[11]};
        if (s) m.features[s->features].insert_or_assign(o.id, at);
        const bool fresh = m.at.insert_or_assign(o.id, at).second;
        const auto [it, news] = m.models.try_emplace(model, 0);
        it->second += fresh;
        if (news && m.state == Missing::New && !count_missing)
            std::printf("missing: %s is shown at %.1f %.1f %.1f and not drawn: family %d%s\n", model.c_str(), double(at.x), double(at.y), double(at.z), family, placeless ? ", with no place left for it" : "");
    }
}

void LevelRenderer::missing_near(const gr::Vec3& eye) {
    for (auto& [key, m] : missing_) for (const auto& [id, at] : m.at) m.nearest = std::min(m.nearest, gr::length(at - eye));
}

std::vector<Missing> LevelRenderer::missing() const {
    std::vector<Missing> out;
    for (const auto& [key, m] : missing_) out.push_back(m);
    std::stable_sort(out.begin(), out.end(), [](const Missing& a, const Missing& b) { return a.state != b.state ? a.state < b.state : a.at.size() > b.at.size(); });
    return out;
}

} // namespace iso
