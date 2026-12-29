// Names in the air over things, as the dev room has them (viewer/labels.h, docs/DEV_ROOM.md): drawn over the finished frame, sharp, and hidden by what is before them.
#include "render/level_renderer.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace iso {

void LevelRenderer::set_labels(const Labels& to) {
    SDL_GPUDevice* const device = gpu_.device();
    if (label_names_) SDL_ReleaseGPUTexture(device, label_names_), label_names_ = nullptr;
    if (label_sampler_) SDL_ReleaseGPUSampler(device, label_sampler_), label_sampler_ = nullptr;
    labels_ = to.each;
    if (labels_.size() > kMostLabels) labels_.resize(kMostLabels);
    label_rows_ = to.rows;
    if (labels_.empty()) return;
    const auto fail = [](const char* what) { throw std::runtime_error(std::string("the labels: ") + what + ": " + SDL_GetError()); };
    const Uint32 bytes = Uint32(to.wide * to.high * 4);
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D, info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET; // (a target: for its smaller sizes)
    info.width = Uint32(to.wide), info.height = Uint32(to.high), info.layer_count_or_depth = 1, info.num_levels = 4;
    SDL_GPUSamplerCreateInfo how{};
    how.min_filter = how.mag_filter = SDL_GPU_FILTER_LINEAR, how.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR, how.max_lod = 3;
    how.address_mode_u = how.address_mode_v = how.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    if (!(label_names_ = SDL_CreateGPUTexture(device, &info)) || !(label_sampler_ = SDL_CreateGPUSampler(device, &how))) fail("their picture");
    const SDL_GPUTransferBufferCreateInfo by{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0};
    SDL_GPUTransferBuffer* const from = SDL_CreateGPUTransferBuffer(device, &by);
    void* const mapped = from ? SDL_MapGPUTransferBuffer(device, from, false) : nullptr;
    if (!mapped) fail("their upload");
    std::memcpy(mapped, to.rgba.data(), bytes);
    SDL_UnmapGPUTransferBuffer(device, from);
    SDL_GPUCommandBuffer* const cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd) fail("their upload");
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTextureTransferInfo part{from, 0, info.width, info.height};
    SDL_GPUTextureRegion all{};
    all.texture = label_names_, all.w = info.width, all.h = info.height, all.d = 1;
    SDL_UploadToGPUTexture(copy, &part, &all, false);
    SDL_EndGPUCopyPass(copy);
    SDL_GenerateMipmapsForGPUTexture(cmd, label_names_);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, from);
}

void LevelRenderer::draw_labels(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, int over, SDL_GPUTextureFormat color, SDL_GPUTextureFormat second, const SDL_GPUTextureSamplerBinding& frame) {
    if (!has_labels()) return;
    make_mark_pipeline(Mark::Labels, over, color, second, views.count);
    SDL_BindGPUGraphicsPipeline(pass, mark_pipelines_[size_t(Mark::Labels)][over]);
    const SDL_GPUTextureSamplerBinding both[2] = {frame, {label_names_, label_sampler_}};
    SDL_BindGPUFragmentSamplers(pass, 0, both, 2);
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    const gr::Vec3 eye = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    struct { float eye[4], at[kMostLabels][4], size[kMostLabels][4]; } all{{eye.x, eye.y, eye.z, float(label_rows_)}, {}, {}};
    static_assert(sizeof all <= 4096); // (as much as a push may be)
    for (size_t i = 0; i < labels_.size(); i++) {
        const Label& l = labels_[i];
        const float at[4] = {l.at.x, l.at.y, l.at.z, labels}, size[4] = {l.wide / 2, l.high / 2, l.share, l.far};
        std::copy_n(at, 4, all.at[i]), std::copy_n(size, 4, all.size[i]);
    }
    const float look[4] = {1, look_.srgb_target ? 1.0f : 0.0f, 0, 0};
    SDL_PushGPUVertexUniformData(cmd, 0, matrices, sizeof matrices), SDL_PushGPUVertexUniformData(cmd, 1, &all, sizeof all), SDL_PushGPUFragmentUniformData(cmd, 0, look, sizeof look);
    SDL_DrawGPUPrimitives(pass, 6 * Uint32(labels_.size()), 1, 0, 0);
}

} // namespace iso
