// The player's eyes, turning and walking in the headset (viewer/first_person.h).
#include "test_framework.h"

#include "viewer/first_person.h"

using namespace iso;

namespace {

constexpr double kNone[2] = {};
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
    p.scene(feet, 1.57f, kNone);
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
    p.scene(feet, 1.57f, kNone);
    p.frame(0, {}, {}, kFrame);
    const Eyes lean = eyes(p, {0, 0, -1, 0}); // a metre ahead in the room
    CHECK(about(lean.x, 1) && about(lean.z, 0) && about(lean.y, FirstPerson::kStanding));
    CHECK(about(p.heading({0, 0, 0, 30 * kDegree}), 60 * kDegree)); // the head turned to the left
}

namespace {
// The game: takes what it was told some frames ago, now and then none or two of its frames to one of ours, and has a wall.
struct Game {
    float feet[3] = {0, 0, 0}, wall = 1e9f; // (over z)
    double moved[2] = {}, sent[8][2] = {};
    int late = 2, n = 0;
    void frame(FirstPerson& p) {
        for (int k = 0; k < 2; k++) sent[n % 8][k] = p.went()[k];
        const int here = n % 6 == 4 ? 0 : n % 6 == 5 ? 2 : 1;
        for (int i = here - 1; i >= 0; i--) {
            const double* to = sent[(n + 8 - std::min(n, late + i)) % 8];
            feet[0] += float(to[0] - moved[0]), feet[2] = std::min(feet[2] + float(to[1] - moved[1]), wall);
            moved[0] = to[0], moved[1] = to[1];
            p.scene(feet, n % 9 < 4 ? 1.55f : 1.6f, moved);
        }
        n++;
    }
};
} // namespace

TEST(first_person_goes_as_far_as_the_stick_says_in_every_frame) {
    for (int late = 0; late < 4; late++) {
        FirstPerson p;
        p.begin(0, {});
        Game g;
        g.late = late;
        for (int i = 0; i < 10; i++) g.frame(p), p.frame(0, {}, {}, kFrame);
        Eyes last = eyes(p, {});
        for (int i = 0; i < 400; i++) { // stands, walks, strafes, turns back, goes in circles, stops
            const float a = float(i) * 0.12f;
            float x = 0, z = 0;
            if (i >= 20 && i < 60) z = 2.4f;
            else if (i >= 60 && i < 100) x = i / 5 % 2 ? 2.4f : -2.4f; // side to side
            else if (i >= 120 && i < 160) z = i % 2 ? 2.4f : 0;        // a frame on, a frame off
            else if (i >= 180 && i < 340) x = 2.4f * std::sin(a), z = 2.4f * std::cos(a);
            g.frame(p);
            p.wish(x, z);
            p.frame(0, {}, {}, kFrame);
            const Eyes e = eyes(p, {});
            CHECK(about(e.x - last.x, x * kFrame, 2e-4f) && about(e.z - last.z, z * kFrame, 2e-4f)); // from its first frame, and not after its last
            CHECK(about(e.y, last.y, 2e-4f)); // the game's camera bobs
            last = e;
        }
        CHECK(about(last.x, g.feet[0], 2e-3f) && about(last.z, g.feet[2], 2e-3f)); // and she stands where they are
    }
}

TEST(first_person_stops_at_a_wall_and_slides_along_it) {
    FirstPerson p;
    p.begin(0, {});
    Game g;
    g.wall = 1;
    for (int i = 0; i < 10; i++) g.frame(p), p.frame(0, {}, {}, kFrame);
    p.wish(0, 2.4f);
    float most = 0;
    for (int i = 0; i < 72; i++) g.frame(p), p.frame(0, {}, {}, kFrame), most = std::max(most, eyes(p, {}).z);
    CHECK(most < 1.3f); // (known three frames late here; the game keeps her 0.3 off)
    CHECK(about(eyes(p, {}).z, 1, 0.01f));
    p.wish(1.7f, 1.7f);
    const float from = eyes(p, {}).x;
    for (int i = 0; i < 36; i++) {
        g.frame(p), p.frame(0, {}, {}, kFrame);
        CHECK(about(eyes(p, {}).z, 1, 0.02f));
    }
    CHECK(about(eyes(p, {}).x - from, 1.7f, 0.1f));
    p.wish(0, 0);
    for (int i = 0; i < 18; i++) g.frame(p), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, g.feet[0], 0.005f) && about(eyes(p, {}).z, 1, 0.005f));
}

// A door's frame brushed: for a frame or two she goes less far than told, or a little aside, and then on.
TEST(first_person_doorways_are_not_felt) {
    for (int late = 1; late < 4; late++) for (int held = 1; held < 4; held++) for (float share : {0.0f, 0.5f, 0.8f}) {
        FirstPerson p;
        p.begin(0, {});
        float feet[3] = {};
        double sent[8] = {}, moved[2] = {};
        float last = 0, before = 0, most = 0;
        for (int i = 0; i < 120; i++) {
            sent[i % 8] = p.went()[1];
            const double to = i < late ? 0 : sent[(i + 8 - late) % 8];
            const bool brushed = i >= 60 && i < 60 + held;
            feet[2] += float(to - moved[1]) * (brushed ? share : 1), feet[0] += brushed ? 0.01f : 0;
            moved[1] = to;
            p.scene(feet, 1.57f, moved);
            p.wish(0, 1.8f);
            p.frame(0, {}, {}, kFrame);
            const float at = eyes(p, {}).z, went = at - last;
            if (i > 20) most = std::max(most, std::abs(went - before));
            before = went, last = at;
        }
        CHECK(most < 0.033f); // from one frame to the next, of 0.05 a frame (at once it was 0.115)
        CHECK(about(last, feet[2] + float(p.went()[1] - moved[1]), 0.01f));
    }
}

TEST(first_person_goes_along_when_he_is_moved_by_something_else) {
    FirstPerson p;
    p.begin(0, {});
    float feet[3] = {0, 0, 0};
    const double none[2] = {};
    for (int i = 0; i < 36; i++) feet[0] += 0.03f, p.scene(feet, 1.57f, none), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, feet[0], 0.2f)); // (a little behind, without a jolt)
    for (int i = 0; i < 18; i++) p.scene(feet, 1.57f, none), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, feet[0], 0.002f));
}

TEST(first_person_crouches_and_is_put_elsewhere) {
    FirstPerson p;
    p.begin(0, {});
    const float feet[3] = {0, 0, 0}, far[3] = {20, 3, 4};
    p.scene(feet, 1.57f, kNone);
    p.frame(0, {}, {}, kFrame);
    for (int i = 1; i < 36; i++) p.scene(feet, 0.96f, kNone), p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).y, FirstPerson::kCrouched, 0.01f));
    p.scene(far, 1.57f, kNone);
    p.frame(0, {}, {}, kFrame);
    CHECK(about(eyes(p, {}).x, 20) && about(eyes(p, {}).z, 4));
}

TEST(first_person_walk_has_no_curve) {
    float w[2];
    walk_from(0.1f, 0.05f, 0, w);
    CHECK(w[0] == 0 && w[1] == 0);
    walk_from(0, 1, 0, w);
    CHECK(about(w[1], 1));
    walk_from(0, 0.55f, 0, w);
    CHECK(about(w[1], 0.5f));
    walk_from(1, 1, 0, w);
    CHECK(about(std::hypot(w[0], w[1]), 1));
}

TEST(first_person_a_hand_says_which_way_is_ahead) {
    const float down = std::sqrt(0.5f);
    CHECK(about(hand_yaw(0, 0, -1, 1), 0));                                                    // ahead in the room
    CHECK(about(hand_yaw(-1, 0, 0, 0), 90 * kDegree) && about(hand_yaw(1, 0, 0, 0), -90 * kDegree)); // to the left, to the right
    CHECK(about(hand_yaw(0, -down, -down, 1), 0));                                             // hanging half down
    CHECK(hand_yaw(0.1f, -0.99f, 0.1f, 0.7f) == 0.7f);                                         // straight down: as before
}

TEST(first_person_walks_straight_when_the_stick_nearly_is) {
    float w[2];
    for (int quarter = 0; quarter < 4; quarter++) for (float off : {-14.0f, -5.0f, 0.0f, 9.0f, 14.0f}) {
        const float a = (90.0f * float(quarter) + off) * kDegree, straight = 90.0f * float(quarter) * kDegree;
        walk_from(std::sin(a), std::cos(a), 15, w);
        CHECK(about(w[0], std::sin(straight), 1e-4f) && about(w[1], std::cos(straight), 1e-4f)); // and as fast as pushed
    }
    walk_from(std::sqrt(0.5f), std::sqrt(0.5f), 15, w);
    CHECK(about(w[0], w[1], 1e-4f)); // half way stays half way
    float before[2];
    walk_from(0, 1, 15, before);
    for (int i = 1; i <= 720; i++) { // no step all the way round
        walk_from(std::sin(float(i) * 0.5f * kDegree), std::cos(float(i) * 0.5f * kDegree), 15, w);
        CHECK(std::hypot(w[0] - before[0], w[1] - before[1]) < 0.02f && about(std::hypot(w[0], w[1]), 1, 1e-3f));
        before[0] = w[0], before[1] = w[1];
    }
}

TEST(first_person_stays_where_the_eyes_are_as_she_is_moved) {
    FirstPerson p;
    p.begin(0, {});
    const float feet[3] = {2.67f, 7.6f, 9.63f}, put[3] = {2.34f, 7.6f, 9.94f};
    p.scene(feet, 1.57f, p.went());
    for (int i = 0; i < 40; i++) p.frame(0, {}, {}, kFrame);
    const Eyes before = eyes(p, {});
    p.scene(put, 1.57f, p.went()), p.stay();
    CHECK(about(float(p.went()[0]), 0.33f) && about(float(p.went()[1]), -0.31f)); // (as she is told to go)
    for (int i = 0; i < 6; i++) { p.frame(0, {}, {}, kFrame); const Eyes e = eyes(p, {}); CHECK(about(e.x, before.x) && about(e.z, before.z)); }
    p.scene(feet, 1.57f, p.went());
    for (int i = 0; i < 40; i++) p.frame(0, {}, {}, kFrame);
    const Eyes after = eyes(p, {});
    CHECK(about(after.x, before.x) && about(after.z, before.z));
}

// Steps in the room: the eyes go where the head goes, and she comes along.
TEST(first_person_she_follows_the_steps_of_the_one_who_wears_it) {
    FirstPerson p;
    p.begin(0.7f, {});
    float body[3] = {5, 0, 5};
    double told[2] = {};
    FirstPerson::Head head;
    auto frame = [&](bool carries, bool wall) {
        const float e[2] = {p.across(head.x, head.z), p.along(head.x, head.z)};
        (void)e;
        p.frame(0, {}, head, kFrame, carries);
        const double by[2] = {p.went()[0] - told[0], p.went()[1] - told[1]};
        CHECK(std::hypot(by[0], by[1]) < 0.12); // (never a step the game would leave out)
        told[0] = p.went()[0], told[1] = p.went()[1];
        if (!wall) body[0] += float(by[0]), body[2] += float(by[1]);
        p.scene(body, 1.57f, told);
    };
    p.scene(body, 1.57f, told);
    frame(true, false);
    const Eyes start = eyes(p, head);
    for (int i = 0; i < 100; i++) { // two metres aside at a walk: the eyes go just as far, and she is never far from under them
        head.x += 0.02f, head.z -= 0.01f, frame(true, false);
        const Eyes e = eyes(p, head);
        CHECK(std::hypot(e.x - body[0], e.z - body[2]) < FirstPerson::kLean + 0.03f);
        CHECK(std::abs(std::hypot(e.x - start.x, e.z - start.z) - std::hypot(head.x, head.z)) < 0.01f);
    }
    for (int i = 0; i < 60; i++) p.wish(0.5f, 0), frame(true, false); // the stick brings her wholly under them
    CHECK(p.leans(head) < 0.01f);
    p.wish(0, 0);
    for (int i = 0; i < 20; i++) head.x += 0.02f, frame(false, false); // where she cannot be walked she waits, and catches up after
    CHECK(p.leans(head) > 0.35f);
    for (int i = 0; i < 20; i++) frame(true, false);
    CHECK(p.leans(head) < FirstPerson::kLean + 0.001f);
    Eyes last = eyes(p, head);
    for (int i = 0; i < 80; i++) { // something in her way: the eyes go on with the head
        head.x += i < 40 ? 0.02f : 0, frame(true, true);
        const Eyes e = eyes(p, head);
        CHECK(about(std::hypot(e.x - last.x, e.z - last.z), i < 40 ? 0.02f : 0, 1e-3f));
        last = e;
    }
    for (int i = 0; i < 40; i++) frame(true, false); // out of it: she comes after, unfelt
    CHECK(p.leans(head) < FirstPerson::kLean + 0.001f && about(eyes(p, head).x, last.x, 2e-3f) && about(eyes(p, head).z, last.z, 2e-3f));
}

TEST(first_person_recentring_moves_nothing) {
    FirstPerson p;
    p.begin(0.3f, {});
    const float feet[3] = {1, 0, 2};
    p.scene(feet, 1.57f, p.went());
    FirstPerson::Head head{0.1f, 0, 0.05f, 0.4f};
    for (int i = 0; i < 40; i++) p.frame(0, {}, head, kFrame);
    const Eyes before = eyes(p, head);
    const float looks = p.heading(head);
    head = {-1.2f, 0, 0.8f, -1.1f};
    for (int i = 0; i < 40; i++) p.frame(0, {}, head, kFrame);
    const Eyes after = eyes(p, head);
    CHECK(about(after.x, before.x) && about(after.z, before.z) && about(p.heading(head), looks));
}

// Up to a table by the stick, and over it by leaning: the game holds her at its edge, and hears and answers late.
TEST(first_person_leans_over_what_stops_her) {
    for (int late = 0; late < 4; late++) {
        FirstPerson p;
        p.begin(0, {});
        Game g;
        g.late = late, g.wall = 1;
        FirstPerson::Head head;
        auto frame = [&] { g.frame(p), p.frame(0, {}, head, kFrame); };
        for (int i = 0; i < 10; i++) frame();
        p.wish(0, 1.8f);
        for (int i = 0; i < 60; i++) frame();
        CHECK(about(eyes(p, head).z, 1, 0.01f)); // (the stick stops there)
        p.wish(0, 0);
        for (int i = 0; i < 30; i++) frame();
        const float edge = eyes(p, head).z;
        float worst = 0;
        for (int i = 0; i < 200; i++) { // 60 cm out over it, a while there, back again
            if (i < 40) head.z -= 0.015f;
            else if (i >= 140 && i < 180) head.z += 0.015f;
            frame();
            worst = std::max(worst, std::abs(eyes(p, head).z - edge + head.z));
        }
        CHECK(worst < 0.002f);
        CHECK(g.feet[2] <= 1);
        // Leaning still, the stick pushed at it again and again brings nobody through, and along it she goes.
        for (int i = 0; i < 40; i++) head.z -= 0.01f, frame();
        const float out = eyes(p, head).z;
        for (int tap = 0; tap < 20; tap++) { for (int i = 0; i < 40; i++) p.wish(0, i < 10 ? 1.8f : 0), frame(); }
        CHECK(eyes(p, head).z < out + 0.1f);
        const float x = eyes(p, head).x;
        p.wish(1.8f, 0);
        for (int i = 0; i < 36; i++) frame();
        CHECK(about(eyes(p, head).x - x, 1.8f, 0.03f) && std::abs(eyes(p, head).z - out) < 0.12f);
        p.wish(0, 0), g.wall = 1e9f; // (past its end)
        const float stands = eyes(p, head).z;
        float felt = 0, step = 0, before = stands;
        for (int i = 0; i < 60; i++) {
            frame();
            const float z = eyes(p, head).z;
            felt = std::max(felt, std::abs(z - stands)), step = std::max(step, std::abs(z - before)), before = z;
        }
        CHECK(felt < 0.07f && step < 0.012f); // (the stick only just let go: drawn along a little, gently)
        CHECK(std::hypot(eyes(p, head).x - g.feet[0], stands - g.feet[2]) < FirstPerson::kLean + 0.02f);
    }
}

// Before a terminal's screen, behind a desk she cannot pass: the eyes come down to it as in a crouch, go on to it by the stick, and come back.
TEST(first_person_before_a_screen) {
    FirstPerson p;
    FirstPerson::Head head;
    head.y = 1.2f;
    p.begin(0, head);
    Game g;
    g.wall = 1;
    const float at[3] = {0, 1.15f, 2}, faces[2] = {0, -1};
    float last = 0, most = 0;
    auto frame = [&] {
        g.frame(p), p.screen(at, faces, head), p.frame(0, {}, head, kFrame);
        float e[3];
        p.eyes(head, e);
        if (last > 0) most = std::max(most, std::abs(e[2] - last));
        last = e[2];
    };
    float e[3];
    for (int i = 0; i < 40; i++) frame();
    p.eyes(head, e);
    CHECK(about(e[1], FirstPerson::kStanding, 0.01f)); // 2 m off: nothing yet
    most = 0;
    for (int i = 0; i < 160; i++) p.wish(0, 1.8f), frame();
    p.eyes(head, e);
    CHECK(about(e[1], 1.15f, 0.01f));
    CHECK(about(e[2], 2 - FirstPerson::kNearest, 0.03f));
    CHECK(g.feet[2] <= 1.001f);
    CHECK(most < 1.8f * kFrame * 1.5f);
    p.wish(0, 0);
    for (int i = 0; i < 100; i++) frame();
    p.eyes(head, e);
    CHECK(about(e[2], 2 - FirstPerson::kNearest, 0.03f)); // (it stays)
    head.y -= 0.2f, frame();
    p.eyes(head, e);
    CHECK(about(e[1], 0.95f, 0.01f)); // (the head's own way down is its own)
    head.y += 0.2f;
    most = 0;
    for (int i = 0; i < 110; i++) p.wish(0, -1.8f), frame();
    p.wish(0, 0);
    for (int i = 0; i < 60; i++) frame();
    p.eyes(head, e);
    CHECK(about(e[1], FirstPerson::kStanding, 0.01f));
    CHECK(about(e[2], g.feet[2], 0.02f));
    CHECK(most < 1.8f * kFrame * 1.5f);
}

// What the game has at a desk (a chair that turns, a corner) shoves her about: before the screen the eyes feel none of it.
TEST(first_person_before_a_screen_is_not_pushed) {
    FirstPerson p;
    FirstPerson::Head head;
    head.y = 1.6f;
    p.begin(0, head);
    Game g;
    g.wall = 1;
    const float at[3] = {0, 1.15f, 2}, faces[2] = {0, -1};
    float e[3], last[3];
    auto frame = [&] { g.frame(p), p.screen(at, faces, head), p.frame(0, {}, head, kFrame); };
    for (int i = 0; i < 160; i++) p.wish(0, i < 100 ? 1.8f : 0), frame();
    p.eyes(head, last);
    for (int i = 0; i < 300; i++) {
        if (i % 40 == 0) g.feet[0] += i % 80 ? 0.12f : -0.2f, g.feet[2] -= 0.1f;
        frame(), p.eyes(head, e);
        CHECK(about(e[0], last[0], 1e-3f) && about(e[2], last[2], 1e-3f));
    }
    // Leant and stepped about in the room: just as far as the head goes.
    for (int i = 0; i < 100; i++) head.x += 0.003f, frame();
    p.eyes(head, e);
    CHECK(about(std::abs(e[0] - last[0]), 0.3f, 2e-3f) && about(e[2], last[2], 2e-3f));
    // And away: by the stick alone, at its speed, and she is with them again.
    float before = e[2];
    for (int i = 0; i < 140; i++) { p.wish(0, -1.8f), frame(), p.eyes(head, e); CHECK(about(before - e[2], 1.8f * kFrame, 3e-3f)); before = e[2]; }
    for (int i = 0; i < 60; i++) p.wish(0, 0), frame();
    CHECK(std::hypot(e[0] - g.feet[0], e[2] - g.feet[2]) < FirstPerson::kLean + 0.03f);
}
