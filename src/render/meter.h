#pragma once

// How bright the frame is, for the exposure (render/grade.h): a small picture of it, read by the processor some frames later.

#include "render/level_renderer.h"

namespace iso {

class Meter {
public:
    explicit Meter(gr::GpuContext& gpu);
    ~Meter();
    Meter(const Meter&) = delete;
    Meter& operator=(const Meter&) = delete;
    // After the frame's pass: `color`, w x h, of which `part` was drawn, seen through `view_proj`; its light was times `exposure`.
    void look(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* color, int w, int h, const SDL_Rect& part, const gr::Mat4& view_proj, float exposure);
    // What the frame kFrames ago had, once: its brightness as light, mean_of() it. False: none yet.
    bool read(float& mean);
    void restart() { looked_ = 0; } // (what was looked at is of no use any more)

private:
    static constexpr int kSide = 64, kFrames = 4; // (the GPU is never so far behind)
    gr::GpuContext& gpu_;
    SDL_GPUTexture* small_ = nullptr;
    SDL_GPUSampler* point_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SDL_GPUTransferBuffer* down_[kFrames] = {};
    float exposure_[kFrames] = {};
    unsigned looked_ = 0;
    std::vector<float> seen_;
};

} // namespace iso
