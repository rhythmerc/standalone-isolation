// Loose things taken, thrown and come to rest (viewer/things.h).
#include "test_framework.h"

#include "viewer/things.h"

using namespace iso;
using V = Things::V;

namespace {
constexpr float kFrame = 1 / 72.0f;
float gap(const V& a, const V& b) { return gt3r::render::length(a - b); }
void square(std::vector<Things::Triangle>& out, V a, V u, V v) { out.push_back({a, a + u, a + u + v}), out.push_back({a, a + u + v, a + v}); }
// A floor at 0, a table's top at 0.8 a metre square and as thin as paper, a wall at x = 3.
void room(const V&, float, std::vector<Things::Triangle>& out) {
    square(out, {-10, 0, -10}, {20, 0, 0}, {0, 0, 20});
    square(out, {-0.5f, 0.8f, -0.5f}, {1, 0, 0}, {0, 0, 1});
    square(out, {3, 0, -10}, {0, 5, 0}, {0, 0, 20});
}
Things one(V at = {0, 0.85f, 0}, V half = {0.04f, 0.05f, 0.04f}) {
    Things t;
    t.all.push_back({});
    t.all[0].rest.at = at, t.all[0].half = half;
    return t;
}
Things::Hand hand(V at, float grip) { Things::Hand h; h.is = true, h.at.at = at, h.grip = grip, h.from = at, h.along = {0, 0, 1}; return h; }
const V kEye{0, 1.6f, -0.6f};
void step(Things& t, const Things::Hand& right) { const Things::Hand both[2] = {{}, right}; t.frame(kFrame, both, kEye, room); }
} // namespace

TEST(a_thing_is_taken_by_a_hand_that_closes_at_it_and_by_no_other) {
    Things t = one();
    step(t, hand({0, 1.2f, 0}, 0)); CHECK(t.near(1) < 0);
    step(t, hand({0, 0.95f, 0}, 0)); CHECK(t.near(1) == 0 && t.shows(0) && !t.all[0].out);
    step(t, hand({0, 1.2f, 0}, 1)), step(t, hand({0, 0.95f, 0}, 1)); CHECK(t.held(1) < 0); // (closed before it came)
    step(t, hand({0, 0.95f, 0}, 0)), step(t, hand({0, 0.95f, 0}, 1)); CHECK(t.held(1) == 0 && t.all[0].out);
    for (int i = 0; i < 40; i++) step(t, hand({0.5f, 1.3f, 0}, 1));
    CHECK(gap(t.all[0].now.at, {0.5f, 1.25f, 0}) < 0.01f); // (its top is at the palm)
    Things far = one();
    Things::Hand busy = hand({0, 0.95f, 0}, 0);
    busy.free = false;
    step(far, busy); CHECK(far.near(1) < 0);
}

TEST(a_thing_pointed_at_flies_to_the_hand) {
    Things t = one({0, 0.85f, 0.4f});
    auto at = [](float grip, V along = {0, 0, 1}) { Things::Hand h = hand({0, 0.9f, -0.9f}, grip); h.along = along; return h; };
    step(t, at(0, {0, 0, -1})); CHECK(!t.shows(0));
    step(t, at(0)); CHECK(t.shows(0) && t.near(1) == 0);
    step(t, at(1)); CHECK(t.held(1) == 0);
    int frames = 1;
    for (; gap(t.all[0].now.at, {0, 0.9f, -0.9f}) > 0.09f && frames < 72; frames++) { const float before = gap(t.all[0].now.at, {0, 0.9f, -0.9f}); step(t, at(1)); CHECK(gap(t.all[0].now.at, {0, 0.9f, -0.9f}) <= before + 1e-4f); }
    CHECK(frames > 5 && frames < 18); // (within a quarter of a second)
    step(t, at(0)); CHECK(t.held(1) < 0 && gt3r::render::length(t.all[0].speed) < 0.3f); // (it does not go on as it came)
    // Let go on its way it drops there.
    Things half = one({0, 0.85f, 0.4f});
    step(half, at(0)), step(half, at(1)), step(half, at(1)), step(half, at(1)), step(half, at(1)), step(half, at(0));
    CHECK(half.held(1) < 0 && gt3r::render::length(half.all[0].speed) < 0.3f);
    // Not from behind a wall, nor out of the other hand.
    Things hidden = one({3.5f, 1.2f, 0});
    Things::Hand h = hand({2, 1.2f, 0}, 0);
    h.along = {1, 0, 0};
    step(hidden, h); CHECK(!hidden.shows(0));
    hidden.all[0].rest.at.x = 2.8f;
    for (int i = 0; i < 30; i++) step(hidden, h);
    CHECK(hidden.shows(0));
    hidden.all[0].hand = 0;
    step(hidden, h); CHECK(!hidden.shows(0));
}

TEST(a_thing_comes_into_the_hand_as_it_is_best_held) {
    Things t = one();
    std::vector<Grip> ways(2);
    ways[0].in.at = {0.03f, -0.02f, 0}, ways[1].in.at = {0.03f, -0.02f, 0};
    ways[1].in.x = {-1, 0, 0}, ways[1].in.z = {0, 0, -1}; // (the same turned about)
    t.all[0].grips[1] = &ways;
    step(t, hand({0, 0.95f, 0}, 0)), step(t, hand({0, 0.95f, 0}, 1));
    CHECK(t.grip(1) == &ways[0]);
    for (int i = 0; i < 40; i++) step(t, hand({0.5f, 1.3f, 0}, 1));
    CHECK(gap(t.all[0].now.at, {0.53f, 1.28f, 0}) < 0.002f && gap(t.all[0].now.x, {1, 0, 0}) < 0.01f);
    step(t, hand({0.5f, 1.3f, 0}, 0)); CHECK(!t.grip(1));
}

TEST(a_thing_let_go_falls_on_the_table_and_lies_still) {
    for (const V half : {V{0.04f, 0.05f, 0.04f}, V{0.1f, 0.002f, 0.14f}, V{0.006f, 0.006f, 0.07f}}) {
        Things t = one({0, 0.86f, 0}, half);
        step(t, hand({0, 0.92f, 0}, 0)), step(t, hand({0, 0.92f, 0}, 1));
        for (int i = 0; i < 30; i++) { Things::Hand h = hand({0.1f, 1.2f, 0}, 1); const float a = 0.4f; h.at.x = {std::cos(a), std::sin(a), 0}, h.at.y = {-std::sin(a), std::cos(a), 0}; step(t, h); }
        step(t, hand({0.1f, 1.2f, 0}, 0));
        CHECK(t.held(1) < 0 && t.all[0].awake);
        for (int i = 0; i < 72 * 6 && t.all[0].awake; i++) { step(t, hand({0.1f, 1.6f, 0}, 0)); CHECK(t.all[0].now.at.y > 0.8f); }
        CHECK(!t.all[0].awake);
        const Things::Thing& x = t.all[0];
        const float low = x.now.at.y - std::abs(x.now.x.y) * x.half.x - std::abs(x.now.y.y) * x.half.y - std::abs(x.now.z.y) * x.half.z;
        CHECK(std::abs(low - 0.8f) < 0.006f);
    }
}

TEST(a_thing_goes_as_it_is_thrown_and_not_through_a_wall) {
    Things t = one();
    step(t, hand({0, 0.95f, 0}, 0)), step(t, hand({0, 0.95f, 0}, 1));
    for (int i = 0; i < 20; i++) step(t, hand({0, 1.5f, 0}, 1));
    float x = 0;
    for (int i = 0; i < 12; i++) step(t, hand({x += 5 * kFrame, 1.5f, 0}, 1));
    step(t, hand({x, 1.5f, 0}, 0));
    CHECK(std::abs(t.all[0].speed.x - 5) < 0.7f);
    float farthest = 0;
    for (int i = 0; i < 72 * 10 && t.all[0].awake; i++) { step(t, hand({x, 1.6f, 0}, 0)), farthest = std::max(farthest, t.all[0].now.at.x); CHECK(t.all[0].now.at.x < 3 && t.all[0].now.at.y > 0); }
    CHECK(!t.all[0].awake && farthest > 2.5f && t.all[0].now.at.y < 0.1f);
}

TEST(a_thing_let_go_beyond_a_wall_is_on_this_side_of_it) {
    Things t = one();
    step(t, hand({0, 0.95f, 0}, 0)), step(t, hand({0, 0.95f, 0}, 1));
    for (int i = 0; i < 60; i++) step(t, hand({3.3f, 1.2f, 0}, 1));
    step(t, hand({3.3f, 1.2f, 0}, 0));
    CHECK(t.all[0].now.at.x < 3);
    for (int i = 0; i < 72 * 6 && t.all[0].awake; i++) step(t, hand({0, 1.6f, 0}, 0));
    CHECK(!t.all[0].awake && t.all[0].now.at.x < 3 && t.all[0].now.at.y > 0);
}

TEST(the_other_hand_takes_it_out_of_the_first) {
    Things t = one();
    const auto both = [&](float left, float right) { const Things::Hand h[2] = {hand({-0.05f, 0.95f, 0}, left), hand({0.05f, 0.95f, 0}, right)}; t.frame(kFrame, h, kEye, room); };
    both(0, 0), both(0, 1);
    CHECK(t.held(1) == 0);
    both(1, 1);
    CHECK(t.held(0) == 0 && t.held(1) < 0);
}

TEST(what_is_kept_is_not_let_go) {
    Things t = one();
    t.all[0].kept = true;
    step(t, hand({0, 0.95f, 0}, 0)), step(t, hand({0, 0.95f, 0}, 1));
    for (int i = 0; i < 60; i++) step(t, hand({0.5f, 1.3f, 0}, 0));
    CHECK(t.held(1) == 0 && gap(t.all[0].now.at, {0.5f, 1.25f, 0}) < 0.01f);
}

TEST(what_is_given_needs_no_grip_and_is_the_levels_again_when_forgotten) {
    Things t = one({5, 1, 5}, {0.02f, 0.14f, 0.017f});
    t.give(0, 1, hand({0, 1.2f, 0}, 0), {0, 1, 0}), t.all[0].kept = true;
    CHECK(t.held(1) == 0 && t.all[0].out);
    for (int i = 0; i < 40; i++) step(t, hand({0, 1.2f, 0}, 0));
    CHECK(t.held(1) == 0 && gap(t.all[0].now.at, {0, 1.2f, 0}) < 0.001f);
    CHECK(gap(t.all[0].now.y, hand({}, 0).at.z * -1.0f) < 0.001f); // (its top on the thumb's side)
    CHECK(gap(gt3r::render::cross(t.all[0].now.x, t.all[0].now.y), t.all[0].now.z) < 0.001f);
    t.all[0].kept = false; // (gripped once: from then on it is let go like all others)
    for (int i = 0; i < 12; i++) step(t, hand({0.02f * float(i), 1.2f, 0}, 1));
    step(t, hand({0.26f, 1.2f, 0}, 0));
    CHECK(t.held(1) < 0 && t.all[0].awake && t.all[0].speed.x > 1.0f);
    t.forget(0); CHECK(!t.all[0].out && !t.all[0].awake && t.held(1) < 0);
}

TEST(one_that_goes_on_as_another_keeps_its_place_and_its_speed) { // (a flare as it is thrown)
    Things t = one({0, 1.2f, 0}, {0.02f, 0.14f, 0.017f});
    t.all.push_back(t.all[0]), t.all[1].rest.at = {9, 9, 9};
    t.give(0, 1, hand({0, 1.2f, 0}, 0), {0, 1, 0});
    for (int i = 0; i < 12; i++) step(t, hand({0.02f * float(i), 1.2f, 0}, 1));
    step(t, hand({0.26f, 1.2f, 0}, 0));
    const gt3r::render::Vec3 at = t.all[0].now.at, speed = t.all[0].speed;
    t.goes_on(0, 1, t.all[0].now);
    CHECK(!t.all[0].out && t.all[1].out && t.all[1].awake && t.held(1) < 0);
    CHECK(gap(t.all[1].now.at, at) < 1e-5f && gap(t.all[1].speed, speed) < 1e-5f);
    step(t, hand({0.26f, 1.2f, 0}, 0));
    CHECK(t.all[1].now.at.x > at.x && gap(t.all[1].now.at, at) < 0.1f); // (on from there: no jump)
}

TEST(what_is_given_is_not_mirrored_by_a_hand_whose_axes_are) {
    Things t = one({5, 1, 5}, {0.02f, 0.14f, 0.017f});
    Things::Hand h = hand({0, 1.2f, 0}, 0);
    h.at.x = h.at.x * -1.0f;
    t.give(0, 1, h, {0, 1, 0});
    CHECK(gap(gt3r::render::cross(t.all[0].now.x, t.all[0].now.y), t.all[0].now.z) < 0.001f);
    CHECK(gap(t.all[0].now.y, h.at.z * -1.0f) < 0.001f);
}
