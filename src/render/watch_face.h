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
    static constexpr float kLow = 0.25f;            // from there on it is all red
    static constexpr float kThere = 0.65f;          // of a beat the heart is all there, then faint
    static constexpr float kFaint = 0.64f;          // of its ink, then: about half as dark to the eye, a little less in lamp light and more in the dark (gone altogether was too restless)

    // From the game's picture (width x height, four bytes each).
    WatchFace(const uint8_t* rgba, uint32_t width, uint32_t height);
    // How many of the bar's steps are there: none only if she has nothing left.
    static int steps(float health);
    static bool dot(int x, int y, int steps);
    static bool of_heart(int x) { return x < 9; } // (by its column)
    // Where the heart is in a dial's picture, with half a dot about it: left, top, right, bottom, as shares of it.
    static std::array<float, 4> heart();
    // How long the heart takes to blink once, seconds: slow at full health, faster half way, the fastest when it is low.
    static float beat(float health);
    // Its texels, kSide x 2 kSide (red in the lowest byte): colors as their roots, in alpha the share of the light behind. steps below 0: the game's own picture.
    std::vector<uint32_t> picture(int steps, bool faint = false) const;
    // The light behind (linear): green, yellow half way, and red.
    static std::array<float, 3> light(float health);
    // How strong it is. A lamp's strength is always the same: so it fills the screen in the dark, and in a lit room, where the exposure is a quarter of that, only tints it. (Up to
    // 1.7 times that there: her health is still to be told from it.)
    static float strength(float exposure);

private:
    std::vector<uint32_t> plain_; // a dial of the game's, kSide x kSide
};

} // namespace iso
