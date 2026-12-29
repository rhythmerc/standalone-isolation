#include "test_framework.h"
#include "viewer/keypad.h"

using namespace iso;
using V = gt3r::render::Vec3;

namespace {
// A pane 8 cm wide and 11 cm high, facing z, with the film's whole picture on it.
std::vector<ScreenHands::Triangle> pane() {
    const V a{0, 0.11f, 0}, b{0.08f, 0.11f, 0}, c{0.08f, 0, 0}, d{0, 0, 0};
    return {{{a, b, c}, {{{0, 0}, {1, 0}, {1, 1}}}}, {{a, c, d}, {{{0, 0}, {1, 1}, {0, 1}}}}};
}
V before(int key, float off) { const auto at = Keypad::place_of(key); return {at[0] * 0.08f, (1 - at[1]) * 0.11f, off}; }
}

TEST(keypad_numbers_are_where_they_are_seen) {
    for (int k = 0; k < 10; k++) { const auto at = Keypad::place_of(k); CHECK(Keypad::key_at(at[0], at[1]) == k); }
    CHECK(Keypad::key_at(0.262f, 0.83f) == -1); // (nothing beside the 0)
    CHECK(Keypad::key_at(0.02f, 0.3f) == -1);
}

TEST(keypad_takes_a_code_by_finger) {
    Keypad pad;
    const auto on = pane();
    std::vector<int> got;
    for (const int key : {0, 3, 4, 0, 0}) for (int i = 0; i < 20; i++) {
        const float off = std::abs(float(i) - 10) * 0.003f - 0.006f;
        const ScreenHands::Hand hands[2] = {{}, {true, true, before(key, off)}};
        if (pad.frame(1 / 72.0f, Keypad::Takes, false, on, {0.04f, 0.05f, 0.5f}, hands)) {
            got.push_back(pad.key());
            CHECK(pad.hand() == 1);
        }
        if (off < 0) CHECK(std::abs(before(key, off).z + pad.back(1).z) < 1e-4f); // (and the finger is not seen to go in)
    }
    CHECK(got == (std::vector<int>{0, 3, 4, 0, 0}));
}

TEST(keypad_calls_until_it_has_been_pressed) {
    Keypad pad;
    const auto on = pane();
    const ScreenHands::Hand none[2] = {};
    float most = 0;
    for (int i = 0; i < 200; i++) pad.frame(1 / 72.0f, Keypad::Waits, true, on, {0, 0, 1}, none), most = std::max(most, pad.glow());
    CHECK(most > 0.95f);
    pad.frame(1 / 72.0f, Keypad::Waits, false, on, {0, 0, 1}, none);
    CHECK(pad.glow() == 0.0f);
    pad.frame(1 / 72.0f, Keypad::Weak, true, on, {0, 0, 1}, none); // (without power there is nothing to press)
    CHECK(pad.glow() == 0.0f);
}

TEST(keypad_has_the_finger_out_early_and_a_little_beside_it) {
    const auto on = pane();
    const auto out = [&](V tip) {
        Keypad pad;
        const ScreenHands::Hand hands[2] = {{}, {true, true, tip}};
        for (int i = 0; i < 30; i++) CHECK(!pad.frame(1 / 72.0f, Keypad::Waits, true, on, {0.04f, 0.05f, 0.5f}, hands));
        return pad.points(1);
    };
    CHECK(out({0.04f, 0.05f, 0.3f}) == 1.0f);   // 30 cm before it
    CHECK(out({-0.05f, 0.05f, 0.1f}) == 1.0f);  // 5 cm beside it, over it, under it
    CHECK(out({0.04f, 0.17f, 0.1f}) == 1.0f);
    CHECK(out({0.04f, -0.06f, 0.1f}) == 1.0f);
    CHECK(out({0.04f, 0.05f, 0.4f}) == 0.0f);   // but not from anywhere
    CHECK(out({-0.1f, 0.05f, 0.1f}) == 0.0f);
    CHECK(out({0.04f, 0.05f, -0.1f}) == 0.0f);
}
