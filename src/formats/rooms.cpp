#include "formats/rooms.h"

#include "formats/reader.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <thread>

namespace iso {
namespace {

// Names in commands.pak are the first four bytes of a hash of a hash: docs/formats/rooms.md.
constexpr uint32_t kTexture = 0x216acd77, kIndex = 0x92f6c521, kPosition = 0xb3d785e3, kColor = 0x526910a1, kGlow = 0x365eed8c, kName = 0x50eab6d8;
constexpr uint32_t kInteger = 0xe725c187; // a value's type

using Vec = std::array<float, 3>;
Vec minus(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
struct Wall { Vec corner, one, two; };
constexpr float kNever = 1e9f;

float hit(const Wall& w, const Vec& from, const Vec& way) {
    const Vec p = cross(way, w.two);
    const float k = dot(w.one, p);
    if (std::abs(k) < 1e-9f) return kNever;
    const Vec s = minus(from, w.corner);
    const float u = dot(s, p) / k;
    if (u < 0 || u > 1) return kNever;
    const Vec q = cross(s, w.one);
    const float v = dot(way, q) / k;
    if (v < 0 || u + v > 1) return kNever;
    const float t = dot(w.two, q) / k;
    return t > 1e-3f ? t : kNever;
}

} // namespace

Rooms load_rooms(const std::filesystem::path& folder, size_t placements, const TexturePack& textures) {
    Rooms out;
    out.of.assign(placements, -1);
    if (!std::filesystem::exists(folder / "world/environmentmap.bin")) return out;
    const Bytes map = read_file(folder / "world/environmentmap.bin"), script = read_file(folder / "world/commands.pak");

    // The script's cubes: a run of (name, where its value is / 4).
    auto word = [&](size_t at) { uint32_t w = 0; if (at + 4 <= script.size()) std::memcpy(&w, &script[at], 4); return w; };
    auto number = [&](size_t at) { float f = 0; if (at + 4 <= script.size()) std::memcpy(&f, &script[at], 4); return f; };
    for (size_t at = 0; at + 8 <= script.size(); at += 4) {
        if (word(at) != kTexture) continue;
        Room room;
        int index = -1;
        bool placed = false;
        for (size_t k = at; !placed; k += 8) { // (its position is the last of them)
            const uint32_t name = word(k);
            const size_t value = size_t(word(k + 4)) * 4 + 4; // (after its type)
            if (name == kTexture || name == kIndex) {
                if (word(value - 4) != kInteger) break;
                (name == kTexture ? room.texture : index) = int(word(value));
            } else if (name == kColor) for (size_t a = 0; a < 3; a++) room.color[a] = number(value + a * 4) / 255;
            else if (name == kGlow) room.glow = number(value);
            else if (name == kPosition) { for (size_t a = 0; a < 3; a++) room.at[a] = number(value + a * 4); placed = true; }
            else if (name != kName) break;
        }
        if (!placed || index < 0 || index > 4096 || room.texture < 0 || size_t(room.texture) >= textures.textures.size() || !(textures.textures[size_t(room.texture)].state & 2)) continue;
        if (out.rooms.size() <= size_t(index)) out.rooms.resize(size_t(index) + 1);
        out.rooms[size_t(index)] = room;
    }

    Reader in{map, 8};
    for (uint32_t left = in.get<uint32_t>(); left; left--) {
        const int32_t placement = in.get<int32_t>(), room = in.get<int32_t>();
        if (placement >= 0 && size_t(placement) < placements && room >= 0 && size_t(room) < out.rooms.size() && out.rooms[size_t(room)].texture >= 0) out.of[size_t(placement)] = room;
    }
    return out;
}

void measure_rooms(Rooms& rooms, const std::vector<std::array<float, 9>>& triangles, const std::vector<Placement>& placements) {
    std::vector<Wall> walls;
    for (const auto& t : triangles) { const Vec a{t[0], t[1], t[2]}; walls.push_back({a, minus({t[3], t[4], t[5]}, a), minus({t[6], t[7], t[8]}, a)}); }
    auto measure = [&](Room& room) {
        constexpr int kRays = 8; // a side of each face's middle
        for (size_t face = 0; face < 6; face++) {
            const size_t axis = face / 2;
            std::vector<float> far;
            for (int i = 0; i < kRays * kRays; i++) {
                Vec way;
                way[axis] = face & 1 ? 1 : -1;
                way[(axis + 1) % 3] = (float(i % kRays) + 0.5f) / kRays * 1.4f - 0.7f;
                way[(axis + 2) % 3] = (float(i / kRays) + 0.5f) / kRays * 1.4f - 0.7f;
                float nearest = kNever;
                for (const Wall& w : walls) nearest = std::min(nearest, hit(w, room.at, way));
                if (nearest < kNever) far.push_back(nearest);
            }
            if (far.size() < kRays * kRays / 2) { room.low = room.high = {}; return; } // (open there: not a room)
            std::nth_element(far.begin(), far.begin() + std::ptrdiff_t(far.size() / 2), far.end());
            const float middle = far[far.size() / 2];
            (face & 1 ? room.high : room.low)[axis] = room.at[axis] + (face & 1 ? middle : -middle);
        }
    };
    std::vector<std::thread> threads;
    for (size_t w = 0; w < 4; w++) threads.emplace_back([&, w] { for (size_t i = w; i < rooms.rooms.size(); i += 4) if (rooms.rooms[i].texture >= 0) measure(rooms.rooms[i]); });
    for (auto& t : threads) t.join();

    std::vector<std::vector<Vec>> things(rooms.rooms.size());
    for (size_t i = 0; i < rooms.of.size(); i++) if (rooms.of[i] >= 0) { const auto& t = placements[i].transform; things[size_t(rooms.of[i])].push_back({t[12], t[13], t[14]}); }
    for (size_t r = 0; r < things.size(); r++) {
        Room& room = rooms.rooms[r];
        size_t inside = 0;
        for (const Vec& p : things[r]) {
            bool in = true;
            for (size_t a = 0; a < 3; a++) in = in && p[a] > room.low[a] - 1.5f && p[a] < room.high[a] + 1.5f;
            inside += in;
        }
        if (things[r].size() < 20 || (room.low != room.high && inside * 3 >= things[r].size())) continue;
        for (size_t a = 0; a < 3; a++) {
            std::vector<float> at;
            for (const Vec& p : things[r]) at.push_back(p[a]);
            std::sort(at.begin(), at.end());
            room.low[a] = std::min(at[at.size() / 20], room.at[a] - 0.5f), room.high[a] = std::max(at[at.size() - 1 - at.size() / 20], room.at[a] + 0.5f);
        }
    }
}

Cube decode_cube(const TexturePack& pack, const Texture& texture) {
    Cube out;
    const Image& all = texture.best();
    const bool blocks = texture.format == TextureFormat::Bc1 || texture.format == TextureFormat::Bc3 || texture.format == TextureFormat::Bc7;
    if (!(texture.state & 2) || !all.length || all.width != all.height || (!blocks && texture.format != TextureFormat::Bgra8 && texture.format != TextureFormat::Bgrx8)) return out;
    // Each side with its mips, one after another: every one of them a picture like any other.
    TexturePack one{pack.pak, {}};
    auto bytes = [&](uint32_t side) { return blocks ? size_t((side + 3) / 4) * ((side + 3) / 4) * (texture.format == TextureFormat::Bc1 ? 8 : 16) : size_t(side) * side * 4; };
    size_t side_bytes = 0;
    for (uint32_t m = 0; m < all.mips; m++) side_bytes += bytes(std::max(1, all.width >> m));
    if (side_bytes * 6 > all.length) return out;
    for (uint32_t m = 0, before = 0; m < all.mips; m++) {
        const uint32_t side = uint32_t(std::max(1, all.width >> m));
        std::vector<uint8_t>& mip = out.mips.emplace_back();
        for (size_t face = 0; face < 6; face++) {
            Texture t{texture.name, texture.format, 0, {uint16_t(side), uint16_t(side), 1, 1, all.offset + face * side_bytes + before, bytes(side)}, {}};
            const Pixels p = decode_top(one, t);
            mip.insert(mip.end(), p.rgba.begin(), p.rgba.end());
        }
        before += uint32_t(bytes(side));
    }
    out.side = all.width;
    return out;
}

} // namespace iso
