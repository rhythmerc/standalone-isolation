#pragma once

// A prompt as the game draws its own: the pad's button, and white words in the game's letters beside it. Both are read from the interface's archive of the player's install
// (data/ui.pak), so that it looks like the others; without that it is drawn with what there is (scene/muthr_text.h).

#include "scene/muthr_text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace iso {

struct PromptPicture {
    static constexpr int kHigh = 128;                       // twice the game's strip of 64 rows
    static constexpr float kMetres = 0.32f / 736 / 2;       // of one pixel, as the game's own at the hand
    int wide = 0;
    std::vector<uint8_t> rgba; // premultiplied

    PromptPicture(const std::filesystem::path& archive, char button, const std::string& text) {
        constexpr float kEm = 45, kGap = 20; // (the game: letters of 15 at 1280 by 720, buttons of 32 at 1920 by 1080)
        const std::vector<uint8_t> glyph = pixels(file(archive, std::string("DATA/UI/GLYPH_360_") + button + ".DDS"));
        const std::optional<Letters> letters = Letters::read(file(archive, "DATA/UI/FONTS_EN.GFX"));
        const bool known = !glyph.empty() && letters && std::all_of(text.begin(), text.end(), [&](char c) { return letters->of[uint8_t(c)].there; });
        float along = 64 + kGap;
        if (known) for (const char c : text) along += letters->of[uint8_t(c)].step * kEm;
        else along += float(text.size() * 24);
        wide = int(std::ceil(along)) + 8, rgba.assign(size_t(wide * kHigh) * 4, 0);
        const auto put = [&](int x, int y, const float ink[3], float much) {
            uint8_t* const p = &rgba[size_t(y * wide + x) * 4];
            for (int i = 0; i < 3; i++) p[i] = uint8_t(std::lround(std::clamp(ink[i] * much + float(p[i]) * (1 - much), 0.0f, 255.0f)));
            p[3] = uint8_t(std::lround(255 * much + float(p[3]) * (1 - much)));
        };
        const float white[3] = {255, 255, 255}, green[3] = {58, 158, 41};
        if (!known) {
            for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) if (const float r = std::hypot(float(x) - 31.5f, float(y) - 31.5f); r > 26 && r < 32) put(x, y + 32, green, 1);
            const uint8_t inks[2][4] = {{58, 158, 41, 255}, {255, 255, 255, 255}};
            muthr_letter(rgba.data(), wide, 20, 46, 5, button, inks[0]);
            for (size_t i = 0; i < text.size(); i++) muthr_letter(rgba.data(), wide, 84 + int(i) * 24, 50, 4, text[i], inks[1]);
            return;
        }
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { // the button, twice as large
            const float u = std::clamp((float(x) + 0.5f) / 2 - 0.5f, 0.0f, 31.0f), v = std::clamp((float(y) + 0.5f) / 2 - 0.5f, 0.0f, 31.0f);
            const int i = std::min(int(u), 30), j = std::min(int(v), 30);
            float sum[4] = {};
            for (int k = 0; k < 4; k++) {
                const uint8_t* const p = &glyph[size_t((j + k / 2) * 32 + i + k % 2) * 4];
                const float part = (k % 2 ? u - float(i) : 1 - u + float(i)) * (k / 2 ? v - float(j) : 1 - v + float(j)) * float(p[3]) / 255;
                for (int c = 0; c < 3; c++) sum[c] += float(p[c]) * part;
                sum[3] += part;
            }
            if (sum[3] > 0) { const float ink[3] = {sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]}; put(x, y + 32, ink, sum[3]); }
        }
        float at = 64 + kGap;
        for (const char c : text) { // each pixel of a letter by 16 points in it
            const Letter& l = letters->of[uint8_t(c)];
            for (int y = 32; y < 96; y++) for (int x = std::max(int(at) - 2, 0); x < std::min(int(at + l.step * kEm) + 3, wide); x++) {
                int in = 0;
                for (int k = 0; k < 16; k++) in += l.holds((float(x) + (float(k % 4) + 0.5f) / 4 - at) / kEm, (float(y) + (float(k / 4) + 0.5f) / 4 - 82.5f) / kEm);
                if (in) put(x, y, white, float(in) / 16);
            }
            at += l.step * kEm;
        }
    }

private:
    // A button's picture, 32 by 32 in DXT5, as RGBA. Empty: it is something else.
    static std::vector<uint8_t> pixels(const std::vector<uint8_t>& dds) {
        if (dds.size() < 128 + 1024 || std::memcmp(&dds[84], "DXT5", 4) || dds[12] != 32 || dds[16] != 32) return {};
        std::vector<uint8_t> all(32 * 32 * 4);
        for (size_t block = 0; block < 64; block++) {
            const uint8_t* const b = &dds[128 + block * 16];
            uint64_t sees = 0;
            uint32_t which = 0;
            for (int i = 0; i < 6; i++) sees |= uint64_t(b[2 + i]) << (8 * i);
            std::memcpy(&which, b + 12, 4);
            int alpha[8] = {b[0], b[1]}, color[4][3];
            for (int i = 2; i < 8; i++) alpha[i] = b[0] > b[1] ? ((8 - i) * b[0] + (i - 1) * b[1]) / 7 : i < 6 ? ((6 - i) * b[0] + (i - 1) * b[1]) / 5 : i == 6 ? 0 : 255;
            for (int i = 0; i < 2; i++) { const int c = b[8 + 2 * i] | b[9 + 2 * i] << 8; color[i][0] = (c >> 11) * 255 / 31, color[i][1] = (c >> 5 & 63) * 255 / 63, color[i][2] = (c & 31) * 255 / 31; }
            for (int c = 0; c < 3; c++) color[2][c] = (2 * color[0][c] + color[1][c]) / 3, color[3][c] = (color[0][c] + 2 * color[1][c]) / 3;
            for (size_t i = 0; i < 16; i++) {
                uint8_t* const p = &all[((block / 8 * 4 + i / 4) * 32 + block % 8 * 4 + i % 4) * 4];
                for (int c = 0; c < 3; c++) p[c] = uint8_t(color[which >> (2 * i) & 3][c]);
                p[3] = uint8_t(alpha[sees >> (3 * i) & 7]);
            }
        }
        return all;
    }

    using Point = std::array<float, 2>; // in the letter's height, down from the line it stands on
    struct Letter {
        bool there = false;
        float step = 0;
        std::vector<std::vector<Point>> ways; // closed
        bool holds(float x, float y) const {
            bool in = false;
            for (const auto& w : ways) for (size_t i = 0; i < w.size(); i++) {
                const Point &a = w[i], &b = w[(i + 1) % w.size()];
                if ((a[1] > y) != (b[1] > y) && x < a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0])) in = !in;
            }
            return in;
        }
    };
    // One of an interface film's fonts (SWF's DefineFont3): the bold one that the prompts are in.
    struct Letters {
        std::array<Letter, 256> of;
        struct Bits {
            const std::vector<uint8_t>& d;
            size_t at; // bits
            int u(int n) { int v = 0; while (n-- > 0) v = v << 1 | (at / 8 < d.size() ? d[at / 8] >> (7 - at % 8) & 1 : 0), at++; return v; }
            int s(int n) { const int v = u(n); return n && v >> (n - 1) ? v - (1 << n) : v; }
        };
        static std::optional<Letters> read(const std::vector<uint8_t>& d) {
            const auto two = [&d](size_t i) { return i + 2 <= d.size() ? size_t(d[i] | d[i + 1] << 8) : 0; };
            const auto four = [&](size_t i) { return two(i) | two(i + 2) << 16; };
            if (d.size() < 16 || std::memcmp(d.data(), "GFX", 3)) return std::nullopt;
            Bits head{d, 64};
            const int n = head.u(5);
            for (size_t at = (64 + 5 + 4 * size_t(n) + 7) / 8 + 4, next; at + 2 <= d.size(); at = next) {
                const size_t kind = two(at) >> 6;
                size_t size = two(at) & 63;
                at += 2;
                if (size == 63) size = four(at), at += 4;
                if ((next = at + size) > d.size() || kind == 0) break;
                if (kind != 75 || !(d[at + 2] & 1) || std::string(reinterpret_cast<const char*>(&d[at + 5]), d[at + 4]).rfind("Jixellation", 0) != 0) continue; // (bold)
                Letters all;
                const size_t from = at + 5 + d[at + 4] + 2, count = two(from - 2), width = d[at + 2] & 8 ? 4 : 2;
                const auto place = [&](size_t i) { return from + (width == 4 ? four(from + i * 4) : two(from + i * 2)); };
                const size_t codes = place(count), steps = codes + 2 * count + 6;
                if (steps + 2 * count > next) return std::nullopt;
                for (size_t i = 0; i < count; i++) if (const size_t c = two(codes + 2 * i); c < 256) {
                    all.of[c] = {true, float(int16_t(two(steps + 2 * i))) / 20480, {}};
                    outline(d, place(i), all.of[c].ways);
                }
                return all;
            }
            return std::nullopt;
        }
        static void outline(const std::vector<uint8_t>& d, size_t at, std::vector<std::vector<Point>>& ways) {
            Bits b{d, at * 8};
            const int fills = b.u(4), lines = b.u(4);
            int x = 0, y = 0;
            const auto point = [](float px, float py) { return Point{px / 20480, py / 20480}; };
            for (int steps = 0; steps < 4096; steps++) {
                if (b.u(1)) {
                    const bool straight = b.u(1);
                    const int n = b.u(4) + 2;
                    if (ways.empty()) ways.push_back({point(0, 0)});
                    if (straight) {
                        if (b.u(1)) x += b.s(n), y += b.s(n);
                        else { int& one = b.u(1) ? y : x; one += b.s(n); } // (which it is stands first)
                        ways.back().push_back(point(float(x), float(y)));
                    } else {
                        const int cx = x + b.s(n), cy = y + b.s(n), ex = cx + b.s(n), ey = cy + b.s(n);
                        for (int k = 1; k <= 4; k++) { const float t = float(k) / 4, s = 1 - t; ways.back().push_back(point(s * s * float(x) + 2 * t * s * float(cx) + t * t * float(ex), s * s * float(y) + 2 * t * s * float(cy) + t * t * float(ey))); }
                        x = ex, y = ey;
                    }
                } else {
                    const int f = b.u(5);
                    if (!f) return;
                    if (f & 1) { const int n = b.u(5); x = b.s(n), y = b.s(n), ways.push_back({point(float(x), float(y))}); }
                    if (f & 2) b.u(fills);
                    if (f & 4) b.u(fills);
                    if (f & 8) b.u(lines);
                }
            }
        }
    };
    // A file of an archive ("PAK2": the names, where each ends, and they themselves, each at a multiple of four). Empty: not there.
    static std::vector<uint8_t> file(const std::filesystem::path& archive, const std::string& name) {
        std::ifstream in(archive, std::ios::binary);
        uint32_t head[4] = {};
        if (!in.read(reinterpret_cast<char*>(head), 16) || std::memcmp(head, "PAK2", 4) || head[2] > 65536) return {};
        std::vector<std::string> names(head[2]);
        for (std::string& n : names) std::getline(in, n, '\0');
        std::vector<uint32_t> ends(head[2]);
        in.read(reinterpret_cast<char*>(ends.data()), std::streamsize(ends.size() * 4));
        const auto is = std::find(names.begin(), names.end(), name);
        if (!in || is == names.end()) return {};
        const size_t i = size_t(is - names.begin()), from = ((i ? ends[i - 1] : size_t(in.tellg())) + 3) & ~size_t(3);
        if (ends[i] < from) return {};
        std::vector<uint8_t> all(ends[i] - from);
        return in.seekg(std::streamoff(from)) && in.read(reinterpret_cast<char*>(all.data()), std::streamsize(all.size())) ? all : std::vector<uint8_t>();
    }
};

} // namespace iso
