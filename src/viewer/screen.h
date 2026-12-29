#pragma once

// A terminal's screen as the hands use it: touched with the tip of a finger, as any touchscreen is, or pointed at with a ray, by either hand, which does
// nothing at all till that hand's button is pressed: so a finger that goes too far off the glass has not begun something else. What the screen shows is a
// film of the game's, 960 by 720. docs/VR_MOMENTS.md, "Terminals".

#include "render/math3d.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace iso {

class ScreenHands {
public:
    ScreenHands() = default;
    explicit ScreenHands(float lets, float ready = kReady, float beside = 0) : lets_(lets), ready_(ready), beside_(beside) {} // metres off it where a finger that touched it can touch again; and from where, and how far beside it, the first finger is stretched out
    using V = gt3r::render::Vec3;
    static constexpr float kWide = 960, kHigh = 720;
    static constexpr float kNear = 0.08f, kTouch = 0.004f, kOff = 0.016f, kThrough = 0.07f; // metres of the finger's tip from the glass: it is at it; pressed; let go; still pressed, behind it
    static constexpr float kReady = 0.2f;                                                   // the first finger is stretched out from there on
    static constexpr float kFar = 2.1f, kRayFrom = 0.12f, kRayAll = 0.35f;                  // it can be pointed at; from there the ray is seen; and wholly
    static constexpr float kAlpha = 0.16f;                                                  // of the ray

    struct Triangle { std::array<V, 3> at; std::array<std::array<float, 2>, 3> uv; };
    // tip: of its first finger, stretched out; free: it holds nothing; from, along: what it points at, if it has a ray; press: its button
    struct Hand { bool is = false, free = true; V tip; bool ray = false, press = false; V from, along; };

    // Once a frame. `glass`: the screen's triangles (none: there is no screen about); `eye`: on the side it is seen from.
    void frame(float dt, const std::vector<Triangle>& glass, const V& eye, const Hand (&hands)[2]) {
        using namespace gt3r::render;
        tapped_ = false;
        Seen seen[2];
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            Ray& r = rays_[h];
            const bool was = touches_[h];
            if (hand.is && hand.free && !glass.empty()) seen[h] = look(glass, eye, hand);
            const Seen& s = seen[h];
            // It is touched from the front, and stays so till the finger is well off it.
            touches_[h] = s.over && (was ? s.off < lets_ && s.off > -kThrough : front_[h] && s.off < kTouch && s.off > -kThrough);
            front_[h] = s.over ? s.off >= kTouch || (front_[h] && !was && !touches_[h]) : false;
            if (touches_[h] && !was) tapped_ = true, tapper_ = h, tap_ = s.under;
            // The ray goes as the hand comes near; and what is not seen presses nothing.
            const bool close = s.over && s.off < kNear && s.off > -kThrough;
            const float x = std::clamp((length(s.meets - hand.tip) - kRayFrom) / (kRayAll - kRayFrom), 0.0f, 1.0f), wants = s.ray && !close ? x * x * (3 - 2 * x) : 0;
            r.seen += std::clamp(wants - r.seen, -dt / 0.12f, dt / 0.12f);
            follow(dt, r, s, hand.press);
            push_[h] = touches_[h] ? std::max(-s.off, 0.0f) : 0, normal_[h] = s.normal;
            points_[h] = std::clamp(points_[h] + (s.at || (s.over && s.off < ready_ && s.off > -kThrough) || s.ray ? dt : -dt) / 0.12f, 0.0f, 1.0f);
        }
        const auto within = [&](int h) { return seen[h].over && seen[h].off < kNear && seen[h].off > -kThrough; };
        const auto rank = [&](int h) { return touches_[h] ? 4 : rays_[h].down ? 3 : within(h) ? 2 : seen[h].ray ? 1 : 0; };
        const int best = rank(0) > rank(1) || (rank(0) == rank(1) && last_ == 0) ? 0 : 1;
        const int before = hand_;
        const bool was_finger = finger_;
        hand_ = rank(best) ? best : -1;
        if (hand_ < 0) { down_ = false; return; }
        last_ = hand_;
        const Seen& s = seen[hand_];
        finger_ = rank(hand_) == 4 || rank(hand_) == 2;
        if (!finger_) { down_ = rays_[hand_].down, spot_ = rays_[hand_].spot, end_ = s.meets; return; }
        const bool fresh = before != hand_ || !was_finger, pressed = touches_[hand_];
        // As it is pressed it stays where it was, till it is meant to drag.
        if (fresh) spot_ = s.under, down_ = false;
        if (pressed && !down_) kept_ = spot_, drags_ = false;
        down_ = pressed;
        if (down_ && !drags_ && std::hypot((s.under[0] - kept_[0]) * kWide, (s.under[1] - kept_[1]) * kHigh) > 12) drags_ = true;
        if (!fresh && !(down_ && !drags_)) {
            const float share = 1 - std::exp(-dt * 60);
            for (size_t k = 0; k < 2; k++) spot_[k] += (s.under[k] - spot_[k]) * share;
        }
        end_ = s.on;
    }
    void clear() { *this = ScreenHands(lets_, ready_, beside_); }

    int hand() const { return hand_; }                          // the one that is at it; -1: none
    uint32_t state() const { return hand_ < 0 ? 0 : down_ ? 2 : 1; } // LiveHead::screen
    float x() const { return std::clamp(spot_[0], 0.0f, 1.0f) * kWide; }
    float y() const { return std::clamp(spot_[1], 0.0f, 1.0f) * kHigh; }
    const V& end() const { return end_; }                       // on the glass, before the finger or where the ray meets it
    float ray(int hand) const { return rays_[hand].seen; }      // how much of a hand's ray is seen, 0..1, and of the cross at its end
    const V& ray_end(int hand) const { return rays_[hand].end; }
    // The glass there: a whole width and height of the picture, in the world.
    const V& across() const { return across_; }
    const V& down() const { return below_; }
    float points(int hand) const { return points_[hand]; }      // how far its first finger is stretched out, 0..1
    V back(int hand) const { return normal_[hand] * push_[hand]; } // what keeps a finger on the glass, not in it
    bool tapped() const { return tapped_; }                     // a finger has just touched it
    int tapper() const { return tapper_; }
    const std::array<float, 2>& tap() const { return tap_; }    // where, 0..1 from the picture's left and top

private:
    struct Seen { bool ray = false, over = false, at = false; std::array<float, 2> hit{}, under{}; V meets, on, normal; float off = 1; };
    struct Ray { bool on = false, down = false, held = false, drags = false; std::array<float, 2> spot{}, kept{}; float seen = 0; V end; };

    // A hand held out is never still: slow moves are smoothed, quick ones are not. As its button is pressed it stays where it was, till it is meant to drag.
    void follow(float dt, Ray& r, const Seen& s, bool press) {
        if (!s.ray) { r.on = r.down = false, r.held = press; return; }
        const bool fresh = !std::exchange(r.on, true);
        const float far = std::hypot((s.hit[0] - r.spot[0]) * kWide, (s.hit[1] - r.spot[1]) * kHigh);
        if (fresh) r.spot = s.hit, r.held = press; // (a button held as it comes on to the screen presses nothing there)
        if (!press) r.held = false;
        const bool was = r.down;
        r.down = press && !r.held && (was || r.seen > 0.1f);
        if (press && !r.down) r.held = true;
        if (r.down && !was) r.kept = r.spot, r.drags = false;
        if (r.down && !r.drags && std::hypot((s.hit[0] - r.kept[0]) * kWide, (s.hit[1] - r.kept[1]) * kHigh) > 24) r.drags = true;
        if (!fresh && !(r.down && !r.drags)) {
            const float share = 1 - std::exp(-dt * (8 + far * 1.2f));
            for (size_t k = 0; k < 2; k++) r.spot[k] += (s.hit[k] - r.spot[k]) * share;
        }
        r.end = s.meets + across_ * (r.spot[0] - s.hit[0]) + below_ * (r.spot[1] - s.hit[1]);
    }
    Seen look(const std::vector<Triangle>& glass, const V& eye, const Hand& hand) {
        using namespace gt3r::render;
        Seen s;
        V n;
        for (const Triangle& t : glass) { const V c = cross(t.at[1] - t.at[0], t.at[2] - t.at[0]); n = n + (dot(c, n) < 0 ? c * -1.0f : c); }
        n = normalize(n);
        if (dot(n, eye - glass[0].at[0]) < 0) n = n * -1.0f;
        s.normal = n;
        { // (from its first triangle: it is flat, or nearly)
            const Triangle& t = glass[0];
            const V a = t.at[1] - t.at[0], b = t.at[2] - t.at[0];
            const float au = t.uv[1][0] - t.uv[0][0], av = t.uv[1][1] - t.uv[0][1], bu = t.uv[2][0] - t.uv[0][0], bv = t.uv[2][1] - t.uv[0][1], d = au * bv - av * bu;
            if (std::abs(d) > 1e-9f) across_ = (a * bv - b * av) * (1 / d), below_ = (b * au - a * bu) * (1 / d);
        }
        if (beside_ > 0) { // before it or a little beside it: near enough for the finger to be out
            const V a = normalize(across_), b = normalize(below_);
            float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f};
            for (const Triangle& t : glass) for (const V& p : t.at) { const float x = dot(p, a), y = dot(p, b); low[0] = std::min(low[0], x), high[0] = std::max(high[0], x), low[1] = std::min(low[1], y), high[1] = std::max(high[1], y); }
            const float x = dot(hand.tip, a), y = dot(hand.tip, b), off = dot(hand.tip - glass[0].at[0], n);
            s.at = off < ready_ && off > -kThrough && x > low[0] - beside_ && x < high[0] + beside_ && y > low[1] - beside_ && y < high[1] + beside_;
        }
        float best = kFar;
        for (const Triangle& t : glass) {
            float at;
            std::array<float, 2> uv;
            if (hand.ray && dot(hand.along, n) < 0 && meets(t, hand.from, hand.along, at, uv) && at > 0 && at < best) best = at, s.ray = true, s.hit = uv, s.meets = hand.from + hand.along * at;
            if (meets(t, hand.tip, n * -1.0f, at, uv) && std::abs(at) < std::abs(s.off)) s.over = true, s.off = at, s.under = uv, s.on = hand.tip - n * at;
        }
        return s;
    }
    static bool meets(const Triangle& t, const V& from, const V& way, float& at, std::array<float, 2>& uv) {
        using namespace gt3r::render;
        const V a = t.at[1] - t.at[0], b = t.at[2] - t.at[0], p = cross(way, b);
        const float d = dot(a, p);
        if (std::abs(d) < 1e-12f) return false;
        const V s = from - t.at[0];
        const float u = dot(s, p) / d;
        if (u < -1e-4f || u > 1.0001f) return false;
        const V q = cross(s, a);
        const float v = dot(way, q) / d;
        if (v < -1e-4f || u + v > 1.0001f) return false;
        at = dot(b, q) / d;
        for (size_t k = 0; k < 2; k++) uv[k] = t.uv[0][k] * (1 - u - v) + t.uv[1][k] * u + t.uv[2][k] * v;
        return true;
    }

    int hand_ = -1, last_ = 1, tapper_ = -1;
    bool front_[2] = {}, touches_[2] = {}, tapped_ = false, finger_ = false, down_ = false, drags_ = false;
    Ray rays_[2];
    std::array<float, 2> spot_{}, kept_{}, tap_{};
    float lets_ = kOff, ready_ = kReady, beside_ = 0;
    float points_[2] = {}, push_[2] = {};
    V end_, across_, below_, normal_[2];
};

} // namespace iso
