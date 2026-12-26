#pragma once

// A door without a handle that is taken hold of at its free edge and swung open, once something else has let it go: docs/VR_MOMENTS.md, "Levers". It goes with the hand
// about its hinge. Let go it swings on with the speed it had: thrown, it opens all the way and comes back a little from its stop.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace iso {

class Swing {
public:
    using V = gt3r::render::Vec3;
    static constexpr float kGrip = 0.55f, kLoose = 0.35f;             // a grip closes, and opens
    static constexpr float kNear = 0.15f, kFar = 0.9f, kLost = 0.35f; // metres: a hand is at the edge; points at it from no farther; has gone too far from its way to have it still
    static constexpr float kAjar = 0.06f, kSwung = 0.12f, kOpen = 0.8f, kMost = 2.0f; // radians: as it springs free; it is heard; so far, and it is open; and no farther
    static constexpr float kInner = 0.85f;                            // of the way from the hinge to the edge: a hand takes it from there on
    static constexpr float kNotch = 0.17f, kGlide = 0.9f;            // a tick for each; seconds, how long it keeps its speed:
    static constexpr float kDrag = 0.6f, kFastest = 6, kBack = 0.25f; // and what its hinge takes of that (radians a second, a second); no faster; what is left of it at the stop
    static constexpr float kSlow = 0.4f, kWait = 1.6f;                // radians a second: it is open once it is no faster, or so many seconds after it could be
    // `edge`: from the hinge to its free edge, level, as it is closed; way: 1 if it opens from there towards up x edge, else -1; half: it is taken so far up and down from there.
    struct Shape { V hinge, edge, up; float way = 1, half = 0.46f; };
    struct Hand { bool is = false, free = true; V at, from, along; float grip = 0; }; // free: it holds nothing else

    void begin(const Shape& s) { *this = Swing{}, shape_ = s, on_ = true; }
    void clear() { *this = Swing{}; }
    // Once a frame; there: it can be taken now. True, once: it is open.
    bool frame(float dt, bool there, const Hand (&hands)[2]) {
        ticks_ = -1, moved_ = false;
        if (!on_) return false;
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            const bool was = closed_[h];
            closed_[h] = hand.is && hand.grip > (was ? kLoose : kGrip);
            const bool near = there && holder_ < 0 && !open_ && hand.is && hand.free && away(hand.at) < kNear;
            if (near && !near_[h] && !closed_[h]) ticks_ = h, strength_ = 0.3f; // (there it is)
            near_[h] = near;
            takes_[h] = near || (there && holder_ < 0 && !open_ && hand.is && hand.free && points(hand));
            if (!takes_[h] || was || !closed_[h]) continue; // (a hand closed elsewhere takes nothing as it passes)
            holder_ = h, ticks_ = h, strength_ = 0.65f;
            const V d = level(hand.at - shape_.hinge);
            off_ = angle_ - angle_of(d), reach_ = gt3r::render::length(d); // (from wherever it was taken, it is its way that counts)
            slid_ = std::clamp(gt3r::render::dot(hand.at - shape_.hinge, shape_.up), -shape_.half, shape_.half), part_ = part_of(hand.at);
            notch_ = int(angle_ / kNotch);
        }
        const float before = angle_;
        if (holder_ >= 0) {
            const Hand& hand = hands[holder_];
            const V d = level(hand.at - shape_.hinge);
            if (!there || !hand.is || !closed_[holder_] || std::abs(gt3r::render::length(d) - reach_) > kLost) holder_ = -1;
            else {
                angle_ += (std::clamp(angle_of(d) + off_, kAjar, kMost) - angle_) * (1 - std::exp(-dt / 0.03f));
                if (dt > 0) speed_ += ((angle_ - before) / dt - speed_) * (1 - std::exp(-dt / 0.05f));
                if (const int n = int(angle_ / kNotch); n != notch_) notch_ = n, ticks_ = holder_, strength_ = 0.4f;
                if (angle_ > kMost - 0.03f && before <= kMost - 0.03f) ticks_ = holder_, strength_ = 1; // (its stop)
            }
        }
        if (holder_ < 0) {
            if (angle_ < kAjar) angle_ = std::min(kAjar, angle_ + dt * 0.6f); // (it springs free within a tenth of a second)
            else {
                speed_ = std::clamp(speed_, -kFastest, kFastest);
                angle_ += speed_ * dt, speed_ *= std::exp(-dt / kGlide);
                speed_ = std::copysign(std::max(std::abs(speed_) - kDrag * dt, 0.0f), speed_);
                if (angle_ > kMost) angle_ = kMost, speed_ *= -kBack;
                if (angle_ < kAjar) angle_ = kAjar, speed_ = 0;
            }
        }
        if (!swung_ && angle_ > kSwung) swung_ = moved_ = true;
        // (Its swing is to be seen to its end: what comes next has her eyes shut.)
        past_ = angle_ < kOpen ? 0 : past_ + dt;
        if (open_ || past_ <= 0 || (std::abs(speed_) > kSlow && past_ < kWait)) return false;
        return open_ = true;
    }

    bool moved() const { return moved_; } // it has just begun to open: once
    void throw_open() { angle_ = kOpen, speed_ = 1, open_ = true; }
    bool on() const { return on_; }
    bool opened() const { return open_; }
    float angle() const { return angle_; }
    bool takes(int hand) const { return takes_[hand] || holder_ == hand; } // nothing else is that hand's now
    bool waits() const { return on_ && holder_ < 0 && !open_ && std::abs(speed_) < kSlow; } // for a hand
    int holder() const { return holder_; }
    int ticks() const { return ticks_; } // the hand that feels it now; -1: none
    float strength() const { return strength_; }
    // Turned as the door is, about its hinge.
    V turned(const V& v) const {
        using namespace gt3r::render;
        const float c = std::cos(angle_), s = std::sin(angle_) * shape_.way;
        return v * c + cross(shape_.up, v) * s + shape_.up * (dot(shape_.up, v) * (1 - c));
    }
    V edge() const { return shape_.hinge + turned(shape_.edge); }
    V held_at() const { return shape_.hinge + turned(shape_.edge) * part_ + shape_.up * slid_; } // where the hand that has it is seen
    float away(const V& at) const {
        const V d = at - shape_.hinge - turned(shape_.edge) * part_of(at);
        return gt3r::render::length(d - shape_.up * std::clamp(gt3r::render::dot(d, shape_.up), -shape_.half, shape_.half));
    }

private:
    V level(const V& v) const { return v - shape_.up * gt3r::render::dot(v, shape_.up); }
    float part_of(const V& at) const {
        using namespace gt3r::render;
        return std::clamp(dot(at - shape_.hinge, turned(shape_.edge)) / dot(shape_.edge, shape_.edge), kInner, 1.0f);
    }
    // How far it is turned that has its edge that way.
    float angle_of(const V& d) const {
        using namespace gt3r::render;
        const float a = std::atan2(dot(d, cross(shape_.up, shape_.edge)) * shape_.way, dot(d, shape_.edge));
        return a < -1.5f ? a + 6.2831853f : a; // (behind it, and it is wide open)
    }
    bool points(const Hand& hand) const {
        using namespace gt3r::render;
        for (int i = -4; i <= 4; i++) for (int k = 0; k < 4; k++) {
            const V to = shape_.hinge + turned(shape_.edge) * (kInner + (1 - kInner) * float(k) / 3) + shape_.up * (shape_.half * float(i) / 4) - hand.from;
            const float ahead = dot(to, hand.along);
            if (ahead > 0 && ahead < kFar && length(to - hand.along * ahead) < 0.12f) return true;
        }
        return false;
    }

    Shape shape_;
    float angle_ = 0, speed_ = 0, off_ = 0, reach_ = 0, slid_ = 0, part_ = 1, strength_ = 0, past_ = 0;
    int holder_ = -1, ticks_ = -1, notch_ = 0;
    bool on_ = false, open_ = false, closed_[2] = {true, true}, takes_[2] = {}, near_[2] = {}, swung_ = false, moved_ = false;
};

} // namespace iso
