#pragma once

// How the game makes a picture of the light: its curve, its colours, and what its eyes are used to (docs/RENDERER.md, "The
// game's grade"). The curve is Mike Day's ("An efficient and user-friendly tone mapping operator", 2012), the numbers the game's.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace iso {

struct Rgb { float r = 0, g = 0, b = 0; };

struct Grade {
    static constexpr float kKnee = 0.25f, kWhite = 10, kShoulder = 0.95f, kToe = 0.2f; // (its black is 0)
    static constexpr float kMeet = (1 - kToe) * kKnee / ((1 - kShoulder) * (kWhite - kKnee) + (1 - kToe) * kKnee); // what the knee comes out as
    // Light, times the exposure -> 0..1.
    static float curve(float x) {
        const float y = x < kKnee ? kMeet * (1 - kToe) * x / (kKnee - kToe * x) : (1 - kMeet) * (x - kKnee) / (kShoulder * x + (1 - kShoulder) * kWhite - kKnee) + kMeet;
        return std::clamp(y, 0.0f, 1.0f);
    }
    static float light_of(float y) { // (curve() backwards)
        y = std::clamp(y, 0.0f, 1.0f);
        if (y < kMeet) return y * kKnee / (kMeet * (1 - kToe) + y * kToe);
        const float t = (y - kMeet) / (1 - kMeet);
        return (kKnee + t * ((1 - kShoulder) * kWhite - kKnee)) / (1 - t * kShoulder);
    }
    static float brightness(const Rgb& c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }

    // The game's cube of colours (32 a side, RGBA, red the fastest; square roots in and out), or none: as they are.
    std::vector<uint8_t> cube;
    static constexpr int kCube = 32;
    static constexpr float kShare = 0.5f; // how much of the cube's colours is taken

    // The curve is asked of the brightness alone; the colour is kept, and goes as it nears white.
    Rgb of(const Rgb& x) const {
        const float l = brightness(x), t = curve(l), left = std::max(1 - t * t, 1e-5f), by = 1 / std::max(l, 1e-6f);
        const auto one = [&](float c) { return t * std::pow(std::max(c * by, 1e-9f), left); };
        Rgb c{one(x.r), one(x.g), one(x.b)};
        if (!cube.empty()) {
            const Rgb q = look_up({std::sqrt(c.r), std::sqrt(c.g), std::sqrt(c.b)});
            c = {c.r + kShare * (q.r * q.r - c.r), c.g + kShare * (q.g * q.g - c.g), c.b + kShare * (q.b * q.b - c.b)};
        }
        return {std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f), std::clamp(c.b, 0.0f, 1.0f)};
    }
    // What was here before the game's was known: for comparing.
    static Rgb plain(const Rgb& x) {
        const auto one = [](float c) { return std::clamp(c * (2.51f * c + 0.03f) / (c * (2.43f * c + 0.59f) + 0.14f), 0.0f, 1.0f); };
        return {one(x.r), one(x.g), one(x.b)};
    }

    // All of it in one small table (tone.glsl reads it): sqrt(x / (x + 1)) along each side, up to kMost, evenly; square roots in it.
    // Within a third of a step of 256 for 99 of 100 colours, which is what a table this small was chosen by.
    static constexpr int kSide = 32;
    static constexpr float kMost = 20; // (tone.glsl's)
    static float light_at(int i) {
        const float s = float(i) / float(kSide - 1) * std::sqrt(kMost / (kMost + 1)), r = s * s;
        return r / (1 - r);
    }
    std::vector<uint32_t> table(bool game) const { // R10G10B10A2, red the fastest
        std::vector<uint32_t> out;
        out.reserve(size_t(kSide) * kSide * kSide);
        const auto ten = [](float c) { return uint32_t(std::sqrt(c) * 1023 + 0.5f); };
        for (int b = 0; b < kSide; b++) for (int g = 0; g < kSide; g++) for (int r = 0; r < kSide; r++) {
            const Rgb x{light_at(r), light_at(g), light_at(b)}, c = game ? of(x) : plain(x);
            out.push_back(ten(c.r) | ten(c.g) << 10 | ten(c.b) << 20 | 3u << 30);
        }
        return out;
    }

private:
    Rgb look_up(const Rgb& at) const {
        // (The game adds half a texel and so is half a texel off at the top: as it does.)
        const float x[3] = {at.r, at.g, at.b};
        int i[3];
        float f[3];
        for (int k = 0; k < 3; k++) {
            const float p = std::clamp((x[k] + 0.5f / kCube) * kCube - 0.5f, 0.0f, float(kCube - 1));
            i[k] = std::min(int(p), kCube - 2), f[k] = p - float(i[k]);
        }
        float sum[3] = {};
        for (int c = 0; c < 8; c++) {
            const int d[3] = {c & 1, c >> 1 & 1, c >> 2 & 1};
            const float w = (d[0] ? f[0] : 1 - f[0]) * (d[1] ? f[1] : 1 - f[1]) * (d[2] ? f[2] : 1 - f[2]);
            const uint8_t* t = &cube[4 * (size_t(i[2] + d[2]) * kCube * kCube + size_t(i[1] + d[1]) * kCube + size_t(i[0] + d[0]))];
            for (int k = 0; k < 3; k++) sum[k] += w * float(t[k]) / 255;
        }
        return {sum[0], sum[1], sum[2]};
    }
};

// What the eyes are used to: the game's exposure, from how bright what is seen is, but for its brightest tenth.
class Exposure {
public:
    static constexpr float kDisplay = 110, kDim = 0.9f, kTime = 0.5f; // the game's: its display's white, the share asked, seconds
    static constexpr float kUsual = 5.6f;  // (a lit room's: what a level begins with)
    static constexpr float kPlain = 3;     // with Grade::plain(), always

    // The brightness of points of the picture, as light (put in order here).
    static float mean_of(std::vector<float>& seen) {
        if (seen.empty()) return 0;
        const size_t n = std::max<size_t>(size_t(float(seen.size()) * kDim), 1);
        std::nth_element(seen.begin(), seen.begin() + long(n - 1), seen.end());
        double sum = 0;
        for (size_t i = 0; i < n; i++) sum += double(seen[i]);
        return float(sum / double(n));
    }
    void look(float mean) { wanted_ = std::max(mean, 0.0f) * kDisplay, any_ = true; }
    void frame(float dt) { if (any_) used_to_ += (wanted_ - used_to_) * (1 - std::exp(-std::max(dt, 0.0f) / kTime)); }
    void settle() { if (any_) used_to_ = wanted_; } // at once
    // What light is multiplied by before the curve.
    float now() const { return of(used_to_); }
    static float of(float used_to) {
        // Irawan's, after the eye's rods and cones; its bleaching left out: what the game shows is far too dim for it.
        const float a = std::pow(std::max(used_to, 0.0f), 0.6406f), b = std::pow(std::max(used_to, 0.0f), 0.8471f);
        const float seen = std::pow(10.0f, 2.027f * a / (a + 3.103614f) + 0.01711f + 0.9645f * b / (b + 361.866272f) + 0.0182f);
        return 5.5f * kDisplay / (64 * std::min(seen, 4.0f));
    }
    // A share of the light for a fade: so that a dim surface fades by the curve as it did by the one that the fades were made with.
    static float faded(float light) {
        if (light >= 1) return 1;
        constexpr float kDimOne = 0.05f; // of the light, a dim room's walls
        const float was = Grade::plain({kPlain * kDimOne * std::max(light, 0.0f)}).r / Grade::plain({kPlain * kDimOne}).r;
        return Grade::light_of(Grade::curve(kUsual * kDimOne) * was) / (kUsual * kDimOne);
    }

private:
    float used_to_ = 0.18f, wanted_ = 0; // (0.18 comes to about kUsual)
    bool any_ = false;
};

} // namespace iso
