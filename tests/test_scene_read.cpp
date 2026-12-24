// Reading the game's scene (tools/recomp/runtime/scene.c), from made-up memory laid out as docs/SCENE.md has it.
#include "test_framework.h"

extern "C" {
#include "../tools/recomp/runtime/scene.h"
}

#include <cstring>
#include <vector>
#include <sys/mman.h>

namespace {

struct World {
    uint8_t* at(uint64_t address) { return reinterpret_cast<uint8_t*>(address); }
    template <class T> void put(uint64_t address, T v) { std::memcpy(at(address), &v, sizeof v); }
    bool there = false;
    static constexpr uint64_t kGlobals = 0x4024000, kSize = 0x5E0000, kHeap = 0x5000000;
    uint64_t object(int bucket, int i) { return kHeap + 0x10000 + uint64_t(bucket) * 0x4000 + uint64_t(i) * 0x100; }
    World() {
        there = mmap(at(kGlobals), kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == at(kGlobals) &&
                mmap(at(kHeap), 0x100000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == at(kHeap);
        if (!there) return;
        const uint64_t views = kHeap, view = kHeap + 0x1000, parts = kHeap + 0x80000, world = 0x4468320;
        put(world + 0xF2B0, views), put(world + 0x1A50, parts);
        put(views + 0x10, view), put(views + 0x110, uint8_t(1)), put(view + 0x393, uint8_t(0x90));
        put(view + 0x40 + 20, 1.0f);
        put(0x45602C0, uint32_t(2));
        for (int b = 0; b < 2; b++) { // two rooms, of three things each
            const uint64_t bucket = kHeap + 0x2000 + uint64_t(b) * 0x100, list = kHeap + 0x3000 + uint64_t(b) * 0x100, culling = kHeap + 0x4000 + uint64_t(b) * 0x100;
            put(0x455E2C0 + uint64_t(b) * 8, bucket), put(bucket + 4, uint32_t(1)), put(bucket + 0x10, uint32_t(3)), put(bucket + 0x18, list), put(bucket + 0x30, culling);
            for (int i = 0; i < 3; i++) put(list + uint64_t(i) * 8, object(b, i)), put(object(b, i) + 0x30, uint8_t(3)), put(object(b, i) + 0x38, parts + 32), put(object(b, i) + 0x40, uint8_t(1));
        }
    }
    void open(int b, bool is) { put(kHeap + 0x2000 + uint64_t(b) * 0x100 + 4, uint32_t(is)); }
};

World& world() { static World w; return w; }

} // namespace

TEST(scene_read_tells_a_room_again_when_it_is_back) {
    World& w = world();
    CHECK(w.there);
    if (!w.there) return;
    LiveFrame f;
    LiveLists lists;
    auto read = [&] { CHECK(scene_read(&f, &lists) == 1); };
    read(); CHECK(f.objects == 6 && f.changed == 6 && f.removed == 0);
    read(); CHECK(f.objects == 6 && f.changed == 0 && f.removed == 0);
    w.open(1, false);
    read(); CHECK(f.objects == 3 && f.changed == 0 && f.removed == 3);
    read(); CHECK(f.objects == 3 && f.changed == 0 && f.removed == 0);
    w.open(1, true);
    read(); CHECK(f.objects == 6 && f.changed == 3 && f.removed == 0); // nothing about them is new, but they were gone
    read(); CHECK(f.changed == 0 && f.removed == 0);
    w.put(w.object(0, 1), 5.0f);
    read(); CHECK(f.changed == 1 && f.objects == 6);
}

TEST(scene_read_tells_the_parts_materials_and_then_what_a_script_changes) {
    World& w = world();
    if (!w.there) return;
    constexpr uint64_t kWorld = 0x4468320, kParts = World::kHeap + 0x80000, kMaterials = World::kHeap + 0x90000, kConstants = World::kHeap + 0xA0000;
    for (uint32_t m = 0; m < 3; m++) {
        w.put(kMaterials + m * 200 + 0xB6, uint16_t(500 + m));
        for (uint32_t k = 0; k < 3; k++) w.put(kMaterials + m * 200 + 0x88 + k * 8, kConstants + 1000 * k + 16 * m);
    }
    for (uint32_t i = 0; i < 10; i++) w.put(kParts + i * 32 + 8, kMaterials + 200 * (i % 2));
    w.put(kWorld + 0x1900, kMaterials), w.put(kWorld + 0x1908, uint32_t(3)), w.put(kWorld + 0x1888, kConstants), w.put(kWorld + 0x1A58, uint32_t(10));
    LiveFrame f;
    LiveLists lists;
    std::vector<LivePart> told;
    auto round = [&] { // (a quarter of them each frame)
        told.clear();
        for (int i = 0; i < 4; i++) {
            CHECK(scene_read(&f, &lists) == 1);
            told.insert(told.end(), lists.parts, lists.parts + f.parts);
        }
    };
    round();
    CHECK(told.size() == 10);
    for (uint32_t i = 0; i < told.size(); i++) CHECK(told[i].part == i && told[i].shader == 500 + i % 2 && told[i].at[0] == 16 * (i % 2) && told[i].at[2] == 2000 + 16 * (i % 2));
    round(); CHECK(told.empty());
    w.put(kParts + 7 * 32 + 8, kMaterials + 400);
    round(); CHECK(told.size() == 1 && told[0].part == 7 && told[0].shader == 502 && told[0].at[1] == 1032);
    w.put(kParts + 7 * 32 + 8, kMaterials + 401); // (no material: left alone)
    round(); CHECK(told.empty());
}
