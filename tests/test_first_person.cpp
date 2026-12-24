// The player's eyes, turning and walking in the headset (viewer/first_person.h).
#include "test_framework.h"

#include "viewer/first_person.h"

using namespace iso;

namespace {

constexpr float kFrame = 1 / 36.0f, kDegree = 0.0174533f;
bool about(float a, float b, float by = 1e-3f) { return std::abs(a - b) < by; }

struct Eyes { float x, y, z; };
Eyes eyes(const FirstPerson& p, const FirstPerson::Head& h) {
    float o[3];
    p.origin(o);
    return {o[0] + p.across(h.x, h.z), o[1] + h.y, o[2] + p.along(h.x, h.z)};
}

} // namespace

TEST(first_person_snap_turns_once_a_push) {
    FirstPerson p;
    const FirstPerson::Head h;
    const Comfort c;
    p.begin(0, h);
    int steps = 0;
    for (int i = 0; i < 30; i++) steps += p.frame(1, c, h, kFrame);
    CHECK(steps == 1 && about(p.facing(), 45 * kDegree));
    for (int i = 0; i < 5; i++) steps += p.frame(0.45f, c, h, kFrame); // (not let go yet)
    CHECK(steps == 1);
    p.frame(0, c, h, kFrame);
    steps += p.frame(-1, c, h, kFrame);
    CHECK(steps == 2 && about(p.facing(), 0));
}

TEST(first_person_smooth_turn_is_even_from_its_first_frame) {
    FirstPerson p;
    const FirstPerson::Head h;
    Comfort c;
    c.snap = false, c.turn_speed = 90;
    p.begin(0, h);
    float last = 0;
    for (int i = 0; i < 36; i++) {
        CHECK(!p.frame(1, c, h, kFrame));
        CHECK(about(p.facing() - last, 90 * kDegree / 36));
        last = p.facing();
    }
    CHECK(about(last, 90 * kDegree, 1e-2f));
    p.frame(0, c, h, kFrame);
    CHECK(p.facing() == last);
    p.frame(0.1f, c, h, kFrame); // (its middle is not quite still)
    CHECK(p.facing() == last);
}

TEST(first_person_turns_about_the_head) {
    FirstPerson p;
    p.begin(0.3f, {});
    const float feet[3] = {10, 2, -5};
    p.scene(feet, 1.57f);
    const FirstPerson::Head h{0.4f, 0.1f, -0.25f, 0.2f}; // leaning away from where it began
    p.frame(0, {}, h, kFrame);
    const Eyes before = eyes(p, h);
    for (int i = 0; i < 5; i++) {
        CHECK(p.frame(1, {}, h, kFrame));
        p.frame(0, {}, h, kFrame);
        const Eyes now = eyes(p, h);
        CHECK(about(now.x, before.x) && about(now.y, before.y) && about(now.z, before.z));
    }
}

TEST(first_person_eyes_ahead_is_the_games_ahead) {
    FirstPerson p;
    p.begin(90 * kDegree, {}); // to the game's x
    const float feet[3] = {0, 0, 0};
    p.scene(feet, 1.57f);
    p.frame(0, {}, {}, kFrame);
    const Eyes lean = eyes(p, {0, 0, -1, 0}); // a metre ahead in the room
    CHECK(about(lean.x, 1) && about(lean.z, 0) && about(lean.y, FirstPerson::kStanding));
    CHECK(about(p.heading({0, 0, 0, 30 * kDegree}), 60 * kDegree)); // the head turned to the left
}

TEST(first_person_walks_evenly_whatever_the_frames) {
    FirstPerson p;
    p.begin(0, {});
    float feet[3] = {0, 0, 0};
    p.scene(feet, 1.57f);
    p.frame(0, {}, {}, kFrame);
    p.wish(0, 2.4f);
    float last = 0, least = 1, most = 0;
    for (int i = 0; i < 72; i++) { // he starts two frames late; now and then a frame of ours sees none of the game's and the next two, or a long one
        const int here = i < 2 ? 0 : i % 6 == 4 ? 0 : i % 6 == 5 ? 2 : 1;
        for (int k = 0; k < here; k++) feet[2] += (i % 11 == 3 ? 1.4f : 1) * 2.4f / 36, p.scene(feet, i % 9 < 4 ? 1.55f : 1.6f);
        p.frame(0, {}, {}, kFrame);
        const Eyes e = eyes(p, {});
        CHECK(about(e.y, FirstPerson::kStanding)); // the game's camera bobs
        if (i > 4) least = std::min(least, e.z - last), most = std::max(most, e.z - last);
        last = e.z;
    }
    CHECK(least > 0.060f && most < 0.076f); // (0.0667 a frame)
    p.wish(0, 0);
    for (int i = 0; i < 18; i++) p.scene(feet, 1.57f), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).z, feet[2], 0.005f));
}

TEST(first_person_stops_at_a_wall_and_slides_along_it) {
    FirstPerson p;
    p.begin(0, {});
    float feet[3] = {0, 0, 0};
    p.scene(feet, 1.57f);
    p.frame(0, {}, {}, kFrame);
    p.wish(0, 2.4f);
    for (int i = 0; i < 36; i++) { // the wall is at 1 m
        feet[2] = std::min(feet[2] + 2.4f / 36, 1.0f);
        p.scene(feet, 1.57f), p.frame(0, {}, {}, kFrame);
        CHECK(eyes(p, {}).z < 1.13f); // (the game keeps him 0.3 off)
    }
    CHECK(about(eyes(p, {}).z, 1, 0.02f));
    for (int i = 0; i < 36; i++) feet[0] += 0.01f, p.scene(feet, 1.57f), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, feet[0], 0.04f) && about(eyes(p, {}).z, 1, 0.02f));
}

TEST(first_person_crouches_and_is_put_elsewhere) {
    FirstPerson p;
    p.begin(0, {});
    const float feet[3] = {0, 0, 0}, far[3] = {20, 3, 4};
    p.scene(feet, 1.57f);
    p.frame(0, {}, {}, kFrame);
    for (int i = 1; i < 36; i++) p.scene(feet, 0.96f), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).y, FirstPerson::kCrouched, 0.01f));
    p.scene(far, 1.57f);
    p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, 20) && about(eyes(p, {}).z, 4));
}

TEST(first_person_walk_has_no_curve) {
    float w[2];
    walk_from(0.1f, 0.05f, w);
    CHECK(w[0] == 0 && w[1] == 0);
    walk_from(0, 1, w);
    CHECK(about(w[1], 1));
    walk_from(0, 0.55f, w);
    CHECK(about(w[1], 0.5f));
    walk_from(1, 1, w);
    CHECK(about(std::hypot(w[0], w[1]), 1));
}
