#pragma once

// The lamps' shadows: a map of depths for each spotlight that the game gives one, kept until something moves in its beam, and one of
// its own for the torch. What is drawn into them is LevelRenderer's. docs/RENDERER.md, "Shadows".

#include "render/gpu_context.h"
#include "render/math3d.h"

#include <cstdint>
#include <vector>

namespace iso {

namespace gr = gt3r::render;

// What a spotlight lights: from `near` to `far` along its way, and -1 to 1 of `across` and `up` a metre ahead (level.frag's Light).
struct Beam {
    gr::Vec3 at, across, up, along;
    float near = 0, far = 0;
    bool same(const Beam& other) const;
    bool touches(const gr::Vec3& center, float radius) const;
    bool mirrored() const; // (a picture in its beam may be turned over)
    gr::Mat4 matrix() const;  // the world to the map
    static constexpr float kNearest = 0.05f; // level.frag's, too
};

struct ShadowOptions {
    bool lamps = true, torch = true;
    int torch_side = 1024;  // of its map: 512, 1024 or 2048
    int lamp_side = 512;    // and of each lamp's
    int filter = 1;         // 0: as the map has it (its four nearest texels mixed), 1: softer
    int most = 4;           // maps drawn again a frame, the torch's aside
    bool by_turns = false;  // what only has something moving in its beam is drawn again every other frame, half of them in each
    bool operator==(const ShadowOptions&) const = default;
};

class ShadowMaps {
public:
    static constexpr Uint32 kLayers = 64; // bsp_torrens has 25 such lights, hab_airport 73, not all lit
    explicit ShadowMaps(gr::GpuContext& gpu);
    ~ShadowMaps();
    ShadowMaps(const ShadowMaps&) = delete;
    ShadowMaps& operator=(const ShadowMaps&) = delete;

    struct Lamp { uint64_t id; Beam beam; bool torch = false; float away = 0; bool seen = true; int map = 0; }; // map, once planned: 0 none, 1 and up its layer's number, -1 the torch's
    struct Map { Beam beam; int layer; }; // layer: -1 the torch's
    // Which lamps have a map this frame, the nearest first where there are more than fit, and which of those are to be drawn now:
    // what is new or has moved, or has something moving (`stirred`: balls) in its beam. A lamp without a map yet has none.
    const std::vector<Map>& plan(std::vector<Lamp>& lamps, const std::vector<std::array<float, 4>>& stirred, const ShadowOptions& options, bool all = false);
    // A pass over one map, cleared.
    SDL_GPURenderPass* begin(SDL_GPUCommandBuffer* cmd, const Map& map);

    SDL_GPUTexture* lamps() const { return lamps_; }
    SDL_GPUTexture* torch() const { return torch_; }
    SDL_GPUSampler* sampler() const { return sampler_; }
    static constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    static float side(int map, const ShadowOptions& options) { return map < 0 ? float(options.torch_side) : float(options.lamp_side); }

private:
    struct Slot { uint64_t id = 0; Beam beam; bool used = false, drawn = false, stale = true; uint64_t since = 0; bool stirred = false; uint64_t drawn_at = 0; };
    SDL_GPUTexture* make(Uint32 side, Uint32 layers);
    void clear(int first, int end);
    gr::GpuContext& gpu_;
    SDL_GPUTexture *lamps_ = nullptr, *torch_ = nullptr;
    int torch_side_ = 0, lamp_side_ = 0;
    SDL_GPUSampler* sampler_ = nullptr;
    std::vector<Slot> slots_{kLayers};
    std::vector<Map> now_;
    uint64_t frame_ = 0;
};

} // namespace iso
