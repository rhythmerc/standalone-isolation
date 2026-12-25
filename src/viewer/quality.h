#pragma once

// What a device can afford: every saving made for the Quest is a setting that starts at one of these, never a thing built in, so
// that a PC need not have it. `--quality quest` or `pc` (before the options it is to be changed by); else what this is built for.
// docs/RENDERER.md, "Quality".

#include <string_view>

namespace iso {

struct Quality {
    float particles; // the picture that water and the like are drawn into, of the size shown, a side; 1: right onto it
    int anisotropy;  // of the surfaces' pictures; known as the viewer starts
};

inline constexpr Quality kQuest{0.5f, 4}, kPc{1, 16};
#if defined(__ANDROID__)
inline constexpr Quality kHere = kQuest;
#else
inline constexpr Quality kHere = kPc;
#endif

} // namespace iso
