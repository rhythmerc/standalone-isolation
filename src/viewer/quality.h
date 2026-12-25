#pragma once

// What a device can afford: every saving made for the Quest is a setting that starts at one of these, never a thing built in, so
// that a PC need not have it. `--quality quest` or `pc` (before the options it is to be changed by); else what this is built for.
// docs/RENDERER.md, "Quality".

#include <string_view>

namespace iso {

struct Quality {
    float particles; // the picture that water and the like are drawn into, of the size shown, a side; 1: right onto it
    int anisotropy;  // of the surfaces' pictures; known as the viewer starts
    int lamps;       // that light a cell of the grid, the brightest there (Culling's)
    int lamp_map;    // a side of the lamps' shadow maps (ShadowOptions')
    int samples;     // of the frame's that a pixel shown is made of when it is enlarged: 5, or 9 with the corners (TemporalOptions')
    float smallest;  // a thing's radius, of how far off it is, under which it is not drawn (Culling's)
    bool movement;   // the pictures of what moved as large as the frame, else half, a side (Temporal's)
    bool operator==(const Quality&) const = default;
};

inline constexpr Quality kQuest{0.5f, 4, 48, 512, 5, 0.002f, false}, kPc{1, 16, 128, 1024, 9, 0.0005f, true};
#if defined(__ANDROID__)
inline constexpr Quality kHere = kQuest;
#else
inline constexpr Quality kHere = kPc;
#endif

} // namespace iso
