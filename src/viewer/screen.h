#pragma once

// A terminal's screen as the hands use it: pointed at from afar, a ray and a cursor on it, or touched with the tip of a finger. What
// it shows is a film of the game's, 960 by 720. docs/VR_MOMENTS.md, "Terminals".

#include "render/math3d.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace iso {

class ScreenHands {
public:
    using V = gt3r::render::Vec3;
    static constexpr float kWide = 960, kHigh = 720;
    static constexpr float kNear = 0.08f, kTouch = 0.004f, kOff = 0.016f, kThrough = 0.07f; // metres of the finger's tip from the glass: it is at the finger, not the ray; pressed; let go; still pressed, behind it
    static constexpr float kFar = 2.1f, kRayFrom = 0.12f, kRayAll = 0.35f;                  // it can be pointed at; from there the ray is seen; and wholly
    static constexpr float kAlpha = 0.16f;                                                  // of the ray

    struct Triangle { std::array<V, 3> at; std::array<std::array<float, 2>, 3> uv; };
    // from, along: what it points at; tip: of its first finger, stretched out; press: its button; free: it holds nothing
    struct Hand { bool is = false, free = true, press = false; V from, along, tip; bool ray = true; }; // ray: it may point

    // Once a frame. `glass`: the screen's triangles (none: there is no screen about); `eye`: on the side it is seen from; `on`: it is lit, or can be
    // turned on from where she is, else only a touch counts.
    void frame(float dt, const std::vector<Triangle>& glass, const V& eye, bool on, const Hand (&hands)[2]) {
        using namespace gt3r::render;
        tapped_ = false;
        Seen seen[2];
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            if (!hand.is || !hand.free || glass.empty()) { front_[h] = touches_[h] = false; continue; }
            seen[h] = look(glass, eye, hand);
            Seen& s = seen[h];
            const bool was = touches_[h];
            // It is touched from the front, and stays so till the finger is well off it.
            touches_[h] = s.over && (was ? s.off < kOff && s.off > -kThrough : front_[h] && s.off < kTouch && s.off > -kThrough);
            front_[h] = s.over ? s.off >= kTouch || (front_[h] && !was && !touches_[h]) : false;
            if (touches_[h] && !was) tapped_ = true, tapper_ = h;
            if (!on || !hand.ray) s.ray = false;
        }
        const auto rank = [&](int h) { return touches_[h] ? 4 : finger(seen[h]) ? 3 : seen[h].ray ? 1 : 0; };
        const int best = rank(0) > rank(1) || (rank(0) == rank(1) && last_ == 0) ? 0 : 1;
        const int before = hand_;
        hand_ = rank(best) ? best : -1;
        for (int h = 0; h < 2; h++) push_[h] = touches_[h] ? std::max(-seen[h].off, 0.0f) : 0, normal_[h] = seen[h].normal;
        for (int h = 0; h < 2; h++) points_[h] = std::clamp(points_[h] + (rank(h) && (on || finger(seen[h])) ? dt : -dt) / 0.12f, 0.0f, 1.0f);
        if (hand_ < 0) { held_ = false; ray_ = std::max(ray_ - dt / 0.12f, 0.0f); return; }
        last_ = hand_;
        const Seen& s = seen[hand_];
        const bool by_finger = rank(hand_) > 1, fresh = before != hand_ || by_finger != finger_;
        finger_ = by_finger;
        const std::array<float, 2> to = by_finger ? s.under : s.hit;
        // A hand held out is never still: slow moves are smoothed, quick ones are not. As its button is pressed it stays where it was, till it is meant to drag.
        const bool pressed = by_finger ? touches_[hand_] : hands[hand_].press;
        const float dx = (to[0] - spot_[0]) * kWide, dy = (to[1] - spot_[1]) * kHigh, far = std::hypot(dx, dy);
        if (fresh) spot_ = to, held_ = pressed && !by_finger; // (a button held as it comes on to the screen presses nothing there)
        else if (pressed && !down_) kept_ = spot_, drags_ = false;
        if (!pressed) held_ = false;
        down_ = pressed && !held_;
        if (down_ && !drags_) { if (std::hypot((to[0] - kept_[0]) * kWide, (to[1] - kept_[1]) * kHigh) > (by_finger ? 12.0f : 24.0f)) drags_ = true; }
        if (!fresh && !(down_ && !drags_)) {
            const float share = 1 - std::exp(-dt * (by_finger ? 60.0f : 8.0f + far * 1.2f));
            for (int k = 0; k < 2; k++) spot_[size_t(k)] += (to[size_t(k)] - spot_[size_t(k)]) * share;
        }
        end_ = by_finger ? s.on : s.meets;
        { // (from its first triangle: it is flat, or nearly)
            const Triangle& t = glass[0];
            const V a = t.at[1] - t.at[0], b = t.at[2] - t.at[0];
            const float au = t.uv[1][0] - t.uv[0][0], av = t.uv[1][1] - t.uv[0][1], bu = t.uv[2][0] - t.uv[0][0], bv = t.uv[2][1] - t.uv[0][1], d = au * bv - av * bu;
            if (std::abs(d) > 1e-9f) across_ = (a * bv - b * av) * (1 / d), below_ = (b * au - a * bu) * (1 / d);
        }
        const float away = length(s.meets - hands[hand_].tip), x = std::clamp((away - kRayFrom) / (kRayAll - kRayFrom), 0.0f, 1.0f);
        const float wants = !on || by_finger || !s.ray ? 0 : x * x * (3 - 2 * x);
        ray_ += std::clamp(wants - ray_, -dt / 0.12f, dt / 0.12f);
    }
    void clear() { *this = ScreenHands{}; }

    int hand() const { return hand_; }                          // the one that is at it; -1: none
    uint32_t state() const { return hand_ < 0 ? 0 : down_ ? 2 : 1; } // LiveHead::screen
    float x() const { return std::clamp(spot_[0], 0.0f, 1.0f) * kWide; }
    float y() const { return std::clamp(spot_[1], 0.0f, 1.0f) * kHigh; }
    float ray() const { return kAlpha * ray_; }                 // how much of the ray is seen
    float cursor() const { return ray_; }                       // and of the cursor, which goes with it
    bool lights() const { return hand_ >= 0 && ray_ > 0.1f; }    // what it is at lights up: not for a finger, which has no ray
    const V& end() const { return end_; }
    // The glass there: a whole width and height of the picture, in the world.
    const V& across() const { return across_; }
    const V& down() const { return below_; }
    float points(int hand) const { return points_[hand]; }      // how far its first finger is stretched out, 0..1
    V back(int hand) const { return normal_[hand] * push_[hand]; } // what keeps a finger on the glass, not in it
    bool tapped() const { return tapped_; }                     // a finger has just touched it
    int tapper() const { return tapper_; }

private:
    struct Seen { bool ray = false, over = false; std::array<float, 2> hit{}, under{}; V meets, on, normal; float off = 1; };
    bool finger(const Seen& s) const { return s.over && s.off < kNear && s.off > -kThrough; }

    static Seen look(const std::vector<Triangle>& glass, const V& eye, const Hand& hand) {
        using namespace gt3r::render;
        Seen s;
        V n;
        for (const Triangle& t : glass) { const V c = cross(t.at[1] - t.at[0], t.at[2] - t.at[0]); n = n + (dot(c, n) < 0 ? c * -1.0f : c); }
        n = normalize(n);
        if (dot(n, eye - glass[0].at[0]) < 0) n = n * -1.0f;
        s.normal = n;
        float best = kFar;
        s.off = 1;
        for (const Triangle& t : glass) {
            float at;
            std::array<float, 2> uv;
            if (dot(hand.along, n) < 0 && meets(t, hand.from, hand.along, at, uv) && at > 0 && at < best) best = at, s.ray = true, s.hit = uv, s.meets = hand.from + hand.along * at;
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
    bool front_[2] = {}, touches_[2] = {}, tapped_ = false, finger_ = false, down_ = false, held_ = false, drags_ = false;
    std::array<float, 2> spot_{}, kept_{};
    float ray_ = 0, points_[2] = {}, push_[2] = {};
    V end_, across_, below_, normal_[2];
};

// What we add to the film's picture: the cursor, a cross of blocks as such a terminal would have it, and a frame about what can be clicked and has
// no look of its own for that. `rgba`: width * height * 4 bytes from the top.
struct ScreenMarks {
    float x = 0, y = 0, cursor = 0; // on the stage; how much of it is seen
    std::array<float, 4> box{};     // empty: none
    bool operator==(const ScreenMarks&) const = default;
    bool any() const { return cursor > 0.02f || box[2] > box[0]; }
    void draw(uint8_t* rgba, int width, int height) const {
        const float sx = float(width) / ScreenHands::kWide, sy = float(height) / ScreenHands::kHigh;
        const auto fill = [&](float x0, float y0, float x1, float y1, float much) {
            const int l = std::clamp(int(std::lround(x0 * sx)), 0, width), r = std::clamp(int(std::lround(x1 * sx)), 0, width), t = std::clamp(int(std::lround(y0 * sy)), 0, height), b = std::clamp(int(std::lround(y1 * sy)), 0, height);
            static constexpr float kColor[3] = {190, 255, 205};
            for (int j = t; j < b; j++) for (int i = l; i < r; i++) {
                uint8_t* const p = rgba + (size_t(j) * size_t(width) + size_t(i)) * 4;
                for (int c = 0; c < 3; c++) p[c] = uint8_t(float(p[c]) + (kColor[c] - float(p[c])) * much);
                p[3] = 255;
            }
        };
        if (box[2] > box[0]) {
            const auto [l, t, r, b] = box;
            fill(l, t, r, t + 3, 0.8f), fill(l, b - 3, r, b, 0.8f), fill(l, t + 3, l + 3, b - 3, 0.8f), fill(r - 3, t + 3, r, b - 3, 0.8f);
        }
        if (cursor <= 0.02f) return;
        constexpr float kBlock = 4; // (it goes from block to block)
        const float cx = std::floor(x / kBlock) * kBlock, cy = std::floor(y / kBlock) * kBlock;
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) for (int k = 2; k <= 5; k++) {
            const float l = cx + float(dx * k) * kBlock, t = cy + float(dy * k) * kBlock;
            fill(l, t, l + kBlock, t + kBlock, cursor);
        }
        fill(cx, cy, cx + kBlock, cy + kBlock, cursor);
    }
};

} // namespace iso
