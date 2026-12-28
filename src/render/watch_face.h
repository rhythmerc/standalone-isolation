#pragma once

// The face of her watch: its lower screen shows her health, as dots of an LCD with a light behind it (docs/RENDERER.md, "Her watch"). The picture is the game's own
// (watch[d], for both dials), with the screens drawn anew; how much of the light behind comes through is its alpha. Made by the processor as the health changes: nothing of it is
// worked out while it is drawn.

#include <array>
#include <cstdint>
#include <vector>

namespace iso {

class WatchFace {
public:
    static constexpr int kSide = 256;               // a dial's picture; the upper one's is above the lower one's
    static constexpr int kAcross = 31, kDown = 10;  // dots
    static constexpr int kSteps = 18;               // of the bar
    static constexpr float kLow = 0.25f;            // from there on it flashes

    // From the game's picture (width x height, four bytes each).
    WatchFace(const uint8_t* rgba, uint32_t width, uint32_t height);
    // How many of the bar's steps are there: none only if she has nothing left.
    static int steps(float health);
    static bool dot(int x, int y, int steps);
    // Its texels, kSide x 2 kSide (red in the lowest byte): colors as their roots, in alpha the share of the light behind. steps below 0: the game's own picture.
    std::vector<uint32_t> picture(int steps) const;
    // The light behind (linear), at a time in seconds: green, yellow half way, and red, which flashes.
    static std::array<float, 3> light(float health, double seconds);
    // How strong it is. A lamp's strength is always the same: so it fills the screen in the dark, and in a lit room, where the exposure is a quarter of that, only tints it. (Up to
    // 1.7 times that there: her health is still to be told from it.)
    static float strength(float exposure);

private:
    std::vector<uint32_t> plain_; // a dial of the game's, kSide x kSide
};

} // namespace iso
