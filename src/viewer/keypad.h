#pragma once

// A door's keypad under a finger: its numbers are a film of the game's on one pane, and each is pressed where it is seen. Until the first of them has been pressed they
// pulse green, all together, as what a finger is for does; after that this one is known. docs/VR_MOMENTS.md, "Keypads".

#include "viewer/screen.h"

#include <cmath>
#include <vector>

namespace iso {

class Keypad {
public:
    using V = gt3r::render::Vec3;
    enum State : uint32_t { None, Waits, Takes, Wrong, Granted, Weak }; // LiveFrame::keypad: it has not been begun; it hears numbers; what was put in is wrong; it is open; it has no power
    // Where the numbers are in the film's picture: 1 2 3, 4 5 6, 7 8 9, and 0 under the 8.
    static constexpr float kBeat = 2.4f, kLeast = 0.2f; // seconds, a share of its light: as TouchButton's
    static constexpr float kFrom = 0.32f, kBeside = 0.07f; // metres: the finger is out from so far off, and so far beside its pane
    static constexpr float kLeft = 0.262f, kTop = 0.117f, kAcross = 0.2305f, kDown = 0.2385f;

    static int key_at(float u, float v) {
        const int x = int(std::floor((u - kLeft) / kAcross + 0.5f)), y = int(std::floor((v - kTop) / kDown + 0.5f));
        if (x < 0 || x > 2 || y < 0 || y > 3) return -1;
        return y < 3 ? y * 3 + x + 1 : x == 1 ? 0 : -1;
    }
    static std::array<float, 2> place_of(int key) {
        const int x = key ? (key - 1) % 3 : 1, y = key ? (key - 1) / 3 : 3;
        return {kLeft + kAcross * float(x), kTop + kDown * float(y)};
    }

    // Once a frame. fresh: nobody has pressed any number of it yet. Returns whether one was pressed: key(), by hand().
    bool frame(float dt, uint32_t state, bool fresh, const std::vector<ScreenHands::Triangle>& pane, const V& eye, const ScreenHands::Hand (&hands)[2]) {
        fingers_.frame(dt, pane, eye, hands);
        const bool calls = fresh && !pane.empty() && (state == Waits || state == Takes);
        since_ = calls ? since_ + dt : 0;
        glow_ = calls ? kLeast + (1 - kLeast) * (0.5f - 0.5f * std::cos(since_ / kBeat * 6.2831853f)) : 0;
        key_ = fingers_.tapped() ? key_at(fingers_.tap()[0], fingers_.tap()[1]) : -1;
        return key_ >= 0;
    }
    void clear() { fingers_.clear(), glow_ = since_ = 0, key_ = -1; }
    int key() const { return key_; }
    int hand() const { return fingers_.tapper(); }
    float glow() const { return glow_; } // 0..1
    float points(int hand) const { return fingers_.points(hand); }
    V back(int hand) const { return fingers_.back(hand); }

private:
    ScreenHands fingers_{0.009f, kFrom, kBeside}; // (the next number is close by: a finger need not go far off the last)
    float glow_ = 0, since_ = 0;
    int key_ = -1;
};

} // namespace iso
