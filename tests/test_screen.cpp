// A terminal's screen under the hands (viewer/screen.h).
#include "test_framework.h"

#include "viewer/screen.h"

using namespace iso;
using V = ScreenHands::V;

namespace {
// 0.24 by 0.18 m, seen from +z; its picture's left is at -x, its top up.
std::vector<ScreenHands::Triangle> glass() {
    const V a{-0.12f, 0.09f, 0}, b{0.12f, 0.09f, 0}, c{0.12f, -0.09f, 0}, d{-0.12f, -0.09f, 0};
    return {{{a, b, c}, {{{0, 0}, {1, 0}, {1, 1}}}}, {{a, c, d}, {{{0, 0}, {1, 1}, {0, 1}}}}};
}
constexpr float kFrame = 1.0f / 36;
ScreenHands::Hand at(float x, float y, float z, bool press = false) { return {true, true, press, {x, y, z + 0.1f}, {0, 0, -1}, {x, y, z}}; }
const V kEye{0, 0, 0.6f};
bool near(float a, float b, float by) { return std::abs(a - b) <= by; }
}

TEST(screen_is_pointed_at_from_afar) {
    ScreenHands s;
    const auto g = glass();
    ScreenHands::Hand none;
    for (int i = 0; i < 20; i++) s.frame(kFrame, g, kEye, true, {none, at(0.06f, 0.045f, 0.5f)});
    CHECK(s.hand() == 1 && s.state() == 1 && near(s.x(), 720, 2) && near(s.y(), 180, 2));
    CHECK(near(s.ray(), ScreenHands::kAlpha, 0.001f) && s.points(1) == 1 && s.points(0) == 0);
    CHECK(s.lights());
    // Its button; and while that is held a small move is none, a large one drags.
    s.frame(kFrame, g, kEye, true, {none, at(0.06f, 0.045f, 0.5f, true)});
    CHECK(s.state() == 2 && !s.tapped());
    for (int i = 0; i < 20; i++) s.frame(kFrame, g, kEye, true, {none, at(0.064f, 0.045f, 0.5f, true)});
    CHECK(near(s.x(), 720, 2));
    for (int i = 0; i < 40; i++) s.frame(kFrame, g, kEye, true, {none, at(0.06f, 0.0f, 0.5f, true)});
    CHECK(near(s.y(), 360, 3) && s.state() == 2);
    // Away from it, or turned from it: nothing.
    ScreenHands::Hand off = at(0, 0, 0.5f);
    off.along = {1, 0, 0};
    for (int i = 0; i < 20; i++) s.frame(kFrame, g, kEye, true, {none, off});
    CHECK(s.hand() < 0 && s.state() == 0 && s.ray() == 0 && s.points(1) == 0);
    // A button that was held as the hand came on to it presses nothing.
    for (int i = 0; i < 5; i++) s.frame(kFrame, g, kEye, true, {none, at(0, 0, 0.5f, true)});
    CHECK(s.state() == 1);
    // What is behind the screen does not point at it, and one that is off cannot be pointed at.
    ScreenHands::Hand behind = at(0, 0, -0.5f);
    behind.along = {0, 0, 1};
    s.clear(), s.frame(kFrame, g, kEye, true, {none, behind});
    CHECK(s.hand() < 0);
    s.frame(kFrame, g, kEye, false, {none, at(0, 0, 0.5f)});
    CHECK(s.hand() < 0);
}

TEST(screen_is_touched_with_a_finger) {
    ScreenHands s;
    const auto g = glass();
    ScreenHands::Hand none;
    int taps = 0, down = 0;
    const auto go = [&](float from, float to, bool on = true, float x = -0.06f, float y = 0) {
        for (int i = 1; i <= 12; i++) s.frame(kFrame, g, kEye, on, {at(x, y, from + (to - from) * float(i) / 12), none}), taps += s.tapped(), down += s.state() == 2;
    };
    go(0.5f, 0.05f);
    go(0.05f, 0.05f);
    CHECK(!s.lights()); // (nor does what it is at light up)
    CHECK(taps == 0 && s.hand() == 0 && s.ray() < 0.03f); // (the ray goes as the hand comes near)
    go(0.05f, -0.01f);
    CHECK(taps == 1 && s.state() == 2 && s.tapper() == 0 && near(s.x(), 240, 3) && near(s.y(), 360, 3));
    CHECK(near(s.back(0).z, 0.01f, 0.0005f) && s.back(1).z == 0); // (it is kept on the glass)
    go(-0.01f, -0.01f, true, -0.06f, -0.06f);
    CHECK(taps == 1 && near(s.y(), 600, 6)); // (it is dragged)
    go(-0.01f, 0.01f, true, -0.06f, -0.06f);
    CHECK(s.state() == 2); // (a little off it is not off it)
    go(0.01f, 0.04f);
    CHECK(s.state() == 1 && s.back(0).z == 0);
    go(0.04f, 0.0f), go(0.0f, 0.04f);
    CHECK(taps == 2);
    // From behind it is not touched; one that is off is.
    s.clear(), taps = 0;
    go(-0.2f, -0.05f), go(-0.05f, 0.001f);
    CHECK(taps == 0);
    go(0.1f, 0.0f, false);
    CHECK(taps == 1);
    // A hand that holds something touches nothing.
    s.clear(), taps = 0;
    for (int i = 0; i < 10; i++) { auto h = at(0, 0, 0.05f - 0.006f * float(i)); h.free = false; s.frame(kFrame, g, kEye, true, {h, none}), taps += s.tapped(); }
    CHECK(taps == 0 && s.hand() < 0);
}

TEST(screen_marks_are_within_the_picture) {
    constexpr int w = 96, h = 72;
    std::vector<uint8_t> p(size_t(w * h * 4) + 8, 0);
    ScreenMarks m;
    m.draw(p.data(), w, h);
    CHECK(!m.any() && std::all_of(p.begin(), p.end(), [](uint8_t b) { return !b; }));
    m.x = 480, m.y = 360, m.cursor = 1, m.box = {288, 77, 875, 127};
    std::vector<uint8_t> big(960 * 720 * 4, 0);
    m.draw(big.data(), 960, 720);
    const auto on = [&](int x, int y) { return big[size_t(y * 960 + x) * 4 + 1] > 100; };
    CHECK(m.any() && on(481, 361) && on(490, 361) && on(481, 350) && !on(486, 361) && !on(520, 361) && on(289, 100) && on(600, 78) && !on(600, 100));
    for (const float x : {0.0f, 959.0f}) for (const float y : {0.0f, 719.0f}) m.x = x, m.y = y, m.draw(p.data(), w, h);
    CHECK(std::all_of(p.end() - 8, p.end(), [](uint8_t b) { return !b; }));
}

// One that is off: only the hand that may turn it on points at it; and what a whole width and height of its picture are, for a cursor laid over it.
TEST(screen_that_is_off_is_pointed_at_by_one_hand) {
    const auto g = glass();
    ScreenHands s;
    ScreenHands::Hand left = at(-0.06f, 0, 0.5f), right = at(0.06f, 0, 0.5f);
    left.ray = false;
    for (int i = 0; i < 40; i++) s.frame(kFrame, g, kEye, true, {left, right});
    CHECK(s.hand() == 1 && s.cursor() > 0.9f);
    using namespace gt3r::render;
    const auto& t = g[0];
    const auto by = [&](int k) { return t.at[0] + s.across() * (t.uv[size_t(k)][0] - t.uv[0][0]) + s.down() * (t.uv[size_t(k)][1] - t.uv[0][1]); };
    CHECK(length(by(1) - t.at[1]) < 1e-4f && length(by(2) - t.at[2]) < 1e-4f);
}
