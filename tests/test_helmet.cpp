// The helmet about her head: free for a little, then taken along, never far behind.
#include "viewer/helmet.h"
#include "test_framework.h"

using namespace iso;

namespace {
constexpr float kFrame = 1.0f / 72;
Helmet::Pose turned(float left, gt3r::render::Vec3 at = {}) { return {at, 0, std::sin(left / 2), 0, std::cos(left / 2)}; }
float left(const Helmet& h) { return 2 * std::atan2(h.pose().y, h.pose().w); }
}

TEST(a_helmet_lets_the_head_move_a_little) {
    Helmet h;
    h.frame(kFrame, turned(1));
    CHECK(std::abs(left(h) - 1) < 1e-5f);
    for (int i = 0; i < 50; i++) h.frame(kFrame, turned(1 + 0.9f * Helmet::kFree));
    CHECK(std::abs(left(h) - 1) < 1e-4f);
    for (int i = 0; i < 50; i++) h.frame(kFrame, turned(1, {0.8f * Helmet::kRoom, 0, 0}));
    CHECK(gt3r::render::length(h.pose().at) < 1e-4f);
}

TEST(a_helmet_comes_along_behind) {
    Helmet h;
    float head = 0;
    h.frame(kFrame, turned(0));
    for (int i = 0; i < 72; i++) h.frame(kFrame, turned(head += 3.0f * kFrame)); // (172 degrees a second)
    CHECK(head - left(h) > Helmet::kFree && head - left(h) < Helmet::kMostTurn + 1e-3f);
    for (int i = 0; i < 72; i++) h.frame(kFrame, turned(head));
    CHECK(std::abs(head - left(h) - Helmet::kFree) < 2e-3f); // (rests against it)
    // Turned about the neck, not the eyes; and the same at any rate of frames.
    Helmet a, b;
    a.frame(kFrame, turned(0)), b.frame(kFrame, turned(0));
    for (int i = 0; i < 36; i++) a.frame(1.0f / 36, turned(1, {0, 0, 0.1f}));
    for (int i = 0; i < 90; i++) b.frame(1.0f / 90, turned(1, {0, 0, 0.1f}));
    CHECK(gt3r::render::length(a.pose().at - b.pose().at) < 1e-3f && std::abs(left(a) - left(b)) < 1e-3f);
    // Put elsewhere (the headset set anew): there at once.
    a.frame(kFrame, turned(-2, {3, 0, 0}));
    CHECK(std::abs(left(a) + 2) < 1e-4f && gt3r::render::length(a.pose().at - gt3r::render::Vec3{3, 0, 0}) < 1e-4f);
}
