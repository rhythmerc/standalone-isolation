// Reading the game's scene (tools/recomp/runtime/scene.c), from made-up memory laid out as docs/SCENE.md has it.
#include "test_framework.h"

extern "C" {
#include "../tools/recomp/runtime/scene.h"
#include "../tools/recomp/runtime/own_view.h"
#include "../tools/recomp/runtime/terminal.h"
#include "formats/level.h"
}

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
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

TEST(scene_read_tells_how_a_thing_glows) {
    World& w = world();
    CHECK(w.there);
    if (!w.there) return;
    LiveFrame f;
    LiveLists lists;
    const uint64_t first = World::kHeap + 0xC0000, second = World::kHeap + 0xC1000, thing = w.object(0, 2);
    w.put(0x4464E28, uint64_t(4)), w.put(0x4464E20, first), w.put(0x4464E00, second);
    auto told = [&](uint16_t number, uint8_t type) {
        w.put(thing + 0x30, type), w.put(thing + 0xAA, number);
        CHECK(scene_read(&f, &lists) == 1 && f.changed == 1);
        iso::Emits e;
        std::memcpy(&e, lists.changed[0].constants + LIVE_EMITS, sizeof e);
        return e;
    };
    for (const uint64_t at : {first + 36 * 3, second + 36 * 2}) for (int k = 0; k < 5; k++) w.put(at + 8 + uint64_t(k) * 4, float(k + 1) + (at > second ? 10.0f : 0.0f));
    w.put(first + 36 * 3 + 0x1C, uint32_t(5)); // recolored, off
    iso::Emits e = told(3, 7); // the first list's last
    CHECK(e.tint[0] == 1 && e.tint[2] == 3 && e.strength == 4 && e.bounce == 5 && e.flags == (iso::Emits::Recolored | iso::Emits::Off | iso::Emits::Known));
    e = told(6, 7); // the second's third
    CHECK(e.tint[0] == 11 && e.strength == 14 && e.bounce == 15 && e.flags == iso::Emits::Known);
    e = told(0xFFFF, 7); // none: told, but not known
    CHECK(e.flags != 0 && !(e.flags & iso::Emits::Known));
    e = told(3, 3); // another kind of thing has something else there
    CHECK(e.flags == 0);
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

// The game is told of one thing alone that can be used, the one the hand points at, and its rays go there; it is chosen once they meet it. All is as it was
// when the game has chosen.
TEST(uses_are_what_the_hand_points_at_and_the_eyes_could_reach) {
    World& w = world();
    if (!w.there) return;
    constexpr uint64_t kGame = World::kHeap + 0xB0000, kAll = kGame + 0x200, kList = kGame + 0x400, kPlayer = kGame + 0x1000, kCameras = kGame + 0x3000, kFollow = kGame + 0x4000, kUses = World::kHeap + 0xC0000;
    constexpr uint64_t kEyes = World::kHeap + 0x1000, kGlows = kGame + 0x5000;
    const uint32_t loads = own_loads();
    own_drawn(100);
    w.put(0x4024F60, kGame), w.put(kGame + 0x10, kAll), w.put(kAll + 0x108, uint32_t(1)), w.put(kAll + 0x100, kList), w.put(kList, kPlayer);
    w.put(0x4024F40, kGame + 0x6000), w.put(kGame + 0xB0, kCameras), w.put(kCameras + 0x350, kFollow), w.put(kCameras + 0x348, kFollow);
    w.put(0x4024C60, kUses);
    auto use = [&](int i) { return kUses + 0x78 + 0xB0 * uint64_t(i); };
    auto is = [&](int i) { return *w.at(use(i) + 0xA6); };
    auto place = [&](int i, float x, float y, float z, uint8_t how) { w.put(use(i) + 0x40, x), w.put(use(i) + 0x44, y), w.put(use(i) + 0x48, z), w.put(use(i) + 0xA6, how); };
    // 9 has something that glows and may; 700 is not to be used now; 40 is in the hand's line, but too far.
    place(3, 0, 1.2f, 2, 0x97), place(9, 1.5f, 1.2f, 1.9f, 7), place(700, -1.5f, 1.2f, 2, 5), place(1023, 0, 1, -1, 7), place(40, 0.01f, 1.2f, 9, 7);
    w.put(use(9) + 0x78, kGlows), w.put(kGlows + 0xC, uint32_t(2)), w.put(use(9) + 0xA7, uint8_t(0x14)), w.put(use(3) + 0xA7, uint8_t(0x04));
    const float eye[3] = {0, 1.6f, 0}, looks[3] = {0, 0, 1};
    std::memcpy(w.at(kEyes + 0xC0), eye, 12), std::memcpy(w.at(kEyes + 0xD0), looks, 12);
    LiveHead h{};
    h.on = h.points = 1, h.hand[1] = 1.2f, h.along[2] = 1;
    bool walled = false;
    auto frame = [&] { // the game's part: what its rays meet
        game_head(&h), own_uses();
        float along[3];
        std::memcpy(along, w.at(kEyes + 0xD0), 12);
        int met = -1;
        for (const int i : {3, 9, 40, 700, 1023}) {
            float to[3];
            std::memcpy(to, w.at(use(i) + 0x40), 12);
            const float d[3] = {to[0] - eye[0], to[1] - eye[1], to[2] - eye[2]}, far = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if ((is(i) & 3) && !walled && far < 2.5f && (d[0] * along[0] + d[1] * along[1] + d[2] * along[2]) / far > 0.999f) met = i;
        }
        CHECK(!(is(40) & 3)); // (never asked about)
        w.put(kUses + 0x2C088, met);
        own_uses_after();
        CHECK(is(3) == 0x97 && is(9) == 7 && is(700) == 5 && is(1023) == 7 && is(40) == 7 && *w.at(kUses + 0x2C098) == 0);
        CHECK(*w.at(use(9) + 0xA7) == 0x14 && *w.at(use(3) + 0xA7) == 0x04 && !std::memcmp(w.at(kEyes + 0xD0), looks, 12));
        return int(own_used()) - 1;
    };
    float at[3] = {};
    CHECK(frame() == 3 && own_dark(at) && at[2] == 2);
    h.along[0] = 0.62f, h.along[2] = 0.785f;
    CHECK(frame() == 9 && !own_dark(at) && at[0] == 1.5f); // (where it is, all the same)
    h.along[0] = -0.6f, h.along[2] = 0.8f;
    CHECK(frame() == -1);
    h.along[0] = 0, h.along[2] = 1, h.card = 1, h.slot[0] = 0.3f, h.slot[1] = 0.9f, h.slot[2] = 2; // (it takes her card)
    CHECK(frame() == -1);
    h.slot[1] = 1.5f; // (what is under the slot does not)
    CHECK(frame() == 3);
    walled = true;
    const auto began = std::chrono::steady_clock::now();
    int still = 0;
    while (std::chrono::steady_clock::now() - began < std::chrono::milliseconds(700)) { still = frame(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    CHECK(still == -1);
    h.along[2] = -1, h.card = 2, h.slot[1] = 0.9f; // (the card is in, wherever the hand is)
    CHECK(frame() == 3);
    h.on = 0, game_head(&h), own_uses(); // (no headset: the game's own way)
    CHECK(own_used() == 0 && is(3) == 0x97 && is(9) == 7);
    own_uses_after();
    // A save loaded: no world for seconds, then her again, as another or the same. As she has dressed she is another at once: that is none.
    own_drawn(101), own_drawn(101.03);
    CHECK(own_loads() == loads + 1);
    w.put(kList, kPlayer + 0x1000), own_drawn(101.06);
    CHECK(own_loads() == loads + 1);
    w.put(kAll + 0x108, uint32_t(0)), own_drawn(101.1), w.put(kAll + 0x108, uint32_t(1)), own_drawn(101.2);
    CHECK(own_loads() == loads + 1);
    w.put(kList, kPlayer), own_drawn(106);
    CHECK(own_loads() == loads + 2);
    own_drawn(116); // (the game was put aside: she is the same)
    CHECK(own_loads() == loads + 2);
    w.put(kAll + 0x108, uint32_t(0)), own_drawn(117), w.put(kAll + 0x108, uint32_t(1)), own_drawn(121);
    CHECK(own_loads() == loads + 3);
    w.put(0x4024F60, uint64_t(0)), w.put(0x4024C60, uint64_t(0));
}

// The shower's: only a finger on it works it, so neither the hand's pointing nor the pad has it, and the viewer is told of it.
TEST(a_button_for_a_finger_is_told_and_not_pointed_at) {
    World& w = world();
    if (!w.there) return;
    constexpr uint64_t kGame = World::kHeap + 0xB0000, kAll = kGame + 0x200, kList = kGame + 0x400, kPlayer = kGame + 0x1000, kCameras = kGame + 0x3000, kFollow = kGame + 0x4000, kUses = World::kHeap + 0xC0000, kEyes = World::kHeap + 0x1000;
    std::memset(w.at(kUses), 0, 0x2D000);
    w.put(0x4024F60, kGame), w.put(kGame + 0x10, kAll), w.put(kAll + 0x108, uint32_t(1)), w.put(kAll + 0x100, kList), w.put(kList, kPlayer);
    w.put(kGame + 0xB0, kCameras), w.put(kCameras + 0x350, kFollow), w.put(kCameras + 0x348, kFollow), w.put(0x4024C60, kUses);
    const uint64_t use = kUses + 0x78 + 0xB0 * 22;
    const float place[6] = {0, 1.2f, 2, 0, 1.1f, 2.1f}, eye[3] = {0, 1.6f, 0};
    std::memcpy(w.at(use + 0x40), place, sizeof place), std::memcpy(w.at(kEyes + 0xC0), eye, 12);
    w.put(use + 0xA6, uint8_t(0x87)), w.put(use + 0x58, 0x447656CDu), w.put(use + 0x5C, 0xE22CEC2Eu);
    CHECK(by_touch(use));
    LiveHead h{};
    h.on = h.points = 1, h.hand[1] = 1.2f, h.along[2] = 1;
    game_head(&h), own_uses(), w.put(kUses + 0x2C088, -1), own_uses_after();
    CHECK(own_used() == 0);
    LiveFrame f;
    LiveLists lists;
    w.put(0x40254A0, 33.5);
    CHECK(scene_read(&f, &lists) == 1 && f.button == 23 && f.button_at[2] == 2 && f.button_middle[1] == 1.1f && f.clock == 33.5);
    w.put(use + 0xA6, uint8_t(0x85)); // (not now)
    CHECK(scene_read(&f, &lists) == 1 && f.button == 0);
    w.put(use + 0xA6, uint8_t(0x87)), w.put(use + 0x48, 6.5f); // (too far)
    CHECK(scene_read(&f, &lists) == 1 && f.button == 0);
    w.put(use + 0x48, 2.0f), w.put(use + 0x5C, 0x12345678u); // (another button of the same kind is the pad's as ever)
    CHECK(!by_touch(use) && scene_read(&f, &lists) == 1 && f.button == 0);
    w.put(0x4024F60, uint64_t(0)), w.put(0x4024C60, uint64_t(0));
}

TEST(scene_read_tells_particles_with_their_time) {
    World& w = world();
    if (!w.there) return;
    LiveFrame f;
    LiveLists lists;
    const uint64_t it = w.object(0, 2);
    w.put(it + 0x30, uint8_t(1)), w.put(it + 0x88, 1e5f), w.put(it + 0x8C, 32.25f);
    CHECK(scene_read(&f, &lists) == 1);
    bool told = false;
    for (uint32_t i = 0; i < f.changed; i++) if (lists.changed[i].id == it) {
        float v[2];
        std::memcpy(v, lists.changed[i].constants, 8);
        told = lists.changed[i].type == 1 && v[0] == 1e5f && v[1] == 32.25f;
    }
    CHECK(told);
    w.put(it + 0x88, 40.0f); // it is to end
    CHECK(scene_read(&f, &lists) == 1 && f.changed == 1 && lists.changed[0].id == it);
    w.put(it + 0x30, uint8_t(2)); // (this kind is not read)
    CHECK(scene_read(&f, &lists) == 1 && f.removed == 1);
    w.put(it + 0x30, uint8_t(3));
    CHECK(scene_read(&f, &lists) == 1);
}

// The shower's: used, its button throws the switch itself, with no animation, and the interface stays.
TEST(the_shower_is_used_without_its_animation) {
    std::vector<uint8_t> data;
    auto link = [&](uint32_t from, uint32_t when, uint32_t to, uint32_t what) {
        const uint32_t v[8] = {0x1F30303E, uint32_t(data.size()), from, 77, when, to, 5, what};
        data.resize(data.size() + 32), std::memcpy(data.data() + data.size() - 32, v, 32);
        return data.size() - 32;
    };
    auto to = [&](size_t at) { std::array<uint32_t, 3> e; std::memcpy(e.data(), data.data() + at + 20, 12); return std::array<uint32_t, 2>{e[0], e[2]}; };
    using E = std::array<uint32_t, 2>;
    link(0x11, 0x22, 0xD8362560, 0x539D4314), link(0x33, 0x44, 0x5346BA84, 0xC9AE9127); // (what they are given instead is there)
    const size_t moves = link(0x4183E21A, 0x06D322FB, 0xB27B202F, 1), hides = link(0x4183E21A, 0x06D322FB, 0x5346BA84, 0xED356CAC), sound = link(0x4183E21A, 0x06D322FB, 0xD65740F7, 3);
    CHECK(terminal_script(data.data(), data.size()) == 2);
    CHECK((to(moves) == E{0xD8362560, 0x539D4314}) && (to(hides) == E{0x5346BA84, 0xC9AE9127}) && (to(sound) == E{0xD65740F7, 3}));
}

// A vent's opening: the barrier is not put up as she steps before it, and once inside she is told to be in it, by a link that was done already.
TEST(a_vent_is_walked_into) {
    std::vector<uint8_t> data;
    auto link = [&](uint32_t from, uint32_t when, uint32_t to, uint32_t what, uint32_t script = 0xD69F566E) {
        const uint32_t v[8] = {script, uint32_t(data.size()), from, 77, when, to, 5, what};
        data.resize(data.size() + 32), std::memcpy(data.data() + data.size() - 32, v, 32);
        return data.size() - 32;
    };
    auto to = [&](size_t at) { std::array<uint32_t, 3> e; std::memcpy(e.data(), data.data() + at + 20, 12); return e; };
    using E = std::array<uint32_t, 3>;
    const size_t barrier = link(0x57D19E06, 0x98678B2B, 0x6E1B7DB3, 0x2B1E8456), once = link(0x57D19E06, 0x98678B2B, 0x3541C1CF, 8), out = link(0x57D19E06, 0x98678B2B, 0x87AA09FD, 0x7B1942DD);
    const size_t inside = link(0xB7C00CF8, 0xAF66AD73, 0x3541C1CF, 8), climbed = link(0x99, 0x98, 0x87AA09FD, 0x92A3D98F), down = link(0x99, 0x98, 0x6E1B7DB3, 0x300D495E), other = link(0x57D19E06, 0x98678B2B, 0x6E1B7DB3, 0x2B1E8456, 0x11111111);
    CHECK(terminal_script(data.data(), data.size()) == 2);
    CHECK((to(barrier) == E{0x6E1B7DB3, 5, 0x300D495E}) && (to(inside) == E{0x87AA09FD, 5, 0x92A3D98F}));
    CHECK((to(once) == E{0x3541C1CF, 5, 8}) && (to(out) == E{0x87AA09FD, 5, 0x7B1942DD}) && (to(climbed) == E{0x87AA09FD, 5, 0x92A3D98F}) && (to(down) == E{0x6E1B7DB3, 5, 0x300D495E}) && (to(other) == E{0x6E1B7DB3, 5, 0x2B1E8456}));
}

// A script whose links are as those of the terminals': what plays the animation and moves the camera goes elsewhere, the rest stays.
TEST(terminals_are_used_without_their_animation) {
    std::vector<uint8_t> data(3); // (what is before need not end on four bytes; its own begin so)
    data.resize(4);
    auto link = [&](uint32_t from, uint32_t when, uint32_t to, uint32_t kind, uint32_t what, uint32_t script = 0x985DE9EE) {
        const uint32_t v[8] = {script, uint32_t(data.size()), from, 77, when, to, kind, what};
        data.resize(data.size() + 32), std::memcpy(data.data() + data.size() - 32, v, 32);
        return data.size() - 32;
    };
    auto end = [&](size_t at) { std::array<uint32_t, 3> e; std::memcpy(e.data(), data.data() + at + 20, 12); return e; };
    const size_t animation = link(0x023A6349, 0x830C2104, 0x93F931EA, 1, 2), camera = link(0x023A6349, 0x830C2104, 0x1A05FEAE, 3, 4), film = link(0x023A6349, 0x830C2104, 0x7D45F8A8, 5, 6);
    link(0x46B702F4, 20, 0x2FDD8C40, 7, 21); // (that it is asked for is another matter)
    const size_t flag = link(0x023A6349, 0x830C2104, 0x2FDD8C40, 7, 0xD2B3CC2B), out = link(0x46B702F4, 0xE99B26F6, 0x5316FCA4, 9, 10), stop = link(0x46B702F4, 0xE99B26F6, 0x93F931EA, 1, 11);
    link(0x93F931EA, 12, 0x7C68AF63, 13, 14), link(0xD450D3A0, 15, 0x023A6349, 16, 0x2B1E8456);
    const size_t other = link(0x023A6349, 0x830C2104, 0x93F931EA, 1, 2, 0x11111111);
    CHECK(terminal_script(data.data(), data.size()) == 4);
    using E = std::array<uint32_t, 3>;
    CHECK((end(animation) == E{0x2FDD8C40, 7, 0xD2B3CC2B}) && (end(camera) == E{0x2FDD8C40, 7, 0xD2B3CC2B}) && (end(film) == E{0x7D45F8A8, 5, 6}) && (end(flag) == E{0x2FDD8C40, 7, 0xD2B3CC2B}));
    CHECK((end(out) == E{0x023A6349, 16, 0x2B1E8456}) && (end(stop) == E{0x7C68AF63, 13, 14}) && (end(other) == E{0x93F931EA, 1, 2}));
}
