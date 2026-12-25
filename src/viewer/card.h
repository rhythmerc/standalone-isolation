#pragma once

// The player's card and a slot for it (the sign-in console by her locker, the emergency phones the game is saved at), put in by hand: seen through beside the slot until it is gripped;
// free in the hand; near the slot and about straight it is drawn onto the slot's line, and only what the hand does along that
// counts; pulled away it is free again; let go it goes back to its place. docs/VR_MOMENTS.md.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace iso {

// A place and three ways at right angles, each of length 1.
struct Stand {
    gt3r::render::Vec3 at, x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    using V = gt3r::render::Vec3;
    V way(const V& v) const { return x * v.x + y * v.y + z * v.z; }
    V back(const V& v) const { return {gt3r::render::dot(x, v), gt3r::render::dot(y, v), gt3r::render::dot(z, v)}; }
    V point(const V& p) const { return at + way(p); }
    Stand operator*(const Stand& o) const { return {point(o.at), way(o.x), way(o.y), way(o.z)}; }
    Stand inverse() const { // (as they are at right angles)
        Stand r;
        r.x = {x.x, y.x, z.x}, r.y = {x.y, y.y, z.y}, r.z = {x.z, y.z, z.z};
        r.at = r.way(at * -1.0f);
        return r;
    }
    // Some of the way from here to there.
    Stand toward(const Stand& to, float share) const {
        Stand r;
        r.at = at + (to.at - at) * share;
        r.y = gt3r::render::normalize(y + (to.y - y) * share);
        const V side = z + (to.z - z) * share;
        r.z = gt3r::render::normalize(side - r.y * gt3r::render::dot(side, r.y));
        const V third = gt3r::render::cross(r.y, r.z);
        r.x = gt3r::render::dot(third, x) < 0 ? third * -1.0f : third; // (whichever hand its space has)
        return r;
    }
};

class CardReader {
public:
    enum State { Away, Ready, Free, Sliding, In };
    // In the card's own space: how far along y its blade ends, and where the blade's middle is along z. How deep its end goes: until
    // the handle is at the slot. (Measured from the meshes, the last where the game itself has a card in a slot.)
    static constexpr float kBlade = 0.192f, kAcross = 0.013f, kDeep = 0.15f;
    static constexpr float kNear = 0.04f, kAlong = 0.04f, kAway = 0.10f, kBack = 0.07f, kStraight = 0.64f; // metres (locked within the first two; free again so far aside, or so far out); the cosine of 50 degrees
    static constexpr float kReach = 0.11f, kGrip = 0.55f, kLetGo = 0.35f;

    // The slot: the middle of its mouth; x up, y to the left as one stands before it, z into it.
    void slot(const Stand& at) { slot_ = at; }
    // The card on the slot's line, its end so deep in it.
    Stand on_line(float deep) const {
        return slot_ * Stand{{-kAcross, 0, deep - kBlade}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}};
    }
    bool faces(const Stand::V& eye) const { return gt3r::render::dot(eye - slot_.at, slot_.z) < 0; } // it is on the side one stands at
    Stand place() const { // where it waits: in front of the slot, a little to the right of it
        Stand s = on_line(-0.09f);
        s.at = s.at - slot_.y * 0.085f;
        return s;
    }

    // The card as a hand has it: the fist round the bar of its handle, the blade ahead of the knuckles, its upper end by the thumb. (`which`: 0 the left. The
    // hand as OpenXR's grip: -y ahead, -z the thumb's side.)
    Stand in_hand(const Stand& hand, int which) const {
        const Stand line = on_line(0);
        Stand c;
        c.y = hand.y * -1.0f, c.z = hand.z * -1.0f;
        c.x = gt3r::render::cross(c.y, c.z) * (gt3r::render::dot(gt3r::render::cross(line.y, line.z), line.x) < 0 ? -1.0f : 1.0f);
        c.at = hand.at - c.way({0, kBar, kBarAcross}) + gt3r::render::cross(hand.z, hand.y) * (which ? kPalm : -kPalm);
        return c;
    }
    static constexpr float kBar = -0.034f, kBarAcross = -0.001f, kPalm = 0.009f; // where the grip is on the card, along its y and z, and how much nearer to the palm the bar lies (by eye: the fingers go through the gap and round it)
    struct Hand { bool is = false; Stand at; float grip = 0; bool points = false; }; // at: where it holds things; points: at the card from afar, which a grip then brings to it
    struct Said { float buzz = 0; int hand = -1; bool click = false, in = false; }; // for the hand that has the card; in: it has just gone in whole
    // Once a frame; `near`: the player is at the slot and free to use it.
    Said frame(float dt, bool near, const Hand (&hands)[2]) {
        Said said;
        for (int h = 0; h < 2; h++) if (hands[h].grip < kLetGo) closed_[h] = false;
        if (state_ == Away || state_ == Ready) {
            if (!near && state_ == Ready) leaves_ = card_;
            state_ = near ? Ready : Away;
            // It is hers: it comes from her chest, just behind what she sees, and goes back there; out of a slot straight first.
            const auto ease = [](float x) { return x * x * (3 - 2 * x); };
            Stand chest = place();
            chest.at = chest_;
            if (state_ == Ready) {
                if (fly_ <= 0) card_ = chest;
                fly_ = std::min(fly_ + dt / kFlight, 1.0f), pull_ = 0;
                Stand to = place();
                to.at = chest.at + (to.at - chest.at) * ease(fly_);
                card_ = card_.toward(to, 1 - std::exp(-dt / (fly_ < 1 ? 0.02f : 0.08f)));
            } else if (pull_ > 0) {
                pull_ = std::max(pull_ - dt / 0.3f, 0.0f);
                leaves_ = card_ = on_line(-0.04f + (kDeep + 0.04f) * ease(pull_));
            } else if (fly_ > 0) {
                fly_ = std::max(fly_ - dt / kFlight, 0.0f);
                card_ = leaves_, card_.at = chest.at + (leaves_.at - chest.at) * ease(fly_);
            } else card_ = chest;
        }
        if (state_ == Ready) for (int h = 0; h < 2 && state_ == Ready; h++) {
            const bool grips = hands[h].is && hands[h].grip > kGrip && !closed_[h];
            if (hands[h].grip > kGrip) closed_[h] = true; // (a hand closed elsewhere takes nothing as it passes)
            // Its handle, or anywhere along the half of the blade that is next to it.
            const float along = std::clamp(gt3r::render::dot(hands[h].at.at - card_.at, card_.y), -0.03f, 0.09f);
            const bool afar = gt3r::render::length(hands[h].at.at - card_.point({0, along, kAcross})) > kReach;
            if (!grips || (afar && !hands[h].points)) continue;
            state_ = Free, fly_ = 1, hand_ = h, held_ = hands[h].at.inverse() * in_hand(hands[h].at, h); // (at once, wherever it was taken)
            from_ = card_, flown_ = 0, flies_in_ = afar ? std::clamp(gt3r::render::length(hands[h].at.at - card_.at) / kFast, 0.1f, 0.22f) : 0;
            said.click = true;
        }
        if (state_ == Free || state_ == Sliding) {
            const Hand& hand = hands[hand_];
            said.hand = hand_;
            if (!near || (hand.is && hand.grip < kLetGo)) { state_ = near ? Ready : Away, leaves_ = card_; said.hand = -1; return finish(dt, said); }
            const Stand wants = hand.is ? hand.at * held_ : card_;
            if (hand.is) has_ = hand.at;
            const bool comes = flown_ < flies_in_;
            const Stand in = slot_.inverse() * wants;
            const gt3r::render::Vec3 end = in.point({0, kBlade, kAcross});
            // (once on the line, however the hand is turned: where the handle is counts as well as where the blade ends)
            const float off = state_ == Free ? std::hypot(end.x, end.y) : std::min(std::hypot(end.x, end.y), std::hypot(in.at.x + kAcross, in.at.y));
            const float handle = in.at.z + kBlade, deep = state_ == Free ? end.z : handle + lag_;
            if (state_ == Free) {
                eased_ += (0 - eased_) * (1 - std::exp(-dt / 0.05f));
                // (the card is the same either way up: its blade's edge may point down)
                if (!comes && off < kNear && deep > -kAlong && deep < 0.03f && in.y.z > kStraight && std::abs(in.z.x) > kStraight && std::abs(in.x.y) > 0.5f) state_ = Sliding, deep_ = std::min(deep, 0.0f), lag_ = deep_ - handle, said.click = true;
            } else if (off > kAway || deep < -kBack) state_ = Free;
            if (state_ == Sliding) {
                eased_ += (1 - eased_) * (1 - std::exp(-dt / 0.05f));
                const float before = deep_;
                deep_ = std::clamp(handle + lag_, -kBack, kDeep);
                if (deep_ > 0 || before > 0) said.buzz = std::min(std::abs(deep_ - before) / std::max(dt, 0.001f) / 0.25f, 1.0f); // (as it rubs in the slot: 1 at 25 cm a second)
                if (deep_ >= kDeep - 0.003f) state_ = In, said.in = said.click = true, since_ = 0, deep_ = kDeep, eased_ = 1;
            }
            card_ = wants.toward(on_line(deep_), eased_);
            if (comes) flown_ += dt, card_ = from_.toward(card_, std::min(flown_ / flies_in_, 1.0f));
        } else if (state_ == In) {
            since_ += dt;
            card_ = card_.toward(on_line(kDeep), 1 - std::exp(-dt / 0.03f));
            if (hands[hand_].grip < kLetGo || !hands[hand_].is) let_go_ = true;
            if (!let_go_) said.hand = hand_;
        } else eased_ = 0;
        return finish(dt, said);
    }
    // The game has done with it, or would not have it: it goes back to its place.
    void done() { if (state_ == In) state_ = Away, eased_ = 0, fly_ = pull_ = 1; }
    // Where she keeps it: her chest, a little behind her eyes.
    void chest(const Stand::V& at) { chest_ = at; }
    bool flies() const { return state_ == Away && fly_ > 0; } // on its way back there
    static constexpr float kFlight = 0.45f; // seconds
    static constexpr float kFast = 9; // metres a second, to a hand that takes it from afar, as loose things come (viewer/things.h)

    State state() const { return state_; }
    float since() const { return since_; }        // seconds since it went in
    const Stand& card() const { return card_; }
    float shown() const { return shown_; }        // 0 none, kGhost as it waits, 1 whole
    // The hand that has it, and where that hand is then: on the card, wherever the card is kept.
    int holder() const { return state_ == Free || state_ == Sliding || (state_ == In && !let_go_) ? hand_ : -1; }
    Stand holding() const { return state_ == Free && flown_ < flies_in_ ? has_ : card_ * held_.inverse(); } // (as it comes from afar the hand stays where it is)
    static constexpr float kGhost = 0.4f;

private:
    Said finish(float dt, Said said) {
        const float to = state_ == Away ? (fly_ > 0 ? 1.0f : 0.0f) : state_ == Ready && fly_ > 0.8f && gt3r::render::length(card_.at - place().at) < 0.01f ? kGhost : 1; // (seen through only as it waits: solid on its way there, from her or out of a hand)
        // What is seen through has no depth of its own, so the headset's in-between frames smear it as it goes fast: it is seen through as it waits and no longer.
        if (to < 1 && fly_ > 0) shown_ += (to - shown_) * (1 - std::exp(-dt / 0.07f)), shown_ = std::abs(to - shown_) < 0.01f ? to : shown_;
        else shown_ = to;
        if (state_ != In) let_go_ = false;
        return said;
    }
    Stand slot_, card_, held_; // held_: the card in the hand's space
    State state_ = Away;
    int hand_ = 0;
    float shown_ = 0, eased_ = 0, deep_ = 0, since_ = 0, lag_ = 0; // lag_: from how deep the handle says to how deep it is; eased_: how much of the way onto the line it is
    Stand leaves_; // from where it goes back
    Stand from_, has_; // where a hand took it from afar, and that hand
    float flown_ = 0, flies_in_ = 0; // seconds of the way to it, and how many it takes
    Stand::V chest_;
    float fly_ = 0, pull_ = 0; // 0 at her chest, 1 there; how much of the way out of the slot is left
    bool closed_[2] = {}, let_go_ = false;
};

} // namespace iso
