#include "render/hand_rig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace iso {
namespace {

// The skeleton's bones for the left hand; the right's are kOther further on. The fingers have three each, from the root.
constexpr int kForearm = 5, kWrist = 8, kPalm = 9, kOther = 23, kFingers[5] = {22, 10, 13, 19, 16};

// Turned about an axis of length 1 through `about`, by an angle.
struct Turn { gr::Vec3 axis, about; float c, s; };
gr::Vec3 turned(const gr::Vec3& v, const Turn& t) { return v * t.c + gr::cross(t.axis, v) * t.s + t.axis * (gr::dot(t.axis, v) * (1 - t.c)); }

// An affine map as where three ways and the origin go.
struct Map {
    gr::Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, at;
    gr::Vec3 way(const gr::Vec3& v) const { return x * v.x + y * v.y + z * v.z; }
    gr::Vec3 point(const gr::Vec3& p) const { return way(p) + at; }
    Map after(const Turn& t) const { // the turn first, then this
        Map m;
        m.x = way(turned({1, 0, 0}, t)), m.y = way(turned({0, 1, 0}, t)), m.z = way(turned({0, 0, 1}, t));
        m.at = point(t.about - turned(t.about, t));
        return m;
    }
    void put(float* out) const {
        const float rows[12] = {x.x, y.x, z.x, at.x, x.y, y.y, z.y, at.y, x.z, y.z, z.z, at.z};
        std::copy_n(rows, 12, out);
    }
};

// Each joint's bend in turn, from the root: what a finger's bones go through, on top of where the hand has them.
template <typename Each> void curl(const HandRig::Hand& rest, const float (&bent)[5][3], float across, const Map& whole, Each each) {
    constexpr float kMost[2][3] = {{0.35f, 0.6f, 0.8f}, {1.15f, 1.45f, 0.8f}}, kAcross = 0.9f; // radians, a joint: the thumb's, the others'
    for (int f = 0; f < 5; f++) {
        Map at = whole;
        // The way it bends: into the palm; the thumb across it.
        const gr::Vec3 into = f ? rest.palm : gr::normalize(rest.palm * 0.7f - rest.thumb * 0.7f);
        if (const float a = across * kAcross; !f && a != 0) at = at.after({gr::normalize(gr::cross(rest.thumb, rest.palm)), rest.joints[0][0], std::cos(a), std::sin(a)});
        for (int k = 0; k < 3; k++) {
            const gr::Vec3 along = (k < 2 ? rest.joints[f][k + 1] : rest.tips[f]) - rest.joints[f][k];
            const float angle = std::clamp(bent[f][k], -0.3f, k ? 1.0f : HandRig::kMostBent) * kMost[f ? 1 : 0][k];
            at = at.after({gr::normalize(gr::cross(gr::normalize(along), into)), rest.joints[f][k], std::cos(angle), std::sin(angle)});
            each(f, k, at);
        }
    }
}

} // namespace

HandRig::Fingers HandRig::fingers(int hand, const float (&bent)[5][3], float across) const {
    const Hand& rest = hands_[hand];
    Fingers out;
    curl(rest, bent, across, Map{}, [&](int f, int k, const Map& at) {
        if (!k) out.at[f][0] = rest.joints[f][0];
        out.at[f][k + 1] = at.point(k < 2 ? rest.joints[f][k + 1] : rest.tips[f]);
    });
    return out;
}

gr::Vec3 HandRig::tip(int hand, const HandPose& held, int finger) const {
    const Hand& rest = hands_[hand];
    const gr::Vec3 ahead = gr::normalize(held.ahead), thumb = gr::normalize(held.thumb - ahead * gr::dot(held.thumb, ahead)), palm = gr::cross(ahead, thumb) * (hand ? 1.0f : -1.0f); // (as `pose` has them)
    const float straight[5][3] = {};
    const gr::Vec3 v = fingers(hand, straight, 0).at[finger][3] - rest.middle;
    return held.at + (ahead * gr::dot(rest.ahead, v) + thumb * gr::dot(rest.thumb, v) + palm * gr::dot(rest.palm, v)) * held.size;
}

bool HandRig::of_hands(const Mesh& mesh) {
    if (mesh.bones.empty()) return false;
    for (size_t v = 0; v < mesh.bones.size(); v++) for (size_t k = 0; k < 4; k++) {
        const int b = mesh.bones[v][k], one = b >= kForearm + kOther ? b - kOther : b; // (the bones 25 to 27 are no hand's)
        if (mesh.weights[v][k] > 8 && (one < kWrist - 1 || one > 24)) return false;
    }
    return true;
}

bool HandRig::of_arms(const Mesh& mesh) {
    if (mesh.bones.empty()) return false;
    bool arm = false;
    for (size_t v = 0; v < mesh.bones.size(); v++) for (size_t k = 0; k < 4; k++) {
        const int b = mesh.bones[v][k], one = b >= kForearm + kOther ? b - kOther : b;
        if (mesh.weights[v][k] > 8 && (one < kForearm || one > kPalm)) return false;
        arm |= mesh.weights[v][k] > 200 && one == kForearm;
    }
    return arm;
}

Mesh HandRig::cut(const Mesh& arms, Mesh& closing) const {
    Mesh out;
    closing = {};
    const std::array<uint8_t, 4> all{255, 0, 0, 0};
    auto side_of = [&](size_t v) { return hands_[0].middle.x * arms.positions[v][0] > 0 ? 0 : 1; };
    auto over = [&](size_t v) { // metres before the cut, to the hand's side
        const Hand& h = hands_[side_of(v)];
        const auto& p = arms.positions[v];
        return gr::dot(gr::Vec3{p[0], p[1], p[2]} - h.middle, h.ahead) + kCut;
    };
    // A vertex some of the way from one to another.
    auto put = [&](size_t a, size_t b, float share) {
        auto mix = [&](const auto& from, auto& to) {
            if (from.size() != arms.positions.size()) return;
            auto x = from[a];
            for (size_t k = 0; k < x.size(); k++) x[k] += (from[b][k] - x[k]) * share;
            to.push_back(x);
        };
        mix(arms.positions, out.positions), mix(arms.normals, out.normals), mix(arms.tangents, out.tangents);
        mix(arms.colors, out.colors), mix(arms.uvs, out.uvs), mix(arms.lightmap, out.lightmap);
        out.sides.push_back(arms.sides.size() == arms.positions.size() ? arms.sides[a] : 1);
        out.bones.push_back({uint8_t(kWrist + side_of(a) * kOther), 0, 0, 0}), out.weights.push_back(all);
        return uint16_t(out.positions.size() - 1);
    };
    std::vector<int> kept(arms.positions.size(), -1);
    std::map<std::pair<size_t, size_t>, uint16_t> between; // the vertices made on the edges that are cut
    std::vector<uint16_t> rims[2];
    for (size_t t = 0; t + 2 < arms.indices.size(); t += 3) {
        std::vector<uint16_t> shape;
        for (size_t k = 0; k < 3; k++) {
            const size_t a = arms.indices[t + k], b = arms.indices[t + (k + 1) % 3];
            const float x = over(a), y = over(b);
            if (x >= 0) {
                if (kept[a] < 0) kept[a] = put(a, a, 0);
                shape.push_back(uint16_t(kept[a]));
            }
            if ((x >= 0) == (y >= 0)) continue;
            const auto [at, fresh] = between.try_emplace({std::min(a, b), std::max(a, b)}, uint16_t(0));
            if (fresh) at->second = put(a, b, x / (x - y)), rims[side_of(a)].push_back(at->second);
            shape.push_back(at->second);
        }
        for (size_t k = 2; k < shape.size(); k++) out.indices.insert(out.indices.end(), {shape[0], shape[k - 1], shape[k]});
    }
    for (int h = 0; h < 2; h++) {
        const Hand& hand = hands_[h];
        if (rims[h].size() < 3) continue;
        gr::Vec3 middle;
        auto at = [&](uint16_t v) { const auto& p = out.positions[v]; return gr::Vec3{p[0], p[1], p[2]}; };
        for (uint16_t v : rims[h]) middle = middle + at(v) * (1.0f / float(rims[h].size()));
        auto angle = [&](uint16_t v) { const gr::Vec3 d = at(v) - middle; return std::atan2(gr::dot(d, hand.thumb), gr::dot(d, hand.palm)); };
        std::sort(rims[h].begin(), rims[h].end(), [&](uint16_t a, uint16_t b) { return angle(a) < angle(b); });
        auto add = [&](const gr::Vec3& p) {
            closing.positions.push_back({p.x, p.y, p.z}), closing.normals.push_back({-hand.ahead.x, -hand.ahead.y, -hand.ahead.z}), closing.uvs.push_back({0, 0}), closing.sides.push_back(1);
            closing.bones.push_back({uint8_t(kWrist + h * kOther), 0, 0, 0}), closing.weights.push_back(all);
            return uint16_t(closing.positions.size() - 1);
        };
        const uint16_t center = add(middle);
        for (uint16_t v : rims[h]) add(at(v));
        const size_t n = rims[h].size();
        for (size_t k = 0; k < n; k++) closing.indices.insert(closing.indices.end(), {center, uint16_t(center + 1 + k), uint16_t(center + 1 + (k + 1) % n)});
    }
    return out;
}

Mesh HandRig::close(const Mesh& glove) const {
    Mesh out;
    for (int h = 0; h < 2; h++) {
        const Hand& hand = hands_[h];
        std::vector<std::array<float, 2>> rim; // where its triangles go through the plane: toward the thumb, out of the palm
        const auto at = [&](size_t v) { const auto& p = glove.positions[v]; return gr::Vec3{p[0], p[1], p[2]} - hand.middle; };
        for (size_t t = 0; t + 2 < glove.indices.size(); t += 3) for (size_t k = 0; k < 3; k++) {
            const gr::Vec3 a = at(glove.indices[t + k]), b = at(glove.indices[t + (k + 1) % 3]);
            const float x = gr::dot(a, hand.ahead) + kCuff, y = gr::dot(b, hand.ahead) + kCuff;
            if ((x >= 0) == (y >= 0) || glove.positions[glove.indices[t + k]][0] * hand.middle.x <= 0) continue;
            const gr::Vec3 p = a + (b - a) * (x / (x - y));
            rim.push_back({gr::dot(p, hand.thumb), gr::dot(p, hand.palm)});
        }
        if (rim.size() < 8) continue;
        // The hull about them: the glove has an inside too.
        std::sort(rim.begin(), rim.end());
        std::vector<std::array<float, 2>> hull;
        const auto turns = [](const auto& a, const auto& b, const auto& c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); };
        for (int side = 0; side < 2; side++, std::reverse(rim.begin(), rim.end())) {
            const size_t first = hull.size();
            for (const auto& p : rim) {
                while (hull.size() >= first + 2 && turns(hull[hull.size() - 2], hull.back(), p) <= 0) hull.pop_back();
                hull.push_back(p);
            }
            hull.pop_back();
        }
        const uint16_t from = uint16_t(out.positions.size());
        for (const auto& p : hull) {
            const gr::Vec3 v = hand.middle - hand.ahead * kCuff + (hand.thumb * p[0] + hand.palm * p[1]) * 0.985f;
            out.positions.push_back({v.x, v.y, v.z}), out.normals.push_back({-hand.ahead.x, -hand.ahead.y, -hand.ahead.z}), out.uvs.push_back({0, 0}), out.sides.push_back(1);
            out.bones.push_back({uint8_t(kWrist + h * kOther), 0, 0, 0}), out.weights.push_back({255, 0, 0, 0});
        }
        for (size_t k = 2; k < hull.size(); k++) out.indices.insert(out.indices.end(), {from, uint16_t(from + k - 1), uint16_t(from + k)});
    }
    return out;
}

bool HandRig::measure(const Mesh& mesh) {
    ready_ = false;
    std::array<std::array<double, 4>, kBones> middle{};
    std::map<std::pair<int, int>, std::array<double, 4>> shared; // where two bones bend the same: the joint between them
    for (size_t v = 0; v < mesh.bones.size(); v++) for (size_t i = 0; i < 4; i++) {
        const int a = mesh.bones[v][i];
        const double w = mesh.weights[v][i] / 255.0;
        if (w <= 0 || a >= kBones) continue;
        for (size_t k = 0; k < 3; k++) middle[size_t(a)][k] += double(mesh.positions[v][k]) * w;
        middle[size_t(a)][3] += w;
        for (size_t j = 0; j < 4; j++) {
            const int b = mesh.bones[v][j];
            const double both = w * mesh.weights[v][j] / 255.0;
            if (b <= a || both <= 0) continue;
            auto& s = shared[{a, b}];
            for (size_t k = 0; k < 3; k++) s[k] += double(mesh.positions[v][k]) * both;
            s[3] += both;
        }
    }
    auto mean = [](const std::array<double, 4>& s) { return gr::Vec3{float(s[0] / s[3]), float(s[1] / s[3]), float(s[2] / s[3])}; };
    for (int h = 0; h < 2; h++) {
        Hand& hand = hands_[h];
        const int by = h * kOther;
        auto of = [&](int bone, gr::Vec3& out) { const auto& s = middle[size_t(bone + by)]; if (s[3] <= 0) return false; out = mean(s); return true; };
        auto between = [&](int a, int b, gr::Vec3& out) { const auto it = shared.find({std::min(a, b) + by, std::max(a, b) + by}); if (it == shared.end()) return false; out = mean(it->second); return true; };
        gr::Vec3 wrist, last;
        if (!of(kWrist, wrist)) return false;
        for (int f = 0; f < 5; f++) {
            if (!between(kPalm, kFingers[f], hand.joints[f][0]) && !between(kWrist, kFingers[f], hand.joints[f][0])) return false;
            if (!between(kFingers[f], kFingers[f] + 1, hand.joints[f][1]) || !between(kFingers[f] + 1, kFingers[f] + 2, hand.joints[f][2]) || !of(kFingers[f] + 2, last)) return false;
            hand.tips[f] = last + (last - hand.joints[f][2]); // (the last bone's middle is half way there)
        }
        const gr::Vec3 knuckles = (hand.joints[1][0] + hand.joints[2][0] + hand.joints[3][0] + hand.joints[4][0]) * 0.25f;
        hand.ahead = gr::normalize(knuckles - wrist);
        const gr::Vec3 side = hand.joints[1][0] - hand.joints[4][0];
        hand.thumb = gr::normalize(side - hand.ahead * gr::dot(side, hand.ahead));
        // (the game's world is left-handed: this sign, and the same in pose())
        hand.palm = gr::cross(hand.ahead, hand.thumb) * (h ? 1.0f : -1.0f);
        hand.middle = wrist * 0.3f + knuckles * 0.7f + hand.palm * 0.028f; // (what is held lies on the palm, not in it)
        // How thick it all is: the vertices of each bone, about it.
        std::vector<float> palm;
        for (int f = 0; f < 5; f++) for (int k = 0; k < 3; k++) {
            const gr::Vec3 a = hand.joints[f][k], b = (k < 2 ? hand.joints[f][k + 1] : hand.tips[f]) - a;
            float sum = 0, count = 0;
            for (size_t v = 0; v < mesh.bones.size(); v++) for (size_t i = 0; i < 4; i++) if (mesh.bones[v][i] == kFingers[f] + k + by && mesh.weights[v][i] > 150) {
                const gr::Vec3 p = gr::Vec3{mesh.positions[v][0], mesh.positions[v][1], mesh.positions[v][2]} - a;
                const float t = std::clamp(gr::dot(p, b) / std::max(gr::dot(b, b), 1e-9f), 0.0f, 1.0f);
                sum += gr::length(p - b * t), count++;
            }
            hand.flesh[f][k] = count ? std::clamp(sum / count, 0.004f, 0.016f) : 0.008f;
        }
        for (size_t v = 0; v < mesh.bones.size(); v++) if (mesh.weights[v][0] > 100 && (mesh.bones[v][0] == kPalm + by || mesh.bones[v][0] == kWrist + by)) {
            const gr::Vec3 p = gr::Vec3{mesh.positions[v][0], mesh.positions[v][1], mesh.positions[v][2]} - hand.middle;
            if (std::abs(gr::dot(p, hand.ahead)) < 0.02f && std::abs(gr::dot(p, hand.thumb)) < 0.025f) palm.push_back(gr::dot(p, hand.palm));
        }
        std::sort(palm.begin(), palm.end());
        hand.skin = palm.empty() ? -0.013f : std::clamp(palm[palm.size() * 9 / 10], -0.025f, 0.0f);
    }
    return ready_ = true;
}

void HandRig::pose(const HandPose (&hands)[2], float* out) const {
    for (int b = 0; b < kBones; b++) Map{{}, {}, {}, hands[hands[0].is ? 0 : 1].at}.put(out + b * 12);
    if (!ready_) return;
    for (int h = 0; h < 2; h++) {
        const Hand& rest = hands_[h];
        const HandPose& to = hands[h];
        const int by = h * kOther;
        if (!to.is) {
            for (int b = kForearm; b <= 24; b++) Map{{}, {}, {}, to.at}.put(out + (b + by) * 12);
            continue;
        }
        const gr::Vec3 ahead = gr::normalize(to.ahead), thumb = gr::normalize(to.thumb - ahead * gr::dot(to.thumb, ahead)), palm = gr::cross(ahead, thumb) * (h ? 1.0f : -1.0f);
        Map whole;
        auto carried = [&](const gr::Vec3& v) { return ahead * gr::dot(rest.ahead, v) + thumb * gr::dot(rest.thumb, v) + palm * gr::dot(rest.palm, v); };
        whole.x = carried({1, 0, 0}), whole.y = carried({0, 1, 0}), whole.z = carried({0, 0, 1});
        whole.x = whole.x * to.size, whole.y = whole.y * to.size, whole.z = whole.z * to.size;
        whole.at = to.at - whole.way(rest.middle);
        for (int b = kForearm; b <= kPalm; b++) whole.put(out + (b + by) * 12);
        curl(rest, to.bent, to.across, whole, [&](int f, int k, const Map& at) { at.put(out + (kFingers[f] + k + by) * 12); });
    }
}

} // namespace iso
