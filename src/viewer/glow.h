#pragma once

// How what she can use or take glows: at once as a hand points at it, then between all of its light and half of it for as long as
// the hand does. And the faint ray from her hand to what it would use.

#include <algorithm>
#include <cmath>

namespace iso {

class Glow {
public:
    static constexpr float kIn = 0.12f, kBeat = 1.6f, kLeast = 0.5f; // seconds; how much of it is always there

    // Once a frame; `what` glows now (below 0: nothing). Another one begins anew.
    void frame(float dt, int what) {
        if (what != what_) what_ = what, at_ = 0;
        else if ((at_ += dt) > kIn + kBeat) at_ -= kBeat;
    }
    float now() const { return what_ < 0 ? 0 : course(at_); }
    static float course(float at) {
        if (at < kIn) { const float x = std::max(at / kIn, 0.0f); return x * x * (3 - 2 * x); }
        return kLeast + (1 - kLeast) * (0.5f + 0.5f * std::cos((at - kIn) / kBeat * 6.2831853f));
    }

private:
    int what_ = -1;
    float at_ = 0;
};

class UseRay {
public:
    static constexpr float kAlpha = 0.14f, kFade = 0.12f; // how much of it is seen; seconds to come or go
    // Once a frame; `what` it goes to, and where that is (below 0: nothing; it goes out where it was).
    void frame(float dt, int what, const float (&at)[3]) {
        if (what >= 0) {
            if (what != what_ && what_ >= 0) seen_ = 0; // (not across from one to another)
            std::copy(at, at + 3, at_);
        }
        what_ = what;
        seen_ = std::clamp(seen_ + (what >= 0 ? dt : -dt) / kFade, 0.0f, 1.0f);
    }
    float alpha() const { return kAlpha * seen_; }
    const float* at() const { return at_; }

private:
    int what_ = -1;
    float seen_ = 0, at_[3] = {};
};

} // namespace iso
