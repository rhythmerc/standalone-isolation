// The particles the game's GPU moves by itself (CA_PARTICLE without its CPU feature), as far as the shower needs them: those that
// add light, are lit, and lie one of three ways. docs/RENDERER.md, "Particles".
#include "render/level_renderer.h"

#include "render/shaders/spirv/particles_frag.h"
#include "render/shaders/spirv/particles_frag_over.h"
#include "render/shaders/spirv/particles_vert.h"
#include "render/shaders/spirv/particles_vert_multiview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace iso {
namespace {
// The features' numbers (CathodeLib's ShaderTypes.cs), and those that are drawn here: a system with any other is left out.
enum Feature { LowRes = 1, Looping = 3, AnimatedAlpha = 4, FlipX = 5, FlipY = 6, Facing = 10, Flat = 14, Stretched = 16, Additive = 20, Lit = 25, DepthTest = 30, Launched = 32, Rim = 34, Ball = 37, Disc = 38, RandomTurn = 44, NearFade = 46, Animated = 47, FilmBlend = 51, Flow = 59 };
constexpr uint64_t bit(int k) { return uint64_t(1) << k; }
constexpr uint64_t kNeeded = bit(Looping) | bit(Additive) | bit(Lit) | bit(DepthTest);
constexpr uint64_t kKnown = kNeeded | bit(0) | bit(LowRes) | bit(AnimatedAlpha) | bit(FlipX) | bit(FlipY) | bit(7) | bit(Facing) | bit(Flat) | bit(Stretched) | bit(Launched) | bit(33) /* an area */ | bit(Rim) | bit(Ball) | bit(Disc) |
                            bit(39) /* gravity */ | bit(42) /* spread */ | bit(43) /* rotation */ | bit(RandomTurn) | bit(NearFade) | bit(Animated) | bit(FilmBlend) | bit(52) /* softness: 1 cm here */ | bit(Flow);
constexpr float kLight = 0.3f; // how much of the light that comes by a drop sends to the eye: by eye, against the original, added as light (an sRGB target)
void fail(const char* what) { throw std::runtime_error(std::string("particles: ") + what + ": " + SDL_GetError()); }
} // namespace

void LevelRenderer::find_particles(gr::Uploader& up, const Level& level) {
    std::vector<float> seeds;
    for (size_t k = 0; k < level.renderables.size(); k++) {
        const Renderable& r = level.renderables[k];
        if (r.material_source || r.model_source || r.material < 0 || r.model < 0 || size_t(r.material) >= materials_.materials.size()) continue;
        const size_t m = size_t(r.material);
        const Shader& s = materials_.shaders[size_t(materials_.materials[m].shader)];
        if (s.family != 12 || (s.features & kNeeded) != kNeeded || (s.features & ~kKnown) || std::popcount(s.features & (bit(Facing) | bit(Flat) | bit(Stretched))) != 1) continue;
        auto has = [&](int f) { return (s.features & bit(f)) != 0; };
        auto number = [&](size_t parameter, float otherwise) { const float* p = materials_.vertex_parameter(m, parameter, 1); return p ? *p : otherwise; };
        auto pixel = [&](size_t parameter, float otherwise) { const float* p = materials_.parameter(m, parameter, 1); return p ? *p : otherwise; };
        auto picture = [&](size_t slot) -> SDL_GPUTexture* {
            const TextureRef* t = materials_.texture(m, slot);
            if (!t) return nullptr;
            const auto [it, first] = held_.try_emplace({t->source, t->index}, nullptr);
            if (first) { const TexturePack& pack = t->source ? shared_ : own_; it->second = texture(up, pack, pack.textures[size_t(t->index)]); }
            return it->second;
        };
        Particles p{};
        p.picture = picture(has(Flow) ? 3 : 0), p.flow = has(Flow) ? picture(2) : flat_;
        p.count = Uint32(std::clamp(number(3, 0), 0.0f, 1000.0f));
        if (!p.picture || !p.flow || !p.count) continue;
        const Submesh& mesh = level.submeshes[size_t(r.model)];
        if (seeds.empty()) { // the one mesh they all are: four corners each, 8 bytes a corner, with the particle's own number in the third two
            if (mesh.data.size() < 1000 * 32) continue;
            for (size_t i = 0; i < 1000; i++) { int16_t x; std::memcpy(&x, mesh.data.data() + i * 32 + 4, 2); seeds.push_back(float(x) / 32767); }
        }
        ParticleSystem& to = p.is;
        const float set[][4] = {{number(48, 0), number(49, 0), number(50, 0), has(Ball) ? 2.0f : has(Rim) ? 1.0f : 0.0f},
                                {number(45, 0), number(46, 0), number(47, 0), has(Launched) ? 1.0f : 0.0f},
                                {number(51, 0), number(52, 0), number(57, 0), number(58, 0)},
                                {number(59, 0), number(60, 0), number(61, 0), number(62, 0)},
                                {number(65, 0), has(NearFade) ? number(66, 0) : 0.0f, number(67, 0), has(RandomTurn) ? 1.0f : 0.0f},
                                {has(Animated) ? number(68, 0) : 0.0f, std::max(number(69, 1), 1.0f), number(70, 1), number(28, 0)}};
        std::memcpy(to.area, set, sizeof set);
        to.across[3] = has(Flat) ? 2.0f : has(Facing) ? 1.0f : 0.0f, to.upward[3] = float(has(FlipX) + has(FlipY));
        to.look[2] = pixel(72, 1), to.look[3] = has(AnimatedAlpha);
        if (has(Flow)) to.flow[0] = std::max(pixel(89, 1), 1e-3f), to.flow[1] = pixel(90, 1), to.flow[2] = pixel(91, 1), to.flow[3] = pixel(92, 0);
        particles_.emplace(int(k), p);
    }
    if (!seeds.empty()) seeds_ = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, seeds.data(), Uint32(seeds.size() * 4));
    if (!live_) for (size_t k = 0; k < level.placements.size(); k++) { // (nobody turns them on: `try_particles` does)
        const Placement& p = level.placements[k];
        if (!particles_.contains(p.first)) continue;
        Emitter e{p.first, {}, {}};
        for (size_t a = 0; a < 3; a++) for (size_t c = 0; c < 4; c++) e.rows[a * 4 + c] = p.transform[c * 4 + a];
        std::memcpy(e.numbers, p.constants.data(), sizeof e.numbers);
        emitters_[k + 1] = e;
    }
}

// 1: what the object is, is a system of particles, whether it is drawn here or not.
bool LevelRenderer::follow_particles(const LiveObject& o) {
    if (o.type != 1) { emitters_.erase(o.id); return false; }
    if (o.hidden || !particles_.contains(int(o.first))) { emitters_.erase(o.id); return true; }
    Emitter& e = emitters_[o.id];
    e.renderable = int(o.first);
    std::memcpy(e.rows, o.rows, sizeof e.rows), std::memcpy(e.numbers, o.constants, sizeof e.numbers);
    return true;
}

// over: 0 in the frame's own pass; 3 in a small one of their own; else onto a finished picture, as the first of so many targets.
void LevelRenderer::make_particle_pipeline(int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, [[maybe_unused]] bool foveated) {
    if (!seeds_ || particle_pipelines_[over]) return;
    const bool onto = over == 1 || over == 2;
    SDL_GPUShader* const vs = views > 1 ? gpu_.create_shader({shaders::particles_vert_multiview_spv, sizeof shaders::particles_vert_multiview_spv, "", "", "", ""}, true, 0, 2, 3)
                                        : gpu_.create_shader({shaders::particles_vert_spv, sizeof shaders::particles_vert_spv, "", "", "", ""}, true, 0, 2, 3);
    SDL_GPUShader* const fs = onto ? gpu_.create_shader({shaders::particles_frag_over_spv, sizeof shaders::particles_frag_over_spv, "", "", "", ""}, false, 3, 2, 0)
                                   : gpu_.create_shader({shaders::particles_frag_spv, sizeof shaders::particles_frag_spv, "", "", "", ""}, false, 2, 1, 0);
    if (!vs || !fs) fail("a shader");
    const SDL_GPUVertexBufferDescription buffer{0, 4, SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
    const SDL_GPUVertexAttribute seed{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, 0};
    SDL_GPUColorTargetDescription targets[2] = {};
    targets[0].format = color;
    targets[0].blend_state.enable_blend = true;
    targets[0].blend_state.src_color_blendfactor = targets[0].blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    targets[0].blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO, targets[0].blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    targets[0].blend_state.color_blend_op = targets[0].blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    targets[1].format = depth; // (when there are two it is no depth's: the history's, which they are kept out of)
    targets[1].blend_state.enable_color_write_mask = true;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs, info.fragment_shader = fs;
    info.vertex_input_state = {&buffer, 1, &seed, 1};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
    info.rasterizer_state.enable_depth_clip = true;
    info.multisample_state.sample_count = samples;
    info.depth_stencil_state.enable_depth_test = !onto;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    info.target_info = {targets, onto ? Uint32(over) : 1, onto ? SDL_GPU_TEXTUREFORMAT_INVALID : depth, !onto, 0, 0, 0};
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) {
        info.props = SDL_CreateProperties();
        SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views);
    }
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
    if (foveated && info.props) SDL_SetBooleanProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
    particle_pipelines_[over] = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
    if (info.props) SDL_DestroyProperties(info.props);
    if (!particle_pipelines_[over]) fail("a pipeline");
    SDL_ReleaseGPUShader(gpu_.device(), vs), SDL_ReleaseGPUShader(gpu_.device(), fs);
}

// Before the pass: which there are to draw, and what their shaders are told but for the look.
void LevelRenderer::gather_particles(const Views& views) {
    shown_particles_.clear();
    if (!particle_pipelines_[0]) return;
    const gr::Vec3 middle = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    for (const auto& [id, e] : emitters_) {
        const Particles& p = particles_.at(e.renderable);
        const float* const n = e.numbers; // PARTICLE_GPU_CONSTANTS: its end, its start, its random number, -, width over height, ...
        const double now = live_ ? clock_ : try_particles, since = now - double(n[1]), whole = double(n[0]) - double(n[1]);
        if (!(since > 0 && since < whole) || (!live_ && try_particles <= 0)) continue; // (at its end each of its particles has ended)
        const gr::Vec3 at{e.rows[3], e.rows[7], e.rows[11]};
        if (gr::length(at - middle) > n[5] + 4) continue;
        ParticleSystem s = p.is;
        std::memcpy(s.rows, e.rows, sizeof s.rows);
        const float set[][4] = {{float(since), float(whole), n[2], float(std::fmod(now, 1000.0))}, {n[16], n[17], n[18], n[19]}, {n[8], n[9], n[10], n[11]}, {n[4], n[5], n[6], n[7]}};
        std::memcpy(s.time, set, sizeof set);
        std::copy_n(n + 20, 3, s.wind);
        s.middle[0] = middle.x, s.middle[1] = middle.y, s.middle[2] = middle.z, s.middle[3] = kLight;
        if (s.across[3] == 1) {
            const gr::Vec3 to = gr::normalize(middle - at), x = gr::normalize(gr::cross({0, 1, 0}, to)), y = gr::cross(to, x);
            s.across[0] = x.x, s.across[1] = x.y, s.across[2] = x.z, s.upward[0] = y.x, s.upward[1] = y.y, s.upward[2] = y.z;
        }
        std::copy_n(grid_, 4, s.grid), std::copy_n(grid_size_, 4, s.cells);
        shown_particles_.emplace_back(&p, s);
    }
}

// After all else in the pass: they only add to it.
void LevelRenderer::draw_particles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, DrawStats* stats) {
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    SDL_BindGPUGraphicsPipeline(pass, particle_pipelines_[over]);
    const SDL_GPUBufferBinding vb{seeds_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_GPUBuffer* const storage[3] = {lights_, cells_, lists_};
    SDL_BindGPUVertexStorageBuffers(pass, 0, storage, 3);
    SDL_PushGPUVertexUniformData(cmd, 1, matrices, sizeof matrices);
    for (auto& [p, s] : shown_particles_) {
        s.look[0] = look_.exposure, s.look[1] = look_.srgb_target;
        const SDL_GPUTextureSamplerBinding t[2] = {{p->picture, gpu_.sampler(false, false)}, {p->flow, gpu_.sampler(false, false)}};
        SDL_BindGPUFragmentSamplers(pass, 0, t, 2);
        SDL_PushGPUFragmentUniformData(cmd, 0, &s, sizeof s);
        SDL_PushGPUVertexUniformData(cmd, 0, &s, sizeof s);
        SDL_DrawGPUPrimitives(pass, 4, p->count, 0, 0);
        if (stats) stats->batches++, stats->instances += p->count, stats->triangles += p->count * 2;
    }
}

void LevelRenderer::draw_over(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on) {
    if (!has_over()) return;
    const int over = on.history == SDL_GPU_TEXTUREFORMAT_INVALID ? 1 : 2;
    make_particle_pipeline(over, on.format, on.history, SDL_GPU_SAMPLECOUNT_1, views.count, false);
    const SDL_GPUTextureSamplerBinding frame{on.frame, on.point};
    SDL_BindGPUFragmentSamplers(pass, 2, &frame, 1);
    SDL_PushGPUFragmentUniformData(cmd, 1, on.part, sizeof on.part + sizeof on.size);
    look_.srgb_target = on.srgb;
    draw_particles(cmd, pass, views, over, nullptr);
}

void LevelRenderer::draw_small(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views) {
    make_particle_pipeline(3, kSmall, kSmallDepth, SDL_GPU_SAMPLECOUNT_1, views.count, false);
    look_.srgb_target = true; // (kept as light; what adds it to the picture sees to the rest)
    draw_particles(cmd, pass, views, 3, nullptr);
}

} // namespace iso
