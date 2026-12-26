#pragma once

// How light goes round a level, worked out by its makers: which patches of its surfaces each texel of a small lightmap sees,
// and how much of each. With the patches lit now, that gives the light they pass on. docs/formats/bounce.md.

#include "formats/level.h"

namespace iso {

// A part of a level that is lit by itself: its lightmap, and all that lights it. Every list has kSize entries; many are empty.
struct BounceSlice {
    static constexpr int kSide = 128, kSize = kSide * kSide, kSources = 32;
    static constexpr uint16_t kNone = 0xFFFF;
    struct Patch {                      // about half a meter of a surface
        std::array<float, 3> at{}, normal{}, color{}; // the color as the file has it, 0 to 1
        float size = 0;                 // 0: no patch
        uint16_t texel = kNone;         // where in the lightmap it lies: the light it gets from the others
    };
    struct Cluster { std::array<float, 3> at{}; uint32_t first = 0, count = 0; }; // the light of the patches members[first...], their sum

    // A placement that glows, on one of the patches it lies on: how much of the patch gives its light (0 to 4), and of its material
    // the color and the strength, which a placement's own may stand in for (Emits, formats/level.h).
    struct Glow { uint16_t patch = 0; int placement = -1; float much = 0, strength = 0; std::array<float, 3> color{}; };

    std::vector<Patch> patches;
    std::vector<Glow> glows;            // by placement
    std::vector<Cluster> clusters;      // what receivers see
    std::vector<uint16_t> members;      // patches
    std::vector<std::array<float, 3>> receivers;
    std::vector<uint16_t> receiver_of;  // by texel, x + kSide * y; kNone: nothing is there
    std::vector<uint16_t> sources;      // kSources clusters a receiver
    std::vector<float> weights;         // and how much of each it gets
    std::vector<uint16_t> probes;       // texels that lie on no surface: receivers in the open, one a cell of 2 m, that see all around. What moves is lit by the 8 about it
};
struct Bounce {
    struct Place { int slice = -1; float scale[2] = {}, offset[2] = {}; }; // texels = Mesh::lightmap * scale + offset
    std::vector<BounceSlice> slices;
    std::vector<Place> of;              // by placement; slice -1: it is in no lightmap
};

// Empty where the level has none.
Bounce load_bounce(const std::filesystem::path& folder, const Level& level);

} // namespace iso
