#include "render/smoothing.h"

#include "render/depth_input.h"
#include "render/shaders/generated/temporal_vert.h"
#include "render/shaders/generated/temporal_vert_multiview.h"
#include "render/shaders/spirv/particles_under_frag.h"
#include "render/shaders/spirv/particles_under_frag_depth.h"
#include "render/shaders/spirv/particles_under_frag_depths.h"
#include "render/shaders/spirv/particles_under_frag_lay.h"
#include "render/shaders/spirv/temporal_added.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace iso {
namespace {

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string("smoke and the smoothing over time: ") + what + ": " + SDL_GetError()); }

void draw_lenses(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Lenses::Numbers& of) { // a pipeline of lenses_shader's: all of the view, or what there is to be seen of it
    SDL_PushGPUVertexUniformData(cmd, 0, &of, sizeof of);
    SDL_DrawGPUPrimitives(pass, of.how[0] > 0 ? Lenses::kInside : 3, 1, 0, 0);
}

} // namespace

Smoothing::Smoothing(gr::GpuContext& gpu, SDL_GPUTextureFormat target, bool srgb, int views, int width, int height, bool whole_movement, bool foveated)
    : gr::Temporal(gpu, target, srgb, views, width, height, whole_movement, foveated), gpu_(gpu), target_(target), srgb_(srgb), views_(views), w_(width), h_(height) {
    SDL_GPUSamplerCreateInfo si{};
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    point_ = SDL_CreateGPUSampler(gpu.device(), &si);
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    linear_ = SDL_CreateGPUSampler(gpu.device(), &si);
    if (!point_ || !linear_) fail("a sampler");
}

Smoothing::~Smoothing() {
    SDL_GPUDevice* const device = gpu_.device();
    for (SDL_GPUTexture* t : {small_, small_depth_, small_depths_, haze_, laid_}) if (t) SDL_ReleaseGPUTexture(device, t);
    for (SDL_GPUSampler* s : {point_, linear_}) if (s) SDL_ReleaseGPUSampler(device, s);
    for (SDL_GPUGraphicsPipeline* p : {small_fill_, small_lay_, small_depths_fill_, small_add_, lay_}) if (p) SDL_ReleaseGPUGraphicsPipeline(device, p);
}

SDL_GPURenderPass* Smoothing::begin(SDL_GPUCommandBuffer* cmd, const SDL_GPUColorTargetInfo* colors, Uint32 count, const SDL_GPUDepthStencilTargetInfo* depth) const {
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views_ > 1) return SDL_BeginGPURenderPassWithViews(cmd, colors, count, depth, Uint32(views_));
#endif
    return SDL_BeginGPURenderPass(cmd, colors, count, depth);
}

void Smoothing::movers(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Views& views) {
    if (!level.movers()) return;
    gr::Temporal::movers(cmd, views, [&](SDL_GPURenderPass* pass, const Views& now, const Views& last) { level.draw_movers(cmd, pass, now, last); }, everywhere ? std::span<const gr::Ball>{} : level.moving_balls());
}

void Smoothing::make_small(float share) {
    SDL_GPUDevice* const device = gpu_.device();
    const int w = std::max(int(std::ceil(float(w_) * share)), 16), h = std::max(int(std::ceil(float(h_) * share)), 16);
    if (!small_ || w != small_w_ || h != small_h_) {
        for (SDL_GPUTexture* t : {small_, small_depth_, small_depths_, haze_}) if (t) SDL_ReleaseGPUTexture(device, t);
        small_w_ = w, small_h_ = h;
        SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D_ARRAY, LevelRenderer::kSmall, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, Uint32(w), Uint32(h), Uint32(views_), 1, SDL_GPU_SAMPLECOUNT_1, 0};
        small_ = SDL_CreateGPUTexture(device, &ti), haze_ = SDL_CreateGPUTexture(device, &ti);
        ti.format = LevelRenderer::kSmallDepth, ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
#ifdef SDL_GPU_RENDER_PASS_DEPTH_INPUT
        ti.props = SDL_CreateProperties(), SDL_SetBooleanProperty(ti.props, SDL_PROP_GPU_TEXTURE_CREATE_DEPTH_INPUT_BOOLEAN, true);
#endif
        small_depth_ = SDL_CreateGPUTexture(device, &ti);
        if (ti.props) SDL_DestroyProperties(ti.props), ti.props = 0;
        ti.format = SDL_GPU_TEXTUREFORMAT_R16_FLOAT, ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER; // (as exact as the frame's alpha)
        small_depths_ = SDL_CreateGPUTexture(device, &ti);
        if (!small_ || !haze_ || !small_depth_ || !small_depths_) fail("the particles' picture");
    }
    if (small_fill_) return;
    set_added(shaders::temporal_added, 3);
    SDL_GPUShader* const vs = gpu_.create_shader(views_ > 1 ? gr::ShaderCode{gr::shaders::temporal_vert_multiview_spv, sizeof gr::shaders::temporal_vert_multiview_spv, "", "", "", ""}
                                                            : gr::ShaderCode{gr::shaders::temporal_vert_spv, sizeof gr::shaders::temporal_vert_spv, "", "", "", ""}, true, 0, 0);
    SDL_GPUShader* const seen = lenses_shader(gpu_, views_);
    SDL_GPUShader* const fill = gpu_.create_shader({shaders::particles_under_frag_depth_spv, sizeof shaders::particles_under_frag_depth_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const depths = gpu_.create_shader({shaders::particles_under_frag_depths_spv, sizeof shaders::particles_under_frag_depths_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const add = gpu_.create_shader({shaders::particles_under_frag_spv, sizeof shaders::particles_under_frag_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const lay = gpu_.create_shader({shaders::particles_under_frag_lay_spv, sizeof shaders::particles_under_frag_lay_spv, "", "", "", ""}, false, 2, 2);
    if (!vs || !fill || !depths || !add || !lay) fail("a shader");
    const struct { SDL_GPUShader* fs; SDL_GPUGraphicsPipeline** to; } all[] = {{fill, &small_fill_}, {fill, &small_lay_}, {depths, &small_depths_fill_}, {add, &small_add_}, {lay, &lay_}};
    for (const auto& [fs, to] : all) {
        if (to == &small_lay_ && !kDepthInput) continue;
        SDL_GPUColorTargetDescription targets[2] = {};
        targets[0].format = fs == fill ? LevelRenderer::kSmall : fs == depths ? SDL_GPU_TEXTUREFORMAT_R16_FLOAT : fs == lay ? kColor : target_, targets[1].format = fs == fill ? LevelRenderer::kSmall : kColor;
        SDL_GPUColorTargetBlendState& b = targets[0].blend_state;
        if (fs == fill) b.enable_color_write_mask = targets[1].blend_state.enable_color_write_mask = true; // (none of it)
        else if (fs == add) {
            b.enable_blend = true, b.src_color_blendfactor = b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        }
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = fs == add || fs == depths ? vs : seen, info.fragment_shader = fs;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.color_target_descriptions = targets, info.target_info.num_color_targets = fs == add || fs == depths || fs == lay ? 1 : 2;
        if (fs == fill) {
            info.target_info.depth_stencil_format = LevelRenderer::kSmallDepth, info.target_info.has_depth_stencil_target = true;
            info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true, info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
        }
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views_ > 1) info.props = SDL_CreateProperties(), SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views_);
#endif
        if (to == &small_lay_) depth_input(info, 1);
        *to = SDL_CreateGPUGraphicsPipeline(device, &info);
        if (info.props) SDL_DestroyProperties(info.props);
        if (!*to) fail("a pipeline for particles");
    }
    for (SDL_GPUShader* s : {vs, seen, fill, add, depths, lay}) SDL_ReleaseGPUShader(device, s);
}

void Smoothing::make_ready(LevelRenderer& level, const SmoothingOptions& options) {
    if (options.particles < 0.99f) make_small(options.particles);
    const bool apart = options.particles < 0.99f && options.sparks == 1; // (resolve's, wherever there is anything to lay over)
    level.make_ready(views_, target_, options.sharpen > 0 || apart ? SDL_GPU_TEXTUREFORMAT_INVALID : kColor, kDepthInput && options.depths == 3, options.smoke_first);
}

void Smoothing::resolve(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* target, const SmoothingOptions& options, LevelRenderer* level) {
    const bool sharpening = options.sharpen > 0;
    const int shown_w = shown_width(), shown_h = shown_height();
    // Particles in a smaller picture of their own, behind what the frame has before them.
    const SDL_Rect in = part();
    const bool small = level && level->has_over() && (options.particles < 0.99f || level->has_haze()); // (haze has no other way)
    int small_w = 0, small_h = 0;
    const bool apart = small && !sharpening && options.sparks == 1;
    const bool haze = small && !sharpening && options.fog_first && options.depths != 2 && level->has_haze(); // (what is sharpened first has no place for it: then with the smoke)
    const bool lays = small && !sharpening && options.smoke_first && options.depths != 3 && level->has_first(true, options.fog_first);
    if (level) level->sparks_small = small && options.sparks == 2;
    if (small) {
        make_small(options.particles);
        const float less = options.smoke > 0 ? std::clamp(std::sqrt(options.smoke / std::max(level->covered(), 1e-3f)), std::min(options.least_smoke, 1.0f), 1.0f) : 1; // (smoke before the eyes: many layers, and soft)
        small_w = std::clamp(int(float(shown_w * small_w_ / w_) * less), 8, small_w_), small_h = std::clamp(int(float(shown_h * small_h_ / h_) * less), 8, small_h_);
        const float where[8] = {float(in.x) / float(w_), float(in.y) / float(h_), float(in.w) / float(w_), float(in.h) / float(h_), 1 / float(small_w), 1 / float(small_h), 0, 0};
        const float used[8] = {0, 0, float(small_w) / float(small_w_), float(small_h) / float(small_h_), where[4], where[5], 1, 0}; // (of the depths' own picture)
        const SDL_GPUTextureSamplerBinding frame{color(), point_};
        const SDL_GPUViewport all{0, 0, float(small_w), float(small_h), 0, 1};
        if (options.depths == 2) {
            SDL_GPUColorTargetInfo of{};
            of.texture = small_depths_, of.load_op = SDL_GPU_LOADOP_DONT_CARE, of.store_op = SDL_GPU_STOREOP_STORE;
#ifdef SDL_GPU_RENDER_PASS_AREA
            if (small_w < small_w_ || small_h < small_h_) SDL_UseGPURenderPassArea(cmd, Uint32(small_w), Uint32(small_h));
#endif
            SDL_GPURenderPass* const first = begin(cmd, &of, 1);
            if (!first) fail("the depths' pass");
            SDL_SetGPUViewport(first, &all);
            SDL_BindGPUGraphicsPipeline(first, small_depths_fill_);
            SDL_BindGPUFragmentSamplers(first, 0, &frame, 1);
            SDL_PushGPUFragmentUniformData(cmd, 0, where, sizeof where);
            SDL_DrawGPUPrimitives(first, 3, 1, 0, 0);
            SDL_EndGPURenderPass(first);
        }
        SDL_GPUColorTargetInfo to[2] = {};
        for (SDL_GPUColorTargetInfo& t : to) t.load_op = SDL_GPU_LOADOP_CLEAR, t.store_op = SDL_GPU_STOREOP_STORE;
        to[0].texture = small_, to[1].texture = haze_;
        if (!haze && !lays) to[1].load_op = SDL_GPU_LOADOP_DONT_CARE, to[1].store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPUDepthStencilTargetInfo depth{};
        depth.texture = small_depth_, depth.clear_depth = 1, depth.load_op = SDL_GPU_LOADOP_CLEAR, /* (nearer than all, where the lenses show nothing; elsewhere the fill below has the frame's) */ depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
        depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
#ifdef SDL_GPU_RENDER_PASS_DEPTH_INPUT
        const bool reads = options.depths == 3 && SDL_UseGPURenderPassDepthInput(cmd);
#else
        constexpr bool reads = false;
#endif
#ifdef SDL_GPU_RENDER_PASS_AREA
        if (small_w < small_w_ || small_h < small_h_) SDL_UseGPURenderPassArea(cmd, Uint32(small_w), Uint32(small_h));
#endif
        SDL_GPURenderPass* const drops = begin(cmd, to, 2, &depth);
        if (!drops) fail("the particles' pass");
        SDL_SetGPUViewport(drops, &all);
        const SDL_GPUTextureSamplerBinding depths{small_depths_, point_};
        SDL_BindGPUGraphicsPipeline(drops, reads ? small_lay_ : small_fill_);
        SDL_BindGPUFragmentSamplers(drops, 0, options.depths == 2 ? &depths : &frame, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, options.depths == 2 ? used : where, sizeof where);
        draw_lenses(cmd, drops, wider);
#ifdef SDL_GPU_RENDER_PASS_DEPTH_INPUT
        if (reads && !SDL_ReadGPURenderPassDepth(drops)) fail("the particles' depths");
#endif
        level->draw_small(cmd, drops, views, {LevelRenderer::kSmall, SDL_GPU_TEXTUREFORMAT_INVALID, true, color(), point_, {where[0], where[1], where[2], where[3]}, {where[4], where[5], 0, options.depths < 1 ? 1.0f : 0.0f},
                                              options.depths == 2 ? small_depths_ : nullptr, {used[2], used[3]}, lays ? options.fog_first : haze, options.mixed, reads, lays});
        SDL_EndGPURenderPass(drops);
    }
    if (lays) {
        if (!laid_) {
            const SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D_ARRAY, kColor, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, Uint32(w_), Uint32(h_), Uint32(views_), 1, SDL_GPU_SAMPLECOUNT_1, 0};
            if (!(laid_ = SDL_CreateGPUTexture(gpu_.device(), &ti))) fail("the picture with smoke");
        }
        SDL_GPUColorTargetInfo on{};
        on.texture = laid_, on.load_op = wider.how[0] > 0 ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE, on.store_op = SDL_GPU_STOREOP_STORE;
#ifdef SDL_GPU_RENDER_PASS_AREA
        if (in.x + in.w < w_ || in.y + in.h < h_) SDL_UseGPURenderPassArea(cmd, Uint32(in.x + in.w), Uint32(in.y + in.h));
#endif
        SDL_GPURenderPass* const laying = begin(cmd, &on, 1);
        if (!laying) fail("the smoke's pass onto the frame");
        const SDL_GPUViewport there{float(in.x), float(in.y), float(in.w), float(in.h), 0, 1};
        SDL_SetGPUViewport(laying, &there);
        SDL_BindGPUGraphicsPipeline(laying, lay_);
        const SDL_GPUTextureSamplerBinding both[2] = {{color(), point_}, {haze_, linear_}};
        SDL_BindGPUFragmentSamplers(laying, 0, both, 2);
        const float numbers[8] = {float(in.x), float(in.y), float(in.x + in.w - 1), float(in.y + in.h - 1), float(small_w) / float(small_w_), float(small_h) / float(small_h_), float(options.mixed), 0};
        SDL_PushGPUFragmentUniformData(cmd, 1, numbers, sizeof numbers);
        draw_lenses(cmd, laying, wider);
        SDL_EndGPURenderPass(laying);
    }
    const bool adds = small && !sharpening && (!lays || level->has_after(true, options.fog_first)); // (else the smoothing has nothing of theirs to do)
    const float fw = float(w_), fh = float(h_), sw = float(shown_w), sh = float(shown_h);
    const SDL_GPUTextureSamplerBinding pictures[3] = {{small_, linear_}, {small_depths_, point_}, {haze_, linear_}};
    const struct { float added[4], haze[4]; } numbers{{small ? float(small_w) / float(small_w_) : 0, small ? float(small_h) / float(small_h_) : 0, float(options.mixed), float(options.depths == 2)},
                                                      {float(small_w) / float(in.w), float(small_h) / float(in.h), float(haze && !lays), 0}};
    const auto over = [&](SDL_GPURenderPass* pass, const Shown& on) {
        if (small && sharpening) { // (else it is added already)
            const float where[8] = {0, 0, float(small_w) / float(small_w_), float(small_h) / float(small_h_), 1 / sw, 1 / sh, srgb_ ? 1.0f : 0.0f, 0};
            const SDL_GPUTextureSamplerBinding drops{small_, linear_};
            SDL_BindGPUGraphicsPipeline(pass, small_add_);
            SDL_BindGPUFragmentSamplers(pass, 0, &drops, 1);
            SDL_PushGPUFragmentUniformData(cmd, 0, where, sizeof where);
            SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        }
        const LevelRenderer::Over to{on.format, on.history, on.srgb, on.frame, on.point, {on.part[0], on.part[1], on.part[2], on.part[3]}, {on.one[0], on.one[1], 0, 0}};
        if (small) level->draw_sparks(cmd, pass, views, to);
        else level->draw_over(cmd, pass, views, to);
    };
    // (Told only if there is something to draw: with it the engine's pass cannot be shaded by a density map.)
    const bool draws = level && level->has_over() && !apart && (!small || sharpening || level->has_sparks());
    gr::Temporal::resolve(cmd, views, target, options, draws ? DrawOver(over) : DrawOver{},
                          {adds, adds ? std::span<const SDL_GPUTextureSamplerBinding>(pictures) : std::span<const SDL_GPUTextureSamplerBinding>{}, std::as_bytes(std::span(&numbers, 1)), lays ? laid_ : nullptr});
    if (!apart || !level->has_sparks()) return;
    SDL_GPUColorTargetInfo onto{};
    onto.texture = target, onto.load_op = SDL_GPU_LOADOP_LOAD, onto.store_op = SDL_GPU_STOREOP_STORE;
#ifdef SDL_GPU_RENDER_PASS_AREA
    if (shown_w < w_ || shown_h < h_) SDL_UseGPURenderPassArea(cmd, Uint32(shown_w), Uint32(shown_h));
#endif
    SDL_GPURenderPass* const pass = begin(cmd, &onto, 1);
    if (!pass) fail("the sparks' pass");
    const SDL_GPUViewport all{0, 0, sw, sh, 0, 1};
    SDL_SetGPUViewport(pass, &all);
    over(pass, {target_, SDL_GPU_TEXTUREFORMAT_INVALID, srgb_, color(), point_, {float(in.x) / fw, float(in.y) / fh, float(in.w) / fw, float(in.h) / fh}, {1 / sw, 1 / sh, 0, 0}});
    SDL_EndGPURenderPass(pass);
}

} // namespace iso
