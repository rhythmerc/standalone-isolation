// The suit locker's door: it springs free, goes with the hand, glides on, and is open once.
#include "viewer/glow.h"
#include "viewer/swing.h"
#include "test_framework.h"

using namespace iso;

namespace {
constexpr float kFrame = 1.0f / 72;
using V = gt3r::render::Vec3;
Swing::Shape door(float way) { return {{0, 1, 0}, {way, 0, 0}, {0, 1, 0}, way}; } // (either opens towards -z)
Swing::Hand hand(const V& at, float grip) { return {true, true, at, at, {0, 0, 1}, grip}; }
}

TEST(a_door_goes_with_the_hand_and_is_open_once) {
    for (const float way : {1.0f, -1.0f}) {
        Swing s;
        s.begin(door(way));
        Swing::Hand hands[2];
        for (int i = 0; i < 72; i++) CHECK(!s.frame(kFrame, true, hands));
        CHECK(std::abs(s.angle() - Swing::kAjar) < 1e-3f && s.edge().z < 0 && s.waits());
        const V grips = s.edge() + V{0, 0.4f, -0.05f};
        hands[1] = hand(grips, 0);
        s.frame(kFrame, true, hands);
        CHECK(s.takes(1) && !s.takes(0));
        hands[1].grip = 1;
        s.frame(kFrame, true, hands);
        CHECK(s.holder() == 1 && !s.waits());
        CHECK(std::abs(s.held_at().y - 1.4f) < 1e-3f);
        int opened = 0;
        for (int i = 0; i <= 144; i++) { // a metre round the hinge
            const float a = Swing::kAjar + float(i) / 144;
            hands[1].at = V{way * std::cos(a), 1.4f, -std::sin(a)};
            opened += s.frame(kFrame, true, hands);
        }
        for (int i = 0; i < 36; i++) opened += s.frame(kFrame, true, hands);
        CHECK(opened == 1 && s.opened() && s.angle() > 0.95f && s.holder() == 1);
    }
}

TEST(a_door_let_go_glides_on_and_stays) {
    Swing s;
    s.begin(door(1));
    Swing::Hand hands[2];
    for (int i = 0; i < 36; i++) s.frame(kFrame, true, hands);
    hands[0] = hand(s.edge(), 0);
    s.frame(kFrame, true, hands);
    hands[0].grip = 1;
    float a = Swing::kAjar;
    for (int i = 0; i < 36; i++) hands[0].at = V{std::cos(a), 1, -std::sin(a)}, s.frame(kFrame, true, hands), a += 0.6f * kFrame;
    const float at = s.angle();
    CHECK(at > 0.25f && at < 0.4f);
    hands[0].grip = 0;
    for (int i = 0; i < 288; i++) s.frame(kFrame, true, hands);
    CHECK(s.holder() < 0 && s.angle() > at + 0.1f && s.angle() < at + 0.4f && !s.opened());
    // A hand that goes off with a closed grip has not got it any more; one that comes closed takes nothing.
    const float rests = s.angle();
    hands[0] = hand(s.edge(), 0), s.frame(kFrame, true, hands);
    hands[0].grip = 1, s.frame(kFrame, true, hands);
    CHECK(s.holder() == 0);
    hands[0].at = V{3, 1, 0};
    s.frame(kFrame, true, hands);
    CHECK(s.holder() < 0);
    hands[0].at = s.edge();
    s.frame(kFrame, true, hands);
    CHECK(s.holder() < 0 && std::abs(s.angle() - rests) < 0.2f);
}

TEST(a_cue_is_always_there_and_brighter_near) {
    Cue c;
    CHECK(c.now() == 0);
    float low = 1, high = 0;
    for (int i = 0; i < 400; i++) { c.frame(kFrame, true, 4); if (i > 72) low = std::min(low, c.now()), high = std::max(high, c.now()); }
    CHECK(low > 0.12f && high < 0.6f && high > 2 * low); // (far off: there, and beating)
    for (int i = 0; i < 72; i++) c.frame(kFrame, true, 0.1f);
    low = 1, high = 0;
    for (int i = 0; i < 400; i++) c.frame(kFrame, true, 0.0f), low = std::min(low, c.now()), high = std::max(high, c.now());
    CHECK(high > 0.95f && low < 0.45f && low > 0.3f); // (at it: brighter, and beating as much)
    for (int i = 0; i < 72; i++) c.frame(kFrame, false, 0.1f);
    CHECK(c.now() == 0);
}

TEST(a_door_is_taken_at_its_edge_and_nowhere_else) {
    Swing s;
    s.begin(door(1));
    Swing::Hand hands[2];
    for (int i = 0; i < 36; i++) s.frame(kFrame, true, hands);
    hands[0] = hand(s.edge(), 0), hands[1] = hand({0.4f, 1, 0}, 0);
    s.frame(kFrame, true, hands);
    CHECK(s.takes(0) && !s.takes(1));
}

TEST(a_door_thrown_and_let_go_part_way_swings_on_until_it_is_open) {
    Swing s;
    s.begin(door(1));
    Swing::Hand hands[2];
    for (int i = 0; i < 36; i++) s.frame(kFrame, true, hands);
    hands[0] = hand(s.edge(), 0);
    s.frame(kFrame, true, hands);
    hands[0].grip = 1;
    float a = Swing::kAjar, most = 0;
    int opened = 0, at = 0;
    for (; a < 0.45f; a += 2.5f * kFrame) hands[0].at = V{std::cos(a), 1, -std::sin(a)}, opened += s.frame(kFrame, true, hands);
    const float let_go = s.angle();
    CHECK(let_go < 0.5f && !opened);
    hands[0].grip = 0;
    for (int i = 0; i < 288; i++) {
        if (s.frame(kFrame, true, hands)) opened++, at = i;
        most = std::max(most, s.angle());
        CHECK(s.angle() <= Swing::kMost);
    }
    CHECK(opened == 1 && most > 1.4f && s.angle() > 1.2f);
    CHECK(at > 36 && at < 130); // (its swing is seen, and does not keep anybody waiting)
}
