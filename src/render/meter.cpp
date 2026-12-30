#include "render/meter.h"

#include "render/grade.h"
#include "render/shaders/spirv/meter_frag.h"
#include "render/shaders/generated/temporal_vert.h"

#include <stdexcept>
#include <string>

namespace iso {

namespace {
[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string("the exposure: ") + what + ": " + SDL_GetError()); }
}

Meter::Meter(gr::GpuContext& gpu) : gpu_(gpu) {
    SDL_GPUDevice* device = gpu.device();
    const SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, kSide, kSide, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
    if (!(small_ = SDL_CreateGPUTexture(device, &ti))) fail("its picture");
    SDL_GPUSamplerCreateInfo si{};
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    if (!(point_ = SDL_CreateGPUSampler(device, &si))) fail("a sampler");
    const SDL_GPUTransferBufferCreateInfo di{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, kSide * kSide * 4, 0};
    for (auto& d : down_) if (!(d = SDL_CreateGPUTransferBuffer(device, &di))) fail("a buffer");
    SDL_GPUShader* const vs = gpu.create_shader({gr::shaders::temporal_vert_spv, sizeof gr::shaders::temporal_vert_spv, "", "", "", ""}, true, 0, 0);
    SDL_GPUShader* const fs = gpu.create_shader({shaders::meter_frag_spv, sizeof shaders::meter_frag_spv, "", "", "", ""}, false, 1, 1);
    if (!vs || !fs) fail("a shader");
    SDL_GPUColorTargetDescription target{};
    target.format = ti.format;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs, info.fragment_shader = fs, info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &target, info.target_info.num_color_targets = 1;
    pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &info);
    SDL_ReleaseGPUShader(device, vs), SDL_ReleaseGPUShader(device, fs);
    if (!pipeline_) fail("a pipeline");
}

Meter::~Meter() {
    SDL_GPUDevice* device = gpu_.device();
    SDL_ReleaseGPUTexture(device, small_);
    SDL_ReleaseGPUSampler(device, point_);
    SDL_ReleaseGPUGraphicsPipeline(device, pipeline_);
    for (auto* d : down_) SDL_ReleaseGPUTransferBuffer(device, d);
}

void Meter::look(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* color, int w, int h, const SDL_Rect& part, const gr::Mat4& view_proj, float exposure) {
    // The game's picture is some 75 degrees across, the headset's far more: only so much of its middle is asked, that what is
    // at the edge of sight does not count for more than it does in the game. In clip space, straight ahead is where the eye's own is.
    const auto length = [&](int row) { return std::sqrt(view_proj.at(row, 0) * view_proj.at(row, 0) + view_proj.at(row, 1) * view_proj.at(row, 1) + view_proj.at(row, 2) * view_proj.at(row, 2)); };
    const auto along = [&](int a, int b) { return view_proj.at(a, 0) * view_proj.at(b, 0) + view_proj.at(a, 1) * view_proj.at(b, 1) + view_proj.at(a, 2) * view_proj.at(b, 2); };
    float from[2], size[2];
    const float reach[2] = {0.77f, 0.6f};
    for (int k = 0; k < 2; k++) {
        const float middle = along(k, 3), scale = std::sqrt(std::max(length(k) * length(k) - middle * middle, 0.0f)); // (row 3 is the way ahead, one long)
        const float a = std::max(middle - scale * reach[k], -1.0f), b = std::min(middle + scale * reach[k], 1.0f);
        from[k] = k ? 0.5f - b / 2 : 0.5f + a / 2, size[k] = std::max(b - a, 0.0f) / 2; // (up is down in the picture)
    }
    const float where[4] = {(float(part.x) + from[0] * float(part.w)) / float(w), (float(part.y) + from[1] * float(part.h)) / float(h), size[0] * float(part.w) / float(w), size[1] * float(part.h) / float(h)};
    SDL_GPUColorTargetInfo to{};
    to.texture = small_, to.load_op = SDL_GPU_LOADOP_DONT_CARE, to.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(cmd, &to, 1, nullptr);
    if (!pass) fail("its pass");
    const SDL_GPUTextureSamplerBinding frame{color, point_};
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_BindGPUFragmentSamplers(pass, 0, &frame, 1);
    SDL_PushGPUFragmentUniformData(cmd, 0, where, sizeof where);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    const unsigned at = looked_++ % kFrames;
    exposure_[at] = exposure;
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion of{};
    of.texture = small_, of.w = of.h = kSide, of.d = 1;
    SDL_GPUTextureTransferInfo into{};
    into.transfer_buffer = down_[at];
    SDL_DownloadFromGPUTexture(copy, &of, &into);
    SDL_EndGPUCopyPass(copy);
}

bool Meter::read(float& mean) {
    if (looked_ < unsigned(kFrames)) return false;
    const unsigned at = looked_ % kFrames; // the oldest, the next to be written
    if (exposure_[at] <= 0) return false;
    const auto* px = static_cast<const float*>(SDL_MapGPUTransferBuffer(gpu_.device(), down_[at], false));
    if (!px) return false;
    seen_.assign(px, px + kSide * kSide);
    SDL_UnmapGPUTransferBuffer(gpu_.device(), down_[at]);
    for (float& s : seen_) s = Grade::light_of(s) / exposure_[at];
    exposure_[at] = 0;
    mean = Exposure::mean_of(seen_);
    return true;
}

} // namespace iso
