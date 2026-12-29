#pragma once

// Temporal antialiasing after open-ac's (MIT; docs/RENDERER.md, Temporal antialiasing): each frame is drawn a part of a
// pixel off the last and blended into the frames before it. Where a pixel of what stands still was comes from its
// depth, which the frame has in its alpha, and of what moves from a picture of that alone (movers()); the history has its depth too, and is trusted far where it is the same surface.

#include "render/level_renderer.h"

#include <functional>

namespace iso {

struct TemporalOptions {
    float blend = 0.1f;   // the new frame's share where the history is the same surface
    float moving = 0.2f;  // and there, moving `speed` pixels a frame or more: each look at a moved history blurs it a little
    float speed = 2;
    float keep = 1;       // how much of the trust below stays then (0..1)
    float fresh = 0.4f;   // and where it is not
    float clamp = 1.25f;  // how far from the new frame's colors the history may be, standard deviations: elsewhere
    float trusted = 4;    // and on the same surface
    float floor = 0.1f;  // and there this much more, of the display's range: a glint this frame missed is kept
    float spread = -1;    // the jitter's reach, of a pixel (below 0: half of one with MSAA, else all of it)
    // How fast a sample's weight falls with its distance from the pixel's middle: higher is sharper. Lower
    // is steadier: an edge steps less from pixel to pixel as the head moves. 12 was chosen in the headset, with no RCAS.
    float fall = 12;
    float up_near = 4;    // enlarging: the new frame counts for less the farther its nearest sample is (as `fall`, the frame's pixels)
    float sharpen = 0;    // what is shown (not the history), after AMD's RCAS: its strength, 0..1
    float bias = 0;   // the pictures' mip level
    float smoke = 0;      // that picture is made smaller, to `least_smoke` a side at most, where smoke covers the view more times over than this; 0: never
    float particles = 1;  // water and the like (LevelRenderer::draw_over): their picture's size, of what is shown, a side; 1: right onto it
    float least_smoke = 0.6f;
    bool coarse_edges = false; // resolve() shades fewer pixels towards the view's edges, as the frame's pass does (`density`)
    // Where smoke and fog find what is behind them, the same picture each way. 0: in the frame, before all else (as it was). 1: there, but only where a card's own picture shows
    // something. 2: as 1, in a picture of the depths alone that is as small as theirs, made first; what lays theirs over the frame reads it too.
    // 3: in the depths their own pass was given to test them by, which it has at hand (depth_input.h); as 1 where that cannot be.
    int depths = 1;
    bool fog_first = true; // fog and beams of light go into the frame before it is smoothed over time, in a picture of their own; else onto what that made, with the smoke: where they end at a thing there were steps
    // Smoke, too, and then fog and beams the same way: kept as light in one picture, and laid onto the frame's samples in a pass of its own, as large as the frame is drawn; so what smooths has none of it to do. Flames, water
    // and what a hand holds stay after it. (Not when it is sharpened by RCAS, nor with `depths` 3.)
    bool smoke_first = true;
    float wafts = 2.35f; // where there is smoke: before the point, how many times `blend` the new frame counts; after it, how much of the trust in the same surface stays (none: smoke showed the frame's own pixels; all: jets of steam were a blur)
    // Where sparks and drops go (LevelRenderer::draw_sparks). 0: onto what is shown in the pass that makes it, 1: in a pass of their own after it, 2: into the smoke's small picture. The Quest's driver draws
    // the pass that makes what is shown straight into memory, but in tiles, each copied out after it, once anything is drawn over it: 1.3 ms, however few the sparks.
    int sparks = 1;
    bool mixed = true;    // and mixed with it as light, as in the game; else as the display has both
    bool corners = false; // enlarging: nine of the frame's samples for each pixel, not five
    // Contact shade: the dark where things stand on or close to others, from the frame's depths (contact.frag). How strong, 0: none, and no pass for it; and how far it reaches, metres.
    float contact = 0, contact_reach = 0.12f;
    bool sharp = true;    // the history read with a Catmull-Rom filter, else bilinear
};

class Temporal {
public:
    static constexpr SDL_GPUTextureFormat kColor = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT; // linear color; the depth in alpha
    // `target`: the format resolve() writes, `srgb`: it encodes sRGB itself. `views`: 2 for both eyes in a pass.
    Temporal(gr::GpuContext& gpu, SDL_GPUTextureFormat target, bool srgb, int views, int width, int height, bool whole_movement = false, bool foveated = false, bool contact = false); // (whole_movement: else the pictures of what moved are half as large, a side; contact: TemporalOptions::contact may be asked for)
    ~Temporal();
    Temporal(const Temporal&) = delete;
    Temporal& operator=(const Temporal&) = delete;

    SDL_GPUTexture* color() const { return color_; } // the frame is drawn into this (a layer a view), Look::depth_in_alpha
    // The part of the pictures drawn from here on, `width` x `height`, the history carried over: with dynamic resolution
    // nothing is made again. In color() it is in the middle (part()), so that a density map made for all of it stays about
    // where the eyes look; in the target and the history at the top left. `shown_w` x `shown_h`: what the target and the history
    // hold then (0: as much as is drawn): larger, and the frames of some time fill it between them (temporal upscaling).
    void set_part(int width, int height, int shown_w = 0, int shown_h = 0);
    bool upscales() const { return shown_w_ != part_w_ || shown_h_ != part_h_; }
    int shown_width() const { return shown_w_; }
    int shown_height() const { return shown_h_; }
    // The pictures' mip level for what is shown: finer than the frame's own when it is enlarged.
    float bias(const TemporalOptions& options) const;
    SDL_Rect part() const { return {(w_ - part_w_) / 4 * 2, (h_ - part_h_) / 4 * 2, part_w_, part_h_}; }
    Views jittered(const Views& views, const TemporalOptions& options);
    // color() blended into the history (or, after restart(), taken as it is) and written to `target`. `views`: the frame's, without the jitter.
    // `level`: what of it is drawn over that (LevelRenderer::draw_over).
    void make_ready(LevelRenderer& level, const TemporalOptions& options); // what resolve would else make with the first smoke or spark there is
    void resolve(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* target, const TemporalOptions& options, LevelRenderer* level = nullptr);
    // Has the next pass shaded by a density map for all of resolve()'s target (Session::use_foveation), if it can: set after the constructor was told `foveated`.
    std::function<bool(SDL_GPUCommandBuffer*)> density;
    // After the frame's pass, before the two below: what moved by itself since the last frame, drawn small. (Else: nothing did.)
    void movers(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Views& views);
    // Space warp's pictures (the engine's Session::SpaceWarpTargets) from color()'s depths, before resolve(): each texel's
    // movement since the last frame, of what is nearest in and around it, and its depth. No geometry is drawn again.
    void motion(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* motion, SDL_GPUTexture* depth, SDL_GPUTextureFormat motion_format, SDL_GPUTextureFormat depth_format, int width, int height);
    // Clip space of `now` -> of `last`, for what stands still (from the eye of `now`).
    static gr::Mat4 between(const gr::Mat4& now, const gr::Mat4& last, const gr::Vec3& eye);
    // What of the view the lenses show: only so much is worked out in resolve(), the rest is black. `lenses` for what is shown, `wider` for what that is made of
    // (the smoke's small picture), a little more, as it looks at what is beside a pixel. (Not with RCAS, which has a pass of its own.)
    Lenses::Numbers lenses, wider;
    void restart() { valid_ = false; } // the history is of no use any more

private:
    gr::GpuContext& gpu_;
    SDL_GPUTextureFormat target_;
    bool srgb_;
    bool foveated_ = false, contacts_ = false;
    int views_, w_, h_, last_ = 0, moved_by_ = 2;
    int part_w_, part_h_, shown_w_, shown_h_, before_w_, before_h_; // drawn, shown, and shown by the last frame
    SDL_GPUGraphicsPipeline *pipeline_[2][2][3] = {}, *history_alone_[2][3] = {}; // (the first by whether they lay the contact shade on, then by whether a density map is used; as large as drawn; enlarged; enlarged of nine samples)
    SDL_GPUGraphicsPipeline *sharpen_ = nullptr, *motion_ = nullptr;
    SDL_GPUSampler *point_ = nullptr, *linear_ = nullptr;
    SDL_GPUTexture *color_ = nullptr, *history_[2] = {};
    SDL_GPUTexture *moved_[2] = {}, *moved_depth_ = nullptr;
    // Particles drawn smaller: their picture, made when it is first wanted, what fills its depths, and what adds it to a sharpened target.
    SDL_GPUTexture *small_ = nullptr, *small_depth_ = nullptr, *small_depths_ = nullptr, *haze_ = nullptr, *laid_ = nullptr; // laid_: the frame with smoke and fog on it (smoke_first). // haze_: fog and beams alone; (the last: the frame's depths to read, TemporalOptions::small_depths)
    SDL_GPUGraphicsPipeline *small_depths_fill_ = nullptr, *small_lay_ = nullptr; // (small_lay_: small_fill_, for depths that are read after it)
    SDL_GPUGraphicsPipeline *small_fill_ = nullptr, *small_add_ = nullptr, *lay_ = nullptr, *with_small_[2][2][3] = {}; // (as pipeline_, adding it)
    int small_w_ = 0, small_h_ = 0;
    // The contact shade's picture, half as large as the frame a side: made when it is first wanted.
    SDL_GPUTexture* contact_ = nullptr;
    SDL_GPUGraphicsPipeline* contact_pipeline_ = nullptr;
    void make_contact();
    unsigned contact_pixel() const { return (step_ >> 1 & 1) | ((step_ ^ step_ >> 3) & 1) << 1; } // of the four that a texel of it stands for, the one looked at in this frame
    void shade_contact(SDL_GPUCommandBuffer* cmd, const Views& views, const TemporalOptions& options);
    void make_small(float share);
    float moved_size_[4] = {}; // of the part drawn, and one over all; 0: nothing moved
    float moved_before_[4] = {}; // and the last frame's
    Views before_;
    bool valid_ = false;
    float jitter_[2] = {}; // pixels
    unsigned step_ = 0;
};

} // namespace iso
