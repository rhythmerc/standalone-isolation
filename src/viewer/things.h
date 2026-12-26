#pragma once

// Things of the world taken in the hand, held, and thrown: cups, pens, toys, what is loose by its name (LevelRenderer::loose). The game gives few of
// them a body of their own, so they fall and bounce here, against the level's own triangles. docs/VR_MOMENTS.md, "Loose things".

#include "viewer/card.h"
#include "viewer/grips.h"

#include <algorithm>
#include <array>
#include <functional>
#include <utility>
#include <vector>

namespace iso {

class Things {
public:
    using V = gt3r::render::Vec3;
    using Triangle = std::array<V, 3>;
    // What is solid within a ball, but for the things themselves that are somewhere else than the level has them.
    using Around = std::function<void(const V& at, float radius, std::vector<Triangle>& out)>;
    struct Hand { bool is = false, free = true; Stand at; float grip = 0; V from, along; bool elsewhere = false; }; // elsewhere: what it points at that it would take is no loose thing; free: it has nothing else to do; from, along: what it points at
    static constexpr float kReach = 0.10f, kGrip = 0.55f, kLetGo = 0.35f, kPoints = 2.0f; // metres; from how far a thing pointed at comes to the hand


    struct Thing {
        Stand rest;       // its box's middle and axes where the level has it
        V half;           // of its box
        Stand now;        // where it is, once `out`
        bool out = false; // it has been taken: it is where we say from then on
        bool awake = false, shown = true, kept = false; // shown: there to be taken; kept: once taken no hand lets go of it
        V speed, spin;    // metres and radians a second
        int hand = -1;
        const std::vector<Grip>* grips[2] = {}; // how each hand would hold it, once that is worked out
        const Stand& at() const { return out ? now : rest; }
    };
    std::vector<Thing> all;

    int held(int hand) const { return held_[hand]; }
    const Grip* grip(int hand) const { return held_[hand] < 0 ? nullptr : grip_[hand]; } // how it holds that; none: as it was taken
    bool touches(int hand) const { return near_[hand] >= 0; }
    int near(int hand) const { return near_[hand] >= 0 ? near_[hand] : points_[hand]; } // what it would take now
    int points(int hand) const { return points_[hand]; } // the same, but only from afar
    bool shows(int thing) const { return (near_[0] == thing || near_[1] == thing || (points_[0] == thing && !quiet_[0]) || (points_[1] == thing && !quiet_[1])) && all[size_t(thing)].hand < 0; } // (not one the other hand has, though it can be taken from it)
    bool shows_any() const { for (const int i : {near_[0], near_[1], points_[0], points_[1]}) if (i >= 0 && shows(i)) return true; return false; }
    void clear() { all.clear(); for (int h = 0; h < 2; h++) held_[h] = near_[h] = points_[h] = -1, grip_[h] = nullptr, closed_[h] = true; }

    // Put into a hand, by nobody's grip: as it is held best with that way of its box on the thumb's side.
    void give(int i, int h, const Hand& hand, const V& up) {
        const Grip* best = nullptr;
        float most = -1e9f;
        if (all[size_t(i)].grips[h]) for (const Grip& g : *all[size_t(i)].grips[h]) if (const float good = g.good - g.in.way(up).z * 2; good > most) most = good, best = &g;
        take(i, h, hand, false);
        Stand in; // (if no way to hold it is known: its middle in the palm)
        const V side = std::abs(up.x) > 0.7f ? V{0, 1, 0} : V{1, 0, 0}, third = gt3r::render::cross(up, side);
        const auto axis = [&](const V& a) { return V{gt3r::render::dot(a, side), -gt3r::render::dot(a, third), -gt3r::render::dot(a, up)}; };
        in.x = axis({1, 0, 0}), in.y = axis({0, 1, 0}), in.z = axis({0, 0, 1});
        const auto handed = [](const Stand& s) { return gt3r::render::dot(gt3r::render::cross(s.x, s.y), s.z); };
        if (handed(hand.at * in) * handed(all[size_t(i)].rest) < 0) (std::abs(up.x) > 0.7f ? in.y : in.x) = (std::abs(up.x) > 0.7f ? in.y : in.x) * -1.0f; // (a controller's axes are the other way round in the game's world)
        grip_[h] = best, in_[h] = from_[h] = to_[h] = best ? best->in : in, pull_[h] = {};
        all[size_t(i)].now = hand.at * in_[h];
    }
    // One goes on as another, of the same shape: where that is and as fast, or in the same hand; `from` is the level's again.
    void goes_on(int from, int as, const Stand& now) {
        Thing &a = all[size_t(from)], &b = all[size_t(as)];
        const int h = a.hand;
        b.now = now, b.speed = a.speed, b.spin = a.spin, b.out = b.shown = true, b.awake = h < 0, b.kept = false, b.hand = h;
        for (int k = 0; k < 2; k++) if (!b.grips[k]) b.grips[k] = a.grips[k];
        const Grip* const grip = h < 0 ? nullptr : grip_[h];
        forget(from);
        if (h >= 0) held_[h] = as, grip_[h] = grip;
    }
    // No longer ours: it is where the level has it.
    void forget(int i) {
        Thing& t = all[size_t(i)];
        if (t.hand >= 0) held_[t.hand] = -1, grip_[t.hand] = nullptr;
        t.hand = -1, t.out = t.awake = t.kept = false, t.speed = t.spin = {};
    }

    // How far a point is from a thing's box, and the box's point next to it.
    static float away(const Thing& t, const V& p, V* on = nullptr) {
        const V l = t.at().back(p - t.at().at), c{std::clamp(l.x, -t.half.x, t.half.x), std::clamp(l.y, -t.half.y, t.half.y), std::clamp(l.z, -t.half.z, t.half.z)};
        if (on) *on = t.at().point(c);
        return gt3r::render::length(l - c);
    }

    // Once a frame. `eye`: a place that is surely free. Which hands took something, or have what they took from afar come in (1, 2).
    int frame(float dt, const Hand (&hands)[2], const V& eye, const Around& around) {
        dt = std::clamp(dt, 0.001f, 0.05f);
        int took = 0;
        asked_ = false;
        for (Seen& s : seen_) s.age += dt;
        std::erase_if(seen_, [](const Seen& s) { return s.age > 0.5f; });
        for (int h = 0; h < 2; h++) {
            const Hand& hand = hands[h];
            const int pointed = points_[h];
            near_[h] = points_[h] = -1, quiet_[h] = hand.elsewhere;
            if (held_[h] >= 0) {
                Thing& t = all[size_t(held_[h])];
                if (hand.is && (hand.grip > kLetGo || t.kept)) took |= int(carry(t, h, hand, dt)) << h;
                else if (hand.is) let_go(t, h, eye, around);
                else continue; // (not tracked for a moment: it stays where it is)
            }
            if (!hand.is) continue;
            if (hand.grip < kLetGo) closed_[h] = false;
            if (held_[h] >= 0 || !hand.free) { if (hand.grip > kGrip) closed_[h] = true; continue; }
            float nearest = kReach;
            line_.clear();
            for (size_t i = 0; i < all.size(); i++) {
                const Thing& t = all[i];
                if (!t.shown) continue;
                const V to = t.at().at - hand.at.at;
                const float reach = gt3r::render::length(t.half) + kPoints;
                if (gt3r::render::dot(to, to) > reach * reach) continue;
                const float far = away(t, hand.at.at) + 0.02f * gt3r::render::length(to); // (of two that touch, the one whose middle is nearer)
                if (far < nearest) nearest = far, near_[h] = int(i);
                const V line = t.at().at - hand.from;
                const float ahead = gt3r::render::dot(line, hand.along), aside = gt3r::render::length(line - hand.along * ahead);
                const float off = ahead > 0 ? away(t, hand.from + hand.along * ahead) : 1; // (from its box)
                if (ahead > 0 && t.hand < 0 && off < 0.02f + 0.07f * ahead) line_.push_back({((off + 0.3f * aside) / ahead + 0.03f * ahead) * (int(i) == pointed ? 0.6f : 1.0f), int(i)}); // (not to and fro between two)
            }
            if (near_[h] < 0) {
                std::sort(line_.begin(), line_.end());
                for (size_t k = 0; k < line_.size() && k < 4 && points_[h] < 0; k++) if (seen(line_[k].second, eye, around)) points_[h] = line_[k].second;
            }
            if (hand.grip <= kGrip || closed_[h]) continue;
            closed_[h] = true; // (a hand closed elsewhere takes nothing as it passes)
            const int one = near_[h] >= 0 ? near_[h] : points_[h];
            if (one < 0) continue;
            take(one, h, hand, near_[h] < 0), near_[h] = points_[h] = -1, took |= 1 << h;
        }
        for (Thing& t : all) if (t.awake && t.hand < 0) fall(t, dt, around);
        return took;
    }

private:
    static V turned(const V& v, const V& by) { // about `by`, as many radians as it is long
        const float a = gt3r::render::length(by);
        if (a < 1e-6f) return v;
        const V n = by * (1 / a);
        return v * std::cos(a) + gt3r::render::cross(n, v) * std::sin(a) + n * (gt3r::render::dot(n, v) * (1 - std::cos(a)));
    }
    static void turn(Stand& s, const V& by) {
        s.x = gt3r::render::normalize(turned(s.x, by)), s.y = turned(s.y, by), s.z = turned(s.z, by);
        s.y = gt3r::render::normalize(s.y - s.x * gt3r::render::dot(s.x, s.y));
        s.z = gt3r::render::normalize(s.z - s.x * gt3r::render::dot(s.x, s.z) - s.y * gt3r::render::dot(s.y, s.z));
    }

    // Nothing but itself is between it and the eyes. Asked anew a few times a second.
    bool seen(int i, const V& eye, const Around& around) {
        const Thing& t = all[size_t(i)];
        const auto last = std::find_if(seen_.begin(), seen_.end(), [&](const Seen& s) { return s.of == i; });
        if (last != seen_.end() && (last->age < 0.25f || asked_)) return last->is;
        if (std::exchange(asked_, true)) return false; // (one a frame: it goes through all the level)
        std::vector<Triangle> solid;
        bool is = false;
        const V middle = t.at().at;
        around((eye + middle) * 0.5f, gt3r::render::length(middle - eye) * 0.5f + 0.02f, solid);
        for (const float up : {0.0f, gt3r::render::length(t.half) * 0.5f}) {
            const V way = middle + V{0, up, 0} - eye;
            const float s = first(solid, eye, way, nullptr);
            is |= s >= 1 || away(t, eye + way * s) < 0.03f;
        }
        if (last != seen_.end()) *last = {i, is, 0};
        else seen_.push_back({i, is, 0});
        return is;
    }

    void take(int i, int h, const Hand& hand, bool afar) {
        Thing& t = all[size_t(i)];
        if (t.hand >= 0) held_[t.hand] = -1; // (out of the other hand)
        if (!t.out) t.now = t.rest, t.out = true;
        V on;
        away(t, hand.at.at, &on);
        in_[h] = hand.at.inverse() * t.now;
        pull_[h] = hand.at.back(hand.at.at - on); // (its side comes to the palm)
        Stand comes = in_[h]; // (from afar: as it lies, its side at the palm)
        if (afar) comes.at = comes.at + pull_[h];
        grip_[h] = t.grips[h] ? Grips::nearest(*t.grips[h], comes) : nullptr;
        from_[h] = in_[h], to_[h] = grip_[h] ? grip_[h]->in : comes, flown_[h] = 0;
        flies_[h] = afar ? std::clamp(gt3r::render::length(from_[h].at - to_[h].at) / kFast, 0.1f, 0.22f) : 0;
        t.hand = h, held_[h] = i, t.awake = false, t.speed = t.spin = {};
        count_[h] = 0;
    }
    // True as what comes from afar is there.
    bool carry(Thing& t, int h, const Hand& hand, float dt) {
        const float share = 1 - std::exp(-dt / 0.035f);
        bool there = false;
        if (flies_[h] > 0) {
            const float x = std::min((flown_[h] += dt) / flies_[h], 1.0f);
            in_[h] = from_[h].toward(to_[h], x * x * (3 - 2 * x));
            if (x >= 1) flies_[h] = 0, pull_[h] = {}, in_[h] = to_[h], there = true;
        } else if (grip_[h]) in_[h] = in_[h].toward(grip_[h]->in, share); // (into the hand as it would be held)
        else {
            const V some = pull_[h] * share;
            in_[h].at = in_[h].at + some, pull_[h] = pull_[h] - some;
        }
        t.now = hand.at * in_[h];
        for (size_t k = kKept - 1; k > 0; k--) was_[h][k] = was_[h][k - 1];
        was_[h][0] = {t.now, dt}, count_[h] = flies_[h] > 0 || there ? 0 : std::min(count_[h] + 1, kKept); // (let go on its way it drops)
        return there;
    }
    // As it went the last twentieth of a second or so.
    void let_go(Thing& t, int h, const V& eye, const Around& around) {
        float time = 0;
        size_t k = 0;
        while (k + 1 < count_[h] && time < 0.055f) time += was_[h][k++].dt;
        t.speed = t.spin = {};
        if (time > 0) {
            const Stand &a = was_[h][k].at, &b = was_[h][0].at;
            t.speed = (b.at - a.at) * (1 / time);
            const V about = (gt3r::render::cross(a.x, b.x) + gt3r::render::cross(a.y, b.y) + gt3r::render::cross(a.z, b.z)) * 0.5f; // (its length: the sine of how far)
            t.spin = about * (1 / time);
        }
        limit(t.speed, 12), limit(t.spin, 25);
        t.hand = -1, held_[h] = -1, t.awake = true;
        // Let go in a wall or beyond one: it is on this side of it.
        const V way = t.now.at - eye;
        std::vector<Triangle> solid;
        around((eye + t.now.at) * 0.5f, gt3r::render::length(way) * 0.5f + 0.1f, solid);
        V n;
        if (const float s = first(solid, eye, way, &n); s < 1) t.now.at = eye + way * s + n * (least(t.half) + 0.01f), t.speed = t.speed - n * std::min(gt3r::render::dot(t.speed, n), 0.0f);
    }
    static void limit(V& v, float most) { if (const float l = gt3r::render::length(v); l > most) v = v * (most / l); }
    static float least(const V& h) { return std::max(std::min({h.x, h.y, h.z}), 0.004f); }

    // Where a line from `from` meets the first of them, 0..1 of `way`, 1: none; `n`: that one's normal, towards `from`.
    static float first(const std::vector<Triangle>& solid, const V& from, const V& way, V* n) {
        using namespace gt3r::render;
        float best = 1;
        for (const Triangle& t : solid) {
            const V a = t[1] - t[0], b = t[2] - t[0], p = cross(way, b);
            const float d = dot(a, p);
            if (std::abs(d) < 1e-12f) continue;
            const float i = 1 / d;
            const V s = from - t[0];
            const float u = dot(s, p) * i;
            if (u < -1e-4f || u > 1.0001f) continue;
            const V q = cross(s, a);
            const float v = dot(way, q) * i;
            if (v < -1e-4f || u + v > 1.0001f) continue;
            const float at = dot(b, q) * i;
            if (at < 0 || at >= best) continue;
            best = at;
            if (n) { *n = normalize(cross(a, b)); if (dot(*n, way) > 0) *n = *n * -1.0f; }
        }
        return best;
    }

    // One that moves by itself. Its middle is always somewhere free: what a line from there to a point of its skin meets, that point is behind.
    void fall(Thing& t, float dt, const Around& around) {
        using namespace gt3r::render;
        Solid* near = nullptr;
        const float size = length(t.half) + 0.02f;
        const int me = int(&t - all.data());
        for (Solid& s : near_things_) if (s.of == me) near = &s;
        if (!near) near_things_.push_back({me, {}, 1e9f, {}}), near = &near_things_.back();
        near->age += dt;
        if (near->age > 0.5f || length(t.now.at - near->at) > 0.25f) { // (doors move, too)
            near->at = t.now.at, near->age = 0, near->solid.clear();
            around(t.now.at, size + 0.25f + 0.25f, near->solid);
        }
        close_.clear();
        const float reach = size + length(t.speed) * dt;
        for (const Triangle& q : near->solid) {
            const V n = cross(q[1] - q[0], q[2] - q[0]);
            const float l = length(n);
            if (l < 1e-9f || std::abs(dot(n, t.now.at - q[0])) > reach * l) continue;
            const auto out = [&](float V::*k) { const float c = t.now.at.*k; return std::min({q[0].*k, q[1].*k, q[2].*k}) > c + reach || std::max({q[0].*k, q[1].*k, q[2].*k}) < c - reach; };
            if (!out(&V::x) && !out(&V::y) && !out(&V::z)) close_.push_back(q);
        }
        constexpr int kSteps = 2;
        const float step = dt / kSteps;
        const V h{std::max(t.half.x, 0.004f), std::max(t.half.y, 0.004f), std::max(t.half.z, 0.004f)};
        const V fat{std::max(h.x, 0.02f), std::max(h.y, 0.02f), std::max(h.z, 0.02f)}; // (a thin one would spin like mad)
        const V ease{3 / (fat.y * fat.y + fat.z * fat.z), 3 / (fat.x * fat.x + fat.z * fat.z), 3 / (fat.x * fat.x + fat.y * fat.y)};
        const auto turns = [&](const V& about) { const V l = t.now.back(about); return t.now.way({l.x * ease.x, l.y * ease.y, l.z * ease.z}); };
        for (int s = 0; s < kSteps; s++) {
            t.speed.y -= 9.8f * step;
            struct Touch { V r, n; float deep, back, push = 0, eased; };
            std::array<Touch, 26> touch;
            int touches = 0;
            for (int k = 0; k < 27; k++) {
                if (k == 13) continue;
                const V r = t.now.way({h.x * float(k % 3 - 1), h.y * float(k / 3 % 3 - 1), h.z * float(k / 9 - 1)});
                const float l = length(r);
                V n;
                const float at = first(close_, t.now.at, r * ((l + 0.003f) / l), &n);
                if (at >= 1) continue;
                const float deep = -dot(n, r) * (1 - at * (l + 0.003f) / l), into = -dot(n, t.speed + cross(t.spin, r));
                const V arm = cross(r, n);
                touch[size_t(touches++)] = {r, n, deep, deep < 0 ? deep / step : into > 0.6f ? into * 0.3f : 0.0f, 0, 1 / (1 + dot(arm, turns(arm)))};
            }
            for (int pass = 0; pass < 8; pass++) for (int k = 0; k < touches; k++) {
                Touch& c = touch[size_t(k)];
                const auto push = [&](const V& by) { t.speed = t.speed + by, t.spin = t.spin + turns(cross(c.r, by)); };
                const float into = -dot(c.n, t.speed + cross(t.spin, c.r)), more = std::max((into + c.back) * c.eased, -c.push); // (back: how fast it is to come away; below 0: how fast it may still come nearer)
                c.push += more, push(c.n * more);
                const V along = t.speed + cross(t.spin, c.r), slip = along - c.n * dot(along, c.n);
                const float fast = length(slip);
                if (fast < 1e-5f) continue;
                const V way = slip * (1 / fast), arm = cross(c.r, way);
                push(way * -std::min(fast / (1 + dot(arm, turns(arm))), 0.5f * std::max(more, c.push * 0.125f)));
            }
            V out;
            for (int k = 0; k < touches; k++) if (const Touch& c = touch[size_t(k)]; c.deep > 0.0005f) {
                const float lacks = std::min(c.deep, 0.02f) * 0.5f - dot(out, c.n);
                if (lacks > 0) out = out + c.n * lacks;
            }
            t.spin = t.spin * std::exp(-step * (touches ? 2.5f : 0.2f)), limit(t.spin, 40);
            // Its middle never goes through anything.
            V way = t.speed * step + out, n;
            if (const float at = first(close_, t.now.at, way * 1.05f, &n); at < 1) way = way * std::max(at - 0.1f, 0.0f), t.speed = t.speed - n * (dot(t.speed, n) * 1.3f);
            t.now.at = t.now.at + way;
            turn(t.now, t.spin * step);
            const bool rests = touches >= 3 && length(t.speed) < 0.06f && length(t.spin) * length(h) < 0.06f;
            near->still = rests ? near->still + step : 0;
        }
        if (near->still > 0.4f || t.now.at.y < t.rest.at.y - 30) { // (at rest; or fallen out of the world: back where it was)
            if (near->still <= 0.4f) t.out = false;
            t.awake = false, t.speed = t.spin = {};
            std::erase_if(near_things_, [&](const Solid& x) { return x.of == me; });
        }
    }

    struct Was { Stand at; float dt = 0; };
    struct Solid { int of; V at; float age; std::vector<Triangle> solid; float still = 0; };
    struct Seen { int of; bool is; float age; };
    static constexpr size_t kKept = 8;
    static constexpr float kFast = 9; // metres a second, on the way to the hand
    std::vector<std::pair<float, int>> line_; // what a hand points at, the straightest first
    std::vector<Seen> seen_;
    bool asked_ = false;
    Stand from_[2], to_[2]; // on its way, in the hand's space
    float flies_[2] = {}, flown_[2] = {}; // seconds it takes, 0: it is there; and since when
    std::vector<Solid> near_things_; // what is solid about each that is awake
    std::vector<Triangle> close_;
    int held_[2] = {-1, -1}, near_[2] = {-1, -1}, points_[2] = {-1, -1};
    bool quiet_[2] = {};
    bool closed_[2] = {true, true};
    Stand in_[2]; // it, in the hand's space
    V pull_[2];
    const Grip* grip_[2] = {};
    std::array<Was, kKept> was_[2];
    size_t count_[2] = {};
};

} // namespace iso
