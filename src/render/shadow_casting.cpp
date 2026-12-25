// LevelRenderer: what is drawn into the lamps' maps (render/shadow_maps.h). docs/RENDERER.md, "Shadows".
#include "render/level_renderer.h"

#include "render/shaders/spirv/shadow_frag.h"
#include "render/shaders/spirv/shadow_frag_cutout.h"
#include "render/shaders/spirv/shadow_vert.h"
#include "render/shaders/spirv/shadow_vert_skinned.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace iso {

Beam LevelRenderer::beam_of(const Light& l) const {
    LightRecord r{};
    shape_beam(r, l);
    const auto& way = l.axis[2];
    return {{l.position[0], l.position[1], l.position[2]}, {r.across[0], r.across[1], r.across[2]}, {r.up[0], r.up[1], r.up[2]}, {way[0], way[1], way[2]}, l.near, l.end};
}

void LevelRenderer::plan_shadows(gr::Vec3 eye, const float (&planes)[2][4][4], int views) {
    // A character that is bent another way stirs what is about it.
    for (const auto& [id, f] : figures_) {
        const LiveObject& o = f.object;
        const auto before = pose_before_.find(id);
        if ((o.hidden & ~LIVE_OWN) || (f.own && !own_body) || !o.bones || size_t(o.pose + o.bones) * 12 > posed_.size()) continue;
        if (before == pose_before_.end() || size_t(before->second + o.bones) * 12 > posed_before_.size() || std::memcmp(posed_.data() + size_t(o.pose) * 12, posed_before_.data() + size_t(before->second) * 12, size_t(o.bones) * 48) != 0)
            stirred_.push_back({o.rows[3], o.rows[7], o.rows[11], f.reach});
    }
    lamps_.clear();
    for (const Lit& lit : lit_) {
        const Light& l = lit.light;
        if (l.type != Light::Spot || !(l.features & Light::Shadow) || l.outer <= 0.05f || l.end <= std::max(l.near, 0.0f) + 0.05f) continue;
        if (std::max({l.color[0], l.color[1], l.color[2]}) * l.visibility <= 0) continue;
        ShadowMaps::Lamp lamp{lit.id, beam_of(l), lit.torch};
        const gr::Vec3 middle = lamp.beam.at + lamp.beam.along * (l.end * 0.5f);
        const float reach = l.end * std::max(0.5f, std::sqrt(std::max(1 - l.outer * l.outer, 0.0f)) + 0.1f);
        lamp.away = std::max(gr::length(middle - eye) - reach, 0.0f);
        lamp.seen = views == 0;
        for (int v = 0; v < views && !lamp.seen; v++)
            lamp.seen = std::none_of(planes[v], planes[v] + 4, [&](const float* p) { return p[0] * middle.x + p[1] * middle.y + p[2] * middle.z + p[3] < -reach; });
        lamps_.push_back(lamp);
    }
    to_draw_ = maps_->plan(lamps_, stirred_, shadows, !live_);
    stirred_.clear();
    map_of_.clear();
    for (const ShadowMaps::Lamp& lamp : lamps_) if (lamp.map) map_of_.emplace(lamp.id, lamp.map);
    live_stats_.shadowed = map_of_.size(), live_stats_.maps = to_draw_.size();
}

void LevelRenderer::gather_casters() {
    casts_.clear();
    casters_.clear();
    const Uint64 began = SDL_GetTicksNS();
    for (size_t m = 0; m < to_draw_.size(); m++) {
        const Beam& beam = to_draw_[m].beam;
        const bool torch = to_draw_[m].layer < 0;
        const uint8_t never = torch ? 1 | 64 : 1; // the game's flags: casts none, casts none in the torch's light
        const float texel = 2 / std::min(gr::length(beam.across), gr::length(beam.up)) / ShadowMaps::side(to_draw_[m].layer < 0 ? -1 : 1, shadows);
        auto casts = [&](size_t i) {
            const Part& p = parts_[i];
            const Place& place = places_[size_t(p.place)];
            if (!place.shown || place.taken || place.cull & never || !beam.touches(p.center, p.radius)) return false;
            if (p.radius < 0.5f * texel * gr::length(p.center - beam.at)) return false; // under a texel
            const float away = p.group < 0 ? 0 : gr::length(groups_[size_t(p.group)] - beam.at); // (its shape there: the lamp's distance, so that a map stays right as one walks)
            if (p.group >= 0 && (away < p.from || away >= p.to)) return false;
            casters_.push_back(p.instance);
            return true;
        };
        auto add = [&](int geometry, int surface, Uint32 first, bool skinned) {
            if (const Uint32 count = Uint32(casters_.size()) - first) casts_.push_back({m, geometry, surface, first, count, skinned});
        };
        for (const Batch& b : batches_) {
            if (surfaces_[size_t(b.surface)].kind == Blended) continue;
            const Uint32 first = Uint32(casters_.size());
            for (size_t i = b.first; i < b.first + b.count; i++) if (parts_[i].other < 0) casts(i);
            add(b.geometry, b.surface, first, false);
        }
        for (const int i : others_) {
            const Part& p = parts_[size_t(i)];
            const Uint32 first = Uint32(casters_.size());
            if (surfaces_[size_t(p.other)].kind != Blended && casts(size_t(i))) add(p.geometry, p.other, first, false);
        }
        for (const Elsewhere& e : elsewhere) if (e.place >= 0 && e.opacity >= 1 && !e.worn && !(torch && e.carried)) for (const int k : places_[size_t(e.place)].parts) {
            Part p = parts_[size_t(k)];
            const int surface = p.other >= 0 ? p.other : batch_surface_[size_t(k)];
            if ((p.group >= 0 && p.from > 0) || surfaces_[size_t(surface)].kind == Blended) continue;
            std::copy_n(e.rows, 12, p.instance.rows), put(p);
            if (!beam.touches(p.center, p.radius)) continue;
            const Uint32 first = Uint32(casters_.size());
            casters_.push_back(p.instance), add(p.geometry, surface, first, false);
        }
        for (const auto& [id, f] : figures_) {
            const LiveObject& o = f.object;
            if ((o.hidden & ~LIVE_OWN) || (f.own && (torch || !own_body)) || !o.bones || size_t(o.pose + o.bones) * 12 > posed_.size()) continue; // (her own hands hold the torch)
            const gr::Vec3 at{o.rows[3], o.rows[7], o.rows[11]};
            if (!beam.touches(at, f.reach)) continue;
            const float away = gr::length(at - beam.at);
            for (const FigurePart& p : f.parts) {
                const int surface = figure_surfaces_[size_t(p.renderable)];
                if (away < p.from || away >= p.to || surfaces_[size_t(surface)].kind == Blended) continue;
                const Uint32 first = Uint32(casters_.size());
                Instance i{};
                i.rows[0] = float(o.pose);
                set_part(i, o.constants);
                casters_.push_back(i);
                add(p.geometry, surface, first, true);
            }
        }
    }
    live_stats_.casters = casters_.size();
    live_stats_.shadow_ms = double(SDL_GetTicksNS() - began) / 1e6;
}

void LevelRenderer::draw_shadows(SDL_GPUCommandBuffer* cmd) {
    if (to_draw_.empty()) return;
    SDL_GPUDevice* const d = gpu_.device();
    if (casters_.size() > casters_room_) {
        if (caster_buffer_) SDL_ReleaseGPUBuffer(d, caster_buffer_), SDL_ReleaseGPUTransferBuffer(d, caster_staging_);
        casters_room_ = Uint32(casters_.size()) * 3 / 2 + 1024;
        const SDL_GPUBufferCreateInfo b{SDL_GPU_BUFFERUSAGE_VERTEX, casters_room_ * Uint32(sizeof(Instance)), 0};
        const SDL_GPUTransferBufferCreateInfo t{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, b.size, 0};
        caster_buffer_ = SDL_CreateGPUBuffer(d, &b), caster_staging_ = SDL_CreateGPUTransferBuffer(d, &t);
        if (!caster_buffer_ || !caster_staging_) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
    }
    if (!casters_.empty()) {
        void* const to = SDL_MapGPUTransferBuffer(d, caster_staging_, true);
        if (!to) return;
        const Uint32 bytes = Uint32(casters_.size() * sizeof(Instance));
        std::memcpy(to, casters_.data(), bytes);
        SDL_UnmapGPUTransferBuffer(d, caster_staging_);
        SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
        const SDL_GPUTransferBufferLocation from{caster_staging_, 0};
        const SDL_GPUBufferRegion region{caster_buffer_, 0, bytes};
        SDL_UploadToGPUBuffer(copy, &from, &region, true);
        SDL_EndGPUCopyPass(copy);
    }
    size_t next = 0;
    for (size_t m = 0; m < to_draw_.size(); m++) {
        SDL_GPURenderPass* const pass = maps_->begin(cmd, to_draw_[m]);
        const gr::Mat4 matrix = to_draw_[m].beam.matrix();
        SDL_PushGPUVertexUniformData(cmd, 0, &matrix, sizeof matrix);
        const int turned = to_draw_[m].beam.mirrored() ? 2 : 1;
        SDL_GPUGraphicsPipeline* bound = nullptr;
        int surface = -1;
        for (; next < casts_.size() && casts_[next].map == m; next++) {
            const Cast& c = casts_[next];
            const Surface& s = surfaces_[size_t(c.surface)];
            const bool cut = s.kind == Cutout;
            SDL_GPUGraphicsPipeline* const wanted = shadow_pipelines_[c.skinned][cut][s.two_sided ? 0 : turned];
            if (wanted != bound) {
                SDL_BindGPUGraphicsPipeline(pass, bound = wanted);
                const SDL_GPUBufferBinding vb[3] = {{vertices_, 0}, {caster_buffer_, 0}, {skin_, 0}}, ib{indices_, 0};
                SDL_BindGPUVertexBuffers(pass, 0, vb, c.skinned ? 3 : 2);
                if (c.skinned) SDL_BindGPUVertexStorageBuffers(pass, 0, &bones_, 1);
                SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                surface = -1;
            }
            if (cut && surface != c.surface) {
                surface = c.surface;
                const SDL_GPUTextureSamplerBinding t[2] = {{s.textures[0], gpu_.sampler(false, false)}, {s.textures[3], gpu_.sampler(false, false)}};
                SDL_BindGPUFragmentSamplers(pass, 0, t, 2);
                const struct { float scales[4]; Uint32 how[4]; } cutting{{s.tint[3], s.numbers[1], s.numbers[2], 0}, {s.flags[0] & kAlphaMap ? s.flags[0] & kAlphaRed ? 2u : 1u : 0u, 0, 0, 0}};
                SDL_PushGPUFragmentUniformData(cmd, 0, &cutting, sizeof cutting);
            }
            const Geometry& g = geometry_[size_t(c.geometry)];
            SDL_DrawGPUIndexedPrimitives(pass, g.index_count, c.count, g.first_index, g.vertex, c.first);
        }
        SDL_EndGPURenderPass(pass);
    }
    to_draw_.clear();
    casts_.clear();
}

void LevelRenderer::make_shadow_pipelines() {
    auto shader = [&](const unsigned char* code, size_t size, bool vertex, bool more) {
        SDL_GPUShader* const s = gpu_.create_shader({code, size, "", "", "", ""}, vertex, !vertex && more ? 2 : 0, vertex || more ? 1 : 0, vertex && more ? 1 : 0);
        if (!s) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
        return s;
    };
    SDL_GPUShader* const vs[2] = {shader(shaders::shadow_vert_spv, sizeof shaders::shadow_vert_spv, true, false), shader(shaders::shadow_vert_skinned_spv, sizeof shaders::shadow_vert_skinned_spv, true, true)};
    SDL_GPUShader* const fs[2] = {shader(shaders::shadow_frag_spv, sizeof shaders::shadow_frag_spv, false, false), shader(shaders::shadow_frag_cutout_spv, sizeof shaders::shadow_frag_cutout_spv, false, true)};
    const SDL_GPUVertexBufferDescription buffers[3] = {{0, kVertexBytes, SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}, {1, sizeof(Instance), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}, {2, 8, SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}};
    const SDL_GPUVertexAttribute attributes[9] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 20}, {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
                                                 {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16}, {7, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32}, {9, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 64},
                                                 {10, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 80}, {11, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, 0}, {12, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 4}};
    for (int skinned = 0; skinned < (skin_ ? 2 : 1); skinned++) for (int cut = 0; cut < 2; cut++) for (int faces = 0; faces < 3; faces++) {
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs[skinned];
        info.fragment_shader = fs[cut];
        info.vertex_input_state = {buffers, skinned ? 3u : 2u, attributes, skinned ? 9u : 7u};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        // (What faces the lamp, as it is seen: a ceiling's back does not hide the room below from a lamp set in it.)
        info.rasterizer_state.cull_mode = faces ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.front_face = faces == 2 ? SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE : SDL_GPU_FRONTFACE_CLOCKWISE;
        info.rasterizer_state.enable_depth_clip = true;
        info.rasterizer_state.enable_depth_bias = true;
        info.rasterizer_state.depth_bias_constant_factor = 1;
        info.rasterizer_state.depth_bias_slope_factor = 1.5f;
        info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
        info.target_info = {nullptr, 0, ShadowMaps::kFormat, true, 0, 0, 0};
        if (!(shadow_pipelines_[skinned][cut][faces] = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info))) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
    }
    for (SDL_GPUShader* s : {vs[0], vs[1], fs[0], fs[1]}) SDL_ReleaseGPUShader(gpu_.device(), s);
}

} // namespace iso
