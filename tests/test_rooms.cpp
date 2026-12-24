// The rooms' cubes (src/formats/rooms.h), from small made-up files laid out as docs/formats/rooms.md has them.
#include "test_framework.h"

#include "formats/rooms.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace iso;

namespace {

struct File {
    std::vector<uint8_t> bytes;
    template <class T> void put(size_t at, T v) { if (bytes.size() < at + sizeof v) bytes.resize(at + sizeof v); std::memcpy(&bytes[at], &v, sizeof v); }
    void write(const std::filesystem::path& p) const { std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); }
};

// The box from `low` to `high`, but for the faces in `open`: two triangles each.
std::vector<std::array<float, 9>> box(std::array<float, 3> low, std::array<float, 3> high, unsigned open = 0) {
    std::vector<std::array<float, 9>> out;
    for (size_t f = 0; f < 6; f++) {
        if (open >> f & 1) continue;
        const size_t a = f / 2, b = (a + 1) % 3, c = (a + 2) % 3;
        std::array<float, 3> p[4];
        for (size_t k = 0; k < 4; k++) p[k][a] = f & 1 ? high[a] : low[a], p[k][b] = k == 1 || k == 2 ? high[b] : low[b], p[k][c] = k >= 2 ? high[c] : low[c];
        for (size_t k : {1, 2}) out.push_back({p[0][0], p[0][1], p[0][2], p[k][0], p[k][1], p[k][2], p[k + 1][0], p[k + 1][1], p[k + 1][2]});
    }
    return out;
}
bool near(float a, float b) { return std::abs(a - b) < 0.01f; }

} // namespace

TEST(rooms_read_from_the_scripts) {
    const auto folder = std::filesystem::temp_directory_path() / ("iso_rooms_" + std::to_string(getpid()));
    std::filesystem::create_directories(folder / "world");
    File script;
    script.put(4, 0x216acd77u); // a name that leads nowhere
    script.put(8, 0xFFFFFFFu);
    auto value = [&](size_t at, uint32_t name, size_t where) { script.put(at, name), script.put(at + 4, uint32_t(where / 4)); };
    value(64, 0x216acd77, 128), value(72, 0x365eed8c, 160), value(80, 0x526910a1, 176), value(88, 0x92f6c521, 136), value(96, 0xb3d785e3, 200);
    script.put(128, 0xe725c187u), script.put(132, 1), script.put(136, 0xe725c187u), script.put(140, 2);
    script.put(164, 0.25f);
    for (size_t a = 0; a < 3; a++) script.put(180 + a * 4, 51.0f * float(a + 1)), script.put(204 + a * 4, float(a) + 1.5f);
    script.write(folder / "world/commands.pak");
    File map;
    map.put(8, 3u);
    const int pairs[3][2] = {{0, 2}, {3, -1}, {4, 1}}; // (no such room as 1)
    for (size_t i = 0; i < 3; i++) map.put(12 + i * 8, pairs[i][0]), map.put(16 + i * 8, pairs[i][1]);
    map.write(folder / "world/environmentmap.bin");

    TexturePack pack;
    pack.textures.resize(2);
    pack.textures[1].state = 7;
    const Rooms r = load_rooms(folder, 5, pack);
    std::filesystem::remove_all(folder);
    CHECK(r.rooms.size() == 3 && r.rooms[1].texture == -1);
    CHECK(r.of == std::vector<int>({2, -1, -1, -1, -1}));
    const Room& room = r.rooms[2];
    CHECK(room.texture == 1 && near(room.glow, 0.25f) && near(room.color[2], 0.6f) && near(room.at[0], 1.5f) && near(room.at[2], 3.5f));
}

TEST(rooms_measured_by_their_walls) {
    Rooms r;
    r.rooms.resize(3);
    for (Room& room : r.rooms) room.texture = 0, room.at = {1, 1.5f, 0};
    r.rooms[2].at = {50, 0, 0}; // outside
    std::vector<Placement> placements(30);
    r.of.assign(30, 1);
    for (size_t i = 0; i < 30; i++) placements[i].transform = {}, placements[i].transform[12] = 20 + float(i % 6), placements[i].transform[14] = float(i % 3);
    measure_rooms(r, box({-2, 0, -3}, {4, 2.5f, 3}), placements);
    for (size_t a = 0; a < 3; a++) CHECK(near(r.rooms[0].low[a], std::array{-2.0f, 0.0f, -3.0f}[a]) && near(r.rooms[0].high[a], std::array{4.0f, 2.5f, 3.0f}[a]));
    CHECK(r.rooms[1].high[0] > 24 && near(r.rooms[1].low[0], 0.5f)); // (its things are elsewhere: about them, and where it was taken)
    CHECK(r.rooms[2].low == r.rooms[2].high); // (not known)
}
