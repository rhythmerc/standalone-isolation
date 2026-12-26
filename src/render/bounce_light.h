#pragma once

// Light that goes round a level (formats/bounce.h), worked out on the GPU a part of the level at a time: the patches lit, their
// clusters' means, and what reaches each texel of its lightmaps, all in one picture. docs/RENDERER.md "Light that goes round".

#include "formats/bounce.h"
#include "render/gpu_context.h"
#include "render/math3d.h"

#include <cmath>
#include <unordered_map>

namespace iso {

namespace gr = gt3r::render;

class BounceLight {
public:
    static constexpr float kOnSurfaces = 2.574f; // times what is in light(): how surfaces take it, as the game keeps it (it takes 1 / 2.574 of that for the patches)
    static constexpr int kAcross = 4, kSide = BounceSlice::kSide * kAcross, kHigh = kSide + 64; // slices beside one another; the picture's size, with the things' rows below

    BounceLight(gr::GpuContext& gpu, const Bounce& bounce); // of a level that has some
    ~BounceLight();
    BounceLight(const BounceLight&) = delete;
    BounceLight& operator=(const BounceLight&) = delete;

    // From a mesh's lightmap coordinates to the picture's, 0 to 1: scale, offset. Below 0: it is in none.
    static std::array<float, 4> place(const Bounce::Place& of);

    // The same for a thing that is in no lightmap: a texel of its own, by what is around it. For good, or (follow) while it moves
    // about, by a name of its own; forget what was not followed since the last time.
    std::array<float, 4> thing(gr::Vec3 at);
    std::array<float, 4> follow(uint64_t name, gr::Vec3 at, bool passing, float share = 1); // share: how much of it gets there
    void forget();
    // Whether a point can be looked around at all: one that is no number, or beyond any level, has no cell (the search among the cells about it would never end).
    static bool somewhere(gr::Vec3 at) { return std::abs(at.x) < 1e5f && std::abs(at.y) < 1e5f && std::abs(at.z) < 1e5f; }

    struct Lights { SDL_GPUBuffer *records, *cells, *lists; const float* grid; const Sint32* size; }; // level.frag's
    // How much of its light each placement that glows gives now (how it glows: its tint, `bounce`, flags). Only what changed costs something.
    template <class Of> void glow(SDL_GPUCommandBuffer* cmd, Of of) {
        bool changed = false;
        for (size_t i = 0; i < objects_.size(); i++) {
            const Emits e = of(objects_[i].placement);
            const float much = e.flags & Emits::Known && !(e.flags & Emits::Off) ? e.bounce : 0;
            Object now{objects_[i].placement, {e.tint[0] * much, e.tint[1] * much, e.tint[2] * much}, e.flags & (Emits::Recolored | Emits::Absolute)};
            if (now.tint != objects_[i].tint || now.flags != objects_[i].flags) objects_[i] = now, changed = true;
        }
        if (changed) send_glows(cmd);
    }
    // The next part, `parts` of them for all; the first time all of it, a few times over.
    void update(SDL_GPUCommandBuffer* cmd, const Lights& lights, int parts);

    SDL_GPUTexture* light() const { return light_; }
    SDL_GPUTexture* way() const { return way_; }
    std::string summary() const;

private:
    void send_glows(SDL_GPUCommandBuffer* cmd);
    void run(SDL_GPUCommandBuffer* cmd, const Lights& lights, int part, int parts, bool fresh);
    gr::GpuContext& gpu_;
    SDL_GPUTexture *light_ = nullptr, *way_ = nullptr;
    SDL_GPUBuffer *patches_ = nullptr, *given_ = nullptr, *clusters_ = nullptr, *members_ = nullptr, *sources_ = nullptr, *texels_ = nullptr, *seen_ = nullptr, *bases_ = nullptr;
    static constexpr Uint32 kMoving = 4096, kThings = kSide * (kHigh - kSide); // of the things, the first are those that move
    using Around = std::array<Uint32, 16>;
    Around look_around(gr::Vec3 at, float share = 1) const;
    bool probes_around(gr::Vec3 at, float share, Around& out) const;
    struct Near { gr::Vec3 at, normal; Uint32 texel; };
    static constexpr float kNear = 2.5f;
    std::unordered_map<uint64_t, std::vector<Near>> near_; // by cell of kNear
    struct Probe { gr::Vec3 at; Uint32 texel; int slice; };
    static constexpr float kApart = 2;                        // about how far they are from each other
    std::unordered_map<uint64_t, std::vector<Probe>> probes_; // by cell of kApart
    struct Follower { Uint32 slot; gr::Vec3 at; bool passing, seen; };
    std::unordered_map<uint64_t, Follower> followers_;
    std::vector<Uint32> free_;
    std::vector<Around> moving_, still_; // the things' records; still_ are sent once
    size_t sent_ = 0;                    // of still_
    bool moved_ = false;
    SDL_GPUBuffer *around_ = nullptr, *reached_ = nullptr;
    SDL_GPUTransferBuffer* around_staging_ = nullptr;
    void send_things(SDL_GPUCommandBuffer* cmd);
    struct Object { int placement; std::array<float, 3> tint; uint32_t flags; };
    struct Glow { Uint32 patch, object; float much, strength; std::array<float, 3> color; }; // patch: of glows_
    std::vector<Object> objects_;
    std::vector<Glow> glowing_;
    std::vector<std::array<float, 4>> given_off_;
    SDL_GPUBuffer* glows_ = nullptr;
    SDL_GPUTransferBuffer* glow_staging_ = nullptr;
    SDL_GPUComputePipeline* steps_[4] = {};
    Uint32 counts_[3] = {}; // patches, clusters, texels
    int next_ = 0;
    bool fresh_ = true;
};

} // namespace iso
