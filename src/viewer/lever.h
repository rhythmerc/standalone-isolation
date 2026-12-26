#pragma once

// A lever of the world that is taken hold of and pulled, and works in no other way: docs/VR_MOMENTS.md, "Levers". It shines blue while a
// grip would take it. It goes with the hand, and back by itself if it is let go before its end.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace iso {

class Lever {
public:
    using V = gt3r::render::Vec3;
    static constexpr float kGrip = 0.55f, kLoose = 0.35f;            // a grip closes, and opens
    static constexpr float kNear = 0.15f, kFar = 0.9f, kLost = 0.3f; // metres: a hand is at its bar; points at it from no farther; has gone too far from it to have it still
    static constexpr float kDone = 0.75f, kNotch = 0.26f;            // radians: so near its end it is pulled, and goes the rest by itself (a wrist does not); a tick for each
    static constexpr float kBack = 5, kOn = 9;                       // radians a second, back, and on to its end
    // Its bar: `reach` from the hinge, `half` to either side of its middle; it goes from `rest` to `end`, radians from upright, outwards.
    struct Shape { V hinge, side, up, out; float reach = 0.146f, half = 0.107f, rest = 0.3f, end = 2.84f; };
    struct Hand { bool is = false, free = true; V at, from, along; float grip = 0; }; // free: it holds nothing else

    // Once a frame; there: it can be pulled now. True, once: it was, to its end.
    bool frame(float dt, bool there, const Shape& s, const Hand (&hands)[2]) {
        using namespace gt3r::render;
        shape_ = s, ticks_ = -1, taken_ = false;
        if (!there || angle_ < s.rest) angle_ = there ? s.rest : std::max(angle_, s.rest);
        bool pulled = false;
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            const bool was = closed_[h];
            closed_[h] = hand.is && hand.grip > (was ? kLoose : kGrip);
            const bool near = there && !spent_ && holder_ < 0 && hand.is && hand.free && away(hand.at) < kNear;
            if (near && !near_[h] && !closed_[h]) ticks_ = h, strength_ = 0.3f; // (there it is)
            near_[h] = near;
            takes_[h] = near || (there && !spent_ && holder_ < 0 && hand.is && hand.free && points(hand));
            if (!takes_[h] || was || !closed_[h]) continue; // (a hand closed elsewhere takes nothing as it passes)
            holder_ = h, ticks_ = h, strength_ = 0.65f, taken_ = true;
            off_ = bar() - hand.at, off_ = off_ - s.side * dot(off_, s.side); // (from wherever it was taken, it is its way that counts)
            slid_ = std::clamp(dot(hand.at - s.hinge, s.side), -s.half * 0.6f, s.half * 0.6f);
            notch_ = int(angle_ / kNotch);
        }
        if (holder_ >= 0) {
            const Hand& hand = hands[holder_];
            const V d = hand.at + off_ - s.hinge;
            const float x = dot(d, s.out), y = dot(d, s.up);
            const bool lost = std::abs(std::hypot(x, y) - s.reach) > kLost;
            if (!there || !hand.is || !closed_[holder_] || lost) holder_ = -1;
            else {
                // (At the hinge itself a hand has no angle. Behind the lever's plane it is at one of its ends.)
                float to = std::hypot(x, y) > 0.03f ? std::atan2(x, y) : angle_;
                if (to < 0) to = angle_ > 1.57f ? s.end : s.rest;
                if (!spent_) angle_ += (std::clamp(to, s.rest, s.end) - angle_) * (1 - std::exp(-dt / 0.03f));
                if (const int n = int(angle_ / kNotch); n != notch_) notch_ = n, ticks_ = holder_, strength_ = 0.45f;
                if (angle_ > s.end - kDone && !spent_) pulled = spent_ = true, ticks_ = holder_, strength_ = 1;
            }
        }
        if (spent_) angle_ = std::min(angle_ + kOn * dt, s.end);
        else if (holder_ < 0) angle_ = std::max(angle_ - kBack * dt, s.rest);
        return pulled;
    }
    // As it was at first: once what it does is done, with nobody looking.
    void clear() { *this = Lever{}; }

    float angle() const { return angle_; }
    bool moved() const { return angle_ > shape_.rest + 0.001f; }
    bool glows() const { return holder_ < 0 && !spent_ && (takes_[0] || takes_[1]); }
    bool takes(int hand) const { return takes_[hand] || holder_ == hand; } // nothing else is that hand's now
    int holder() const { return holder_; }
    int ticks() const { return ticks_; }          // the hand that feels it now; -1: none
    float strength() const { return strength_; }
    bool taken() const { return taken_; }         // just now
    // Where the hand that has it is seen: at its bar.
    V held_at() const { return bar() + shape_.side * slid_; }
    V bar() const { return shape_.hinge + (shape_.up * std::cos(angle_) + shape_.out * std::sin(angle_)) * shape_.reach; }

private:
    float away(const V& at) const {
        using namespace gt3r::render;
        const V d = at - bar();
        const float along = std::clamp(dot(d, shape_.side), -shape_.half, shape_.half);
        return length(d - shape_.side * along);
    }
    bool points(const Hand& hand) const {
        using namespace gt3r::render;
        const V to = bar() - hand.from;
        const float ahead = dot(to, hand.along);
        return ahead > 0 && ahead < kFar && dot(hand.along, shape_.out) < 0 && length(to - hand.along * ahead) < shape_.half + 0.05f;
    }

    Shape shape_;
    float angle_ = 0, strength_ = 0, slid_ = 0;
    V off_{};
    int holder_ = -1, ticks_ = -1, notch_ = 0;
    bool closed_[2] = {true, true}, takes_[2] = {}, near_[2] = {}, spent_ = false, taken_ = false;
};

} // namespace iso
