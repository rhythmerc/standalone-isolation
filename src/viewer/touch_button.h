#pragma once

// A button of the world that is pressed with a finger, and in no other way: docs/VR_MOMENTS.md, "Buttons". It shines green: a slow
// pulse while it can be pressed and she is near it or points at it, steady once a finger comes to it, out as it is pressed.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace iso {

class TouchButton {
public:
    using V = gt3r::render::Vec3;
    static constexpr float kAbout = 1.1f, kPoints = 3, kReach = 0.15f;       // metres: from the eyes, it shines; as far it can be pointed at; from a finger's tip, that is stretched out
    static constexpr float kTravel = 0.009f, kClick = 0.007f, kLet = 0.003f; // how far it goes in; where it clicks; and where it is let go
    static constexpr float kThrough = 0.07f, kBeside = 0.012f;               // a finger this deep in it is no longer at it; the tip's own width
    static constexpr float kBeat = 2.4f, kLeast = 0.2f, kIn = 0.2f, kRest = 3; // seconds, a share of its light, seconds, seconds after a press till it shines again
    // tip: of its first finger, stretched out; free: it holds nothing; press: its button
    struct Hand { bool is = false, free = true, press = false; V tip, from, along; };

    // Once a frame. there: there is one that can be pressed; at, out: the middle of its front and the way that faces; radius: its size.
    void frame(float dt, bool there, const V& at, const V& out, float radius, const V& eye, const Hand (&hands)[2]) {
        using namespace gt3r::render;
        clicked_ = refused_ = -1;
        rest_ = std::max(rest_ - dt, 0.0f), flash_ = std::max(flash_ - dt / 0.5f, 0.0f);
        float in = 0, nearest = 1e9f;
        bool pointed = false;
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            const bool pressed = hand.press && !pressed_[h];
            pressed_[h] = hand.press;
            push_[h] = 0;
            float reaches = 0;
            if (there && hand.is && hand.free) {
                const V d = hand.tip - at;
                const float off = dot(d, out), aside = length(d - out * off);
                const bool over = aside < radius + kBeside;
                // From the front alone: a finger that comes from beside or behind it does not push.
                front_[h] = over && off > -kThrough && (front_[h] || off >= 0);
                if (off > -kThrough) nearest = std::min(nearest, length(d)), reaches = length(d) < kReach + radius ? 1.0f : 0.0f;
                if (front_[h]) {
                    const float deep = std::clamp(-off, 0.0f, kTravel);
                    push_[h] = std::max(-off - kTravel, 0.0f);
                    if (deep > in) in = deep, by_ = h;
                }
                const V to = at - hand.from;
                const float ahead = dot(to, hand.along);
                const bool points = ahead > 0 && ahead < kPoints && length(to - hand.along * ahead) < radius + 0.08f * ahead && dot(hand.along, out) < 0;
                pointed |= points;
                if (points && pressed && !reaches) refused_ = h, flash_ = 1; // (not so: it shines up once, to say what to do)
            } else front_[h] = false;
            points_[h] = std::clamp(points_[h] + (reaches > 0 ? dt : -dt) / 0.12f, 0.0f, 1.0f);
        }
        if (!down_ && in >= kClick) down_ = true, clicked_ = by_, rest_ = kRest;
        else if (down_ && in <= kLet) down_ = false;
        // It follows the finger at once, and comes back by itself.
        in_ = in > in_ ? in : std::max(in, in_ - dt * 0.12f);
        const bool finger = nearest < kReach + radius, wants = there && rest_ <= 0 && !down_ && (finger || pointed || length(at - eye) < kAbout);
        if (!wants) beat_ = 0; else if (!finger) beat_ += dt;
        const float pulse = kLeast + (1 - kLeast) * (0.5f - 0.5f * std::cos(beat_ / kBeat * 6.2831853f)), to = !wants ? 0 : finger ? 0.85f : pulse;
        glow_ += std::clamp(to - glow_, -dt / kIn, dt / kIn);
    }
    void clear() { *this = TouchButton{}; }

    float in() const { return in_; }                           // metres
    float glow() const { return glow_ + flash_ * flash_ * 1.2f * (rest_ <= 0); }
    int clicked() const { return clicked_; }                   // the hand that has just pressed it; -1: none
    int refused() const { return refused_; }                   // the hand that has just pointed and pressed its button instead
    float points(int hand) const { return points_[hand]; }     // how far its first finger is stretched out, 0..1
    float back(int hand) const { return push_[hand]; }         // how far a finger is to be held out of it

private:
    bool pressed_[2] = {}, front_[2] = {}, down_ = false;
    int clicked_ = -1, refused_ = -1, by_ = 1;
    float in_ = 0, glow_ = 0, beat_ = 0, rest_ = 0, flash_ = 0, points_[2] = {}, push_[2] = {};
};

} // namespace iso
