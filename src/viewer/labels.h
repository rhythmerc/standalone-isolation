#pragma once

// The names of the things in a level, from a file beside it (labels.txt), which only the dev room has (tools/devroom/room.txt, docs/DEV_ROOM.md):
//   label <x> <y> <z> <name>    a large thing's, read from across the room
//   tag <x> <y> <z> <name>      a small one's, read from near it

#include "render/level_renderer.h"
#include "viewer/hint.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace iso {

inline LevelRenderer::Labels read_labels(std::istream& in) {
    constexpr int kDot = 2, kDown = 11; // pixels of a block of a letter; blocks of a row: a letter's seven with two about it
    struct Read { gr::Vec3 at; bool large; std::string name; };
    std::vector<Read> read;
    size_t most = 0;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string kind, name;
        Read r{};
        if (!(words >> kind >> r.at.x >> r.at.y >> r.at.z) || (kind != "label" && kind != "tag") || !std::getline(words >> std::ws, name) || read.size() >= LevelRenderer::kMostLabels) continue;
        while (!name.empty() && (name.back() == ' ' || name.back() == '\r')) name.pop_back();
        for (char& c : name) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        r.large = kind == "label", r.name = name, most = std::max(most, name.size()), read.push_back(r);
    }
    LevelRenderer::Labels all;
    if (read.empty()) return all;
    const auto across = [](const std::string& name) { return int(name.size()) * 6 + 3; };
    all.rows = int(read.size()), all.wide = across(std::string(most, ' ')) * kDot, all.high = all.rows * kDown * kDot;
    all.rgba.assign(size_t(all.wide * all.high) * 4, 0);
    for (int n = 0; n < all.rows; n++) {
        const Read& r = read[size_t(n)];
        const int wide = across(r.name);
        for (int y = 0; y < kDown * kDot; y++) for (int x = 0; x < wide * kDot; x++) {
            const int i = x / kDot - 2, j = y / kDot - 2, c = i < 0 ? -1 : i / 6;
            const bool ink = c >= 0 && c < int(r.name.size()) && i % 6 < 5 && j >= 0 && j < 7 && (Hint::letter(r.name[size_t(c)])[j] >> (4 - i % 6) & 1);
            uint8_t* const to = &all.rgba[size_t((n * kDown * kDot + y) * all.wide + x) * 4];
            to[0] = to[1] = to[2] = ink ? 255 : 0, to[3] = ink ? 255 : 200;
        }
        const float block = r.large ? 0.0065f : 0.0024f; // metres
        all.each.push_back({r.at, float(wide) * block, kDown * block, float(wide * kDot) / float(all.wide), r.large ? 16.0f : 3.5f});
    }
    return all;
}

inline LevelRenderer::Labels labels_of(const std::filesystem::path& level) {
    std::ifstream in(level / "labels.txt");
    return in ? read_labels(in) : LevelRenderer::Labels{};
}

} // namespace iso
