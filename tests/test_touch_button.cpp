// A button for a finger (viewer/touch_button.h).
#include "test_framework.h"

#include "viewer/touch_button.h"

using namespace iso;
using V = TouchButton::V;

namespace {
constexpr float kFrame = 1.0f / 36, kRadius = 0.04f;
const V kAt{0, 0, 0}, kOut{0, 0, 1}, kNear{0, 0.3f, 0.6f}, kFar{0, 0.3f, 2.5f};
// A finger's tip there; its hand points past the button.
TouchButton::Hand tip(float x, float y, float z) { return {true, true, false, {x, y, z}, {x, y, z + 0.18f}, {1, 0, 0}}; }
TouchButton::Hand away() { return tip(0.5f, -0.5f, 0.5f); }
void frames(TouchButton& b, int n, const V& eye, const TouchButton::Hand& h, bool there = true) { for (int i = 0; i < n; i++) b.frame(kFrame, there, kAt, kOut, kRadius, eye, {TouchButton::Hand{}, h}); }
}

TEST(button_shines_when_she_is_near) {
    TouchButton b;
    frames(b, 90, kFar, away());
    CHECK(b.glow() == 0);
    float least = 9, most = 0;
    frames(b, 20, kNear, away());
    for (int i = 0; i < 180; i++) { frames(b, 1, kNear, away()); least = std::min(least, b.glow()), most = std::max(most, b.glow()); }
    CHECK(least < 0.3f && most > 0.95f); // it pulses
    frames(b, 20, kNear, away(), false); // it cannot be pressed now
    CHECK(b.glow() == 0);
    // Afar, but pointed at.
    TouchButton::Hand h = tip(0.05f, 0, 1.9f);
    h.from = {0.05f, 0, 2}, h.along = {0, 0, -1};
    frames(b, 45, kFar, h);
    CHECK(b.glow() > 0.5f && b.points(1) == 0);
}

TEST(button_is_pressed_by_a_finger) {
    TouchButton b;
    int clicks = 0;
    frames(b, 15, kNear, tip(0, 0, 0.12f));
    CHECK(b.points(1) == 1 && b.points(0) == 0 && std::abs(b.glow() - 0.85f) < 1e-3f); // stretched out; steady
    for (float z = 0.12f; z > -0.03f; z -= 0.01f) { frames(b, 1, kNear, tip(0.01f, 0, z)); clicks += b.clicked() == 1; }
    CHECK(clicks == 1 && std::abs(b.in() - TouchButton::kTravel) < 1e-6f && b.back(1) > 0.01f);
    for (int i = 0; i < 30; i++) { frames(b, 1, kNear, tip(0.01f, 0, -0.02f)); clicks += b.clicked() >= 0; }
    CHECK(clicks == 1 && b.glow() == 0); // held in: once, and dark
    frames(b, 10, kNear, tip(0, 0, 0.05f));
    CHECK(b.in() == 0 && b.back(1) == 0);
    for (float z = 0.05f; z > -0.02f; z -= 0.01f) { frames(b, 1, kNear, tip(0, 0, z)); clicks += b.clicked() == 1; }
    CHECK(clicks == 2); // and again
    // It shines again, in a while.
    frames(b, 30, kNear, away());
    CHECK(b.glow() == 0);
    frames(b, 130, kNear, away());
    CHECK(b.glow() > 0);
}

TEST(button_is_pressed_from_the_front_alone) {
    TouchButton b;
    int clicks = 0;
    for (float x = 0.2f; x > -0.2f; x -= 0.01f) { frames(b, 1, kNear, tip(x, 0, -0.02f)); clicks += b.clicked() >= 0; } // along behind its front
    for (float z = -0.2f; z < -0.01f; z += 0.01f) { frames(b, 1, kNear, tip(0, 0, z)); clicks += b.clicked() >= 0; }   // from behind
    CHECK(clicks == 0 && b.in() == 0);
    TouchButton::Hand full = tip(0, 0, -0.01f); // a hand that holds something
    full.free = false;
    frames(b, 5, kNear, tip(0, 0, 0.02f)), frames(b, 5, kNear, full);
    CHECK(b.clicked() < 0 && b.in() == 0);
}

TEST(button_does_not_take_the_pads) {
    TouchButton b;
    TouchButton::Hand h = tip(0, 0, 0.9f);
    h.from = {0, 0, 1}, h.along = {0, 0, -1};
    frames(b, 60, kNear, h);
    const float before = b.glow();
    h.press = true;
    frames(b, 1, kNear, h);
    CHECK(b.refused() == 1 && b.clicked() < 0 && b.in() == 0 && b.glow() > before + 0.5f);
    frames(b, 1, kNear, h);
    CHECK(b.refused() < 0); // once
}
