#pragma once

// What a device can afford: every saving made for the Quest is a setting that starts at one of these, never a thing built in, so
// that a PC need not have it. `--quality quest` or `pc` (before the options it is to be changed by); else what this is built for.
// docs/RENDERER.md, "Quality".

#include <string_view>

namespace iso {

struct Quality {
    float particles; // the picture that water and the like are drawn into, of the size shown, a side; 1: right onto it
    float smoke;     // it is smaller still where smoke covers the view more times over than this (SmoothingOptions'); 0: never
    float least_smoke; // to so much a side, at the least
    float puffs;     // and so many of its puffs are drawn there, at the least, each the stronger (LevelRenderer::Thin); 1: all
    int anisotropy;  // of the surfaces' pictures; known as the viewer starts
    int lamps;       // that light a cell of the grid, the brightest there (Culling's)
    int lamp_map;    // a side of the lamps' shadow maps (ShadowOptions')
    int samples;     // of the frame's that a pixel shown is made of when it is enlarged: 5, or 9 with the corners (SmoothingOptions')
    bool lamp_turns; // lamps' shadows with something moving in them are drawn anew every other frame (ShadowOptions')
    bool coarse_edges; // enlarging, fewer pixels are worked out towards the view's edges, as foveation has it (SmoothingOptions')
    float smallest;  // a thing's radius, of how far off it is, under which it is not drawn (Culling's)
    bool movement;   // the pictures of what moved as large as the frame, else half, a side (Temporal's)
    float glow;      // how far out a flare's glow in a hand is drawn, of the ball it is; 1: to where nothing is left of it (LevelRenderer::glow_reach)
    bool operator==(const Quality&) const = default;
};

inline constexpr Quality kQuest{0.5f, 8.0f, 1.0f, 0.5f, 4, 48, 512, 5, true, false, 0.002f, false, 0.75f}, kPc{1, 0, 1, 1, 16, 128, 1024, 9, false, false, 0.0005f, true, 1};
#if defined(__ANDROID__)
inline constexpr Quality kHere = kQuest;
#else
inline constexpr Quality kHere = kPc;
#endif

} // namespace iso
