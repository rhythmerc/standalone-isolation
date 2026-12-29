#include "render/temporal.h"

#include "render/depth_input.h"
#include "render/shader_constants.h"
#include "render/shaders/spirv/contact_frag.h"
#include "render/shaders/spirv/lenses_vert.h"
#include "render/shaders/spirv/lenses_vert_multiview.h"
#include "render/shaders/spirv/particles_under_frag.h"
#include "render/shaders/spirv/particles_under_frag_depth.h"
#include "render/shaders/spirv/particles_under_frag_depths.h"
#include "render/shaders/spirv/particles_under_frag_lay.h"
#include "render/shaders/spirv/temporal_frag.h"
#include "render/shaders/spirv/temporal_frag_added.h"
#include "render/shaders/spirv/temporal_frag_history.h"
#include "render/shaders/spirv/temporal_motion_frag.h"
#include "render/shaders/spirv/temporal_sharpen_frag.h"
#include "render/shaders/spirv/temporal_upscale_frag.h"
#include "render/shaders/spirv/temporal_upscale_frag_corners.h"
#include "render/shaders/spirv/temporal_upscale_frag_corners_added.h"
#include "render/shaders/spirv/temporal_upscale_frag_corners_history.h"
#include "render/shaders/spirv/temporal_upscale_frag_added.h"
#include "render/shaders/spirv/temporal_upscale_frag_history.h"
#include "render/shaders/spirv/temporal_vert.h"
#include "render/shaders/spirv/temporal_vert_multiview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <vector>

namespace iso {
namespace {

float halton(unsigned i, unsigned base) {
    float f = 1, r = 0;
    for (; i > 0; i /= base) f /= float(base), r += f * float(i % base);
    return r;
}

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string("temporal antialiasing: ") + what + ": " + SDL_GetError()); }

SDL_GPUShader* lenses_shader(gr::GpuContext& gpu, int views) {
    SDL_GPUShader* const s = views > 1 ? gpu.create_shader({shaders::lenses_vert_multiview_spv, sizeof shaders::lenses_vert_multiview_spv, "", "", "", ""}, true, 0, 1)
                                       : gpu.create_shader({shaders::lenses_vert_spv, sizeof shaders::lenses_vert_spv, "", "", "", ""}, true, 0, 1);
    if (!s) fail("a shader");
    return s;
}
void draw_lenses(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Lenses::Numbers& of) { // a pipeline of lenses_shader's: all of the view, or what there is to be seen of it
    SDL_PushGPUVertexUniformData(cmd, 0, &of, sizeof of);
    SDL_DrawGPUPrimitives(pass, of.how[0] > 0 ? Lenses::kInside : 3, 1, 0, 0);
}

} // namespace

Temporal::Temporal(gr::GpuContext& gpu, SDL_GPUTextureFormat target, bool srgb, int views, int width, int height, bool whole_movement, [[maybe_unused]] bool foveated, bool contact) : gpu_(gpu), target_(target), srgb_(srgb), views_(views), w_(width), h_(height), part_w_(width), part_h_(height), shown_w_(width), shown_h_(height), before_w_(width), before_h_(height) {
    moved_by_ = whole_movement ? 1 : 2, contacts_ = contact;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
    foveated_ = foveated && views > 1;
#endif
    SDL_GPUDevice* device = gpu.device();
    const SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D_ARRAY, kColor, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, Uint32(w_), Uint32(h_), Uint32(views_), 1, SDL_GPU_SAMPLECOUNT_1, 0};
    for (SDL_GPUTexture** t : {&color_, &history_[0], &history_[1]})
        if (!(*t = SDL_CreateGPUTexture(device, &ti))) fail("a picture");
    const SDL_GPUTextureCreateInfo mi{SDL_GPU_TEXTURETYPE_2D_ARRAY, LevelRenderer::kMoved, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, Uint32(w_ + moved_by_ - 1) / Uint32(moved_by_), Uint32(h_ + moved_by_ - 1) / Uint32(moved_by_), Uint32(views_), 1, SDL_GPU_SAMPLECOUNT_1, 0};
    SDL_GPUTextureCreateInfo di = mi;
    di.format = LevelRenderer::kMovedDepth, di.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    if (!(moved_[0] = SDL_CreateGPUTexture(device, &mi)) || !(moved_[1] = SDL_CreateGPUTexture(device, &mi)) || !(moved_depth_ = SDL_CreateGPUTexture(device, &di))) fail("a picture");
    SDL_GPUSamplerCreateInfo si{};
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    point_ = SDL_CreateGPUSampler(device, &si);
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    linear_ = SDL_CreateGPUSampler(device, &si);
    SDL_GPUShader* vs = views_ > 1 ? gpu.create_shader({shaders::temporal_vert_multiview_spv, sizeof shaders::temporal_vert_multiview_spv, "", "", "", ""}, true, 0, 0)
                                   : gpu.create_shader({shaders::temporal_vert_spv, sizeof shaders::temporal_vert_spv, "", "", "", ""}, true, 0, 0);
    SDL_GPUShader* const seen = lenses_shader(gpu, views_);
    if (!point_ || !linear_ || !vs) fail("a shader");
    auto pipeline = [&](const unsigned char* code, size_t size, Uint32 pictures, std::initializer_list<SDL_GPUTextureFormat> formats, [[maybe_unused]] bool coarse = false, bool all = false) {
        SDL_GPUShader* fs = gpu.create_shader({code, size, "", "", "", ""}, false, pictures, 1);
        if (!fs) fail("a shader");
        SDL_GPUColorTargetDescription targets[2] = {};
        Uint32 count = 0;
        for (SDL_GPUTextureFormat f : formats) targets[count++].format = f;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = all ? vs : seen;
        info.fragment_shader = fs;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.color_target_descriptions = targets;
        info.target_info.num_color_targets = count;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views_ > 1) {
            info.props = SDL_CreateProperties();
            SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views_);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
            if (coarse) SDL_SetBooleanProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        }
#endif
        SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device, &info);
        if (info.props) SDL_DestroyProperties(info.props);
        SDL_ReleaseGPUShader(device, fs);
        if (!p) fail("a pipeline");
        return p;
    };
    for (Uint32 on = 0; on <= Uint32(contacts_); on++) { // (temporal.frag's CONTACT)
        const auto make = [&](const unsigned char* code, size_t size, std::initializer_list<SDL_GPUTextureFormat> formats, bool coarse = false) {
            const auto made = with_constants(code, size, {on});
            return pipeline(reinterpret_cast<const unsigned char*>(made.data()), size, 5, formats, coarse);
        };
        for (int coarse = 0; coarse <= foveated_; coarse++) {
            pipeline_[on][coarse][0] = make(shaders::temporal_frag_spv, sizeof shaders::temporal_frag_spv, {target, kColor}, coarse);
            pipeline_[on][coarse][1] = make(shaders::temporal_upscale_frag_spv, sizeof shaders::temporal_upscale_frag_spv, {target, kColor}, coarse);
            pipeline_[on][coarse][2] = make(shaders::temporal_upscale_frag_corners_spv, sizeof shaders::temporal_upscale_frag_corners_spv, {target, kColor}, coarse);
        }
        history_alone_[on][0] = make(shaders::temporal_frag_history_spv, sizeof shaders::temporal_frag_history_spv, {kColor});
        history_alone_[on][1] = make(shaders::temporal_upscale_frag_history_spv, sizeof shaders::temporal_upscale_frag_history_spv, {kColor});
        history_alone_[on][2] = make(shaders::temporal_upscale_frag_corners_history_spv, sizeof shaders::temporal_upscale_frag_corners_history_spv, {kColor});
    }
    sharpen_ = pipeline(shaders::temporal_sharpen_frag_spv, sizeof shaders::temporal_sharpen_frag_spv, 1, {target}, false, true);
    SDL_ReleaseGPUShader(device, vs), SDL_ReleaseGPUShader(device, seen);
}

Temporal::~Temporal() {
    SDL_GPUDevice* device = gpu_.device();
    for (SDL_GPUTexture* t : {color_, history_[0], history_[1], moved_[0], moved_[1], moved_depth_, small_, small_depth_, small_depths_, haze_, laid_, contact_}) if (t) SDL_ReleaseGPUTexture(device, t);
    for (SDL_GPUSampler* s : {point_, linear_}) SDL_ReleaseGPUSampler(device, s);
    for (SDL_GPUGraphicsPipeline* p : {sharpen_, motion_, contact_pipeline_, small_fill_, small_lay_, small_depths_fill_, small_add_, lay_}) if (p) SDL_ReleaseGPUGraphicsPipeline(device, p);
    for (int on = 0; on < 2; on++)
        for (int k = 0; k < 3; k++)
            for (SDL_GPUGraphicsPipeline* p : {pipeline_[on][0][k], pipeline_[on][1][k], with_small_[on][0][k], with_small_[on][1][k], history_alone_[on][k]}) if (p) SDL_ReleaseGPUGraphicsPipeline(device, p);
}

// Clip space of `now` -> of `last`. In double throughout, and from the eye: an error of a twentieth of a pixel a frame is
// half a pixel over the ten frames a history holds.
gr::Mat4 Temporal::between(const gr::Mat4& now, const gr::Mat4& last, const gr::Vec3& eye) {
    double a[4][8], b[4][4];
    const double e[3] = {double(eye.x), double(eye.y), double(eye.z)};
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 4; k++) a[i][k] = double(now.at(i, k)), b[i][k] = double(last.at(i, k)), a[i][4 + k] = i == k;
        for (int k = 0; k < 3; k++) a[i][3] += double(now.at(i, k)) * e[k], b[i][3] += double(last.at(i, k)) * e[k];
    }
    for (int c = 0; c < 4; c++) { // Gauss and Jordan
        int most = c;
        for (int i = c + 1; i < 4; i++) if (std::abs(a[i][c]) > std::abs(a[most][c])) most = i;
        for (int k = 0; k < 8; k++) std::swap(a[c][k], a[most][k]);
        const double by = a[c][c] != 0 ? 1 / a[c][c] : 0;
        for (double& v : a[c]) v *= by;
        for (int i = 0; i < 4; i++) {
            const double f = i == c ? 0 : a[i][c];
            for (int k = 0; k < 8; k++) a[i][k] -= f * a[c][k];
        }
    }
    gr::Mat4 out;
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++) {
            double sum = 0;
            for (int j = 0; j < 4; j++) sum += b[i][j] * a[j][4 + k];
            out.at(i, k) = float(sum);
        }
    return out;
}

void Temporal::set_part(int width, int height, int shown_w, int shown_h) {
#ifdef SDL_GPU_RENDER_PASS_AREA
    part_w_ = std::clamp(width, 16, w_), part_h_ = std::clamp(height, 16, h_);
    shown_w_ = std::clamp(shown_w, part_w_, w_), shown_h_ = std::clamp(shown_h, part_h_, h_);
#else
    (void)width, (void)height, (void)shown_w, (void)shown_h;
#endif
}

float Temporal::bias(const TemporalOptions& options) const { return options.bias + (upscales() ? std::log2(float(part_w_) / float(shown_w_)) : 0.0f); }

Views Temporal::jittered(const Views& views, const TemporalOptions& options) {
    // (Sixteen places of Halton's sequence, or about eight for each pixel shown.)
    const unsigned places = std::max(16u, unsigned(8.0f * float(shown_w_) * float(shown_h_) / (float(part_w_) * float(part_h_)) + 0.5f)), i = step_++ % places + 1;
    const float spread = options.spread >= 0 ? options.spread : gpu_.msaa() > 1 ? 0.5f : 1.0f;
    const float x = (halton(i, 2) - 0.5f) * spread * 2 / float(part_w_), y = (halton(i, 3) - 0.5f) * spread * 2 / float(part_h_);
    jitter_[0] = x * float(part_w_) / 2, jitter_[1] = -y * float(part_h_) / 2;
    Views out = views;
    for (gr::Mat4& m : out.view_proj)
        for (int k = 0; k < 4; k++) m.at(0, k) += x * m.at(3, k), m.at(1, k) += y * m.at(3, k);
    return out;
}

void Temporal::movers(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Views& views) {
    moved_size_[0] = 0;
    if (!valid_ || !level.movers()) return;
    SDL_GPUColorTargetInfo c{};
    c.texture = moved_[last_];
    c.load_op = SDL_GPU_LOADOP_CLEAR;
    c.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo d{};
    d.texture = moved_depth_;
    d.load_op = SDL_GPU_LOADOP_CLEAR;
    d.store_op = d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    const int w = part_w_ / moved_by_, h = part_h_ / moved_by_, all_w = (w_ + moved_by_ - 1) / moved_by_, all_h = (h_ + moved_by_ - 1) / moved_by_;
#ifdef SDL_GPU_RENDER_PASS_AREA
    if (w < all_w || h < all_h) SDL_UseGPURenderPassArea(cmd, Uint32(w), Uint32(h));
#endif
    SDL_GPURenderPass* pass = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views_ > 1) pass = SDL_BeginGPURenderPassWithViews(cmd, &c, 1, &d, Uint32(views_));
    else
#endif
        pass = SDL_BeginGPURenderPass(cmd, &c, 1, &d);
    if (!pass) fail("the movers' pass");
    const SDL_GPUViewport all{0, 0, float(w), float(h), 0, 1};
    SDL_SetGPUViewport(pass, &all);
    const SDL_Rect at = part();
    const float frame[8] = {float(at.x) / float(w_), float(at.y) / float(h_), float(at.w) / float(w_), float(at.h) / float(h_), 1 / float(w), 1 / float(h), 0, 0};
    const SDL_GPUTextureSamplerBinding seen{color_, point_};
    SDL_BindGPUFragmentSamplers(pass, 0, &seen, 1); // (what hides a mover)
    SDL_PushGPUFragmentUniformData(cmd, 0, frame, sizeof frame);
    level.draw_movers(cmd, pass, views, before_);
    SDL_EndGPURenderPass(pass);
    const float size[4] = {float(w), float(h), 1 / float(all_w), 1 / float(all_h)};
    std::memcpy(moved_size_, size, sizeof size);
}

void Temporal::motion(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* motion, SDL_GPUTexture* depth, SDL_GPUTextureFormat motion_format, SDL_GPUTextureFormat depth_format, int width, int height) {
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    SDL_GPUDevice* device = gpu_.device();
    if (!motion_) {
        SDL_GPUShader* vs = views_ > 1 ? gpu_.create_shader({shaders::temporal_vert_multiview_spv, sizeof shaders::temporal_vert_multiview_spv, "", "", "", ""}, true, 0, 0)
                                       : gpu_.create_shader({shaders::temporal_vert_spv, sizeof shaders::temporal_vert_spv, "", "", "", ""}, true, 0, 0);
        SDL_GPUShader* fs = gpu_.create_shader({shaders::temporal_motion_frag_spv, sizeof shaders::temporal_motion_frag_spv, "", "", "", ""}, false, 2, 1);
        if (!vs || !fs) fail("the motion's shader");
        SDL_GPUColorTargetDescription target{};
        target.format = motion_format;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs;
        info.fragment_shader = fs;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
        info.target_info = {&target, 1, depth_format, true, 0, 0, 0};
        info.props = SDL_CreateProperties();
        SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views_);
        motion_ = SDL_CreateGPUGraphicsPipeline(device, &info);
        SDL_DestroyProperties(info.props);
        SDL_ReleaseGPUShader(device, vs);
        SDL_ReleaseGPUShader(device, fs);
        if (!motion_) fail("the motion's pipeline");
    }
    SDL_GPUColorTargetInfo c{};
    c.texture = motion;
    c.load_op = SDL_GPU_LOADOP_DONT_CARE;
    c.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo d{};
    d.texture = depth;
    d.load_op = SDL_GPU_LOADOP_CLEAR;
    d.store_op = SDL_GPU_STOREOP_STORE;
    d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = views_ > 1 ? SDL_BeginGPURenderPassWithViews(cmd, &c, 1, &d, 2) : SDL_BeginGPURenderPass(cmd, &c, 1, &d);
    if (!pass) fail("the motion's pass");
    struct { float was_at[2][16], texel[4], part[4], inside[4], movers[4]; } u{};
    std::memcpy(u.movers, moved_size_, sizeof u.movers);
    const SDL_Rect at = part();
    const float fw = float(w_), fh = float(h_);
    const float where[4] = {float(at.x) / fw, float(at.y) / fh, float(at.w) / fw, float(at.h) / fh}, inside[4] = {(float(at.x) + 1) / fw, (float(at.y) + 1) / fh, (float(at.x + at.w) - 1) / fw, (float(at.y + at.h) - 1) / fh};
    std::memcpy(u.part, where, sizeof where);
    std::memcpy(u.inside, inside, sizeof inside);
    for (int v = 0; v < 2; v++) {
        const gr::Mat4 m = between(views.view_proj[v], (valid_ ? before_ : views).view_proj[v], views.eye[v]);
        std::memcpy(u.was_at[v], &m, sizeof u.was_at[v]);
    }
    u.texel[0] = 1 / float(width), u.texel[1] = 1 / float(height);
    SDL_BindGPUGraphicsPipeline(pass, motion_);
    const SDL_GPUTextureSamplerBinding pictures[2] = {{color_, point_}, {moved_[last_], point_}};
    SDL_BindGPUFragmentSamplers(pass, 0, pictures, 2);
    SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
#else
    (void)cmd, (void)views, (void)motion, (void)depth, (void)motion_format, (void)depth_format, (void)width, (void)height;
#endif
}

void Temporal::make_contact() {
    if (contact_pipeline_) return;
    SDL_GPUDevice* const device = gpu_.device();
    const SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D_ARRAY, SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, Uint32(w_ + 1) / 2, Uint32(h_ + 1) / 2, Uint32(views_), 1, SDL_GPU_SAMPLECOUNT_1, 0};
    if (!(contact_ = SDL_CreateGPUTexture(device, &ti))) fail("the contact shade's picture");
    SDL_GPUShader* const vs = lenses_shader(gpu_, views_);
    SDL_GPUShader* const fs = gpu_.create_shader({shaders::contact_frag_spv, sizeof shaders::contact_frag_spv, "", "", "", ""}, false, 1, 1);
    if (!fs) fail("the contact shade's shader");
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs, info.fragment_shader = fs;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &target, info.target_info.num_color_targets = 1;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views_ > 1) info.props = SDL_CreateProperties(), SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views_);
#endif
    contact_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &info);
    if (info.props) SDL_DestroyProperties(info.props);
    SDL_ReleaseGPUShader(device, vs), SDL_ReleaseGPUShader(device, fs);
    if (!contact_pipeline_) fail("the contact shade's pipeline");
}

void Temporal::shade_contact(SDL_GPUCommandBuffer* cmd, const Views& views, const TemporalOptions& options) {
    make_contact();
    const SDL_Rect in = part();
    const int w = (in.w + 1) / 2, h = (in.h + 1) / 2;
    SDL_GPUColorTargetInfo to{};
    to.texture = contact_, to.load_op = wider.how[0] > 0 ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE, to.clear_color = {1, 1, 1, 1}, to.store_op = SDL_GPU_STOREOP_STORE;
#ifdef SDL_GPU_RENDER_PASS_AREA
    if (in.w < w_ || in.h < h_) SDL_UseGPURenderPassArea(cmd, Uint32(w), Uint32(h));
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    SDL_GPURenderPass* const pass = views_ > 1 ? SDL_BeginGPURenderPassWithViews(cmd, &to, 1, nullptr, Uint32(views_)) : SDL_BeginGPURenderPass(cmd, &to, 1, nullptr);
#else
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(cmd, &to, 1, nullptr);
#endif
    if (!pass) fail("the contact shade's pass");
    const SDL_GPUViewport all{0, 0, float(w), float(h), 0, 1};
    SDL_SetGPUViewport(pass, &all);
    // What the matrix has of depth and of size, whoever made it: its third row is x times its fourth, which is the way ahead, and y; both eyes' are the same.
    const gr::Mat4& m = views.view_proj[0];
    float ahead = 0, along = 0, across = 0, aside = 0;
    for (int k = 0; k < 3; k++) ahead += m.at(3, k) * m.at(3, k), along += m.at(2, k) * m.at(3, k), aside += m.at(0, k) * m.at(3, k);
    const float x = along / ahead, y = m.at(2, 3) - x * m.at(3, 3);
    for (int k = 0; k < 3; k++) { const float v = m.at(0, k) - aside / ahead * m.at(3, k); across += v * v; }
    const float numbers[12] = {float(in.x), float(in.y), float(in.x + in.w - 1), float(in.y + in.h - 1), x, y, std::sqrt(across / ahead) * float(in.w) / 2, float(in.h) * 0.05f,
                               options.contact, options.contact_reach, float(step_ & 15), float(contact_pixel())};
    SDL_BindGPUGraphicsPipeline(pass, contact_pipeline_);
    const SDL_GPUTextureSamplerBinding frame{color_, point_};
    SDL_BindGPUFragmentSamplers(pass, 0, &frame, 1);
    SDL_PushGPUFragmentUniformData(cmd, 0, numbers, sizeof numbers);
    draw_lenses(cmd, pass, wider);
    SDL_EndGPURenderPass(pass);
}

void Temporal::make_small(float share) {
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
    SDL_GPUShader* const vs = views_ > 1 ? gpu_.create_shader({shaders::temporal_vert_multiview_spv, sizeof shaders::temporal_vert_multiview_spv, "", "", "", ""}, true, 0, 0)
                                         : gpu_.create_shader({shaders::temporal_vert_spv, sizeof shaders::temporal_vert_spv, "", "", "", ""}, true, 0, 0);
    SDL_GPUShader* const seen = lenses_shader(gpu_, views_);
    SDL_GPUShader* const fill = gpu_.create_shader({shaders::particles_under_frag_depth_spv, sizeof shaders::particles_under_frag_depth_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const depths = gpu_.create_shader({shaders::particles_under_frag_depths_spv, sizeof shaders::particles_under_frag_depths_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const add = gpu_.create_shader({shaders::particles_under_frag_spv, sizeof shaders::particles_under_frag_spv, "", "", "", ""}, false, 1, 1);
    SDL_GPUShader* const lay = gpu_.create_shader({shaders::particles_under_frag_lay_spv, sizeof shaders::particles_under_frag_lay_spv, "", "", "", ""}, false, 3, 2);
    SDL_GPUShader* with[2][3] = {}; // (temporal.frag's CONTACT; as with_small_)
    const struct { const unsigned char* code; size_t size; } adding[3] = {{shaders::temporal_frag_added_spv, sizeof shaders::temporal_frag_added_spv}, {shaders::temporal_upscale_frag_added_spv, sizeof shaders::temporal_upscale_frag_added_spv}, {shaders::temporal_upscale_frag_corners_added_spv, sizeof shaders::temporal_upscale_frag_corners_added_spv}};
    for (Uint32 on = 0; on <= Uint32(contacts_); on++)
        for (int k = 0; k < 3; k++) {
            const auto made = with_constants(adding[k].code, adding[k].size, {on});
            if (!(with[on][k] = gpu_.create_shader({reinterpret_cast<const unsigned char*>(made.data()), adding[k].size, "", "", "", ""}, false, 8, 1))) fail("a shader");
        }
    if (!vs || !fill || !depths || !add || !lay) fail("a shader");
    struct Made { SDL_GPUShader* fs; SDL_GPUGraphicsPipeline** to; bool coarse = false; };
    std::vector<Made> all = {{fill, &small_fill_}, {fill, &small_lay_}, {depths, &small_depths_fill_}, {add, &small_add_}, {lay, &lay_}};
    for (int on = 0; on <= int(contacts_); on++) for (int coarse = 0; coarse < 2; coarse++) for (int k = 0; k < 3; k++) all.push_back({with[on][k], &with_small_[on][coarse][k], coarse == 1});
    for (const auto& [fs, to, coarse] : all) {
        if ((coarse && !foveated_) || (to == &small_lay_ && !kDepthInput)) continue;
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
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
        if (coarse) SDL_SetBooleanProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        if (to == &small_lay_) depth_input(info, 1);
        *to = SDL_CreateGPUGraphicsPipeline(device, &info);
        if (info.props) SDL_DestroyProperties(info.props);
        if (!*to) fail("a pipeline for particles");
    }
    for (auto& of : with) for (SDL_GPUShader* s : of) if (s) SDL_ReleaseGPUShader(device, s);
    for (SDL_GPUShader* s : {vs, seen, fill, add, depths, lay}) SDL_ReleaseGPUShader(device, s);
}

void Temporal::make_ready(LevelRenderer& level, const TemporalOptions& options) {
    if (contacts_ && options.contact > 0) make_contact();
    if (options.particles < 0.99f) make_small(options.particles);
    const bool apart = options.particles < 0.99f && options.sparks == 1; // (resolve's, wherever there is anything to lay over)
    level.make_ready(views_, target_, options.sharpen > 0 || apart ? SDL_GPU_TEXTUREFORMAT_INVALID : kColor, kDepthInput && options.depths == 3, options.smoke_first);
}

void Temporal::resolve(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* target, const TemporalOptions& options, LevelRenderer* level) {
    const int next = 1 - last_;
    const bool sharpening = options.sharpen > 0, less = lenses.how[0] > 0;
    bool again = false; // (onto what the target holds)
    auto begin = [&](std::initializer_list<SDL_GPUTexture*> textures) {
        SDL_GPUColorTargetInfo targets[2] = {};
        Uint32 count = 0;
        for (SDL_GPUTexture* t : textures) targets[count].texture = t, targets[count].load_op = again ? SDL_GPU_LOADOP_LOAD : less ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE, targets[count].clear_color = {0, 0, 0, t == target ? 1.0f : 0.0f}, targets[count++].store_op = SDL_GPU_STOREOP_STORE; // every pixel is written, or it is black (in the history: of no depth, so nothing is taken from there)
#ifdef SDL_GPU_RENDER_PASS_AREA
        if (shown_w_ < w_ || shown_h_ < h_) SDL_UseGPURenderPassArea(cmd, Uint32(shown_w_), Uint32(shown_h_));
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views_ > 1) return SDL_BeginGPURenderPassWithViews(cmd, targets, count, nullptr, Uint32(views_));
#endif
        return SDL_BeginGPURenderPass(cmd, targets, count, nullptr);
    };
    const bool shaded = contacts_ && options.contact > 0;
    if (shaded) shade_contact(cmd, views, options);
    SDL_GPUTexture* const contact = shaded ? contact_ : history_[last_]; // (else something has to be there, and is not looked at)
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
        small_w = std::clamp(int(float(shown_w_ * small_w_ / w_) * less), 8, small_w_), small_h = std::clamp(int(float(shown_h_ * small_h_ / h_) * less), 8, small_h_);
        const float where[8] = {float(in.x) / float(w_), float(in.y) / float(h_), float(in.w) / float(w_), float(in.h) / float(h_), 1 / float(small_w), 1 / float(small_h), 0, 0};
        const float used[8] = {0, 0, float(small_w) / float(small_w_), float(small_h) / float(small_h_), where[4], where[5], 1, 0}; // (of the depths' own picture)
        const SDL_GPUTextureSamplerBinding frame{color_, point_};
        const SDL_GPUViewport all{0, 0, float(small_w), float(small_h), 0, 1};
        if (options.depths == 2) {
            SDL_GPUColorTargetInfo of{};
            of.texture = small_depths_, of.load_op = SDL_GPU_LOADOP_DONT_CARE, of.store_op = SDL_GPU_STOREOP_STORE;
#ifdef SDL_GPU_RENDER_PASS_AREA
            if (small_w < small_w_ || small_h < small_h_) SDL_UseGPURenderPassArea(cmd, Uint32(small_w), Uint32(small_h));
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
            SDL_GPURenderPass* const first = views_ > 1 ? SDL_BeginGPURenderPassWithViews(cmd, &of, 1, nullptr, Uint32(views_)) : SDL_BeginGPURenderPass(cmd, &of, 1, nullptr);
#else
            SDL_GPURenderPass* const first = SDL_BeginGPURenderPass(cmd, &of, 1, nullptr);
#endif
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
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        SDL_GPURenderPass* const drops = views_ > 1 ? SDL_BeginGPURenderPassWithViews(cmd, to, 2, &depth, Uint32(views_)) : SDL_BeginGPURenderPass(cmd, to, 2, &depth);
#else
        SDL_GPURenderPass* const drops = SDL_BeginGPURenderPass(cmd, to, 2, &depth);
#endif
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
        level->draw_small(cmd, drops, views, {LevelRenderer::kSmall, SDL_GPU_TEXTUREFORMAT_INVALID, true, color_, point_, {where[0], where[1], where[2], where[3]}, {where[4], where[5], 0, options.depths < 1 ? 1.0f : 0.0f},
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
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        SDL_GPURenderPass* const laying = views_ > 1 ? SDL_BeginGPURenderPassWithViews(cmd, &on, 1, nullptr, Uint32(views_)) : SDL_BeginGPURenderPass(cmd, &on, 1, nullptr);
#else
        SDL_GPURenderPass* const laying = SDL_BeginGPURenderPass(cmd, &on, 1, nullptr);
#endif
        if (!laying) fail("the smoke's pass onto the frame");
        const SDL_GPUViewport there{float(in.x), float(in.y), float(in.w), float(in.h), 0, 1};
        SDL_SetGPUViewport(laying, &there);
        SDL_BindGPUGraphicsPipeline(laying, lay_);
        const SDL_GPUTextureSamplerBinding both[3] = {{color_, point_}, {haze_, linear_}, {contact, linear_}};
        SDL_BindGPUFragmentSamplers(laying, 0, both, 3);
        const float numbers[8] = {float(in.x), float(in.y), float(in.x + in.w - 1), float(in.y + in.h - 1), float(small_w) / float(small_w_), float(small_h) / float(small_h_), float(options.mixed), shaded ? float(1 + contact_pixel()) : 0.0f};
        SDL_PushGPUFragmentUniformData(cmd, 1, numbers, sizeof numbers);
        draw_lenses(cmd, laying, wider);
        SDL_EndGPURenderPass(laying);
    }
    const bool adds = small && (!lays || level->has_after(true, options.fog_first)); // (else the smoothing has nothing of theirs to do)
    // (The density map is for all of the target; and what is drawn over this, if anything, has no pipelines for it.)
    const bool coarse = options.coarse_edges && foveated_ && !sharpening && (!level || !level->has_over() || (small && (apart || !level->has_sparks()))) && shown_w_ == w_ && shown_h_ == h_ && density && density(cmd);
    SDL_GPURenderPass* pass = sharpening ? begin({history_[next]}) : begin({target, history_[next]});
    if (!pass) fail("its pass");
    struct { float was_at[2][16], size[4], share[4], reach[4], motion[4], part[4], before[4], weights[12], up[4], movers[4], left[4], added[4], haze[4]; } u{};
    u.haze[0] = float(small_w) / float(in.w), u.haze[1] = float(small_h) / float(in.h), u.haze[2] = haze && !lays, u.haze[3] = shaded && !lays ? float(1 + contact_pixel()) : 0.0f; // (where smoke is laid on the frame first, the shade went on before it)
    if (small) u.added[0] = float(small_w) / float(small_w_), u.added[1] = float(small_h) / float(small_h_), u.added[2] = options.mixed, u.added[3] = options.depths == 2;
    std::memcpy(u.left, moved_before_, sizeof u.left);
    std::memcpy(u.movers, moved_size_, sizeof u.movers);
    const SDL_Rect at = part();
    const float where[4] = {float(at.x), float(at.y), float(at.x + at.w - 1), float(at.y + at.h - 1)}, filled[4] = {float(before_w_), float(before_h_), 1 / float(w_), 1 / float(h_)};
    std::memcpy(u.part, where, sizeof where);
    std::memcpy(u.before, filled, sizeof filled);
    const int places[9][3] = {{0, 0, 0}, {0, -1, 1}, {0, 1, 2}, {1, 0, 3}, {-1, 0, 4}, {-1, -1, 8}, {1, -1, 9}, {-1, 1, 10}, {1, 1, 11}}; // (temporal.frag's near, far, corners)
    float sum = 0;
    for (const auto& p : places) {
        const float x = float(p[0]) - jitter_[0], y = float(p[1]) - jitter_[1];
        sum += u.weights[p[2]] = std::exp(-options.fall * (x * x + y * y));
    }
    for (float& w : u.weights) w /= sum;
    for (int v = 0; v < 2; v++) {
        const int e = v < views.count ? v : 0;
        const gr::Mat4 m = between(views.view_proj[e], before_.view_proj[e], views.eye[e]);
        std::memcpy(u.was_at[v], &m, sizeof u.was_at[v]);
    }
    const float size[4] = {float(shown_w_), float(shown_h_), 1 / float(shown_w_), 1 / float(shown_h_)}, up[4] = {jitter_[0], jitter_[1], options.fall, options.up_near};
    std::memcpy(u.up, up, sizeof up);
    const float share[4] = {options.blend, options.fresh, valid_ ? 1.0f : 0.0f, srgb_ ? 1.0f : 0.0f}, reach[4] = {options.trusted, options.clamp, options.floor, options.sharp ? 1.0f : 0.0f};
    std::memcpy(u.size, size, sizeof size);
    std::memcpy(u.share, share, sizeof share);
    std::memcpy(u.reach, reach, sizeof reach);
    u.motion[0] = options.moving, u.motion[1] = 1 / std::max(options.speed, 1e-3f), u.motion[2] = options.wafts, u.motion[3] = options.keep;
    const int on = shaded && !lays;
    SDL_BindGPUGraphicsPipeline(pass, (sharpening ? history_alone_[on] : adds ? with_small_[on][coarse] : pipeline_[on][coarse])[!upscales() ? 0 : options.corners ? 2 : 1]);
    const bool with_small = adds && !sharpening;
    const SDL_GPUTextureSamplerBinding pictures[8] = {{lays ? laid_ : color_, point_}, {history_[last_], linear_}, {moved_[last_], point_}, {moved_[next], point_}, {with_small ? small_ : contact, linear_}, {small_depths_, point_}, {haze_, linear_}, {contact, linear_}};
    SDL_BindGPUFragmentSamplers(pass, 0, pictures, with_small ? 8 : 5);
    SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
    draw_lenses(cmd, pass, lenses);
    auto over = [&] {
        if (!level || (apart && !again)) return;
        const float sw = float(shown_w_), sh = float(shown_h_), fw = float(w_), fh = float(h_);
        const SDL_GPUViewport all{0, 0, sw, sh, 0, 1};
        SDL_SetGPUViewport(pass, &all);
        if (small && sharpening) { // (else it is added already)
            const float where[8] = {0, 0, float(small_w) / float(small_w_), float(small_h) / float(small_h_), 1 / sw, 1 / sh, srgb_ ? 1.0f : 0.0f, 0};
            const SDL_GPUTextureSamplerBinding drops{small_, linear_};
            SDL_BindGPUGraphicsPipeline(pass, small_add_);
            SDL_BindGPUFragmentSamplers(pass, 0, &drops, 1);
            SDL_PushGPUFragmentUniformData(cmd, 0, where, sizeof where);
            SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        }
        const LevelRenderer::Over on{target_, sharpening || again ? SDL_GPU_TEXTUREFORMAT_INVALID : kColor, srgb_, color_, point_, {float(at.x) / fw, float(at.y) / fh, float(at.w) / fw, float(at.h) / fh}, {1 / sw, 1 / sh, 0, 0}};
        if (small) level->draw_sparks(cmd, pass, views, on);
        else level->draw_over(cmd, pass, views, on);
    };
    if (!sharpening && !coarse) over();
    SDL_EndGPURenderPass(pass);
    if (apart && level->has_sparks()) {
        again = true;
        pass = begin({target});
        if (!pass) fail("the sparks' pass");
        over();
        SDL_EndGPURenderPass(pass);
    }
    if (sharpening) {
        pass = begin({target});
        if (!pass) fail("the sharpening's pass");
        const float params[4] = {std::min(options.sharpen, 1.0f), srgb_ ? 1.0f : 0.0f, float(shown_w_), float(shown_h_)};
        SDL_BindGPUGraphicsPipeline(pass, sharpen_);
        const SDL_GPUTextureSamplerBinding made{history_[next], point_};
        SDL_BindGPUFragmentSamplers(pass, 0, &made, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, params, sizeof params);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        over();
        SDL_EndGPURenderPass(pass);
    }
    last_ = next;
    before_ = views, before_w_ = shown_w_, before_h_ = shown_h_;
    valid_ = true;
    std::memcpy(moved_before_, moved_size_, sizeof moved_before_);
    moved_size_[0] = 0;
}

} // namespace iso
