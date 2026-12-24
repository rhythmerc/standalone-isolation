#pragma once

// The rooms a level has pictures of (cubes, for reflections), and which placements each is for: docs/formats/rooms.md.

#include "formats/level.h"
#include "formats/materials.h"

namespace iso {

struct Room {
    int texture = -1;            // the level's own texture, a cube
    std::array<float, 3> at{};   // where it was taken
    std::array<float, 3> color{1, 1, 1};
    float glow = 1;              // the share of it that is light by itself, where a material asks for that
    std::array<float, 3> low{}, high{}; // the room about it (measure_rooms); alike: not known
};
struct Rooms {
    std::vector<Room> rooms;
    std::vector<int> of;         // by placement: its room, or -1 (its material's own cube)
};

Rooms load_rooms(const std::filesystem::path& folder, size_t placements, const TexturePack& textures);
// Each room's box: from the walls (load_occluders) that are seen from where its picture was taken, or, where they are open or
// leave most of its placements outside, from where those are.
void measure_rooms(Rooms& rooms, const std::vector<std::array<float, 9>>& walls, const std::vector<Placement>& placements);

// A cube with all its mips, +x -x +y -y +z -z, RGBA: a mip's six sides, then the next one's. Empty: not a cube, or a format not read.
struct Cube { uint32_t side = 0; std::vector<std::vector<uint8_t>> mips; };
Cube decode_cube(const TexturePack& pack, const Texture& texture);

} // namespace iso
