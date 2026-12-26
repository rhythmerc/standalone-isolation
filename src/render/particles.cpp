// The game's particles (CA_PARTICLE): those its GPU moves by itself, and those its processor moves, which come laid out (LivePuff). They add light,
// or hide what is behind them as smoke does, and lie one of six ways. docs/RENDERER.md, "Particles".
#include "render/level_renderer.h"

#include "render/shaders/spirv/particles_frag.h"
#include "render/shaders/spirv/particles_frag_over.h"
#include "render/shaders/spirv/particles_frag_small.h"
#include "render/shaders/spirv/particles_vert.h"
#include "render/shaders/spirv/particles_vert_laid.h"
#include "render/shaders/spirv/particles_vert_laid_multiview.h"
#include "render/shaders/spirv/particles_vert_multiview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace iso {
namespace {
// The features' numbers (CathodeLib's ShaderTypes.cs), and those that are drawn here: a system with any other is left out.
enum Feature { LowRes = 1, Looping = 3, AnimatedAlpha = 4, FlipX = 5, FlipY = 6, OnAxisFade = 8, Facing = 10, Upright = 11, Horizontal = 13, Flat = 14, Along = 15, Stretched = 16, Hiding = 18, AlphaRef = 19, Additive = 20, Premultiplied = 21,
               LitSystem = 25, LitEach = 26, Processor = 27, DepthTest = 30, Speeds = 31, Launched = 32, Rim = 34, FromSurface = 35, Box = 36, Ball = 37, Disc = 38, Tinted = 40, MiddleTint = 41, RandomTurn = 44, NearFade = 46, Animated = 47,
               OnePicture = 50, FilmBlend = 51, Soft = 52, SoftBeyond = 53, Sways = 54, Bounds = 55, Ramp = 56, RampAlpha = 57, RampDown = 58, Flow = 59, Sky = 60, Ambient = 62 };
constexpr uint64_t bit(int k) { return uint64_t(1) << k; }
// How they lie; Facing with another is that other (the game's shaders are the same with it and without).
constexpr uint64_t kWays = bit(Upright) | bit(Horizontal) | bit(Flat) | bit(Along) | bit(Stretched), kBlends = bit(Hiding) | bit(AlphaRef) | bit(Additive) | bit(Premultiplied);
constexpr uint64_t kKnown = kWays | kBlends | bit(Facing) | bit(0) | bit(LowRes) | bit(2) /* drawn early */ | bit(Looping) | bit(AnimatedAlpha) | bit(FlipX) | bit(FlipY) | bit(7) | bit(OnAxisFade) | bit(24) /* "none": nothing */ | bit(LitSystem) | bit(LitEach) |
                            bit(Processor) | bit(28) /* by cells */ | bit(29) /* a random number of the processor's */ | bit(DepthTest) | bit(Speeds) | bit(Launched) | bit(33) /* an area */ | bit(Rim) | bit(FromSurface) | bit(Box) | bit(Ball) | bit(Disc) |
                            bit(39) /* gravity */ | bit(Tinted) | bit(MiddleTint) | bit(42) /* spread */ | bit(43) /* rotation */ | bit(RandomTurn) | bit(NearFade) | bit(Animated) | bit(48) /* from any picture */ | bit(49) /* its pictures go round */ |
                            bit(OnePicture) | bit(FilmBlend) | bit(Soft) | bit(SoftBeyond) | bit(Sways) | bit(Bounds) | bit(Ramp) | bit(RampAlpha) | bit(RampDown) | bit(Flow) | bit(Sky) | bit(Ambient) | bit(63) /* a nearer near plane */;
bool drawn_here(uint64_t f) {
    return !(f & ~kKnown) && f & (bit(DepthTest) | bit(Sky)) && std::popcount(f & kBlends) == 1 && (std::popcount(f & kWays) == 1 || (!(f & kWays) && f & bit(Facing)));
}
constexpr Uint32 kMostPuffs = 3600;
constexpr float kSmoke = 1; // and smoke, which hides what is behind it: all of it, as in the game
constexpr float kRoundInSmoke = 0.5f; // and of what goes round, by eye; the game's own number in the second level's first room is a quarter over what this gives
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
        if (s.family != 12 || !drawn_here(s.features)) continue;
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
        p.laid = has(Processor);
        p.picture = picture(has(Flow) ? 3 : 0), p.flow = has(Flow) ? picture(2) : flat_, p.ramp = has(Ramp) ? picture(1) : flat_;
        p.count = Uint32(std::clamp(number(3, 0), 0.0f, 1000.0f));
        if (!p.picture || !p.flow || !p.ramp || !p.count) continue;
        const Submesh& mesh = level.submeshes[size_t(r.model)];
        if (seeds.empty()) { // the one mesh they all are: four corners each, 8 bytes a corner, with the particle's own number in the third two
            if (mesh.data.size() < 1000 * 32) continue;
            for (size_t i = 0; i < 1000; i++) { int16_t x; std::memcpy(&x, mesh.data.data() + i * 32 + 4, 2); seeds.push_back(float(x) / 32767); }
        }
        ParticleSystem& to = p.is;
        const float set[][4] = {{number(48, 0), number(49, 0), number(50, 0), has(Box) ? 4.0f : has(Ball) ? has(Rim) ? 3.0f : 2.0f : has(Rim) ? 1.0f : 0.0f},
                                {number(45, 0), number(46, 0), number(47, 0), has(Launched) ? 1.0f : has(Speeds) ? 2.0f : 0.0f},
                                {number(51, 0), number(52, 0), number(57, 0), number(58, 0)},
                                {number(59, 0), number(60, 0), number(61, 0), number(62, 0)},
                                {number(65, 0), has(NearFade) ? number(66, 0) : 0.0f, number(67, 0), has(RandomTurn) ? 1.0f : 0.0f},
                                {has(Animated) ? number(68, 0) : 0.0f, std::max(number(69, 1), 1.0f), number(70, 1), number(28, 0)}};
        std::memcpy(to.area, set, sizeof set);
        if (has(Speeds) && !has(Launched)) to.launch[0] = number(39, 0), to.launch[1] = number(40, 0), to.launch[2] = 0;
        p.upright = has(Upright);
        if (has(Horizontal)) to.across[2] = 1, to.upward[0] = -1;
        to.across[3] = has(Flat) ? 2.0f : has(Stretched) ? 0.0f : has(Along) ? 3.0f : 1.0f, to.upward[3] = float(has(FlipX) + has(FlipY));
        to.look[2] = pixel(72, 1), to.look[3] = has(AnimatedAlpha);
        const float* const tint = has(Tinted) ? materials_.vertex_parameter(m, 53, 3) : nullptr;
        const float* const ambient = has(Ambient) ? materials_.parameter(m, 94, 3) : nullptr;
        for (int c = 0; c < 3; c++) to.tint[c] = (tint ? tint[c] : 1) * (ambient ? ambient[c] : 1);
        to.tint[3] = !has(Additive);
        const float* const last = has(Tinted) ? materials_.vertex_parameter(m, 54, 3) : nullptr;
        const float* const between = has(Tinted) && has(MiddleTint) ? materials_.vertex_parameter(m, 55, 3) : nullptr;
        for (int c = 0; c < 3; c++) {
            const float by = ambient ? ambient[c] : 1;
            to.tint_end[c] = last ? last[c] * by : to.tint[c], to.tint_mid[c] = between ? between[c] * by : to.tint[c];
        }
        to.tint_end[3] = between ? std::clamp(number(56, 0.5f), 0.001f, 1.0f) : 0;
        to.tint_mid[3] = has(OnAxisFade) && (has(Along) || has(Stretched) || (has(Flat) && has(Facing))); // (its other shaders do not look)
        const float moves[][4] = {{number(41, 0), number(42, 0), number(43, 0), number(44, 0)},
                                  {has(Sways) ? number(75, 0) : 0, has(Sways) ? number(76, 0) : 0, has(Sways) ? number(77, 0) : 0, has(Sways) ? number(78, 0) : 0},
                                  {has(Sways) ? number(79, 0) : 0, has(Sways) ? number(80, 0) : 0, number(27, 0), float(!has(Looping)) + (has(FromSurface) && (has(Launched) || has(Speeds)) && !has(Box) ? 2.0f : 0.0f)},
                                  {pixel(83, 0), pixel(84, 0), pixel(85, 0), pixel(86, 0)},
                                  {has(RampAlpha) ? 2.0f : has(Ramp) ? 1.0f : 0.0f, has(Bounds) ? std::max(pixel(81, 1), 1e-3f) : 0, 1 / (std::max(pixel(82, 0), 0.0f) + 1e-6f), has(RampDown) ? std::max(pixel(88, 0), 1e-6f) : 0}};
        std::memcpy(to.speeds, moves, sizeof moves);
        const float* const sky = has(Sky) ? materials_.vertex_parameter(m, 93, 3) : nullptr;
        if (sky) std::copy_n(sky, 3, to.far);
        to.far[3] = has(Sky), to.kind[0] = has(AlphaRef) ? std::max(pixel(21, 0.5f), 1e-3f) : 0, to.kind[1] = has(Premultiplied);
        to.more[0] = (has(LitSystem) || has(LitEach)) && !ambient, to.more[1] = has(Soft) ? std::max(pixel(71, 0), 0.0f) * 10 : 0, to.more[3] = has(SoftBeyond) ? std::max(pixel(74, 0), 1e-4f) * 10 : 0, to.more[2] = has(OnePicture);
        if (p.laid) { // (what a system the GPU moves has of these in its own numbers)
            const float whole[3][4] = {{number(14, 1), number(15, 1), number(16, 1), number(17, 1)}, {number(5, 0), number(6, 0), number(7, 0), number(8, 0)}, {number(1, 1), number(2, 1000), number(9, 0.1f), number(10, 0.9f)}};
            std::memcpy(to.life, whole[0], 16), std::memcpy(to.size, whole[1], 16), std::memcpy(to.shape, whole[2], 16);
        }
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

// The game cuts a system off when a script stops it (a door's steam), all of it from one frame to the next, and those outside its own narrow view.
// Here what is in the air stays until it has ended by itself: better than the original.
void LevelRenderer::stop(uint64_t id) {
    const auto it = emitters_.find(id);
    if (it == emitters_.end()) return;
    end(it->second);
    emitters_.erase(it);
}

void LevelRenderer::end(const Emitter& e) {
    constexpr size_t kMost = 64;
    const Particles& p = particles_.at(e.renderable);
    const bool before = clock_ < clock_was_ || clock_ - clock_was_ > 1; // (a level begun anew, or a wait: nothing goes on over that)
    const bool once = std::fmod(p.is.swing[3], 2.0f) > 0.5f;
    if (before || endings_.size() >= kMost || (p.laid ? e.puffs.empty() : clock_was_ <= double(e.numbers[1]) || (!once && clock_was_ >= double(e.numbers[0])))) return;
    endings_.push_back({e, clock_was_}), endings_.back().of.placed = e.were_placed;
}

void LevelRenderer::go_on() {
    const float dt = float(clock_ - clock_was_);
    if (dt < 0 || dt > 1) endings_.clear();
    std::erase_if(endings_, [&](Ending& g) {
        const Particles& p = particles_.at(g.of.renderable);
        if (!p.laid) return clock_ - g.at > double(std::max(g.of.numbers[16], g.of.numbers[17]));
        for (LivePuff& q : g.of.puffs) { for (int k = 0; k < 3; k++) q.at[k] += q.goes[k] * dt; q.age += dt; }
        std::erase_if(g.of.puffs, [](const LivePuff& q) { return q.age >= q.life; });
        g.of.first = Uint32(puffs_.size()), g.of.count = Uint32(g.of.puffs.size());
        puffs_.insert(puffs_.end(), g.of.puffs.begin(), g.of.puffs.end());
        return g.of.puffs.empty();
    });
}

// 1: what the object is, is a system of particles, whether it is drawn here or not.
bool LevelRenderer::follow_particles(const LiveObject& o) {
    if (o.type != 1) { stop(o.id); return false; }
    if (o.hidden || !particles_.contains(int(o.first))) { stop(o.id); return true; }
    if (const auto it = emitters_.find(o.id); it != emitters_.end() && (it->second.renderable != int(o.first) || std::memcmp(it->second.numbers + 1, o.constants + 4, 4))) stop(o.id); // (begun anew, or another's)
    float ends;
    std::memcpy(&ends, o.constants, 4);
    if (const auto it = emitters_.find(o.id); it != emitters_.end() && ends < it->second.numbers[0] && double(ends) <= clock_ + 0.05) stop(o.id); // (stopped)
    Emitter& e = emitters_[o.id];
    e.renderable = int(o.first);
    std::memcpy(e.rows, o.rows, sizeof e.rows), std::memcpy(e.numbers, o.constants, sizeof e.numbers);
    return true;
}

// over: 0 in the frame's own pass; 3 in a small one of their own; else onto a finished picture, as the first of so many targets.
void LevelRenderer::make_particle_pipeline(int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, [[maybe_unused]] bool foveated) {
    if (!seeds_ || particle_pipelines_[over][0]) return;
    for (const bool laid : {false, true}) {
    const bool onto = over == 1 || over == 2;
    const bool small = over == 3;
    const auto vertex = [&](const auto& one, const auto& both) { return views > 1 ? gpu_.create_shader({both, sizeof both, "", "", "", ""}, true, 4, 2, 3) : gpu_.create_shader({one, sizeof one, "", "", "", ""}, true, 4, 2, 3); };
    SDL_GPUShader* const vs = laid ? vertex(shaders::particles_vert_laid_spv, shaders::particles_vert_laid_multiview_spv) : vertex(shaders::particles_vert_spv, shaders::particles_vert_multiview_spv);
    SDL_GPUShader* const fs = onto ? gpu_.create_shader({shaders::particles_frag_over_spv, sizeof shaders::particles_frag_over_spv, "", "", "", ""}, false, 5, 2, 0)
                            : small ? gpu_.create_shader({shaders::particles_frag_small_spv, sizeof shaders::particles_frag_small_spv, "", "", "", ""}, false, 5, 2, 0)
                                    : gpu_.create_shader({shaders::particles_frag_spv, sizeof shaders::particles_frag_spv, "", "", "", ""}, false, 4, 1, 0);
    if (!vs || !fs) fail("a shader");
    const SDL_GPUVertexBufferDescription buffer{0, laid ? Uint32(sizeof(LivePuff)) : 4, SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
    const SDL_GPUVertexAttribute seed{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, 0};
    constexpr SDL_GPUVertexAttribute kLaid[3] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(LivePuff, at)}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(LivePuff, goes)}, {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(LivePuff, number)}};
    SDL_GPUColorTargetDescription targets[2] = {};
    targets[0].format = color;
    targets[0].blend_state.enable_blend = true;
    targets[0].blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, targets[0].blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    targets[0].blend_state.src_alpha_blendfactor = small ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ZERO, targets[0].blend_state.dst_alpha_blendfactor = small ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
    targets[0].blend_state.color_blend_op = targets[0].blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    targets[1].format = depth; // (when there are two it is no depth's: the history's, which they are kept out of)
    targets[1].blend_state.enable_color_write_mask = true;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs, info.fragment_shader = fs;
    info.vertex_input_state = {&buffer, 1, laid ? kLaid : &seed, laid ? 3u : 1u};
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
    particle_pipelines_[over][laid] = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
    if (info.props) SDL_DestroyProperties(info.props);
    if (!particle_pipelines_[over][laid]) fail("a pipeline");
    SDL_ReleaseGPUShader(gpu_.device(), vs), SDL_ReleaseGPUShader(gpu_.device(), fs);
    }
}

// What a flare gives off is the air's as soon as it is out. The game has its smoke and flames in the flare's own space, and a flare that is always upright; in a hand all of
// it tilted and swung with that, like a feather on a stick. So each puff keeps how the flare stood as it came out: it leaves the way the burning end points and bends up,
// as warm air does, to go on upwards by what the game would have it go along the flare. Upright that is the game's own way. And sparks fly from where they were struck.
void LevelRenderer::set_free() {
    const gr::Vec3 up{0, 1, 0};
    for (auto& [id, e] : emitters_) {
        const Particles& p = particles_.at(e.renderable);
        float r[12];
        std::copy_n(e.rows, 12, r);
        const Move* const with = goes_along(r);
        if (!with) { e.born.clear(); continue; }
        if (!p.laid) {
            if (!e.stays && std::fmod(p.is.swing[3], 2.0f) > 0.5f) e.stays = true, std::copy_n(r, 12, e.stood);
            continue;
        }
        std::copy_n(r, 12, e.stood);
        if (!e.count || e.first + e.count > puffs_.size()) continue;
        const Born now{0, 0, {r[3], r[7], r[11]}, {r[0], r[4], r[8]}, {r[1], r[5], r[9]}, {r[2], r[6], r[10]}};
        const bool smoke = p.is.tint[3] > 0;
        const float bends = smoke ? 0.05f : 0.10f, along = smoke ? 0 : 0.7f; // metres; how much of its way fire goes with the flare
        std::vector<Born> born;
        born.reserve(e.count);
        size_t next = 0;
        for (Uint32 i = 0; i < e.count; i++) {
            LivePuff& q = puffs_[e.first + i];
            const Born* b = nullptr;
            for (size_t k = 0; k < e.born.size() && !b; k++) if (const Born& o = e.born[(next + k) % e.born.size()]; o.number == q.number && o.age <= q.age + 1e-4f) b = &o, next += k + 1;
            born.push_back(b ? *b : now);
            Born& of = born.back();
            of.number = q.number, of.age = q.age;
            const gr::Vec3 d = gr::normalize(of.z), k = gr::cross(d, up);
            const float c = gr::dot(d, up);
            const auto turned = [&](const gr::Vec3& v) { return c < -0.98f ? v : v + gr::cross(k, v) + gr::cross(k, gr::cross(k, v)) * (1 / (1 + c)); }; // (as what turns its way up turns it)
            const gr::Vec3 at = of.x * q.at[0] + of.y * q.at[1] + of.z * q.at[2], goes = of.x * q.goes[0] + of.y * q.goes[1] + of.z * q.goes[2];
            const float far = gr::dot(at, d), fast = gr::dot(goes, d), left = far > 0 ? std::exp(-far / bends) : 1, straight = far > 0 ? bends * (1 - left) : far, rises = far - straight, part = rises / (rises + 2 * bends);
            const gr::Vec3 beside = at - d * far, sideways = goes - d * fast;
            const gr::Vec3 to = of.at + (now.at - of.at) * along + beside + (turned(beside) - beside) * part + d * straight + up * rises;
            const gr::Vec3 way = sideways + (turned(sideways) - sideways) * part + d * (fast * left) + up * (fast * (1 - left));
            q.at[0] = to.x, q.at[1] = to.y, q.at[2] = to.z, q.goes[0] = way.x, q.goes[1] = way.y, q.goes[2] = way.z;
        }
        e.born = std::move(born), e.placed = true;
    }
}

// Before the pass: which there are to draw, and what their shaders are told but for the look.
void LevelRenderer::gather_particles(SDL_GPUCommandBuffer* cmd, const Views& views) {
    shown_particles_.clear();
    if (!particle_pipelines_[0][0] || !effects.particles) return;
    const Uint32 puffs = std::min(Uint32(puffs_.size()), kMostPuffs);
    if (puffs_new_) set_free();
    if (puffs_new_ && puffs) {
        SDL_GPUDevice* const device = gpu_.device();
        if (!puff_buffer_) {
            const SDL_GPUBufferCreateInfo info{SDL_GPU_BUFFERUSAGE_VERTEX, kMostPuffs * sizeof(LivePuff), 0};
            const SDL_GPUTransferBufferCreateInfo by{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, info.size, 0};
            puff_buffer_ = SDL_CreateGPUBuffer(device, &info), puff_staging_ = SDL_CreateGPUTransferBuffer(device, &by);
            if (!puff_buffer_ || !puff_staging_) fail("a buffer");
        }
        if (void* const to = SDL_MapGPUTransferBuffer(device, puff_staging_, true)) {
            std::memcpy(to, puffs_.data(), puffs * sizeof(LivePuff));
            SDL_UnmapGPUTransferBuffer(device, puff_staging_);
            SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
            const SDL_GPUTransferBufferLocation from{puff_staging_, 0};
            const SDL_GPUBufferRegion region{puff_buffer_, 0, Uint32(puffs * sizeof(LivePuff))};
            SDL_UploadToGPUBuffer(copy, &from, &region, true);
            SDL_EndGPUCopyPass(copy);
        }
    }
    puffs_new_ = false;
    const gr::Vec3 middle = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    // Cards face where she stands, not her very eyes: those move with each turn and lean of the head, and what is near would swing about with them. So what they
    // face goes with the eyes on a leash; and each cloud turns after it only so fast, the nearer the slower: gone by, it stays as it is in the world.
    constexpr float kLeash = 0.35f, kTurns = 0.9f, kStill = 0.6f, kFree = 2.5f; // metres; radians a second; metres: nearer it does not turn, from there on as fast as that
    if (const gr::Vec3 off = middle - faced_; gr::length(off) > 2) faced_ = middle; // (put elsewhere)
    else if (gr::length(off) > kLeash) faced_ = middle - gr::normalize(off) * kLeash;
    const float passed = float(std::clamp(clock_ - turned_at_, 0.0, 0.1));
    turned_at_ = clock_;
    const auto faces = [&](gr::Vec3& now, const gr::Vec3& at, float away) {
        const gr::Vec3 to = gr::normalize(faced_ - at);
        if (gr::dot(now, now) < 0.5f) now = to;
        const float angle = std::acos(std::clamp(gr::dot(now, to), -1.0f, 1.0f)), near = std::clamp((away - kStill) / (kFree - kStill), 0.0f, 1.0f), by = kTurns * passed * near;
        if (angle < 1e-3f) return now;
        const float share = std::min(by / angle, 1.0f), s = std::sin(angle);
        now = s < 0.02f ? (share > 0 ? to : now) : gr::normalize(now * (std::sin((1 - share) * angle) / s) + to * (std::sin(share * angle) / s));
        return now;
    };
    float covered = 0;
    const auto show = [&](uint64_t id, const Emitter& e, double stopped) {
        const Particles& p = particles_.at(e.renderable);
        const float* const n = e.numbers; // PARTICLE_GPU_CONSTANTS: its end, its start, its random number, -, width over height, ...
        const double now = live_ ? clock_ : try_particles, since = now - double(n[1]), whole = double(n[0]) - double(n[1]);
        if (p.laid ? !e.count || e.first + e.count > puffs : !(since > 0 && (since < whole || stopped > 0)) || (!live_ && try_particles <= 0)) return; // (at its end each of its particles has ended)
        float rows[12];
        std::copy_n(e.rows, 12, rows);
        const Move* const with = goes_along(rows);
        if (with && with->shows == Move::Begins) return;
        if (e.placed || e.stays) std::copy_n(e.stood, 12, rows);
        const gr::Vec3 at{rows[3], rows[7], rows[11]};
        const float away = gr::length(at - middle);
        ParticleSystem s = p.is;
        const bool sky = s.far[3] > 0;
        if (!sky && away > (p.laid ? s.shape[1] : n[5]) + 4) return;
        if (e.placed) for (int k = 0; k < 12; k++) rows[k] = k % 5 == 0;
        std::memcpy(s.rows, rows, sizeof s.rows);
        const float set[][4] = {{float(since), float(whole), n[2], float(std::fmod(now, 1000.0))}, {n[16], n[17], n[18], n[19]}, {n[8], n[9], n[10], n[11]}, {n[4], n[5], n[6], n[7]}};
        std::memcpy(s.time, set, p.laid ? sizeof set[0] : sizeof set);
        if (!p.laid) std::copy_n(n + 20, 3, s.wind);
        s.middle[0] = middle.x, s.middle[1] = middle.y, s.middle[2] = middle.z, s.middle[3] = s.tint[3] > 0 ? kSmoke : kLight;
        if (with && with->held && s.across[3] == 1 && s.upward[0] == 0 && !p.upright) { // (a flare's smoke in a hand: begun at arm's length and gone by overhead, so each of its cards faces the eyes by itself, and at once)
            s.across[0] = middle.x, s.across[1] = middle.y, s.across[2] = middle.z, s.upward[0] = s.upward[1] = s.upward[2] = 0;
        } else if (s.across[3] == 1 && s.upward[0] == 0) { // (a level one says how it lies itself)
            const gr::Vec3 to = live_ ? faces(e.faces, at, away) : gr::normalize(middle - at), x = gr::normalize(gr::cross({0, 1, 0}, to)), y = gr::cross(to, x);
            s.across[0] = x.x, s.across[1] = x.y, s.across[2] = x.z, s.upward[0] = y.x, s.upward[1] = y.y, s.upward[2] = y.z;
            if (p.upright) s.upward[0] = 0, s.upward[1] = 1, s.upward[2] = 0;
        }
        if (s.across[3] == 0 || s.across[3] == 3) { const gr::Vec3 to = live_ && !(with && with->held) ? faced_ : middle; s.across[0] = to.x, s.across[1] = to.y, s.across[2] = to.z; }
        std::copy_n(grid_, 4, s.grid), std::copy_n(grid_size_, 4, s.cells);
        round_of(s.around, id | uint64_t(1) << 62, at, s.tint[3] > 0 && s.more[0] > 0);
        s.around[2] = 1, s.around[3] *= kRoundInSmoke, s.kind[2] = effects.smoke_shadows, s.kind[3] = stopped > 0 && !p.laid ? float(std::max(stopped - double(n[1]), 1e-3)) : 0;
        const float before = covered;
        if (p.laid) for (Uint32 i = 0; i < e.count; i++) { // (the view is about 2.4 wide a metre off)
            const LivePuff& q = puffs_[e.first + i];
            const gr::Vec3 a = e.placed ? gr::Vec3{q.at[0], q.at[1], q.at[2]} : at;
            const float part = q.life > 0 ? std::clamp(q.age / q.life, 0.0f, 1.0f) : 0, big = 0.5f * ((s.size[0] + s.size[1]) * (1 - part) + (s.size[2] + s.size[3]) * part), seen = big / (2.4f * std::max(gr::length(a - middle), 0.1f));
            covered += std::min(seen * seen * s.shape[0], 1.0f);
        }
        // Much smoke before the eyes: fewer of the puffs of those systems that cover the most of the view, none of a spark's. (Not
        // where how solid a puff is also says how large it is: those cannot be made stronger.)
        if (p.laid && thin.most > 0 && covered_ > thin.most && !(s.tint[3] > 0 && (s.look[3] > 0.5f || s.kind[0] > 0))) {
            const float much = std::clamp((covered_ / thin.most - 1) * 0.5f, 0.0f, 1.0f), its = std::clamp((covered - before - 0.25f) / 0.75f, 0.0f, 1.0f);
            s.around[2] = 1 - (1 - std::clamp(thin.least, 0.1f, 1.0f)) * much * its;
        }
        shown_particles_.push_back({&p, s, p.laid ? e.first : 0, p.laid ? e.count : p.count, sky ? 1e6f : away});
    };
    for (const auto& [id, e] : emitters_) show(id, e, live_ || try_stop <= 0 ? 0 : try_stop);
    for (size_t k = 0; k < endings_.size(); k++) show(~uint64_t(k), endings_[k].of, endings_[k].at);
    covered_ += (covered - covered_) * std::min(passed * 4, 1.0f);
    std::stable_sort(shown_particles_.begin(), shown_particles_.end(), [](const ShownParticles& a, const ShownParticles& b) { return a.away > b.away; });
}

// What the surfaces about pass on to a place, for one that goes by that name (no other's of BounceLight::follow).
void LevelRenderer::round_of(float (&to)[4], uint64_t name, const gr::Vec3& at, bool wants) {
    to[0] = to[1] = -1, to[3] = 0;
    if (!bounce_ || bounce_parts <= 0 || !wants || look_.bounce <= 0) return;
    const std::array<float, 4> place = bounce_->follow(name, at, true);
    if (place[2] >= 0) to[0] = place[2], to[1] = place[3], to[3] = look_.bounce * BounceLight::kOnSurfaces;
}

// After all else in the pass.
void LevelRenderer::draw_particles(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, DrawStats* stats) {
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    SDL_GPUBuffer* const storage[3] = {lights_, cells_, lists_};
    SDL_BindGPUVertexStorageBuffers(pass, 0, storage, 3);
    const SDL_GPUTextureSamplerBinding lit[4] = {{bounce_ ? bounce_->light() : gpu_.white_texture(), gpu_.sampler(true, true, true)}, {maps_->lamps(), maps_->sampler()}, {maps_->torch(), maps_->sampler()}, {gobos_, gpu_.sampler(false, false)}};
    SDL_BindGPUVertexSamplers(pass, 0, lit, 4);
    SDL_PushGPUVertexUniformData(cmd, 1, matrices, sizeof matrices);
    const SDL_GPUTextureSamplerBinding tone = grade();
    SDL_BindGPUFragmentSamplers(pass, over ? 3 : 2, &tone, 1);
    int bound = -1;
    for (auto& [p, s, first, count, away] : shown_particles_) {
        if (bound != p->laid) {
            bound = p->laid;
            SDL_BindGPUGraphicsPipeline(pass, particle_pipelines_[over][bound]);
            const SDL_GPUBufferBinding vb{bound ? puff_buffer_ : seeds_, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        }
        s.look[0] = look_.exposure, s.look[1] = look_.srgb_target;
        const SDL_GPUTextureSamplerBinding t[2] = {{p->picture, gpu_.sampler(false, false)}, {p->flow, gpu_.sampler(false, false)}};
        SDL_BindGPUFragmentSamplers(pass, 0, t, 2);
        const SDL_GPUTextureSamplerBinding ramp{p->ramp, gpu_.sampler(true, true)};
        SDL_BindGPUFragmentSamplers(pass, over ? 4 : 3, &ramp, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, &s, sizeof s);
        SDL_PushGPUVertexUniformData(cmd, 0, &s, sizeof s);
        SDL_DrawGPUPrimitives(pass, 4, count, 0, first);
        if (stats) stats->batches++, stats->instances += count, stats->triangles += count * 2;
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
    draw_visors(cmd, pass, views, over, on.format, on.history, frame);
}

void LevelRenderer::draw_small(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Over& on) {
    draw_haze(cmd, pass, views, on);
    make_particle_pipeline(3, kSmall, kSmallDepth, SDL_GPU_SAMPLECOUNT_1, views.count, false);
    const SDL_GPUTextureSamplerBinding frame{on.frame, on.point};
    SDL_BindGPUFragmentSamplers(pass, 2, &frame, 1);
    SDL_PushGPUFragmentUniformData(cmd, 1, on.part, sizeof on.part + sizeof on.size);
    look_.srgb_target = true; // (kept as light; what adds it to the picture sees to the rest)
    draw_particles(cmd, pass, views, 3, nullptr);
    draw_visors(cmd, pass, views, 3, kSmall, kSmallDepth, frame);
}

} // namespace iso
