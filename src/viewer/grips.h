#pragma once

// How a hand holds a thing of any shape, worked out from the thing itself: docs/VR_MOMENTS.md, "How a thing sits in the hand". A few ways that people hold
// things are each tried at many places and angles; the thing is brought to the palm, each finger closes joint by joint until it
// touches; and those are kept that touch well from more than one side and go into nothing.

#include "render/hand_rig.h"
#include "viewer/card.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace iso {

struct Grip {
    Stand in;                // the thing's box in the hand's space (OpenXR's grip: -y ahead, -z the thumb's side)
    float bent[5][3], across; // HandPose's
    float good = 0;          // about 1: well held
    const char* way = "";
    float touching = 0, balance = 0, inside = 0, off = 0; // what that is made of
};

class Grips {
public:
    using V = gt3r::render::Vec3;
    using Triangle = std::array<V, 3>;

    // `solid`: the thing's triangles in its box's space (from its middle, axes of length 1); `half`: the box; `mirrored`: whether that space's third axis
    // is not the first two's cross product; `name`: some kinds have a way of their own; `size`: HandPose's. The best first, no two alike.
    static std::vector<Grip> find(const HandRig& rig, int hand, const std::vector<Triangle>& solid, const V& half, bool mirrored, const std::string& name = {}, float size = 1) {
        if (size != 1) { // a larger hand on a thing is this hand on a smaller one
            std::vector<Triangle> smaller = solid;
            for (Triangle& t : smaller) for (V& p : t) p = p * (1 / size);
            std::vector<Grip> out = find(rig, hand, smaller, half * (1 / size), mirrored, name);
            for (Grip& g : out) g.in.at = g.in.at * size;
            return out;
        }
        Grips g(rig, hand, solid, half, mirrored);
        for (const char* tool : {"WRENCH", "HAMMER", "SPANNER", "SCREWDRIVER", "AXE_", "CROWBAR"}) g.tool_ |= name.find(tool) != std::string::npos;
        for (const char* neck : {"BOTTLE", "KETCHUP"}) g.bottle_ |= name.find(neck) != std::string::npos; // (by its neck is as good)
        g.by_top_ = name.find("GAMEPAD") != std::string::npos; // (a stick on a box)
        for (const Authored& a : kAuthored) if (name.find(a.of) != std::string::npos) return g.as_authored(a);
        g.try_all();
        // Roughly first, by some of its points; then the best of those again, by all of them.
        std::sort(g.found_.begin(), g.found_.end(), [](const Found& a, const Found& b) { return a.good > b.good; });
        std::vector<Found> again;
        for (const Found& f : g.found_) {
            if (again.size() >= 40 || f.good < g.found_[0].good - 0.5f) break;
            if (std::none_of(again.begin(), again.end(), [&](const Found& o) { return angle(o.in, f.in) < 0.3f && gt3r::render::length(o.in.at - f.in.at) < 0.012f; })) again.push_back(f);
        }
        g.found_.clear(), g.most_ = -1e9f, g.every_ = 1, g.steps_ = kSteps;
        for (const Found& f : again) g.attempt(f.by, f.put, f.gap, f.close, f.with_palm);
        return g.best();
    }

    // Set by hand, for what is held often or looked at closely: all other things are worked out. It is a bar in a fist: which of the thing's axes goes to the
    // thumb's side (and which way), where the middle of the thing is, from the middle of the hand ahead and to the thumb's side, how deep the bar is let into the palm, how far
    // it leans ahead (radians), and the fingers. The same for both hands.
    struct Authored { const char* of; int axis; float up, ahead, thumb, into, lean; float bent[5][3], across; };
    static constexpr Authored kAuthored[] = {
        // Flares, the lit end up: as they lie about, and as the game holds them. The fingers' last joints lie along it, the thumb is folded over them.
        {"WEAPONS\\FLARE\\BASE_TP", 2, 1, 0.025f, 0.03f, 0.0034f, 0.23f, {{0.98f, 0.97f, -0.3f}, {0.54f, 1.0f, 0.97f}, {0.60f, 1.0f, 0.71f}, {0.72f, 0.91f, 0.98f}, {0.80f, 0.85f, 0.81f}}, 0.54f},
        {"WEAPONS\\FLARE\\BASE", 1, 1, 0.025f, 0.03f, 0.0034f, 0.23f, {{0.98f, 0.97f, -0.3f}, {0.54f, 1.0f, 0.97f}, {0.60f, 1.0f, 0.71f}, {0.72f, 0.91f, 0.98f}, {0.80f, 0.85f, 0.81f}}, 0.54f},
    };
    // The one nearest to how the hand is about the thing already.
    static const Grip* nearest(const std::vector<Grip>& all, const Stand& in) {
        const Grip* best = nullptr;
        float least = 1e9f;
        for (const Grip& g : all) {
            const float cost = angle(g.in, in) + gt3r::render::length(g.in.at - in.at) * 4 - g.good * 1.5f;
            if (cost < least) least = cost, best = &g;
        }
        return best;
    }
    static float angle(const Stand& a, const Stand& b) {
        using gt3r::render::dot;
        return std::acos(std::clamp((dot(a.x, b.x) + dot(a.y, b.y) + dot(a.z, b.z) - 1) / 2, -1.0f, 1.0f));
    }

private:
    struct Way { const char* name; float from[5][3], to[5][3]; float bias; bool anywhere = false; }; // how the fingers start, and how far they would close
    static constexpr int kSteps = 16, kKept = 10;

    Grips(const HandRig& rig, int hand, const std::vector<Triangle>& solid, const V& half, bool mirrored)
        : rig_(rig), rest_(rig.at_rest(hand)), hand_(hand), half_{half.x, half.y, half.z}, mirrored_(mirrored) {
        // The skin as points, so many to the area.
        float area = 0;
        for (const Triangle& t : solid) area += gt3r::render::length(gt3r::render::cross(t[1] - t[0], t[2] - t[0])) / 2;
        const float each = std::max(area / 2500, 0.004f * 0.004f);
        float owed = each / 2;
        unsigned n = 0;
        for (const Triangle& t : solid) {
            owed += gt3r::render::length(gt3r::render::cross(t[1] - t[0], t[2] - t[0])) / 2;
            for (; owed >= each; owed -= each, n++) {
                float u = std::fmod(0.5f + 0.7548777f * float(n % 4096), 1.0f), v = std::fmod(0.5f + 0.5698403f * float(n % 4096), 1.0f);
                if (u + v > 1) u = 1 - u, v = 1 - v;
                skin_.push_back(t[0] + (t[1] - t[0]) * u + (t[2] - t[0]) * v);
            }
        }
        hold_.at = rest_.middle, hold_.y = rest_.ahead * -1.0f, hold_.z = rest_.thumb * -1.0f, hold_.x = gt3r::render::cross(hold_.y, hold_.z) * -1.0f;
        for (int f = 0; f < 5; f++) knuckle_ = std::max(knuckle_, f ? ahead(rest_.joints[f][0]) : -1.0f);
    }
    float ahead(const V& p) const { return gt3r::render::dot(p - rest_.middle, rest_.ahead); }

    // The thing with two of its axes along two ways (at right angles) of the hand's, its middle so far ahead, to the thumb's side, and out of the palm.
    struct Put { V axes[3], at; };
    Put put(int one, const V& along, int two, const V& across, const V& at) const {
        Put p;
        p.axes[one] = along, p.axes[two] = across;
        const int three = 3 - one - two;
        const bool turned = (one + 1) % 3 == two; // one, two, three go round
        p.axes[three] = gt3r::render::cross(along, across) * (turned != mirrored_ ? 1.0f : -1.0f);
        p.at = rest_.middle + rest_.ahead * at.x + rest_.thumb * at.y + rest_.palm * at.z;
        return p;
    }

    std::vector<Grip> as_authored(const Authored& a) const {
        using namespace gt3r::render;
        const int M = (a.axis + 1) % 3, N = (a.axis + 2) % 3;
        const V along = rest_.thumb * std::cos(a.lean) + rest_.ahead * std::sin(a.lean), side = normalize(cross(along, rest_.palm));
        // The bar itself, by what there is of it below the thing's middle: a tag or a catch puts the box's middle beside it.
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (const V& q : skin_) {
            const float v[3] = {q.x, q.y, q.z}, at = v[a.axis] * a.up / half_[a.axis];
            if (at > -0.2f || at < -0.6f) continue;
            for (int k = 0; k < 2; k++) lo[k] = std::min(lo[k], v[k ? N : M]), hi[k] = std::max(hi[k], v[k ? N : M]);
        }
        Put p = put(a.axis, along * a.up, M, side, {a.ahead, a.thumb, rest_.skin + (hi[0] - lo[0] + hi[1] - lo[1]) / 4 - a.into});
        p.at = p.at - p.axes[M] * ((lo[0] + hi[0]) / 2) - p.axes[N] * ((lo[1] + hi[1]) / 2);
        Grip g;
        std::copy_n(&a.bent[0][0], 15, &g.bent[0][0]), g.across = a.across, g.good = 1, g.way = "authored";
        g.in = hold_.inverse() * Stand{p.at, p.axes[0], p.axes[1], p.axes[2]};
        return {g};
    }

    struct Found : Grip { Way by; Put put; float gap; bool close, with_palm; };

    // Brings it to the palm, closes the fingers, and keeps it if it is any good. `gap`: left between it and the palm. close: brought to the palm at all.
    void attempt(const Way& way, const Put& from, float gap, bool close, bool with_palm = true) {
        using namespace gt3r::render;
        Put p = from;
        points_.clear();
        for (size_t i = 0; i < skin_.size(); i += every_) points_.push_back(p.at + p.axes[0] * skin_[i].x + p.axes[1] * skin_[i].y + p.axes[2] * skin_[i].z);
        // The palm is a plate, thicker at the wrist's end of the thumb's side; the wrist and the arm go on behind it.
        const auto over = [&](const V& q) { // how far a point is out of it, or a lot where there is no palm
            const V d = q - rest_.middle;
            const float a = dot(d, rest_.ahead), t = dot(d, rest_.thumb);
            if (a > knuckle_ || a < -0.22f || std::abs(t) > (a < -0.06f ? 0.032f : 0.042f)) return 1e9f;
            const float ball = a < 0.0f && t > 0 ? std::min(t / 0.03f, 1.0f) * 0.012f : 0; // (the thumb's ball)
            return dot(d, rest_.palm) - rest_.skin - ball;
        };
        float least = 1e9f;
        for (const V& q : points_) least = std::min(least, over(q));
        if (least > 1e8f) { if (close) return; least = gap; }
        if (close || least < 0) {
            const V by = rest_.palm * (gap - least);
            p.at = p.at + by;
            for (V& q : points_) q = q + by;
            least = gap;
        }
        const bool palm = with_palm && least < 0.004f;

        // (held far from its middle it would turn in the hand)
        const V middle = p.at - rest_.middle;
        const float off = length(middle - rest_.palm * dot(middle, rest_.palm)) + std::max(dot(middle, rest_.palm) - 0.05f, 0.0f) * (std::strcmp(way.name, "flat") ? 0.7f : 0.2f);
        // What stands is held upright: its top to the thumb, or up from the open hand.
        const V& top = p.axes[1];
        const bool stands = half_[1] > std::min(half_[0], half_[2]);
        const float over_head = tool_ ? 0 : std::max(stands ? -dot(top, rest_.thumb) : 0.0f, !std::strcmp(way.name, "flat") ? -dot(top, rest_.palm) : 0.0f) * 0.5f; // (more than `best` lets through)
        const bool on_end = std::abs(dot(top, rest_.palm)) > 0.7f && (!std::strcmp(way.name, "flat") || !std::strcmp(way.name, "over")); // (standing on the hand, or under it)
        const float lies = stands && !tool_ && !on_end ? 0.45f * (1 - std::max(dot(top, rest_.thumb), 0.0f)) : stands && on_end ? (half_[1] > 0.1f ? 0.3f : 0.15f) : 0;
        const float costs = off * (way.anywhere ? 0.6f : bottle_ ? 2.0f : 5.0f) + way.bias + std::max(over_head, 0.0f) + lies;
        const float at_most = 1.1f - costs; // (what it could still come to: no use going on far below the best)
        if (at_most < most_ - 0.45f) return;
        Found g;
        g.by = way, g.put = from, g.gap = gap, g.close = close, g.with_palm = with_palm;
        g.way = way.name;
        V push = palm ? rest_.palm * 1.5f : V{};
        float pushes = palm ? 1.5f : 0, inside = 0, touching = 0;
        bool thumb = false;
        for (int f = 1; f < 5; f++) if (const Closed c = shut(way, f, 0); true) {
            std::copy_n(c.bent, 3, g.bent[f]), inside += c.inside;
            if (c.touches) push = push + c.toward, pushes += 1, touching += f == 4 ? 0.5f : 1;
        }
        if (at_most - inside * 25 - (3.5f - touching) * 0.1f < most_ - 0.45f) return;
        Closed best;
        float most = -1e9f;
        for (const float across : {0.0f, 0.8f, -0.4f, 0.4f, 1.2f}) {
            if (every_ > 1 && (across < 0 || across == 0.4f)) continue; // (roughly: fewer)
            const Closed c = shut(way, 0, across);
            const float with = c.touches ? 1 - length(push + c.toward * 2) / (pushes + 2) : -c.gap * 10;
            if (const float good = with - c.inside * 40; good > most) most = good, best = c, g.across = across;
        }
        std::copy_n(best.bent, 3, g.bent[0]), inside += best.inside * 2, thumb = best.touches;
        if (thumb) push = push + best.toward * 2, pushes += 2;
        if (!touching || (!thumb && !palm)) return;
        const float balance = 1 - length(push) / pushes;
        g.good = 0.1f * touching + (thumb ? 0.25f : 0) + 0.5f * balance - inside * 25 - costs;
        g.touching = touching + (thumb ? 10.0f : 0), g.balance = balance, g.inside = inside, g.off = off;
        Stand is;
        is.at = p.at, is.x = p.axes[0], is.y = p.axes[1], is.z = p.axes[2];
        g.in = hold_.inverse() * is;
        found_.push_back(g), most_ = std::max(most_, g.good);
    }

    struct Closed { float bent[3] = {}, inside = 0, gap = 1; bool touches = false; V toward; }; // toward: which way it presses
    // One finger, closed until it touches: a joint stops as soon as the bone it moves, or one before that, is at the thing; those after go on.
    Closed shut(const Way& way, int f, float across) {
        using namespace gt3r::render;
        near_.clear();
        const V root = rest_.joints[f][0];
        const float reach = length(rest_.joints[f][1] - root) + length(rest_.joints[f][2] - rest_.joints[f][1]) + length(rest_.tips[f] - rest_.joints[f][2]) + 0.03f;
        for (const V& q : points_) if (const V d = q - root; dot(d, d) < reach * reach) near_.push_back(q);
        Closed c;
        float go[3] = {}; // how far of the way each joint has gone
        const auto pose = [&](const float (&at)[3]) {
            float bent[5][3] = {};
            for (int k = 0; k < 3; k++) bent[f][k] = way.from[f][k] + (way.to[f][k] - way.from[f][k]) * at[k];
            return rig_.fingers(hand_, bent, across);
        };
        // The bones' distance to the nearest point, less how thick the finger is there.
        const auto off = [&](const HandRig::Fingers& at, int k, V* to = nullptr) {
            const V a = at.at[f][k], b = at.at[f][k + 1] - a;
            const float scale = 1 / std::max(dot(b, b), 1e-9f);
            float least = 1e9f;
            V on;
            for (const V& q : near_) {
                const V d = q - a, l = d - b * std::clamp(dot(d, b) * scale, 0.0f, 1.0f);
                if (const float far = dot(l, l); far < least) least = far, on = l;
            }
            if (to) *to = on;
            return std::sqrt(least) - rest_.flesh[f][k] + (k ? 0.0f : f ? 0.004f : 0.008f); // (the flesh at the root of the thumb gives)
        };
        bool stopped[3] = {};
        const HandRig::Fingers open = pose(go);
        for (int k = 0; k < 3; k++) if (const float in = off(open, k); in < -0.001f) c.inside -= in;
        if (!near_.empty() && c.inside < 0.02f) for (int s = 0; s < steps_ && !(stopped[0] && stopped[1] && stopped[2]); s++) {
            float next[3];
            for (int k = 0; k < 3; k++) next[k] = stopped[k] ? go[k] : float(s + 1) / float(steps_);
            HandRig::Fingers at = pose(next);
            for (int k = 0; k < 3; k++) {
                if (stopped[k] || off(at, k) > 0) continue;
                for (int j = 0; j <= k; j++) stopped[j] = true, next[j] = go[j];
                at = pose(next);
            }
            std::copy_n(next, 3, go);
        } else if (near_.empty()) for (float& x : go) x = 0.6f; // (nothing there to hold: as it hangs)
        for (int k = 0; k < 3; k++) c.bent[k] = way.from[f][k] + (way.to[f][k] - way.from[f][k]) * go[k];
        if (near_.empty()) return c;
        const HandRig::Fingers at = pose(go);
        for (int k = 2; k >= 1; k--) { // (what holds is its tip, or the bone before that)
            V to;
            const float gap = off(at, k, &to);
            if (gap < c.gap - 0.001f) c.gap = gap, c.toward = normalize(to);
        }
        c.touches = c.gap < 0.005f;
        return c;
    }

    void try_all() {
        using namespace gt3r::render;
        const V A = rest_.ahead, T = rest_.thumb, P = rest_.palm;
        const auto round = [](const V& a, const V& b, int k, int of) { const float t = 6.2831853f * float(k) / float(of); return a * std::cos(t) + b * std::sin(t); };
        const auto tilted = [&](const V& a, const V& b, float by) { return a * std::cos(by) + b * std::sin(by); };
        const auto way = [&](const char* name, const float (&from)[2][3], const float (&to)[2][3], float bias) {
            Way w{name, {}, {}, bias};
            for (int f = 0; f < 5; f++) for (int k = 0; k < 3; k++) w.from[f][k] = from[f ? 1 : 0][k], w.to[f][k] = to[f ? 1 : 0][k];
            return w;
        };
        const Way wrap = way("wrap", {{-0.3f, 0, 0}, {-0.05f, 0, 0}}, {{1.5f, 1, 1}, {1.2f, 1, 1}}, 0);
        const Way cap = way("over", {{-0.3f, 0, 0}, {0, 0.1f, 0.1f}}, {{1.5f, 1, 1}, {1.4f, 1, 1}}, 0.2f);
        const Way slab = way("edge", {{-0.3f, 0, 0}, {0.35f, 0.02f, 0}}, {{1.5f, 0.5f, 0.6f}, {1.5f, 0.35f, 0.3f}}, 0.0f);
        const Way flat = way("flat", {{-0.3f, 0, 0}, {-0.1f, 0, 0}}, {{1.5f, 1, 1}, {1.2f, 1, 1}}, 0.15f);
        const float most = std::max({half_[0], half_[1], half_[2]});

        // What there is of it in a box of its own space: between which numbers along each axis. None: hi below lo.
        struct Piece { float lo[3], hi[3]; float half(int k) const { return (hi[k] - lo[k]) / 2; } float mid(int k) const { return (hi[k] + lo[k]) / 2; } bool any() const { return hi[0] >= lo[0]; } };
        const auto piece = [&](const float (&lo)[3], const float (&hi)[3]) {
            Piece p{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
            for (const V& q : skin_) {
                const float v[3] = {q.x, q.y, q.z};
                if (v[0] < lo[0] || v[0] > hi[0] || v[1] < lo[1] || v[1] > hi[1] || v[2] < lo[2] || v[2] > hi[2]) continue;
                for (int k = 0; k < 3; k++) p.lo[k] = std::min(p.lo[k], v[k]), p.hi[k] = std::max(p.hi[k], v[k]);
            }
            return p;
        };
        // As `put`, but so that this point of the thing is there.
        const auto put_at = [&](int one, const V& along, int two, const V& across, const V& at, const float (&of)[3]) {
            Put p = put(one, along, two, across, at);
            p.at = p.at - p.axes[0] * of[0] - p.axes[1] * of[1] - p.axes[2] * of[2];
            return p;
        };

        // A tool by its handle: the thicker end past the thumb, its flat in line with the knuckles.
        if (tool_) {
            const int L = half_[0] > half_[1] && half_[0] > half_[2] ? 0 : half_[1] > half_[2] ? 1 : 2, M = half_[(L + 1) % 3] > half_[(L + 2) % 3] ? (L + 1) % 3 : (L + 2) % 3;
            float wide[2];
            for (int end = 0; end < 2; end++) {
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                (end ? lo[L] : hi[L]) = (end ? 0.5f : -0.5f) * half_[L];
                const Piece is = piece(lo, hi);
                wide[end] = is.any() ? is.half(M) : 0;
            }
            const float head = wide[1] >= wide[0] ? 1.0f : -1.0f;
            for (const float at : {0.35f, 0.5f, 0.65f}) {
                const float here = -head * at * half_[L];
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                lo[L] = here - 0.04f, hi[L] = here + 0.04f;
                const Piece is = piece(lo, hi);
                if (!is.any() || is.half(M) > 0.05f) continue;
                float of[3] = {is.mid(0), is.mid(1), is.mid(2)};
                of[L] = here;
                Way w = wrap;
                w.name = "tool", w.bias = -0.2f, w.anywhere = true;
                for (const float to : {1.0f, -1.0f}) for (const float turn : {-0.35f, 0.0f, 0.35f}) for (const float on : {0.0f, 0.012f, 0.024f}) {
                    const V along = tilted(T, A, 0.17f), side = normalize(cross(along, P)), out = normalize(cross(side, along));
                    attempt(w, put_at(L, along * head, M, tilted(side, out, turn) * to, {on, 0, 0.1f + is.half(M)}, of), 0, true);
                }
            }
            if (!found_.empty()) return;
        }

        for (int L = 0; L < 3; L++) {
            const int M = (L + 1) % 3, N = (L + 2) % 3;
            const float thin = std::min(half_[M], half_[N]);
            // A fist round it, across the palm: wherever along it, it is thin enough for one.
            if (half_[L] > 0.025f) for (int slide = 0; slide < 7; slide++) {
                const float room = std::max(half_[L] - 0.04f, 0.0f), here = room * (float(slide) / 3 - 1);
                if (slide != 3 && room < 0.012f) continue;
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                lo[L] = here - 0.04f, hi[L] = here + 0.04f;
                const Piece is = piece(lo, hi);
                if (!is.any() || std::max(is.half(M), is.half(N)) > 0.07f || std::min(is.half(M), is.half(N)) > 0.056f || std::min(half_[L], 0.05f) < std::max(is.half(M), is.half(N)) * 0.7f) continue;
                float of[3] = {is.mid(0), is.mid(1), is.mid(2)};
                of[L] = here;
                const float wide = std::max(is.half(M), is.half(N));
                Way w = wrap;
                if (by_top_ && L == 1 && here > 0) w.anywhere = true, w.bias = -0.3f;
                for (const float up : {1.0f, -1.0f}) for (int k = 0; k < 8; k++) for (const auto& [on, gap] : {std::pair{0.012f, 0.0f}, {0.0f, 0.0f}, {0.024f, 0.0f}, {0.036f, 0.008f}, {0.024f, 0.008f}}) {
                    if (wide < 0.03f && gap > 0) continue;
                    const V along = tilted(T, A, 0.17f) * up, side = normalize(cross(along, P)), to = normalize(cross(side, along)); // (a fist's bar leans ahead a little)
                    attempt(w, put_at(L, along, M, round(side, to, k, 8), {on, 0, 0.1f + wide}, of), gap, true);
                }
            }
            // A handle at its side: what stands out there, if it is a bar.
            for (const int out : {M, N}) for (const float side : {1.0f, -1.0f}) {
                const int by = 3 - L - out;
                if (half_[out] < 0.03f) continue;
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                (side > 0 ? lo[out] : hi[out]) = side * (half_[out] - 0.016f);
                const Piece is = piece(lo, hi);
                if (!is.any() || is.half(by) > 0.018f || is.half(L) < 0.018f || is.half(L) > 0.09f) continue;
                // (with room for fingers behind it, or it is only the thing's own end)
                float behind[3] = {-1, -1, -1}, most_of[3] = {1, 1, 1};
                behind[L] = is.mid(L) - 0.012f, most_of[L] = is.mid(L) + 0.012f;
                behind[out] = side > 0 ? half_[out] - 0.034f : 0.022f - half_[out], most_of[out] = side > 0 ? half_[out] - 0.022f : 0.034f - half_[out];
                if (piece(behind, most_of).any()) continue;
                float of[3] = {is.mid(0), is.mid(1), is.mid(2)};
                Way w = wrap;
                w.name = "handle", w.bias = -0.15f, w.anywhere = true;
                for (const float up : {1.0f, -1.0f}) for (const float turn : {-0.5f, 0.0f, 0.5f}) for (const float on : {0.012f, 0.03f}) for (const float to : {-0.02f, 0.0f, 0.02f}) {
                    const V along = tilted(T, A, 0.17f) * up;
                    const V away = normalize(cross(cross(along, tilted(P, A, turn)), along));
                    attempt(w, put_at(L, along, out, away * -side, {on, to, 0.1f}, of), 0, true);
                }
            }
            // From over its end, the fingers down its sides.
            for (const float up : {1.0f, -1.0f}) {
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                if (up > 0) hi[L] = 0.06f - half_[L]; else lo[L] = half_[L] - 0.06f; // (the end at the palm: `up` is its axis out of the palm)
                const Piece is = piece(lo, hi);
                if (!is.any() || std::max(is.half(M), is.half(N)) > 0.056f || std::max(is.half(M), is.half(N)) < 0.012f) continue;
                float of[3] = {is.mid(0), is.mid(1), is.mid(2)};
                of[L] = 0;
                for (int k = 0; k < 8; k++) for (const float gap : {0.0f, 0.02f, 0.04f})
                    attempt(cap, put_at(L, P * up, M, round(A, T, k, 8), {0.018f, 0.004f, 0.1f + half_[L]}, of), gap, true);
            }
            // By an edge: the fingers along its far face, the thumb on the near one.
            for (const int in : {M, N}) for (const float side : {1.0f, -1.0f}) for (int slide = -1; slide < 2; slide++) {
                const int by = 3 - L - in;
                if (half_[in] < 0.022f || half_[in] < half_[L] || (slide && half_[by] < 0.09f)) continue;
                float lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
                const float here = float(slide) * (half_[by] - 0.045f);
                lo[by] = here - 0.04f, hi[by] = here + 0.04f;
                (side > 0 ? lo[in] : hi[in]) = side * std::max(half_[in] - 0.045f, -half_[in]);
                const Piece is = piece(lo, hi);
                if (!is.any() || is.half(L) > 0.052f || is.half(by) < 0.02f) continue;
                float of[3] = {is.mid(0), is.mid(1), is.mid(2)};
                of[in] = side > 0 ? is.hi[in] : is.lo[in];
                for (const float up : {1.0f, -1.0f}) for (const float gap : {0.004f, 0.02f, 0.035f}) {
                    Way w = slab;
                    w.bias += 0.05f * std::abs(float(slide)), w.anywhere = half_[L] < 0.04f && std::min(half_[in], half_[by]) > 0.055f; // (a plate, a book: no other way)
                    if (!w.anywhere) w.bias += 0.1f;
                    attempt(w, put_at(L, A * up, in, P * -side, {knuckle_ - 0.012f - is.half(L), 0, 0}, of), gap, true, false);
                }
            }
            // On the flat hand.
            if (half_[L] <= thin || most > 0.055f)
                for (const float up : {1.0f, -1.0f}) for (int k = 0; k < 8; k++) attempt(flat, put(L, P * up, M, round(A, T, k, 8), {0.02f, 0, 0.1f + half_[L]}), 0, true);
        }

        // Small things and thin ones: between the tips of the thumb and the first two fingers.
        int S = 0, G = 0;
        for (int k = 1; k < 3; k++) { if (half_[k] < half_[S]) S = k; if (half_[k] >= half_[G]) G = k; }
        const int B = 3 - S - G;
        if (S != G && half_[B] < 0.03f && half_[S] < 0.022f && half_[G] < 0.14f) {
            const float meets[5][3] = {{0.55f, 0.35f, 0.25f}, {0.75f, 0.5f, 0.4f}, {0.8f, 0.5f, 0.4f}, {0.95f, 0.75f, 0.5f}, {1.0f, 0.8f, 0.5f}};
            const float across = 1.0f;
            const HandRig::Fingers at = rig_.fingers(hand_, meets, across);
            const V thumb = at.at[0][3], finger = (at.at[1][3] + at.at[2][3]) * 0.5f, web = (rest_.joints[0][1] + rest_.joints[1][0]) * 0.5f;
            const V D = normalize(finger - thumb), middle = (finger + thumb) * 0.5f, back = normalize((web - middle) - D * dot(web - middle, D)), side = cross(D, back);
            Way pinch{"tips", {}, {}, half_[G] > 0.05f ? -0.1f : 0.0f};
            for (int f = 0; f < 5; f++) for (int k = 0; k < 3; k++) {
                pinch.from[f][k] = f < 3 ? meets[f][k] - (k ? 0.15f : 0.55f) : meets[f][k] * 0.8f;
                pinch.to[f][k] = std::min(meets[f][k] + (k ? 0.25f : 0.5f), 1.0f);
            }
            const float slides = std::max(half_[G] - 0.03f, 0.0f); // (a pen by its lower end, its other over the hand's web)
            for (const float up : {1.0f, -1.0f}) for (int k = 0; k < 8; k++) {
                const V along = round(back, side, k, 8);
                Put p = put(S, D * up, G, along, {});
                p.at = middle + along * (k == 0 || k == 7 || k == 1 ? slides : 0.0f);
                attempt(pinch, p, 0.002f, false, false);
            }
        }
    }

    std::vector<Grip> best() {
        std::sort(found_.begin(), found_.end(), [](const Found& a, const Found& b) { return a.good > b.good; });
        std::vector<Grip> out;
        if (std::getenv("ISO_GRIPS")) for (const char* way : {"wrap", "handle", "tool", "over", "edge", "flat", "tips"}) for (const Grip& g : found_) if (!std::strcmp(g.way, way)) {
            std::printf("   %s %.2f: touching %.1f, balance %.2f, inside %.1f mm, off %.0f mm\n", way, double(g.good), double(g.touching), double(g.balance), double(g.inside * 1000), double(g.off * 1000));
            break;
        }
        for (const Grip& g : found_) {
            if (out.size() >= size_t(kKept) || g.good < found_[0].good - 0.35f) break;
            if (std::none_of(out.begin(), out.end(), [&](const Grip& o) { return angle(o.in, g.in) < 0.6f && gt3r::render::length(o.in.at - g.in.at) < 0.03f; })) out.push_back(g);
        }
        return out;
    }

    const HandRig& rig_;
    const HandRig::Hand& rest_;
    int hand_;
    float half_[3], knuckle_ = -1;
    bool mirrored_, tool_ = false, by_top_ = false, bottle_ = false;
    Stand hold_; // the hand's space, at rest
    std::vector<V> skin_, points_, near_;
    std::vector<Found> found_;
    size_t every_ = 7;
    int steps_ = 8;
    float most_ = -1e9f; // the best so far
};

} // namespace iso
