// Fog and beams of light: the game's balls of fog (CA_FOGSPHERE) and the sheets that stand for light in dusty air (CA_FOGPLANE). Both go into
// the particles' small picture, as light. The fog adds and hides; the beams only add. docs/RENDERER.md, "Fog and beams of light".
#include "render/level_renderer.h"

#include "render/shaders/spirv/fog_frag.h"
#include "render/shaders/spirv/fog_vert.h"
#include "render/shaders/spirv/fog_vert_multiview.h"
#include "render/shaders/spirv/shaft_frag.h"
#include "render/shaders/spirv/shaft_vert.h"
#include "render/shaders/spirv/shaft_vert_multiview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace iso {
namespace {
constexpr uint64_t bit(int k) { return uint64_t(1) << k; }
constexpr int kFogFamily = 32, kShaftFamily = 31;
constexpr size_t kMostAtOnce = 64; // haze.glsl's MOST
// The features' numbers (CathodeLib's ShaderTypes.cs). The fog's:
constexpr uint64_t kCutShort = bit(4), kDense = bit(5), kSoftly = bit(6), kFades = bit(9), kFadesAgain = bit(10), kFogKnown = bit(0) | bit(1) | bit(2) | kCutShort | kDense | kSoftly | kFades | kFadesAgain | bit(11) | bit(13);
// The beams':
constexpr uint64_t kTurns = bit(0), kStarts = bit(5), kDust = bit(6), kPicture = bit(8), kSoftEdge = bit(9), kShaftKnown = bit(0) | bit(1) | bit(2) | bit(3) | bit(4) | kStarts | kDust | kPicture | kSoftEdge;
constexpr float kLeast = 0.0003f; // of a white's light: less is not to be seen on black
struct Corner { float at[3], normal[3], uv[2], color[4]; };
void fail(const char* what) { throw std::runtime_error(std::string("haze: ") + what + ": " + SDL_GetError()); }
} // namespace

void LevelRenderer::find_haze(gr::Uploader& up, const Level& level) {
    std::map<int, int> sheet_of; // by model
    for (size_t k = 0; k < level.renderables.size(); k++) {
        const Renderable& r = level.renderables[k];
        if (r.material_source || r.model_source || r.material < 0 || r.model < 0 || size_t(r.material) >= materials_.materials.size()) continue;
        const size_t m = size_t(r.material);
        const Shader& s = materials_.shaders[size_t(materials_.materials[m].shader)];
        if (s.family == kFogFamily && s.features & kDense && !(s.features & ~kFogKnown)) fogs_[int(k)] = s.features;
        if (s.family != kShaftFamily || s.features & ~kShaftKnown || (s.features & (kDust | kPicture)) != (kDust | kPicture)) continue;
        auto picture = [&](size_t slot) -> SDL_GPUTexture* {
            const TextureRef* t = materials_.texture(m, slot);
            if (!t) return nullptr;
            const auto [it, first] = held_.try_emplace({t->source, t->index}, nullptr);
            if (first) { const TexturePack& pack = t->source ? shared_ : own_; it->second = texture(up, pack, pack.textures[size_t(t->index)]); }
            return it->second;
        };
        auto place = [&](size_t parameter, float otherwise) { const float* p = materials_.vertex_parameter(m, parameter, 1); return p ? *p : otherwise; };
        auto pixel = [&](size_t parameter, float otherwise) { const float* p = materials_.parameter(m, parameter, 1); return p ? *p : otherwise; };
        Shaft shaft{-1, picture(0), picture(2), place(1, 1), place(2, 0), s.features & kStarts ? place(3, 0) : 0, s.features & kSoftEdge ? pixel(4, 0) * 10 : 0, pixel(5, 1), pixel(16, 0), pixel(17, 1), (s.features & kTurns) != 0};
        if (!shaft.dust || !shaft.beam) continue;
        const auto [it, first] = sheet_of.try_emplace(r.model, -1);
        if (first) {
            const Submesh& sub = level.submeshes[size_t(r.model)];
            const Mesh mesh = decode(sub, level.formats[size_t(sub.format)]);
            if (mesh.uvs.size() != mesh.positions.size() || mesh.normals.size() != mesh.positions.size() || mesh.indices.empty()) continue;
            std::vector<Corner> corners(mesh.positions.size());
            float reach = 0;
            for (size_t c = 0; c < corners.size(); c++) {
                std::copy_n(mesh.positions[c].data(), 3, corners[c].at), std::copy_n(mesh.normals[c].data(), 3, corners[c].normal), std::copy_n(mesh.uvs[c].data(), 2, corners[c].uv);
                for (size_t a = 0; a < 4; a++) corners[c].color[a] = mesh.colors.empty() ? 1 : mesh.colors[c][a];
                reach = std::max(reach, std::hypot(corners[c].at[0], corners[c].at[1], corners[c].at[2]));
            }
            it->second = int(sheets_.size());
            sheets_.push_back({up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, corners.data(), Uint32(corners.size() * sizeof(Corner))),
                               up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, mesh.indices.data(), Uint32(mesh.indices.size() * 2)), Uint32(mesh.indices.size()), reach});
        }
        shaft.sheet = it->second;
        if (shaft.sheet >= 0) shafts_.emplace(int(k), shaft);
    }
    if (!fogs_.empty()) { // a ball of 128 faces, none of which cuts into the round one
        std::vector<gr::Vec3> way{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        std::vector<Uint16> faces;
        for (const Uint16 x : {0, 1}) for (const Uint16 y : {2, 3}) for (const Uint16 z : {4, 5}) {
            const bool turned = (x + y + z) & 1; // (all of them seen from outside the same way round)
            faces.insert(faces.end(), {x, turned ? y : z, turned ? z : y});
        }
        for (int split = 0; split < 2; split++) {
            std::map<std::pair<Uint16, Uint16>, Uint16> halves;
            auto half = [&](Uint16 a, Uint16 b) {
                const auto [it, first] = halves.try_emplace({std::min(a, b), std::max(a, b)}, Uint16(way.size()));
                if (first) way.push_back(gr::normalize(way[a] + way[b]));
                return it->second;
            };
            std::vector<Uint16> next;
            for (size_t f = 0; f < faces.size(); f += 3) {
                const Uint16 a = faces[f], b = faces[f + 1], c = faces[f + 2], ab = half(a, b), bc = half(b, c), ca = half(c, a);
                next.insert(next.end(), {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
            }
            faces.swap(next);
        }
        float nearest = 1;
        for (size_t f = 0; f < faces.size(); f += 3) {
            const gr::Vec3 a = way[faces[f]], n = gr::normalize(gr::cross(way[faces[f + 1]] - a, way[faces[f + 2]] - a));
            nearest = std::min(nearest, std::abs(gr::dot(n, a)));
        }
        std::vector<float> at;
        for (const gr::Vec3& w : way) at.insert(at.end(), {w.x / nearest, w.y / nearest, w.z / nearest});
        ball_ = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, at.data(), Uint32(at.size() * 4));
        ball_indices_ = up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, faces.data(), Uint32(faces.size() * 2)), ball_count_ = Uint32(faces.size());
    }
    if (!live_) for (size_t k = 0; k < level.placements.size(); k++) { // (all the beams; the level's file does not say how thick its fog is)
        const Placement& p = level.placements[k];
        if (!shafts_.contains(p.first)) continue;
        Haze h{p.first, {}, {}};
        for (size_t a = 0; a < 3; a++) for (size_t c = 0; c < 4; c++) h.rows[a * 4 + c] = p.transform[c * 4 + a];
        std::memcpy(h.numbers, p.constants.data(), sizeof h.numbers);
        hazes_[k + 1] = h;
    }
}

void LevelRenderer::release_haze() {
    SDL_GPUDevice* const d = gpu_.device();
    for (auto* p : {fog_pipeline_, shaft_pipeline_}) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (const Sheet& s : sheets_) SDL_ReleaseGPUBuffer(d, s.corners), SDL_ReleaseGPUBuffer(d, s.indices);
    for (SDL_GPUBuffer* b : {ball_, ball_indices_}) if (b) SDL_ReleaseGPUBuffer(d, b);
}

// 1: what the object is, is fog or a beam that is drawn here.
bool LevelRenderer::follow_haze(const LiveObject& o) {
    if (!fogs_.contains(int(o.first)) && !shafts_.contains(int(o.first))) { hazes_.erase(o.id); return false; }
    if (o.hidden & ~(int(LIVE_OWN) | int(LIVE_GLOWS))) { hazes_.erase(o.id); return true; }
    Haze& h = hazes_[o.id];
    h.renderable = int(o.first);
    std::memcpy(h.rows, o.rows, sizeof h.rows), std::memcpy(h.numbers, o.constants, sizeof h.numbers);
    return true;
}

void LevelRenderer::gather_haze(const Views& views, const std::function<bool(const gr::Vec3&, const gr::Vec3 (&)[3], float)>& in_view) {
    shown_fog_.clear(), shown_shafts_.clear();
    const gr::Vec3 middle = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const float exposure = std::max(look_.exposure, 0.1f);
    auto seen = [&](const gr::Vec3& at, float reach) { const gr::Vec3 half[3] = {{reach, 0, 0}, {0, reach, 0}, {0, 0, reach}}; return in_view(at, half, reach); };
    // A flare taken up burning has the glow it had: the game's own begins with its new fire (Move::Begins).
    if (great_ == Move::All) glows_.clear();
    std::vector<Haze> as_was;
    if (great_ == Move::Begins) for (const Glow& g : glows_) as_was.push_back(g.of), as_was.back().rows[3] = great_at_.x + g.off.x, as_was.back().rows[7] = great_at_.y + g.off.y, as_was.back().rows[11] = great_at_.z + g.off.z;
    const auto add = [&](const Haze& h, bool known) {
        const float* const n = h.numbers;
        float r[12];
        std::copy_n(h.rows, 12, r);
        const Move* const with = known ? nullptr : goes_along(r);
        if (with && with->shows == Move::Begins) return;
        if (with && great_ == Move::All && with->held && fogs_.contains(h.renderable) && n[12] >= 0.02f) glows_.push_back({h, gr::Vec3{r[3], r[7], r[11]} - great_at_});
        const gr::Vec3 at{r[3], r[7], r[11]};
        const float away = gr::length(at - middle);
        if (const auto fog = fogs_.find(h.renderable); fog != fogs_.end()) { // its colour, how strong, how opaque, dense, -, how softly it meets things, where it fades: twice, its size
            if (!effects.fog || !(n[4] > 0) || !(n[5] > 0) || !(n[12] > 0)) return;
            const uint64_t has = fog->second;
            const float size = n[12], brightest = std::max({n[0], n[1], n[2]}) * n[3] * exposure;
            // It is thinner to the 16th from its middle out: past here there is too little to see.
            const float reach = std::min(std::pow(2 * size * n[5] * std::min(n[4], 1.0f) * std::max(brightest, 1.0f) / kLeast, 1 / 16.0f) - 1, 1.0f);
            if (!(reach > 0)) return;
            FogNumbers f{{at.x, at.y, at.z, size}, {n[0] * n[3], n[1] * n[3], n[2] * n[3], std::min(n[4], 1.0f)}, {n[5], has & kSoftly && n[7] > 0 ? 1 / n[7] : 0, reach, has & kCutShort ? 1.0f : 0.0f}, {0, 1, 0, 1}};
            bool gone = false;
            const float nearest = std::max(away - size, 0.0f), farthest = away;
            for (int k = 0; k < 2; k++) if (has & (k ? kFadesAgain : kFades)) { // all of it at the first, none at the second, whichever is nearer
                const float all = n[8 + k * 2], none = n[9 + k * 2];
                if (all == none) return;
                const float by = 1 / (all - none);
                f.fades[k * 2] = by, f.fades[k * 2 + 1] = -none * by;
                gone |= by > 0 ? farthest < none : nearest > none;
            }
            if (!gone && seen(at, size * reach)) shown_fog_.push_back({away, f});
        } else { // when it starts, how far, which way, -, -, its colour, how opaque, how softly it meets things, its dust's speed and size
            const Shaft& s = shafts_.at(h.renderable);
            if (!effects.shafts || !(n[8] > 0) || !(s.thickness > 0)) return;
            const float large = std::sqrt(std::max({r[0] * r[0] + r[4] * r[4] + r[8] * r[8], r[1] * r[1] + r[5] * r[5] + r[9] * r[9], r[2] * r[2] + r[6] * r[6] + r[10] * r[10]}));
            const float reach = sheets_[size_t(s.sheet)].reach * large, start = s.start * n[0], by = 1 / (s.distance * n[1] - start + 1e-5f), angle = s.angle * n[2];
            if (!seen(at, reach)) return;
            ShaftNumbers b{{}, {n[5], n[6], n[7], std::min(n[8], 1.0f)}, {by, -start * by, 1 - angle, angle}, {s.scale * n[11], float(std::fmod(clock_ * double(s.speed * n[10] * s.scale * n[11]), 1.0)), s.thickness, 0}};
            std::copy_n(r, 12, b.rows);
            if (const float soft = s.softness * n[9]; soft > 0) b.dust[3] = 1 / soft;
            if (s.turns) { // its length stays; its face is turned to the eye
                const gr::Vec3 along{r[2], r[6], r[10]}, to = (live_ ? faced_ : middle) - at, face = to - along * (gr::dot(to, along) / std::max(gr::dot(along, along), 1e-8f));
                if (gr::dot(face, face) > 1e-6f) {
                    const float wide = std::sqrt(r[0] * r[0] + r[4] * r[4] + r[8] * r[8]), high = std::sqrt(r[1] * r[1] + r[5] * r[5] + r[9] * r[9]);
                    const gr::Vec3 y = gr::normalize(face), x = gr::normalize(gr::cross(y, along));
                    const float turned[3][2] = {{x.x * wide, y.x * high}, {x.y * wide, y.y * high}, {x.z * wide, y.z * high}};
                    for (int a = 0; a < 3; a++) b.rows[a * 4] = turned[a][0], b.rows[a * 4 + 1] = turned[a][1];
                }
            }
            shown_shafts_.push_back({&s, b});
        }
    };
    for (const auto& [id, h] : hazes_) add(h, false);
    for (const Haze& h : as_was) add(h, true);
    std::stable_sort(shown_fog_.begin(), shown_fog_.end(), [](const ShownFog& a, const ShownFog& b) { return a.away > b.away; });
    std::stable_sort(shown_shafts_.begin(), shown_shafts_.end(), [](const ShownShaft& a, const ShownShaft& b) { return a.of < b.of; });
}

void LevelRenderer::draw_haze(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on) {
    if (!has_haze()) return;
    for (const bool fog : {true, false}) {
        SDL_GPUGraphicsPipeline*& made = fog ? fog_pipeline_ : shaft_pipeline_;
        if (made) continue;
        const auto vertex = [&](const auto& one, const auto& both) { return views.count > 1 ? gpu_.create_shader({both, sizeof both, "", "", "", ""}, true, 1, 2, 0) : gpu_.create_shader({one, sizeof one, "", "", "", ""}, true, 1, 2, 0); };
        SDL_GPUShader* const vs = fog ? vertex(shaders::fog_vert_spv, shaders::fog_vert_multiview_spv) : vertex(shaders::shaft_vert_spv, shaders::shaft_vert_multiview_spv);
        SDL_GPUShader* const fs = fog ? gpu_.create_shader({shaders::fog_frag_spv, sizeof shaders::fog_frag_spv, "", "", "", ""}, false, 1, 1, 0)
                                      : gpu_.create_shader({shaders::shaft_frag_spv, sizeof shaders::shaft_frag_spv, "", "", "", ""}, false, 3, 1, 0);
        if (!vs || !fs) fail("a shader");
        const SDL_GPUVertexBufferDescription buffer{0, fog ? 12 : Uint32(sizeof(Corner)), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
        const SDL_GPUVertexAttribute has[4] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Corner, normal)},
                                               {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Corner, uv)}, {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Corner, color)}};
        SDL_GPUColorTargetDescription target{};
        target.format = kSmall;
        auto& b = target.blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, b.dst_color_blendfactor = b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs, info.fragment_shader = fs;
        info.vertex_input_state = {&buffer, 1, has, fog ? 1u : 4u};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = fog ? SDL_GPU_CULLMODE_FRONT : SDL_GPU_CULLMODE_NONE; // (a ball's far side: it asks itself what stands before it)
        info.rasterizer_state.enable_depth_clip = !fog;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.depth_stencil_state.enable_depth_test = !fog;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
        info.target_info = {&target, 1, kSmallDepth, true, 0, 0, 0};
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views.count > 1) {
            info.props = SDL_CreateProperties();
            SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views.count);
        }
#endif
        made = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
        if (info.props) SDL_DestroyProperties(info.props);
        SDL_ReleaseGPUShader(gpu_.device(), vs), SDL_ReleaseGPUShader(gpu_.device(), fs);
        if (!made) fail("a pipeline");
    }
    struct { gr::Mat4 view_proj[2]; float eyes[2][4]; } seen{};
    for (int v = 0; v < 2; v++) {
        const int e = v < views.count ? v : 0;
        seen.view_proj[v] = views.view_proj[e];
        seen.eyes[v][0] = views.eye[e].x, seen.eyes[v][1] = views.eye[e].y, seen.eyes[v][2] = views.eye[e].z, seen.eyes[v][3] = look_.exposure;
    }
    const SDL_GPUTextureSamplerBinding tone = grade(), frame{on.frame, on.point};
    SDL_BindGPUVertexSamplers(pass, 0, &tone, 1);
    SDL_PushGPUVertexUniformData(cmd, 1, &seen, sizeof seen);
    SDL_PushGPUFragmentUniformData(cmd, 0, on.part, sizeof on.part + sizeof on.size);
    if (!shown_shafts_.empty()) {
        SDL_BindGPUGraphicsPipeline(pass, shaft_pipeline_);
        std::vector<ShaftNumbers> some;
        for (size_t from = 0, to; from < shown_shafts_.size(); from = to) {
            const Shaft& s = *shown_shafts_[from].of;
            some.clear();
            for (to = from; to < shown_shafts_.size() && to - from < kMostAtOnce && shown_shafts_[to].of == &s; to++) some.push_back(shown_shafts_[to].is);
            const SDL_GPUTextureSamplerBinding t[3] = {{s.dust, gpu_.sampler(false, false)}, {s.beam, gpu_.sampler(false, false)}, frame};
            SDL_BindGPUFragmentSamplers(pass, 0, t, 3);
            const Sheet& sheet = sheets_[size_t(s.sheet)];
            const SDL_GPUBufferBinding corners{sheet.corners, 0}, indices{sheet.indices, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &corners, 1), SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_16BIT);
            SDL_PushGPUVertexUniformData(cmd, 0, some.data(), Uint32(some.size() * sizeof some[0]));
            SDL_DrawGPUIndexedPrimitives(pass, sheet.count, Uint32(some.size()), 0, 0, 0);
        }
    }
    if (!shown_fog_.empty()) {
        SDL_BindGPUGraphicsPipeline(pass, fog_pipeline_);
        SDL_BindGPUFragmentSamplers(pass, 0, &frame, 1);
        const SDL_GPUBufferBinding corners{ball_, 0}, indices{ball_indices_, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &corners, 1), SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        std::vector<FogNumbers> some;
        for (size_t from = 0; from < shown_fog_.size(); from += some.size()) {
            some.clear();
            for (size_t k = from; k < std::min(shown_fog_.size(), from + kMostAtOnce); k++) some.push_back(shown_fog_[k].is);
            SDL_PushGPUVertexUniformData(cmd, 0, some.data(), Uint32(some.size() * sizeof some[0]));
            SDL_DrawGPUIndexedPrimitives(pass, ball_count_, Uint32(some.size()), 0, 0, 0);
        }
    }
}

} // namespace iso
