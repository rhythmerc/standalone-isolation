#pragma once

// The engine's temporal antialiasing and upscaling (its render/temporal.h; docs/RENDERER.md, "Temporal antialiasing") with what of a level is not simply
// drawn into the frame: smoke, fog and beams of light, sparks, water. They have small pictures of their own, which go onto the frame before it is
// smoothed over time, or onto what is shown in the engine's own pass (shaders/temporal_added.glsl) or one after it.

#include "render/level_renderer.h"
#include "render/temporal.h"

namespace iso {

struct SmoothingOptions : gr::TemporalOptions {
    SmoothingOptions() { laid_goes = false; } // (only smoke, fog and beams go into the frame before it is smoothed; sparks are drawn after it)
    float smoke = 0;      // that picture is made smaller, to `least_smoke` a side at most, where smoke covers the view more times over than this; 0: never
    float particles = 1;  // water and the like (LevelRenderer::draw_over): their picture's size, of what is shown, a side; 1: right onto it
    float least_smoke = 0.6f;
    // Where smoke and fog find what is behind them, the same picture each way. 0: in the frame, before all else (as it was). 1: there, but only where a card's own picture shows
    // something. 2: as 1, in a picture of the depths alone that is as small as theirs, made first; what lays theirs over the frame reads it too.
    // 3: in the depths their own pass was given to test them by, which it has at hand (depth_input.h); as 1 where that cannot be.
    int depths = 1;
    bool fog_first = true; // fog and beams of light go into the frame before it is smoothed over time, in a picture of their own; else onto what that made, with the smoke: where they end at a thing there were steps
    // Smoke, too, and then fog and beams the same way: kept as light in one picture, and laid onto the frame's samples in a pass of its own, as large as the frame is drawn; so what smooths has none of it to do. Flames, water
    // and what a hand holds stay after it. (Not when it is sharpened by RCAS, nor with `depths` 3.)
    bool smoke_first = true;
    // Where sparks and drops go (LevelRenderer::draw_sparks). 0: onto what is shown in the pass that makes it, 1: in a pass of their own after it, 2: into the smoke's small picture. The Quest's driver draws
    // the pass that makes what is shown straight into memory, but in tiles, each copied out after it, once anything is drawn over it: 1.3 ms, however few the sparks.
    int sparks = 1;
    bool mixed = true;    // and mixed with it as light, as in the game; else as the display has both
};

class Smoothing : public gr::Temporal {
public:
    // As the engine's.
    Smoothing(gr::GpuContext& gpu, SDL_GPUTextureFormat target, bool srgb, int views, int width, int height, bool whole_movement = false, bool foveated = false);
    ~Smoothing();
    void make_ready(LevelRenderer& level, const SmoothingOptions& options); // what resolve would else make with the first smoke or spark there is
    // What moved by itself since the last frame, if anything did, and where that is.
    void movers(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Views& views);
    // `level`: what of it is drawn over that (LevelRenderer::draw_over).
    void resolve(SDL_GPUCommandBuffer* cmd, const Views& views, SDL_GPUTexture* target, const SmoothingOptions& options, LevelRenderer* level = nullptr);
    // As the engine's `lenses`, for what that is made of (the smoke's small picture): a little more, as it looks at what is beside a pixel.
    Lenses::Numbers wider;
    bool everywhere = false; // all of the view is taken to move whenever something does, to compare with

private:
    void make_small(float share);
    SDL_GPURenderPass* begin(SDL_GPUCommandBuffer* cmd, const SDL_GPUColorTargetInfo* colors, Uint32 count, const SDL_GPUDepthStencilTargetInfo* depth = nullptr) const;

    gr::GpuContext& gpu_;
    SDL_GPUTextureFormat target_;
    bool srgb_;
    int views_, w_, h_;
    SDL_GPUSampler *point_ = nullptr, *linear_ = nullptr;
    // Particles drawn smaller: their picture, made when it is first wanted, what fills its depths, and what adds it to a sharpened target.
    SDL_GPUTexture *small_ = nullptr, *small_depth_ = nullptr, *small_depths_ = nullptr, *haze_ = nullptr, *laid_ = nullptr; // haze_: fog and beams alone; laid_: the frame with smoke and fog on it (smoke_first); small_depths_: the frame's depths to read (`depths` 2)
    SDL_GPUGraphicsPipeline *small_fill_ = nullptr, *small_lay_ = nullptr, *small_depths_fill_ = nullptr; // (small_lay_: small_fill_, for depths that are read after it)
    SDL_GPUGraphicsPipeline *small_add_ = nullptr, *lay_ = nullptr;
    int small_w_ = 0, small_h_ = 0;
};

} // namespace iso
