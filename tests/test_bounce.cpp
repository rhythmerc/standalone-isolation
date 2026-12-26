// The light that goes round (src/formats/bounce.h), from a small made-up file laid out as docs/formats/bounce.md has it.
#include "test_framework.h"

#include "formats/bounce.h"
#include "render/bounce_light.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <unistd.h>

using namespace iso;

namespace {

struct File {
    std::vector<uint8_t> bytes;
    template <class T> void put(size_t at, T v) { if (bytes.size() < at + sizeof v) bytes.resize(at + sizeof v); std::memcpy(&bytes[at], &v, sizeof v); }
    void write(const std::filesystem::path& p) const { std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); }
};
constexpr uint32_t kSize = 16384;
constexpr uint16_t kOne = 0x3C00, kTwo = 0x4000, kHalf = 0x3800; // half floats

// One slice: receiver 5 sees cluster 300, of patches 7 and 8, on the first of which the second placement glows; texel (3, 2) is receiver 5's, and where patch 7 lies.
File made() {
    File f;
    f.put(0, 0x74647272u), f.put(4, 44u), f.put(8, 1u); // one of the 64 bytes not known
    const size_t head = 12 + 64 + 8 + 12;
    f.put(76, 1u), f.put(80, uint32_t(head));           // the slices
    f.put(84, 2u), f.put(88, 0u), f.put(92, 0u);        // two instances, both in it
    f.put(head, 0x73647272u), f.put(head + 4, 10003u);
    size_t at = head + 8 + 22 * 4, where[22] = {};
    const size_t bytes[19] = {kSize * 64, kSize * 32, kSize * 16, kSize * 8, kSize * 4, kSize * 4, kSize * 8, 8, 0, 0, 52, 32, 0, 0, kSize * 4, 0, 0, 0, 24};
    const uint32_t counts[19] = {kSize * 16, kSize * 8, kSize, kSize, kSize, kSize, kSize, 2, 0, 0, 0, 2, 0, 0, kSize, 0, 0, 0, 2};
    for (size_t i = 0; i < 19; i++) {
        f.put(head + 8 + i * 4, uint32_t(at)), f.put(at, counts[i]);
        where[i] = at + 4, at += 4 + bytes[i];
    }
    f.put(at, 0u);
    f.put(where[0] + 5 * 64, uint8_t(300 % 256)), f.put(where[0] + 5 * 64 + 1, uint8_t(300 / 256));
    f.put(where[1] + 5 * 32, uint8_t(255));
    for (size_t k = 0; k < 4; k++) f.put(where[2] + 5 * 16 + k * 4, float(k) + 1);
    for (size_t p : {7, 8}) {
        f.put(where[3] + p * 8, p == 7 ? kOne : kTwo), f.put(where[3] + p * 8 + 6, kHalf);
        f.put(where[4] + p * 4, uint32_t(0xFF7F7F00 | 0xFF)); // z forward
        f.put(where[5] + p * 4 + 1, uint8_t(51)), f.put(where[5] + p * 4 + 2, uint8_t(102)); // green, red
    }
    f.put(where[6] + 300 * 8 + 2, kTwo), f.put(where[6] + 300 * 8 + 6, kTwo);
    f.put(where[7], uint16_t(300)), f.put(where[7] + 2, uint16_t(8)), f.put(where[7] + 4, uint16_t(300)), f.put(where[7] + 6, uint16_t(7));
    f.put(where[11] + 16, 0x00040007u), f.put(where[11] + 20, 0x0F0080FFu), f.put(where[11] + 24, 51u), f.put(where[11] + 28, 0x00FFFFFFu);
    f.put(where[18], 1u), f.put(where[18] + 4, 41u), f.put(where[18] + 8, 0x00020001u); // (more in the count's upper half)
    f.put(where[18] + 12, 0u), f.put(where[18] + 16, 99u), f.put(where[18] + 20, 1u);   // a placement that is not there
    f.put(where[10] + 36, 0x0000FFFFu), f.put(where[10] + 44, 0x00000203u); // in the open: a cell with nothing, then (3, 2)
    const size_t texel = 3 + 128 * 2;
    for (size_t i = 0; i < kSize; i++) f.put(where[14] + i * 4, uint32_t(0x3FFF00FF)); // nothing there, no patch
    f.put(where[14] + texel * 4, uint8_t(5)), f.put(where[14] + 7 * 4 + 2, uint8_t(3)), f.put(where[14] + 7 * 4 + 3, uint8_t(2));
    return f;
}
Level level() {
    Level l;
    l.placements.resize(3);
    for (uint32_t i = 0; i < 3; i++) l.placements[i].number = 40 + i;
    const float t[4] = {2, 3, 4, 5};
    std::memcpy(l.placements[1].constants.data() + 96, t, sizeof t);
    return l;
}
struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("iso_bounce_" + std::to_string(getpid()));
    Folder() { std::filesystem::create_directories(path / "renderable"); }
    ~Folder() { std::filesystem::remove_all(path); }
};

} // namespace

TEST(bounce_read) {
    const Folder folder;
    made().write(folder.path / "renderable/radiosity_runtime.bin");
    std::ofstream(folder.path / "renderable/radiosity_instance_map.txt") << "1 41\n9 42\n"; // (there is no instance 9)
    const Bounce b = load_bounce(folder.path, level());
    CHECK(b.slices.size() == 1 && b.of.size() == 3);
    CHECK(b.of[0].slice == -1 && b.of[1].slice == 0 && b.of[2].slice == -1);
    CHECK(b.of[1].scale[1] == 3 && b.of[1].offset[0] == 4);
    const BounceSlice& s = b.slices[0];
    CHECK(s.receiver_of[3 + 128 * 2] == 5 && s.receiver_of[0] == BounceSlice::kNone);
    CHECK(s.receivers[5][2] == 3);
    CHECK(s.sources[5 * 32] == 300 && std::abs(s.weights[5 * 32] - 0.95f) < 0.02f && s.weights[5 * 32 + 1] == 0);
    CHECK(s.patches[7].at[0] == 1 && s.patches[7].size == 0.5f && s.patches[7].texel == 3 + 128 * 2);
    CHECK(s.patches[8].texel == BounceSlice::kNone && s.patches[0].size == 0);
    CHECK(s.patches[7].normal[2] == 1 && s.patches[7].normal[0] == 0 && std::abs(s.patches[7].color[1] - 0.2f) < 1e-4f);
    CHECK(std::abs(s.patches[7].color[0] - 0.4f) < 1e-4f && s.patches[7].color[2] == 0); // blue comes first in the file
    CHECK(s.glows.size() == 1 && s.glows[0].patch == 7 && s.glows[0].placement == 1);
    CHECK(s.glows[0].color[0] == 1 && std::abs(s.glows[0].color[1] - 0.252f) < 1e-3f && s.glows[0].color[2] == 0);
    CHECK(std::abs(s.glows[0].much - 0.16f) < 1e-4f && s.glows[0].strength == 15.0f / 16); // (a fifth of it, squared, times 4)
    CHECK(s.clusters[300].count == 2 && s.clusters[300].at[1] == 2);
    CHECK(s.members[s.clusters[300].first] == 8 && s.members[s.clusters[300].first + 1] == 7);
}

TEST(bounce_missing_empty_or_broken) {
    const Folder folder;
    CHECK(load_bounce(folder.path, level()).slices.empty());
    std::ofstream(folder.path / "renderable/radiosity_runtime.bin").flush();
    CHECK(load_bounce(folder.path, level()).slices.empty());
    File f = made();
    f.bytes.resize(f.bytes.size() / 2);
    f.write(folder.path / "renderable/radiosity_runtime.bin");
    bool threw = false;
    try { load_bounce(folder.path, level()); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
}

// What is nowhere is not looked around at: that search did not end, and nothing was drawn any more.
TEST(bounce_nowhere) {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(BounceLight::somewhere({-132, 16, -53}) && BounceLight::somewhere({0, 0, 0}));
    for (const float bad : {inf, -inf, nan, 1e30f, -5e9f}) CHECK(!BounceLight::somewhere({bad, 0, 0}) && !BounceLight::somewhere({0, bad, 0}) && !BounceLight::somewhere({0, 0, bad}));
}
