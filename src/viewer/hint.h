#pragma once

// A few words beside a hand, as a small picture: "RT IGNITE" until a flare was lit, "STASH AT CHEST" until something was. Drawn here in blocks, as the game's own lettering is.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace iso {

struct Hint {
    static constexpr int kBlock = 4;                  // pixels
    static constexpr float kMetres = 0.115f / 62;     // a block
    struct Picture { std::vector<uint8_t> rgba; int wide, high; float metres() const { return float(wide / kBlock) * kMetres; } }; // pixels
    static constexpr std::array<uint8_t, 3> kWhite{255, 255, 255}, kViolet{214, 170, 255}; // (violet: what goes to the chest)

    // Premultiplied RGBA: letters on a faint dark ground; before them a trigger's name (or none: nullptr), dark on a white key as rounded as a trigger is.
    static Picture picture(const char* key, bool right, std::initializer_list<const char*> lines, std::array<uint8_t, 3> color = kWhite) {
        const int before = key ? 24 : 5;
        size_t most = 0;
        for (const char* const l : lines) most = std::max(most, std::strlen(l));
        const int across = before + int(most) * 6 + (key ? 2 : 4), down = 7 + 10 * int(lines.size());
        Picture p{std::vector<uint8_t>(size_t(across * down * kBlock * kBlock) * 4), across * kBlock, down * kBlock};
        const auto put = [&](int x, int y, std::array<uint8_t, 3> light, uint8_t cover) { // a block
            for (int j = y * kBlock; j < (y + 1) * kBlock; j++) for (int i = x * kBlock; i < (x + 1) * kBlock; i++) {
                uint8_t* const to = &p.rgba[size_t(j * p.wide + i) * 4];
                std::copy(light.begin(), light.end(), to), to[3] = cover;
            }
        };
        for (int y = 0; y < down; y++) for (int x = 0; x < across; x++) put(x, y, {0, 0, 0}, 110);
        const auto word = [&](const char* w, int x, int y, std::array<uint8_t, 3> light) {
            for (; *w; w++, x += 6) for (int j = 0; j < 7; j++) for (int i = 0; i < 5; i++) if (letter(*w)[j] >> (4 - i) & 1) put(x + i, y + j, light, 255);
        };
        if (key) {
            for (int y = 2; y < 15; y++) for (int x = 2; x < 19; x++) { // (its outer top corner is the round one)
                const int in = right ? 18 - x : x - 2, low = y - 2, off = in + low < 4 ? 1 : (x == 2 || x == 18) && (y == 2 || y == 14);
                if (!off) put(x, y, kWhite, 255);
            }
            word(key, 5, 5, {0, 0, 0});
        }
        int y = 5;
        for (const char* const l : lines) word(l, before + int(most - std::strlen(l)) * 3, y, color), y += 10;
        return p;
    }

    // Fades in and out; what: which there is to tell (below 0: nothing). Another one comes as the one before has gone.
    float frame(float dt, int what) {
        if (what >= 0 && what != what_ && much_ <= 0) what_ = what;
        return much_ = std::clamp(much_ + (what >= 0 && what == what_ ? dt : -dt) / 0.2f, 0.0f, 1.0f);
    }
    int what() const { return what_; }

    static const uint8_t* letter(char c) { // five by seven, a row a byte
        struct Letter { char is; uint8_t rows[7]; };
        static constexpr Letter kLetters[] = {
            {' ', {}}, {'A', {14, 17, 17, 31, 17, 17, 17}}, {'C', {14, 17, 16, 16, 16, 17, 14}}, {'E', {31, 16, 16, 30, 16, 16, 31}}, {'G', {31, 16, 16, 23, 17, 17, 31}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
            {'I', {31, 4, 4, 4, 4, 4, 31}}, {'L', {16, 16, 16, 16, 16, 16, 31}}, {'N', {17, 25, 25, 21, 19, 19, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}}, {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}},
            {'T', {31, 4, 4, 4, 4, 4, 4}}, {'B', {30, 17, 17, 30, 17, 17, 30}}, {'D', {30, 17, 17, 17, 17, 17, 30}}, {'F', {31, 16, 16, 30, 16, 16, 16}}, {'J', {7, 2, 2, 2, 2, 18, 12}}, {'K', {17, 18, 20, 24, 20, 18, 17}},
            {'M', {17, 27, 21, 21, 17, 17, 17}}, {'P', {30, 17, 17, 30, 16, 16, 16}}, {'Q', {14, 17, 17, 17, 21, 18, 13}}, {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}}, {'W', {17, 17, 17, 21, 21, 27, 17}},
            {'X', {17, 17, 10, 4, 10, 17, 17}}, {'Y', {17, 17, 10, 4, 4, 4, 4}}, {'Z', {31, 1, 2, 4, 8, 16, 31}}, {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}},
            {'3', {31, 2, 4, 2, 1, 17, 14}}, {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}}, {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}}, {'8', {14, 17, 17, 14, 17, 17, 14}},
            {'9', {14, 17, 17, 15, 1, 2, 12}}, {'-', {0, 0, 0, 31, 0, 0, 0}}};
        for (const Letter& l : kLetters) if (l.is == c) return l.rows;
        return kLetters[0].rows;
    }

private:
    int what_ = -1;
    float much_ = 0;
};

} // namespace iso
