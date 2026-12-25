// Scenes told with a blink (viewer/blink.h), a card put in by hand (viewer/card.h), and the hands themselves (render/hand_rig.h).
#include "test_framework.h"

#include "render/hand_rig.h"
#include "viewer/grips.h"
#include "viewer/blink.h"
#include "viewer/card.h"
#include "viewer/glow.h"
#include "viewer/moments.h"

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
    for (const float out : {0.09f, 0.045f}) { // (not from too far out)
        hands[0].at = hand_for(r.on_line(-out));
        r.frame(kFrame, true, hands);
        CHECK(r.state() == CardReader::Free);
    }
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
    for (int i = 0; i < 72; i++) { // (solid until it is back)
        r.frame(kFrame, true, hands);
        CHECK(r.state() == CardReader::Ready && (r.shown() == 1 || near(r.card().at, r.place().at, 0.0101f)));
    }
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
    for (int f = 0; f < 5; f++) hands[0].bend(f, 1);
    rig.pose(hands, bones.data());
    // The left palm of a hand held out, thumb up, looks to the right (+x); closed, the tip is back over it.
    const gr::Vec3 closed = moved(12, rig.at_rest(0).tips[1]);
    CHECK(closed.x > knuckle.x + 0.02f && closed.z < open.z - 0.05f);
    CHECK(near(moved(10, rig.at_rest(0).joints[1][1]), moved(11, rig.at_rest(0).joints[1][1]))); // (no joint comes apart)
    hands[1].is = false;
    rig.pose(hands, bones.data());
    CHECK(near(moved(32, {1, 2, 3}), moved(42, {3, 2, 1})));

    // A larger hand grows about what it holds.
    HandPose large = hands[0];
    large.size = 1.5f, hands[0] = large;
    rig.pose(hands, bones.data());
    CHECK(near(moved(9, rig.at_rest(0).middle), hands[0].at));
    CHECK(std::abs(gr::length(moved(9, rig.at_rest(0).joints[1][0]) - moved(9, rig.at_rest(0).joints[4][0])) - 1.5f * gr::length(rig.at_rest(0).joints[1][0] - rig.at_rest(0).joints[4][0])) < 1e-3f);
    hands[0].size = 1;

    // Where the fingers are said to be is where they are drawn.
    HandPose bent = hands[0];
    for (int f = 0; f < 5; f++) for (int k = 0; k < 3; k++) bent.bent[f][k] = 0.2f + 0.1f * float(f) + 0.05f * float(k);
    bent.across = 0.7f, hands[0] = bent;
    rig.pose(hands, bones.data());
    const HandRig::Fingers at = rig.fingers(0, bent.bent, bent.across);
    for (int f = 0; f < 5; f++) for (int g = 0; g < 5; g++)
        CHECK(std::abs(gr::length(at.at[f][3] - at.at[g][3]) - gr::length(moved(fingers[f] + 2, rig.at_rest(0).tips[f]) - moved(fingers[g] + 2, rig.at_rest(0).tips[g]))) < 1e-3f);
}

namespace {
// A hand of the usual size, and a tube along y with both ends shut.
HandRig a_hand() {
    Mesh m;
    const int fingers[5] = {22, 10, 13, 19, 16};
    auto add = [&](gr::Vec3 p, int a, int b) {
        m.positions.push_back({p.x, p.y, p.z}), m.bones.push_back({uint8_t(a), uint8_t(b), 0, 0});
        m.weights.push_back(a == b ? std::array<uint8_t, 4>{255, 0, 0, 0} : std::array<uint8_t, 4>{128, 127, 0, 0});
    };
    for (int h = 0; h < 2; h++) {
        const float s = h ? -1.0f : 1.0f;
        const int by = h * 23;
        add({s * 0.5f, 1, 0}, 8 + by, 8 + by), add({s * 0.5f, 0.95f, 0}, 9 + by, 9 + by);
        for (int f = 0; f < 5; f++) {
            const float z = f ? -0.03f + 0.02f * float(f - 1) : -0.035f, top = f ? 0.9f : 0.97f, bone = f ? 0.032f : 0.036f;
            add({s * 0.5f, top, z}, 9 + by, fingers[f] + by);
            for (int k = 0; k < 3; k++) {
                add({s * 0.5f, top - bone * (float(k) + 0.9f), z}, fingers[f] + k + by, fingers[f] + k + by);
                if (k) add({s * 0.5f, top - bone * float(k), z}, fingers[f] + k - 1 + by, fingers[f] + k + by);
            }
        }
    }
    HandRig rig;
    CHECK(rig.measure(m));
    return rig;
}
std::vector<Grips::Triangle> tube(float r, float half) {
    std::vector<Grips::Triangle> out;
    for (int i = 0; i < 16; i++) {
        const float a = 6.2831853f * float(i) / 16, b = 6.2831853f * float(i + 1) / 16;
        const gr::Vec3 p{r * std::cos(a), -half, r * std::sin(a)}, q{r * std::cos(b), -half, r * std::sin(b)}, up{0, 2 * half, 0};
        out.push_back({p, q, q + up}), out.push_back({p, q + up, p + up}), out.push_back({p, q, gr::Vec3{0, -half, 0}}), out.push_back({p + up, q + up, gr::Vec3{0, half, 0}});
    }
    return out;
}
} // namespace

TEST(a_bottle_is_held_in_the_fist_by_either_hand) {
    const HandRig rig = a_hand();
    const float r = 0.024f;
    for (int h = 0; h < 2; h++) {
        const auto grips = Grips::find(rig, h, tube(r, 0.1f), {r, 0.1f, r}, false);
        CHECK(!grips.empty());
        if (grips.empty()) continue;
        const Grip& g = grips[0];
        CHECK(!std::strcmp(g.way, "wrap") && std::abs(g.in.y.z) > 0.9f); // (it lies as the thumb points)
        CHECK(g.in.y.z < -0.9f && std::abs(g.in.at.z) < 0.05f); // (upright, and by its middle)
        // The fingers are shut round it and not in it.
        const HandRig::Hand& rest = rig.at_rest(h);
        const HandRig::Fingers at = rig.fingers(h, g.bent, g.across);
        Stand hold;
        hold.at = rest.middle, hold.y = rest.ahead * -1.0f, hold.z = rest.thumb * -1.0f, hold.x = gr::cross(hold.y, hold.z) * -1.0f;
        const Stand thing = hold * g.in;
        int touch = 0;
        for (int f = 1; f < 5; f++) for (int k = 1; k < 4; k++) {
            const gr::Vec3 p = at.at[f][k] - thing.at;
            const float away = gr::length(p - thing.y * gr::dot(p, thing.y));
            CHECK(away > r);
            if (k > 1 && away < r + 0.016f) touch++;
        }
        CHECK(touch >= 3);
        // A hand twice the size holds a thing twice the size the same way.
        const auto twice = Grips::find(rig, h, tube(2 * r, 0.2f), {2 * r, 0.2f, 2 * r}, false, {}, 2);
        CHECK(!twice.empty() && gr::length(twice[0].in.at - g.in.at * 2) < 1e-3f && std::abs(twice[0].bent[1][1] - g.bent[1][1]) < 1e-3f);
        // Never upside down; and from however the hand comes, one of them is nearest.
        for (const Grip& o : grips) CHECK(o.in.y.z < 0.5f && Grips::nearest(grips, o.in));
    }
}

// However it is taken, the handle is in the fist and the blade ahead of the knuckles.
TEST(card_pointed_at_comes_to_the_hand) {
    CardReader r;
    r.slot(kSlot);
    CardReader::Hand hands[2];
    for (int i = 0; i < 120; i++) r.frame(kFrame, true, hands);
    Stand far = hand_for(r.card());
    far.at = far.at - kSlot.z * 0.7f;
    hands[1] = {true, far, 0, false};
    r.frame(kFrame, true, hands), hands[1].grip = 1, r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Ready); // not pointed at
    hands[1].points = true, r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::Ready); // a hand closed elsewhere
    hands[1].grip = 0, r.frame(kFrame, true, hands), hands[1].grip = 1;
    const gr::Vec3 was = r.card().at;
    CHECK(r.frame(kFrame, true, hands).click && r.holder() == 1 && r.shown() == 1);
    CHECK(gr::length(r.card().at - was) < 0.3f && near(r.holding().at, far.at, 0.001f)); // on its way, the hand where it is
    for (int i = 0; i < 20; i++) { r.frame(kFrame, true, hands); CHECK(near(r.holding().at, far.at, 0.001f)); }
    CHECK(r.state() == CardReader::Free && near(r.card().point({0, CardReader::kBar, CardReader::kBarAcross}), far.at, 0.01f));
}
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

TEST(blink_opens_early_where_she_will_stand_is_known) {
    Blink b;
    b.hold(), b.early(true), b.close();
    int unseen = 0;
    while (b.state() != Blink::Open) { b.frame(kFrame, false); unseen++; }
    CHECK(unseen * kFrame < 0.6f && b.hurries() && b.clock() > 1); // (half a second, and the game is still at it)
    b.frame(kFrame, true);
    CHECK(!b.hurries() && b.clock() == 1 && b.light() == 1);
}

TEST(card_comes_from_her_and_goes_back) {
    CardReader r;
    r.slot(kSlot);
    const gr::Vec3 chest{1.2f, 0.9f, 2.3f};
    r.chest(chest);
    CardReader::Hand hands[2];
    r.frame(kFrame, false, hands);
    CHECK(r.shown() == 0);
    r.frame(kFrame, true, hands);
    CHECK(near(r.card().at, chest, 0.05f));
    float away = gr::length(r.card().at - r.place().at);
    for (int i = 0; i < 36; i++) { r.frame(kFrame, true, hands); const float now = gr::length(r.card().at - r.place().at); CHECK(now <= away + 0.001f); away = now; }
    CHECK(away < 0.002f && about(r.shown(), CardReader::kGhost));
    r.frame(kFrame, false, hands); // she walks off
    CHECK(r.flies());
    for (int i = 0; i < 30; i++) r.frame(kFrame, false, hands);
    CHECK(!r.flies() && r.shown() == 0 && near(r.card().at, chest, 0.05f));
    // Used: out of the slot straight, then to her.
    for (int i = 0; i < 40; i++) r.frame(kFrame, true, hands);
    hands[1] = {true, hand_for(r.card()), 1};
    r.frame(kFrame, true, hands);
    for (int i = 0; i <= 40; i++) hands[1].at = hand_for(r.on_line(-0.03f + 0.005f * float(i))), r.frame(kFrame, true, hands);
    CHECK(r.state() == CardReader::In);
    hands[1].grip = 0;
    r.done();
    r.frame(kFrame, false, hands);
    const gr::Vec3 in = kSlot.inverse().point(r.card().point({0, CardReader::kBlade, CardReader::kAcross}));
    CHECK(r.flies() && std::hypot(in.x, in.y) < 0.002f && in.z > 0.05f);
    for (int i = 0; i < 40; i++) r.frame(kFrame, false, hands);
    CHECK(!r.flies() && r.shown() == 0);
}

TEST(glow_begins_at_once_and_goes_between_all_and_half) {
    Glow g;
    g.frame(kFrame, -1);
    CHECK(g.now() == 0);
    float least = 1, most = 0, before = 1;
    int bright = 0;
    for (int i = 0; i < int(10 / kFrame); i++) {
        g.frame(kFrame, 7);
        if (i * kFrame <= Glow::kIn + kFrame) continue;
        least = std::min(least, g.now()), most = std::max(most, g.now()), bright += g.now() > 0.75f;
        CHECK(std::abs(g.now() - before) < 0.08f || before == 1); // (never at a jump)
        before = g.now();
    }
    CHECK(least >= 0.5f && least < 0.51f && most > 0.99f && std::abs(bright * kFrame - 5) < 0.5f);
    g.frame(kFrame, 8);
    CHECK(g.now() == 0); // (another: anew)
    for (int i = 0; i < int(Glow::kIn / kFrame) + 1; i++) g.frame(kFrame, 8);
    CHECK(g.now() > 0.98f);
    g.frame(kFrame, -1);
    CHECK(g.now() == 0);
}

TEST(use_ray_is_faint_and_never_sweeps_across) {
    UseRay r;
    const float a[3] = {1, 2, 3}, b[3] = {4, 5, 6}, none[3] = {};
    r.frame(kFrame, -1, none);
    CHECK(r.alpha() == 0);
    for (int i = 0; i < 20; i++) r.frame(kFrame, 5, a);
    CHECK(r.alpha() == UseRay::kAlpha && r.at()[2] == 3);
    r.frame(kFrame, 6, b);
    CHECK(r.alpha() < UseRay::kAlpha * 0.5f && r.at()[2] == 6);
    for (int i = 0; i < 20; i++) r.frame(kFrame, 6, b);
    r.frame(kFrame, -1, none);
    CHECK(r.alpha() > 0 && r.alpha() < UseRay::kAlpha && r.at()[2] == 6); // (it goes out where it was)
    for (int i = 0; i < 20; i++) r.frame(kFrame, -1, none);
    CHECK(r.alpha() == 0);
}

// She wakes as the game begins; and again when it is begun again from its first save, though the level is the same one.
TEST(waking_is_told_again_after_a_reload) {
    Moments m;
    LiveFrame f{};
    Comfort comfort;
    std::snprintf(f.level, sizeof f.level, "Production/BSP_Torrens/");
    auto at = [&](bool own, float x, float y, float z, int frames) {
        for (int i = 0; i < frames; i++) {
            f.flags = own ? LIVE_FIRST_PERSON : 0, f.eye[0] = x, f.eye[1] = y, f.eye[2] = z;
            m.scene(f, {}, comfort), m.frame(kFrame, own);
        }
    };
    for (const bool said : {true, false, true}) { // (whether the game's side has told of the load or not)
        f.loads += said;
        at(true, 4.27f, 9.2f, 10.5f, 20);
        CHECK(!m.holds());
        at(false, 2.69f, 8.02f, 12.53f, 40);
        CHECK(m.holds() && f.eye[0] == 2.69f);
        at(false, 3.2f, 8.6f, 11.8f, 60); // (she climbs out: not seen)
        CHECK(m.dark() || m.stays() || !m.holds());
        at(true, 3.49f, 9.25f, 10.93f, 200);
        CHECK(!m.holds() && !m.stays() && m.light() == 1);
    }
}

TEST(veil_after_a_load_waits_until_she_stands_and_opens_smoothly) {
    Veil v;
    const auto run = [&](float shade, bool own, float x, float height, int frames) { const float body[3] = {x, 0, 0}; for (int i = 0; i < frames; i++) v.scene(shade, own, body, height), v.frame(kFrame, false); };
    run(1, false, 0, 1.6f, 200);
    CHECK(v.light() == 0 && v.settling()); // (the game is still at its loading)
    run(0, true, 23.0f, -8, 1), run(0, true, 23.4f, 1.58f, 1);
    CHECK(v.light() == 0 && v.settling());
    float last = 0;
    int frames = 0;
    while (v.light() < 1 && ++frames < 1000) { run(0, true, 23.4f, 1.58f, 1); CHECK(v.light() >= last && v.light() - last < 0.12f); last = v.light(); }
    CHECK(float(frames) * kFrame > Veil::kStill + Veil::kOpens - 0.1f && float(frames) * kFrame < 1.2f);
    run(0.5f, true, 23.4f, 1.58f, 1); CHECK(std::abs(v.light() - 0.5f) < 0.01f); // (and the game's own fade as it has it)
    run(1, true, 23.4f, 1.58f, 1); CHECK(v.light() == 0);
}

TEST(veil_never_stays_shut_and_leaves_our_own_scenes_alone) {
    Veil v;
    const float body[3] = {};
    for (int i = 0; i < int(2.5f / kFrame); i++) { const float moves[3] = {float(i), 0, 0}; v.scene(0, true, moves, 1.6f), v.frame(kFrame, false); }
    CHECK(!v.settling());
    v.begin(), v.open();
    v.scene(1, false, body, 1.6f), v.frame(kFrame, true);
    CHECK(v.light() == 1);
    for (int i = 0; i < 60; i++) v.frame(kFrame, false);
    CHECK(v.light() == 0);
}

// The second level: lying on the floor is kept as it is seen, the game's own lids in it too; the eyes shut as she gets up, and open when she stands.
TEST(on_the_floor_until_she_stands) {
    Moments m;
    LiveFrame f{};
    Comfort comfort;
    std::snprintf(f.level, sizeof f.level, "Production/HAB_Airport/");
    float least = 1, most = 0;
    auto at = [&](bool own, float x, float y, float z, int frames, float shade = 0) {
        least = 1, most = 0;
        for (int i = 0; i < frames; i++) {
            f.flags = own ? LIVE_FIRST_PERSON : 0, f.eye[0] = x, f.eye[1] = y, f.eye[2] = z, f.shade = shade, f.view[0] = x;
            m.scene(f, {}, comfort), m.frame(kFrame, own);
            least = std::min(least, m.light()), most = std::max(most, m.light());
        }
    };
    at(true, -95.54f, 16.87f, -56.27f, 10, 1); // (a moment her own, in the dark)
    CHECK(!m.holds() && most == 0);
    at(false, -95.112f, 15.63f, -55.96f, 100, 1);
    CHECK(m.holds() && !m.stays() && most == 0);
    at(false, -95.112f, 15.63f, -55.96f, 60, 0);
    at(false, -95.115f, 15.62f, -55.955f, 60, 0);
    CHECK(m.holds() && least == 1 && f.eye[1] == 15.63f && f.view[0] == -95.112f); // (seen, and still)
    at(false, -95.112f, 15.63f, -55.96f, 60, 0.75f); // (her lids, heavy)
    CHECK(m.holds() && most < 0.5f);
    at(false, -95.112f, 15.63f, -55.96f, 60, 0);
    CHECK(least == 1);
    at(false, -95.3f, 15.7f, -55.9f, 60, 0);
    CHECK(m.dark() && !m.stays() && m.clock() > 1 && least == 0);
    at(false, -95.65f, 16.78f, -56.35f, 60, 0);
    CHECK(m.dark());
    at(true, -95.56f, 16.86f, -56.28f, 100, 0);
    CHECK(!m.holds() && !m.dark() && m.light() == 1 && m.clock() == 1);
    at(false, -95.112f, 15.63f, -55.96f, 10, 0); // (once only)
    CHECK(!m.holds());
}
