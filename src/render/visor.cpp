// The glass of a helmet that is worn (CA_SPACESUIT_VISOR): the dirt and the drops on it, over all that is seen through it and out of the
// smoothing over time, into the particles' own picture. What it mirrors (the face, the room) is not drawn. docs/RENDERER.md, "The visor".
#include "render/level_renderer.h"

#include "render/shaders/spirv/visor_frag.h"
#include "render/shaders/spirv/visor_frag_over.h"
#include "render/shaders/spirv/visor_vert.h"
#include "render/shaders/spirv/visor_vert_multiview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace iso {
namespace {
constexpr int kFamily = 64;
constexpr float kDirt = 0.8f; // how much of the light its dirt sends on: by eye, against the original
struct Corner { float at[3], uv[2], much; };
void fail(const char* what) { throw std::runtime_error(std::string("a visor: ") + what + ": " + SDL_GetError()); }
} // namespace

// Those worn before the player's own eyes; an NPC's have names of their own.
bool LevelRenderer::is_worn(const std::string& model) { return model.find("HELMETS\\") != std::string::npos && model.find("NPC") == std::string::npos; }

void LevelRenderer::find_helmets(gr::Uploader& up, const Level& level) {
    for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || size_t(p.first) >= level.renderables.size()) continue;
        const Renderable& r = level.renderables[size_t(p.first)];
        if (r.model < 0 || r.model_source || !is_worn(level.submeshes[size_t(r.model)].model)) continue;
        helmets_.push_back(int(i));
        for (int k = p.first; k < p.first + p.count; k++) {
            const Renderable& x = level.renderables[size_t(k)];
            if (x.material_source || x.model_source || x.material < 0 || x.model < 0) continue;
            const size_t m = size_t(x.material);
            if (materials_.shaders[size_t(materials_.materials[m].shader)].family != kFamily) continue;
            const Submesh& s = level.submeshes[size_t(x.model)];
            const Mesh mesh = decode(s, level.formats[size_t(s.format)]);
            auto picture = [&](size_t slot) -> SDL_GPUTexture* {
                const TextureRef* t = materials_.texture(m, slot);
                if (!t) return nullptr;
                const auto [it, first] = held_.try_emplace({t->source, t->index}, nullptr);
                if (first) { const TexturePack& pack = t->source ? shared_ : own_; it->second = texture(up, pack, pack.textures[size_t(t->index)]); }
                return it->second;
            };
            Visor v{int(i), nullptr, nullptr, 0, {picture(5), picture(6), nullptr, picture(1), picture(2)}, 1, 1};
            if (mesh.uvs.size() != mesh.positions.size() || mesh.indices.empty() || !v.pictures[0] || !v.pictures[1] || !v.pictures[3] || !v.pictures[4]) continue;
            std::vector<Corner> corners(mesh.positions.size());
            for (size_t c = 0; c < corners.size(); c++) {
                std::copy_n(mesh.positions[c].data(), 3, corners[c].at), std::copy_n(mesh.uvs[c].data(), 2, corners[c].uv);
                corners[c].much = mesh.colors.empty() ? 1 : mesh.colors[c][0];
            }
            v.corners = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, corners.data(), Uint32(corners.size() * sizeof(Corner)));
            v.indices = up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, mesh.indices.data(), Uint32(mesh.indices.size() * 2)), v.count = Uint32(mesh.indices.size());
            if (const float* const often = materials_.parameter(m, 14, 1)) v.often = *often;
            if (const float* const often = materials_.parameter(m, 9, 1)) v.drops = *often;
            visors_.push_back(v);
        }
        // A suit's is open below, and the eyes of a headset see past the edge there: closed with black. It follows the edge as it is seen from between the eyes, and goes
        // over that by a hair, a little before it: it is drawn small, and would leave a thread of the room beside it.
        const std::string& name = level.submeshes[size_t(r.model)].model;
        gr::Vec3 low, high;
        if (name.find("SPACESUIT") == name.npos || !box_of({int(i)}, low, high) || high.y - low.y < 0.28f || high.x - low.x < 0.28f) continue;
        constexpr int kRound = 48;
        const gr::Vec3 eye{(low.x + high.x) / 2, low.y + 0.177f, high.z - 0.044f};
        std::array<gr::Vec3, kRound> edge;
        std::array<float, kRound> nearest;
        nearest.fill(1e9f);
        for (int k = p.first; k < p.first + p.count; k++) {
            const Renderable& x = level.renderables[size_t(k)];
            if (x.material_source || x.model_source || x.model < 0) continue;
            const Submesh& s = level.submeshes[size_t(x.model)];
            for (const auto& c : decode(s, level.formats[size_t(s.format)]).positions) {
                const gr::Vec3 d = gr::Vec3{c[0], c[1], c[2]} - eye;
                if (d.y > -0.08f) continue;
                const float out = std::hypot(d.x, d.z) / -d.y;
                const int way = int((std::atan2(d.z, d.x) / 6.2831853f + 1) * kRound) % kRound;
                if (out < nearest[size_t(way)]) nearest[size_t(way)] = out, edge[size_t(way)] = d;
            }
        }
        // (Its corners are few: of each way and the two to either side the farthest out, and then the mean of those: smooth, and nowhere short of the edge.)
        const auto around = [&](const auto& of, int k, auto&& take) { for (int o = -2; o <= 2; o++) take(of[size_t((k + o + kRound) % kRound)]); };
        std::array<float, kRound> most, outs;
        for (int k = 0; k < kRound; k++) { float far = 0; around(nearest, k, [&](float v) { far = std::max(far, v); }); most[size_t(k)] = nearest[size_t(k)] > 1.6f ? 1e9f : std::min(far, nearest[size_t(k)] * 1.15f); }
        for (int k = 0; k < kRound; k++) { float sum = 0; around(most, k, [&](float v) { sum += v / 5; }); outs[size_t(k)] = sum; }
        std::vector<Corner> corners{{{eye.x, low.y, eye.z}, {0, 0}, 0}};
        std::vector<uint16_t> indices;
        for (int k = 0; k < kRound; k++) {
            const float a = (float(k) + 0.5f) * 6.2831853f / kRound;
            gr::Vec3 d = edge[size_t(k)];
            float down = 1; // (as near as the nearest of them: so it is before the shell all along)
            for (int o = -4; o <= 4; o++) if (const size_t n = size_t((k + o + kRound) % kRound); nearest[n] < 1.6f) down = std::min(down, -edge[n].y);
            if (outs[size_t(k)] > 1.6f) d = {std::cos(a) * 0.15f, low.y - eye.y, std::sin(a) * 0.15f}; // (behind her: it is open there, and never seen)
            else d = gr::Vec3{std::cos(a) * outs[size_t(k)] * 1.02f, -1, std::sin(a) * outs[size_t(k)] * 1.02f} * (down * 0.95f);
            corners.push_back({{eye.x + d.x, eye.y + d.y, eye.z + d.z}, {0, 0}, 0});
            for (const int c : {0, 1 + k, 1 + (k + 1) % kRound}) indices.push_back(uint16_t(c));
        }
        SDL_GPUTexture* const white = gpu_.white_texture();
        Visor v{int(i), nullptr, nullptr, Uint32(indices.size()), {white, white, nullptr, white, white}, 1, 1, true};
        v.corners = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, corners.data(), Uint32(corners.size() * sizeof(Corner))), v.indices = up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, indices.data(), Uint32(indices.size() * 2));
        visors_.push_back(v);
    }
    std::stable_partition(visors_.begin(), visors_.end(), [](const Visor& v) { return v.black; }); // (behind the glass)
}

std::vector<int> LevelRenderer::helmets(const gr::Vec3& eye) const {
    std::vector<int> near;
    for (const int i : helmets_) if (const Place& p = places_[size_t(i)]; p.shown && p.known && gr::length(gr::Vec3{p.rows[3], p.rows[7], p.rows[11]} - eye) < 0.6f) near.push_back(i);
    return near;
}

// Before the pass: those there are to draw.
void LevelRenderer::gather_visors() {
    shown_visors_.clear();
    if (live_) for (const Visor& v : visors_) {
        const Place& p = places_[size_t(v.place)];
        const auto worn = std::find_if(elsewhere.begin(), elsewhere.end(), [&](const Elsewhere& e) { return e.place == v.place; });
        if (worn != elsewhere.end() ? worn->opacity <= 0 : !p.shown || !p.known) continue;
        VisorNumbers n{};
        std::copy_n(worn != elsewhere.end() ? worn->rows : p.rows, 12, n.rows);
        std::copy_n(grid_, 4, n.grid), std::copy_n(grid_size_, 4, n.cells);
        round_of(n.around, uint64_t(1) << 63 | uint64_t(v.place), {n.rows[3], n.rows[7], n.rows[11]}, true);
        n.around[2] = v.drops, n.look[2] = kDirt, n.look[3] = v.black ? -1 : v.often;
        shown_visors_.push_back({&v, n});
    }
}

// over: as make_particle_pipeline has it, but never in the frame's own pass.
void LevelRenderer::draw_visors(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, const SDL_GPUTextureSamplerBinding& frame) {
    if (shown_visors_.empty()) return;
    const bool small = over == 3;
    if (SDL_GPUGraphicsPipeline*& made = visor_pipelines_[over]; !made) {
        SDL_GPUShader* const vs = views.count > 1 ? gpu_.create_shader({shaders::visor_vert_multiview_spv, sizeof shaders::visor_vert_multiview_spv, "", "", "", ""}, true, 1, 2, 3)
                                                  : gpu_.create_shader({shaders::visor_vert_spv, sizeof shaders::visor_vert_spv, "", "", "", ""}, true, 1, 2, 3);
        SDL_GPUShader* const fs = small ? gpu_.create_shader({shaders::visor_frag_spv, sizeof shaders::visor_frag_spv, "", "", "", ""}, false, 6, 2, 0)
                                        : gpu_.create_shader({shaders::visor_frag_over_spv, sizeof shaders::visor_frag_over_spv, "", "", "", ""}, false, 6, 2, 0);
        if (!vs || !fs) fail("a shader");
        const SDL_GPUVertexBufferDescription buffer{0, sizeof(Corner), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
        const SDL_GPUVertexAttribute has[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Corner, uv)}};
        SDL_GPUColorTargetDescription targets[2] = {};
        targets[0].format = color;
        auto& b = targets[0].blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.src_alpha_blendfactor = small ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ZERO, b.dst_alpha_blendfactor = small ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        targets[1].format = second, targets[1].blend_state.enable_color_write_mask = true;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs, info.fragment_shader = fs;
        info.vertex_input_state = {&buffer, 1, has, 2};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.enable_depth_clip = true;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.depth_stencil_state.enable_depth_test = small;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
        info.target_info = {targets, small ? 1 : Uint32(over), small ? second : SDL_GPU_TEXTUREFORMAT_INVALID, small, 0, 0, 0};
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
    SDL_BindGPUGraphicsPipeline(pass, visor_pipelines_[over]);
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    SDL_GPUBuffer* const storage[3] = {lights_, cells_, lists_};
    SDL_BindGPUVertexStorageBuffers(pass, 0, storage, 3);
    const SDL_GPUTextureSamplerBinding round{bounce_ ? bounce_->light() : gpu_.white_texture(), gpu_.sampler(true, true, true)};
    SDL_BindGPUVertexSamplers(pass, 0, &round, 1);
    SDL_PushGPUVertexUniformData(cmd, 1, matrices, sizeof matrices);
    for (auto& [v, n] : shown_visors_) {
        n.look[0] = look_.exposure, n.look[1] = look_.srgb_target;
        SDL_GPUTextureSamplerBinding t[6];
        for (int k = 0; k < 5; k++) t[k] = k == 2 ? frame : SDL_GPUTextureSamplerBinding{v->pictures[k], gpu_.sampler(false, false)};
        t[5] = grade();
        SDL_BindGPUFragmentSamplers(pass, 0, t, 6);
        const SDL_GPUBufferBinding corners{v->corners, 0}, indices{v->indices, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &corners, 1), SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_PushGPUFragmentUniformData(cmd, 0, &n, sizeof n), SDL_PushGPUVertexUniformData(cmd, 0, &n, sizeof n);
        SDL_DrawGPUIndexedPrimitives(pass, v->count, 1, 0, 0, 0);
    }
}

} // namespace iso
