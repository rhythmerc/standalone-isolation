#pragma once

// The time of day on her wrist watch (WATCH in the hands' model, a "SAMANI E-125": two dials, one over the other, whose windows the game
// leaves empty): red digits that glow, hours and minutes. The upper has the time where the player is, by the headset's clock, the lower
// Germany's. A window is drawn over the dial's, so the dial itself stays the game's.

#include "formats/level.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <vector>

namespace iso::watch {

constexpr int kWidth = 256, kHeight = 80;                   // a window's picture: as wide to high as the glass; the lower's is under the upper's
constexpr float kGlass[4] = {0.106f, 0.317f, 0.908f, 0.612f}; // the glass in the dial's picture (watch[d]): left, top, right, bottom
constexpr float kOver = 0.0002f;                            // metres over the dial
constexpr float kGlow = 0.025f;                             // how strong its light is: red in a bright room, and no paler than orange in a dark one

// Germany is an hour ahead of UTC; two from the last Sunday of March to the last of October, from 01:00 UTC on (as all of the EU, since 1996).
inline int german_offset(std::time_t t) { // seconds
    using namespace std::chrono;
    const sys_seconds now{seconds(t)};
    const year y = year_month_day(floor<days>(now)).year();
    const auto changes = [&](month m) { return sys_days(y / m / Sunday[last]) + hours(1); };
    return now >= changes(March) && now < changes(October) ? 7200 : 3600;
}

// Minutes since midnight, here and in Germany.
using Times = std::array<int, 2>;
inline Times times(std::time_t t) {
    std::tm here{};
#ifdef _WIN32
    localtime_s(&here, &t);
#else
    tzset(); // (localtime_r need not look whether the player has gone to another zone)
    localtime_r(&t, &here);
#endif
    const int64_t there = (int64_t(t) + german_offset(t)) / 60;
    return {here.tm_hour * 60 + here.tm_min, int((there % 1440 + 1440) % 1440)};
}

// The windows of the dials: a piece over the glass of each, bent as the dial is; the upper one's has the picture's upper half. Empty: there are not two.
inline Mesh windows(const Mesh& dial) {
    Mesh out;
    if (dial.uvs.size() != dial.positions.size() || dial.normals.size() != dial.positions.size() || dial.bones.size() != dial.positions.size()) return out;
    const float mid[2] = {(kGlass[0] + kGlass[2]) / 2, (kGlass[1] + kGlass[3]) / 2};
    for (size_t t = 0; t + 2 < dial.indices.size(); t += 3) {
        const size_t v[3] = {dial.indices[t], dial.indices[t + 1], dial.indices[t + 2]};
        const auto &a = dial.uvs[v[0]], &b = dial.uvs[v[1]], &c = dial.uvs[v[2]];
        const float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
        if (std::abs(area) < 1e-6f) continue;
        auto shares = [&](float x, float y, float* to) { // how much of each corner is there
            to[1] = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / area;
            to[2] = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / area;
            to[0] = 1 - to[1] - to[2];
        };
        float s[3];
        shares(mid[0], mid[1], s);
        if (s[0] < 0 || s[1] < 0 || s[2] < 0) continue; // (the one triangle of each dial that has the glass's middle; the dial is flat)
        const uint16_t first = uint16_t(out.positions.size());
        for (int k = 0; k < 4; k++) {
            const float x = k & 1 ? 1.0f : 0.0f, y = k & 2 ? 1.0f : 0.0f;
            shares(kGlass[0] + (kGlass[2] - kGlass[0]) * x, kGlass[1] + (kGlass[3] - kGlass[1]) * y, s);
            std::array<float, 3> at{}, n = dial.normals[v[0]];
            for (size_t q = 0; q < 3; q++) at[q] = dial.positions[v[0]][q] * s[0] + dial.positions[v[1]][q] * s[1] + dial.positions[v[2]][q] * s[2] + n[q] * kOver;
            out.positions.push_back(at), out.normals.push_back(n), out.uvs.push_back({x, y}), out.sides.push_back(1);
            out.bones.push_back(dial.bones[v[0]]), out.weights.push_back(dial.weights[v[0]]);
        }
        const bool turned = area < 0; // (wound as the dial's own triangle is)
        for (const int k : {0, 1, 2, 2, 1, 3}) out.indices.push_back(uint16_t(first + (turned ? (k == 1 ? 2 : k == 2 ? 1 : k) : k)));
        if (out.positions.size() == 8) break;
    }
    if (out.positions.size() != 8) return {};
    float down = 0; // from the first window to the second, as their writing has it
    for (size_t q = 0; q < 3; q++) down += (out.positions[4][q] - out.positions[0][q]) * (out.positions[2][q] - out.positions[0][q]);
    for (size_t v = 0; v < 8; v++) out.uvs[v][1] = (out.uvs[v][1] + ((v < 4) == (down > 0) ? 0.0f : 1.0f)) / 2;
    return out;
}

// What a window is put together from, drawn once: an empty one with its two dots, then the ten digits, seven strokes each, those that are out just
// seen. (To draw a whole window takes a CPU milliseconds, which no frame should lose as the minute changes.) Bytes red, green, blue, alpha.
constexpr int kPiece = 64, kBefore = 12;          // a digit's piece: how wide, and how much of that is before the digit, for its light and its lean
constexpr int kAt[4] = {10, 62, 144, 196};        // where the digits are in a window
inline std::vector<uint32_t> pieces() {
    constexpr float kTall = 62, kWide = 40, kThick = 9.5f, kGap = 1.6f, kSlant = 0.09f, kTop = (kHeight - kTall) / 2, kColon = 123;
    constexpr uint8_t kLit[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f}; // from the top, clockwise; the last: the middle
    // A stroke: a bar with pointed ends; how far inside it a point is, in the picture's own dots.
    auto bar = [](float x, float y, float x0, float y0, float x1, float y1) {
        const bool flat = y0 == y1;
        const float along = flat ? x : y, across = std::abs(flat ? y - y0 : x - x0), from = flat ? x0 : y0, to = flat ? x1 : y1;
        return std::min(kThick / 2 - across, (std::min(along - from, to - along) - across) * 0.7071f);
    };
    std::vector<uint32_t> out;
    out.reserve(size_t(kWidth + 10 * kPiece) * size_t(kHeight));
    for (int digit = -1; digit < 10; digit++) for (int py = 0; py < kHeight; py++) for (int px = 0; px < (digit < 0 ? kWidth : kPiece); px++) {
        float lit = -1e9f, dark = -1e9f;
        const float y = float(py) + 0.5f - kTop, x = float(px) + 0.5f + (y - kTall / 2) * kSlant;
        if (digit < 0) {
            for (const float at : {0.31f, 0.69f}) lit = std::max(lit, 5.6f - std::sqrt((x - kColon) * (x - kColon) + (y - kTall * at) * (y - kTall * at)));
        } else {
            const float u = x - kBefore, h = kThick / 2, r = kWide - h, m = kTall / 2, b = kTall - h;
            const float strokes[7] = {bar(u, y, h + kGap, h, r - kGap, h), bar(u, y, r, h + kGap, r, m - kGap), bar(u, y, r, m + kGap, r, b - kGap), bar(u, y, h + kGap, b, r - kGap, b),
                                      bar(u, y, h, m + kGap, h, b - kGap), bar(u, y, h, h + kGap, h, m - kGap), bar(u, y, h + kGap, m, r - kGap, m)};
            if (u >= -8 && u <= kWide + 8) for (int k = 0; k < 7; k++) (kLit[digit] >> k & 1 ? lit : dark) = std::max(kLit[digit] >> k & 1 ? lit : dark, strokes[k]);
        }
        const float on = std::clamp(lit + 0.5f, 0.0f, 1.0f), off = std::clamp(dark + 0.5f, 0.0f, 1.0f) * (1 - on);
        const float halo = lit < -30 ? 0 : std::exp(std::min(lit, 0.0f) / 5) * (1 - on); // (the light about a stroke, in the red glass)
        const float core = std::clamp(lit / (kThick / 2), 0.0f, 1.0f) * on;   // (and its middle, a little paler)
        const float red = 14 + 24 * off + 70 * halo + 241 * on, green = 1 + 1 * off + 3 * halo + on * (14 + 40 * core), blue = 2 + 1 * off + 2 * halo + on * (8 + 22 * core);
        auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
        out.push_back(byte(red) | byte(green) << 8 | byte(blue) << 16 | 0xFF000000u);
    }
    return out;
}

// What the windows show at those minutes of the day, 24 hours: of each piece whatever is brighter.
inline std::vector<uint32_t> picture(const std::vector<uint32_t>& drawn, const Times& both) {
    constexpr size_t kWindow = size_t(kWidth) * size_t(kHeight);
    std::vector<uint32_t> out(kWindow * both.size());
    for (size_t window = 0; window < both.size(); window++) {
        std::copy_n(drawn.begin(), kWindow, out.begin() + ptrdiff_t(window * kWindow));
        const int minutes = both[window], digits[4] = {minutes / 600, minutes / 60 % 10, minutes % 60 / 10, minutes % 10};
        for (int d = 0; d < 4; d++) {
            const int left = kAt[d] - kBefore, from = std::max(0, -left), to = std::min(kPiece, kWidth - left);
            for (int y = 0; y < kHeight; y++) {
                const uint8_t* const piece = reinterpret_cast<const uint8_t*>(&drawn[kWindow + size_t((digits[d] * kHeight + y) * kPiece + from)]);
                uint8_t* const at = reinterpret_cast<uint8_t*>(&out[window * kWindow + size_t(y * kWidth + left + from)]);
                for (int k = 0; k < (to - from) * 4; k++) at[k] = std::max(at[k], piece[k]);
            }
        }
    }
    return out;
}

} // namespace iso::watch
