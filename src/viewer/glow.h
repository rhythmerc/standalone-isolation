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

// What has to be found for the way to go on, a lever or a handle: it shines all the while it can be used, brighter the nearer a hand is, and beats all the
// while, too, to less than half of that and back: what only shines could be a lamp of its own. (What there is a choice of glows only as a hand points at it: Glow.)
class Cue {
public:
    static constexpr float kNear = 0.3f, kFar = 1.6f, kBeat = 2.2f, kIn = 0.5f; // metres from a hand; seconds
    static constexpr float kLeast = 0.45f, kMost = 1, kBeats = 0.6f; // how bright from afar, and at it, at the top of a beat; what a beat takes of that
    // Once a frame; there: it can be used, and nobody has it; away: the nearest hand's distance, metres.
    void frame(float dt, bool there, float away) {
        seen_ = std::clamp(seen_ + (there ? dt / kIn : -dt / 0.12f), 0.0f, 1.0f);
        if (seen_ <= 0) at_ = 0;
        if ((at_ += dt * (1 + 0.35f * near_)) > kBeat) at_ -= kBeat;
        const float x = std::clamp((kFar - away) / (kFar - kNear), 0.0f, 1.0f);
        near_ += (x * x * (3 - 2 * x) - near_) * (1 - std::exp(-dt / 0.08f));
    }
    float now() const { return seen_ * (kLeast + (kMost - kLeast) * near_) * (1 - kBeats * (0.5f - 0.5f * std::cos(at_ / kBeat * 6.2831853f))); }

private:
    float seen_ = 0, at_ = 0, near_ = 0;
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
