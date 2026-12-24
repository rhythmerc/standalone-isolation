#pragma once

// Draws a level: its solid, cut-out and blended surfaces, instanced, lit by its lights through a grid of cells over the
// world that is made once (the lights stand still) and serves both eyes. docs/RENDERER.md.

#include "formats/lights.h"
#include "render/gpu_context.h"
#include "render/math3d.h"
#include "render/occlusion.h"

namespace iso {

namespace gr = gt3r::render;

struct Views {
    gr::Mat4 view_proj[2]; // the game's world -> clip
    gr::Vec3 eye[2];
    int count = 1;
};

struct Look { float exposure = 3, ambient = 0.02f; bool srgb_target = false, albedo = false, depth_in_alpha = false; float bias = 0; }; // (the last two: temporal.h's)

struct Culling { bool occlusion = true, lods = true, faces = true; float lod_scale = 1; };

struct DrawStats { size_t batches = 0, instances = 0, triangles = 0; double cull_ms = 0; };

class LevelRenderer {
public:
    // Reads and uploads the level; throws what it cannot read. `samples`, `views`: the passes it will draw in.
    LevelRenderer(gr::GpuContext& gpu, const std::filesystem::path& level_folder, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated = false);
    ~LevelRenderer();
    LevelRenderer(const LevelRenderer&) = delete;
    LevelRenderer& operator=(const LevelRenderer&) = delete;

    // Before the pass: what the views see, its instances uploaded.
    void prepare(SDL_GPUCommandBuffer* cmd, const Views& views);
    // In a pass of `views` with reversed depth cleared to 0.
    DrawStats draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Look& look);
    // Another number of samples for the passes from here on (none being drawn): the pipelines made again.
    void set_samples(SDL_GPUSampleCount samples);
    std::string summary() const { return summary_; }
    Culling culling;

private:
    enum Kind { Solid, Cutout, Blended, Kinds };
    struct Instance { float rows[12], vertex_scale[4], diffuse_scale[4], atlas[4]; };
    struct Part { Instance instance; gr::Vec3 center, half[3]; float radius, from, to; int group, cell; }; // drawn from .. to metres from its LOD group (-1: always)
    struct Geometry { Uint32 first_index = 0, index_count = 0; Sint32 vertex = 0; gr::Vec3 center, half; float radius = 0; bool ready = false; };
    struct Surface { float tint[4], shine[4], numbers[4], emission[4], glass[4]; Uint32 flags[4]; SDL_GPUTexture* textures[4]; Kind kind; bool two_sided; }; // (the shader's Material first)
    struct Batch { int geometry, surface; size_t first, count; };              // of parts_
    struct Drawn { int geometry, surface; Uint32 first, count; float nearest; }; // of the instances uploaded

    void make_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated);
    void make_grid(const std::vector<Light>& lights, gr::Vec3 low, gr::Vec3 high);
    SDL_GPUTexture* texture(gr::Uploader& up, const TexturePack& pack, const Texture& t);

    gr::GpuContext& gpu_;
    struct { SDL_GPUTextureFormat color, depth; int views; bool foveated; } made_{}; // what the pipelines are for
    SDL_GPUGraphicsPipeline* pipelines_[Kinds][2] = {}; // both faces, the front alone
    SDL_GPUBuffer *vertices_ = nullptr, *indices_ = nullptr, *instances_ = nullptr;
    SDL_GPUBuffer *lights_ = nullptr, *cells_ = nullptr, *lists_ = nullptr;
    SDL_GPUTransferBuffer* staging_ = nullptr;
    SDL_GPUTexture* flat_ = nullptr;
    std::vector<SDL_GPUTexture*> textures_;
    std::vector<Geometry> geometry_;
    std::vector<Surface> surfaces_;
    std::vector<Part> parts_;
    std::vector<Batch> batches_;
    std::vector<Drawn> drawn_;
    std::vector<gr::Vec3> groups_;
    std::vector<float> away_; // the groups' distance this frame
    Occluders occluders_;
    struct Cell { gr::Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f}; };
    std::vector<Cell> part_cells_; // boxes around the parts near one another (Part::cell; -1: a large one, alone)
    std::vector<char> cell_seen_;
    std::array<OcclusionView, 2> occlusion_;
    double cull_ms_ = 0;
    size_t blocks_ = 0; // textures the GPU reads in the game's own blocks
    float grid_[4] = {};
    Sint32 grid_size_[4] = {};
    std::string summary_;
};

} // namespace iso
