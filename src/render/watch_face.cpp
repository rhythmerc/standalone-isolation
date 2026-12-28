#include "render/watch_face.h"

#include <algorithm>
#include <cmath>

namespace iso {

namespace {

// The screen in the game's picture, as shares of it; and its size in millimetres.
constexpr float kLeft = 0.0944f, kRight = 0.8984f, kTop = 0.3177f, kBottom = 0.612f, kWide = 14.5f, kHigh = 5.25f;
constexpr float kCream[3] = {0.672f, 0.624f, 0.445f}, kInk[3] = {0.013f, 0.0137f, 0.011f}; // linear
constexpr float kPitch = std::min((kWide - 0.3f) / WatchFace::kAcross, (kHigh - 0.2f) / WatchFace::kDown);

float smooth(float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3 - 2 * t); }

// How much of what lies between a and b is a dot's, along one way: of the dots' lattice, a share of each cell.
float share(float a, float b, int cell) {
    const float low = (float(cell) + 0.07f) * kPitch, high = (float(cell) + 0.93f) * kPitch;
    return std::max(std::min(b, high) - std::max(a, low), 0.0f) / (b - a);
}

struct Ink { float on, all; }; // of a square about a place, how much is under dots that show, and under any

Ink ink(float x, float y, float half, int steps, bool faint) {
    x -= (kWide - kPitch * WatchFace::kAcross) / 2, y -= (kHigh - kPitch * WatchFace::kDown) / 2;
    Ink out{};
    const int i0 = int(std::floor((x - half) / kPitch)), i1 = int(std::floor((x + half) / kPitch)), j0 = int(std::floor((y - half) / kPitch)), j1 = int(std::floor((y + half) / kPitch));
    for (int j = std::max(j0, 0); j <= std::min(j1, WatchFace::kDown - 1); j++) for (int i = std::max(i0, 0); i <= std::min(i1, WatchFace::kAcross - 1); i++) {
        const float much = share(x - half, x + half, i) * share(y - half, y + half, j);
        out.all += much;
        if (WatchFace::dot(i, j, steps)) out.on += faint && WatchFace::of_heart(i) ? much * WatchFace::kFaint : much;
    }
    return out;
}

uint32_t texel(const float (&linear)[3], float alpha) {
    uint32_t out = uint32_t(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255)) << 24;
    for (int k = 0; k < 3; k++) out |= uint32_t(std::lround(std::sqrt(std::clamp(linear[k], 0.0f, 1.0f)) * 255)) << (8 * k);
    return out;
}

} // namespace

WatchFace::WatchFace(const uint8_t* rgba, uint32_t width, uint32_t height) : plain_(size_t(kSide) * kSide) {
    const auto at = [&](int x, int y, int k) { return float(rgba[(size_t(std::clamp(y, 0, int(height) - 1)) * width + size_t(std::clamp(x, 0, int(width) - 1))) * 4 + size_t(k)]); };
    for (int y = 0; y < kSide; y++) for (int x = 0; x < kSide; x++) {
        const float u = (float(x) + 0.5f) / kSide * float(width) - 0.5f, v = (float(y) + 0.5f) / kSide * float(height) - 0.5f;
        const int i = int(std::floor(u)), j = int(std::floor(v));
        const float a = u - float(i), b = v - float(j);
        uint32_t out = 0;
        for (int k = 0; k < 3; k++) out |= uint32_t(std::lround((at(i, j, k) * (1 - a) + at(i + 1, j, k) * a) * (1 - b) + (at(i, j + 1, k) * (1 - a) + at(i + 1, j + 1, k) * a) * b)) << (8 * k);
        plain_[size_t(y) * kSide + size_t(x)] = out;
    }
}

int WatchFace::steps(float health) { return std::clamp(int(std::ceil(health * kSteps - 1e-3f)), 0, kSteps); }

std::array<float, 4> WatchFace::heart() {
    const float left = (kWide - kPitch * kAcross) / 2, top = (kHigh - kPitch * kDown) / 2;
    const auto u = [&](float dots) { return kLeft + (left + dots * kPitch) / kWide * (kRight - kLeft); };
    const auto v = [&](float dots) { return kTop + (top + dots * kPitch) / kHigh * (kBottom - kTop); };
    return {u(1.5f), v(1.5f), u(9.9f), v(8.9f)}; // (and what it casts)
}

float WatchFace::beat(float health) {
    constexpr float kFull = 1.2f, kHalf = 0.72f, kFast = 0.36f;
    return health > 0.5f ? kHalf + (kFull - kHalf) * (std::min(health, 1.0f) - 0.5f) / 0.5f : kFast + (kHalf - kFast) * std::clamp((health - kLow) / (0.5f - kLow), 0.0f, 1.0f);
}

bool WatchFace::dot(int x, int y, int steps) {
    static constexpr const char* kHeart[] = {".XX.XX.", "XXXXXXX", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..."};
    const int row = y - 2, heart = x - 2, bar = x - 11;
    if (row < 0 || row > 5) return false;
    if (heart >= 0 && heart < 7) return kHeart[row][heart] == 'X';
    return bar >= 0 && bar < kSteps && (row == 5 || (row < 4 && bar < steps));
}

std::vector<uint32_t> WatchFace::picture(int steps, bool faint) const {
    std::vector<uint32_t> out(plain_);
    out.insert(out.end(), plain_.begin(), plain_.end());
    if (steps < 0) return out;
    constexpr float kTexel = kWide / ((kRight - kLeft) * kSide); // mm
    for (int dial = 0; dial < 2; dial++) for (int y = 0; y < kSide; y++) for (int x = 0; x < kSide; x++) {
        const float u = (float(x) + 0.5f) / kSide, v = (float(y) + 0.5f) / kSide;
        uint32_t& to = out[(size_t(dial) * kSide + size_t(y)) * kSide + size_t(x)];
        const float mx = (u - kLeft) / (kRight - kLeft) * kWide, my = (v - kTop) / (kBottom - kTop) * kHigh;
        if (mx < 0 || mx > kWide || my < 0 || my > kHigh) { // what is printed about it: some light gets there
            const float off = std::hypot(std::max({-mx, mx - kWide, 0.0f}), std::max({-my, my - kHigh, 0.0f}));
            if (dial) to |= uint32_t(std::lround(0.22f * std::exp(-off / 1.8f) * 255)) << 24;
            continue;
        }
        // (The frame's shade on it, and what its dots cast on the cream behind them.)
        const float shade = (smooth(0, 0.75f, my) * 0.35f + 0.65f) * (smooth(0, 0.45f, mx) * 0.2f + 0.8f);
        const Ink here = dial ? ink(mx, my, kTexel / 2, steps, faint) : Ink{}, cast = dial ? ink(mx - 0.17f, my - 0.22f, kTexel / 2 + 0.11f, steps, faint) : Ink{};
        const float cover = 0.055f * here.all + (1 - 0.055f * here.all) * 0.94f * here.on;
        float color[3];
        for (int k = 0; k < 3; k++) color[k] = kCream[k] * shade * (1 - 0.42f * cast.on) * (1 - cover) + kInk[k] * cover;
        const float from = mx - kWide / 2, up = my - kHigh / 2;
        to = texel(color, dial ? (0.82f + 0.18f * std::exp(-(from * from / 40 + up * up / 9))) / std::max(shade, 0.5f) : 0);
    }
    return out;
}

std::array<float, 3> WatchFace::light(float health) {
    // (Of what the cream makes of it: seen, it is the green, yellow and red of the design.)
    constexpr float kGreen[3] = {0.117f, 1, 0.188f}, kYellow[3] = {1, 0.658f, 0.021f}, kRed[3] = {1, 0.025f, 0.0091f};
    const bool upper = health > 0.5f;
    const float t = upper ? smooth(0.5f, 0.85f, health) : smooth(kLow, 0.42f, health);
    std::array<float, 3> out;
    for (size_t k = 0; k < 3; k++) out[k] = (upper ? kYellow[k] + (kGreen[k] - kYellow[k]) * t : kRed[k] + (kYellow[k] - kRed[k]) * t) / kCream[k];
    return out;
}

float WatchFace::strength(float exposure) {
    constexpr float kShown = 0.62f, kDark = 8.7f; // as shown before the curve in the dark, and the exposure there
    return kShown / (8 * kDark) * std::clamp(std::pow(kDark / std::max(exposure, 0.1f), 0.41f), 1.0f, 1.7f); // (8: level.frag's, over all that glows)
}

} // namespace iso
