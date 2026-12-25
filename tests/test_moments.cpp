// Scenes told with a blink (viewer/blink.h), a card put in by hand (viewer/card.h), and the hands themselves (render/hand_rig.h).
#include "test_framework.h"

#include "render/hand_rig.h"
#include "viewer/blink.h"
#include "viewer/card.h"

using namespace iso;

namespace {
constexpr float kFrame = 1 / 36.0f;
bool about(float a, float b, float by = 1e-3f) { return std::abs(a - b) < by; }
bool near(const gr::Vec3& a, const gr::Vec3& b, float by = 1e-3f) { return gr::length(a - b) < by; }
// A slot in a wall that is met going along +z; the world's hand is the headset's turned over, as in the game.
const Stand kSlot{{1, 1.2f, 3}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
Stand hand_for(const Stand& card) { // the hand that holds it by its handle
    Stand h;
    h.y = card.y * -1.0f, h.z = card.z * -1.0f, h.x = gr::cross(h.y, h.z) * -1.0f, h.at = card.point({0, CardReader::kBar, CardReader::kBarAcross});
    return h;
}
} // namespace

TEST(blink_keeps_the_first_look_then_shuts_and_opens_as_she_stands) {
    Blink b;
    b.hold();
    CHECK(b.holds() && b.light() == 1 && b.clock() == 1);
    for (int i = 0; i < 100; i++) b.frame(kFrame, false);
    CHECK(b.holds());
    b.close();
    float last = 1;
    int frames = 0;
    while (b.state() == Blink::Closing) { b.frame(kFrame, false); CHECK(b.light() <= last); last = b.light(), frames++; }
    CHECK(frames < 10 && b.state() == Blink::Dark && b.light() == 0 && b.clock() > 1);
    for (int i = 0; i < 60; i++) CHECK(!b.frame(kFrame, false));
    CHECK(b.frame(kFrame, true)); // (seen from elsewhere at once: in the dark)
    CHECK(b.light() < 0.1f && b.clock() == 1);
    for (int i = 0; i < 20; i++) b.frame(kFrame, true);
    CHECK(b.state() == Blink::Open && b.light() == 1);
}

TEST(blink_never_stays_shut) {
    Blink b;
    b.hold(), b.close();
    for (int i = 0; i < 36 * 17; i++) b.frame(kFrame, false);
    CHECK(b.state() == Blink::Open);
}

TEST(moved_is_done_once_it_rests) {
    Moved m;
    m.frame(kFrame, true); // (set in place)
    for (int i = 0; i < 100; i++) m.frame(kFrame, false);
    CHECK(!m.done());
    for (int i = 0; i < 108; i++) { m.frame(kFrame, i % 2 == 0); CHECK(!m.done()); }
    for (int i = 0; i < 12; i++) m.frame(kFrame, false);
    CHECK(m.done());
}

TEST(stand_there_and_back) {
    const Stand a = hand_for(kSlot);
    CHECK(near((a * a.inverse()).at, {}) && near((a.inverse() * a).x, {1, 0, 0}) && near(a.inverse().point(a.point({1, 2, 3})), {1, 2, 3}));
    const Stand half = a.toward(a, 0.5f);
    CHECK(near(half.x, a.x) && near(half.y, a.y) && near(half.z, a.z)); // (whichever hand it has)
}

TEST(card_is_taken_slid_in_and_kept_to_the_line) {
    CardReader r;
    r.slot(kSlot);
    CardReader::Hand hands[2];
    CHECK(near(r.on_line(0).point({0, CardReader::kBlade, CardReader::kAcross}), kSlot.at));
    for (int i = 0; i < 36; i++) r.frame(kFrame, false, hands);
    CHECK(r.state() == CardReader::Away && r.shown() == 0);
    for (int i = 0; i < 36; i++) r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Ready && about(r.shown(), CardReader::kGhost));
    hands[1] = {true, hand_for(r.card()), 0};
    r.frame(kFrame, true, hands);
    CHECK(r.holder() == -1);
    hands[1].grip = 1;
    r.frame(kFrame, true, hands);
    CHECK(r.holder() == 1 && r.state() == CardReader::Free);
    CHECK(near(r.holding().at, hands[1].at.at, 0.01f));
    // Brought over, not quite straight, a little to the side.
    Stand off = r.on_line(-0.02f);
    off.at = off.at + kSlot.y * 0.03f;
    off.y = gr::normalize(off.y + off.z * 0.2f), off.z = gr::normalize(off.z - off.y * gr::dot(off.z, off.y));
    const Stand from = hands[1].at, to = hand_for(off);
    for (int i = 1; i <= 20; i++) { hands[1].at = from.toward(to, float(i) / 20); r.frame(kFrame, true, hands); }
    CHECK(r.state() == CardReader::Sliding);
    for (int i = 0; i < 20; i++) r.frame(kFrame, true, hands);
    const gr::Vec3 end = kSlot.inverse().point(r.card().point({0, CardReader::kBlade, CardReader::kAcross}));
    CHECK(std::hypot(end.x, end.y) < 0.002f && gr::dot(r.card().y, kSlot.z) > 0.999f); // on the line, though the hand is not
    // Pushed in: it buzzes as it goes and is done once.
    int in = 0;
    float buzz = 0;
    for (int i = 0; i < 60; i++) {
        hands[1].at.at = hands[1].at.at + kSlot.z * 0.005f;
        const auto s = r.frame(kFrame, true, hands);
        in += s.in, buzz = std::max(buzz, s.buzz);
    }
    CHECK(in == 1 && buzz > 0.3f && r.state() == CardReader::In && r.holder() == 1);
    CHECK(near(r.card().at, r.on_line(CardReader::kDeep).at, 0.002f));
    hands[1].grip = 0;
    r.frame(kFrame, true, hands);
    CHECK(r.holder() == -1 && r.state() == CardReader::In);
    r.done();
    CHECK(r.state() == CardReader::Away);
}

TEST(card_let_go_goes_back_and_pulled_away_is_free) {
    CardReader r;
    r.slot(kSlot);
    CardReader::Hand hands[2];
    for (int i = 0; i < 36; i++) r.frame(kFrame, true, hands);
    hands[0] = {true, hand_for(r.card()), 1};
    r.frame(kFrame, true, hands);
    CHECK(r.holder() == 0);
    hands[0].at = hand_for(r.on_line(0.02f));
    r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Sliding);
    hands[0].at.at = hands[0].at.at + kSlot.x * 0.08f; // (held on the line until it is 10 cm off)
    r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Sliding);
    hands[0].at.at = hands[0].at.at + kSlot.x * 0.05f;
    for (int i = 0; i < 12; i++) r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Free && near(r.card().point({0, CardReader::kBar, CardReader::kBarAcross}), hands[0].at.at, 0.01f));
    hands[0].grip = 0;
    for (int i = 0; i < 36; i++) r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Ready && near(r.card().at, r.place().at, 0.002f) && about(r.shown(), CardReader::kGhost));
    // A hand that was closed as it came takes nothing.
    hands[0] = {true, {{9, 9, 9}}, 1};
    r.frame(kFrame, true, hands);
    hands[0].at = hand_for(r.card());
    r.frame(kFrame, true, hands);
    CHECK(r.holder() == -1);
}

TEST(hand_rig_puts_the_palm_where_it_is_held_and_bends_into_it) {
    // Two hands of points: a bone's own, and one shared at each joint; hanging, thumbs forward (-z), as the game's.
    Mesh m;
    auto add = [&](gr::Vec3 p, int a, int b) {
        m.positions.push_back({p.x, p.y, p.z});
        m.bones.push_back({uint8_t(a), uint8_t(b), 0, 0});
        m.weights.push_back(a == b ? std::array<uint8_t, 4>{255, 0, 0, 0} : std::array<uint8_t, 4>{128, 127, 0, 0});
    };
    const int fingers[5] = {22, 10, 13, 19, 16};
    for (int h = 0; h < 2; h++) {
        const float s = h ? -1.0f : 1.0f;
        const int by = h * 23;
        add({s * 0.5f, 1, 0}, 8 + by, 8 + by), add({s * 0.5f, 0.95f, 0}, 9 + by, 9 + by);
        for (int f = 0; f < 5; f++) {
            const float z = f ? -0.03f + 0.02f * float(f - 1) : -0.05f, top = f ? 0.9f : 0.96f;
            add({s * 0.5f, top, z}, 9 + by, fingers[f] + by);
            for (int k = 0; k < 3; k++) {
                add({s * 0.5f, top - 0.03f * (float(k) + 0.5f), z}, fingers[f] + k + by, fingers[f] + k + by);
                if (k) add({s * 0.5f, top - 0.03f * float(k), z}, fingers[f] + k - 1 + by, fingers[f] + k + by);
            }
        }
    }
    CHECK(HandRig::of_hands(m));
    HandRig rig;
    CHECK(rig.measure(m));
    CHECK(near(rig.at_rest(0).ahead, {0, -1, 0}) && near(rig.at_rest(0).thumb, {0, 0, -1}));
    CHECK(rig.at_rest(0).palm.x < -0.99f && rig.at_rest(1).palm.x > 0.99f); // (towards the body)
    std::vector<float> bones(HandRig::kBones * 12);
    HandPose hands[2];
    for (int h = 0; h < 2; h++) hands[h] = {true, {float(h), 5, 5}, {0, 0, 1}, {0, 1, 0}, {}};
    auto moved = [&](int bone, gr::Vec3 p) { const float* r = &bones[size_t(bone) * 12]; return gr::Vec3{r[0] * p.x + r[1] * p.y + r[2] * p.z + r[3], r[4] * p.x + r[5] * p.y + r[6] * p.z + r[7], r[8] * p.x + r[9] * p.y + r[10] * p.z + r[11]}; };
    rig.pose(hands, bones.data());
    for (int h = 0; h < 2; h++) CHECK(near(moved(9 + 23 * h, rig.at_rest(h).middle), hands[h].at));
    const gr::Vec3 open = moved(12, rig.at_rest(0).tips[1]), knuckle = moved(9, rig.at_rest(0).joints[1][0]);
    CHECK(gr::dot(gr::normalize(open - knuckle), {0, 0, 1}) > 0.99f);
    for (float& b : hands[0].bent) b = 1;
    rig.pose(hands, bones.data());
    // The left palm of a hand held out, thumb up, looks to the right (+x); closed, the tip is back over it.
    const gr::Vec3 closed = moved(12, rig.at_rest(0).tips[1]);
    CHECK(closed.x > knuckle.x + 0.02f && closed.z < open.z - 0.05f);
    CHECK(near(moved(10, rig.at_rest(0).joints[1][1]), moved(11, rig.at_rest(0).joints[1][1]))); // (no joint comes apart)
    hands[1].is = false;
    rig.pose(hands, bones.data());
    CHECK(near(moved(32, {1, 2, 3}), moved(42, {3, 2, 1})));
}

// However it is taken, the handle is in the fist and the blade ahead of the knuckles.
TEST(card_taken_crooked_is_held_by_its_handle) {
    for (int h = 0; h < 2; h++) {
        CardReader r;
        r.slot(kSlot);
        CardReader::Hand hands[2];
        for (int i = 0; i < 36; i++) r.frame(kFrame, true, hands);
        Stand at = hand_for(r.card());
        at.at = at.at + gr::Vec3{0.03f, 0.04f, 0.02f};
        at.y = gr::normalize(at.y + at.x * 0.8f), at.x = gr::cross(at.y, at.z) * -1.0f;
        hands[h] = {true, at, 1};
        r.frame(kFrame, true, hands);
        CHECK(r.holder() == h && gr::dot(r.card().y, at.y) < -0.999f && gr::dot(r.card().z, at.z) < -0.999f);
        CHECK(near(r.card().point({0, CardReader::kBar, CardReader::kBarAcross}), at.at, 0.01f) && near(r.holding().at, at.at, 0.001f));
        CHECK(gr::dot(gr::cross(r.card().y, r.card().z), r.card().x) * gr::dot(gr::cross(r.place().y, r.place().z), r.place().x) > 0); // (not its mirror image)
    }
}
