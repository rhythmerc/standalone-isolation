// What a hand's lever and door sound like (src/viewer/creak.h): silent when still, louder and higher when faster.
#include "test_framework.h"

#include "viewer/hand_sounds.h"

#include <vector>

using iso::Creak;
using iso::Going;
using iso::HandSounds;

namespace {
constexpr float kRate = 48000;
// Seconds of it at a steady speed, by frames of 1/72 s.
std::vector<float> at(const Creak::Kind& kind, float speed, float seconds, float from = 0) {
    Creak c(kind);
    std::vector<float> out;
    for (float t = 0, a = from; t < seconds; t += 1 / 72.0f, a += speed / 72) {
        c.moves(a, 1 / 72.0f, 0);
        std::vector<float> some(size_t(kRate / 72) * 2);
        c.add(some.data(), int(some.size() / 2), kRate);
        out.insert(out.end(), some.begin(), some.end());
    }
    return out;
}
float loud(const std::vector<float>& s) { double sum = 0; for (const float x : s) sum += double(x) * x; return float(std::sqrt(sum / double(s.size()))); }
// How often it goes through zero, a second: how high it is, about.
float high(const std::vector<float>& s) { int n = 0; for (size_t i = 2; i < s.size(); i += 2) n += (s[i] > 0) != (s[i - 2] > 0); return float(n) * kRate / float(s.size()); }
}

TEST(creak_is_silent_while_nothing_moves) {
    for (const auto& kind : {HandSounds::kLever, HandSounds::kDoor, HandSounds::kPump}) {
        CHECK(loud(at(kind, 0, 0.5f, 1.2f)) == 0);
        CHECK(loud(at(kind, Creak::kStill * 0.9f, 0.5f)) == 0); // (a hand is never quite still)
    }
}

TEST(creak_follows_the_hand) {
    for (const auto& kind : {HandSounds::kLever, HandSounds::kDoor, HandSounds::kPump}) {
        const auto slow = at(kind, 0.5f, 3), fast = at(kind, 3, 1);
        CHECK(loud(slow) > 0.001f);
        CHECK(loud(fast) > loud(slow) * 1.6f);
        for (const float x : fast) CHECK(std::isfinite(x) && std::abs(x) < 1);
    }
    // (By a recording of one tone, as what is in a real one goes up and down by itself.)
    std::vector<int16_t> tone(24000 * 2);
    for (size_t i = 0; i < tone.size(); i++) tone[i] = int16_t(9000 * std::sin(float(i) * 6.2831853f * 500 / 24000));
    const Creak::Clip clip{tone.data(), int(tone.size())};
    const Creak::Kind one{{&clip, 1}, {}, {}};
    CHECK(high(at(one, 4, 0.5f)) > high(at(one, 0.5f, 0.5f)) * 1.1f);
}

TEST(creak_ends_as_the_hand_stops) {
    Creak c(HandSounds::kDoor);
    std::vector<float> some(4800 * 2);
    float a = 0;
    for (int f = 0; f < 72; f++) c.moves(a += 2 / 72.0f, 1 / 72.0f, 0), c.add(some.data(), 666, kRate);
    c.moves(a, 1 / 72.0f, 0);
    std::fill(some.begin(), some.end(), 0.0f), c.add(some.data(), 4800, kRate); // a tenth of a second for it to die away
    for (int k = 0; k < 4; k++) std::fill(some.begin(), some.end(), 0.0f), c.add(some.data(), 4800, kRate);
    CHECK(loud(some) < 1e-5f);
}

TEST(creak_strikes_once) {
    Creak c(HandSounds::kLever);
    std::vector<float> first(4800 * 2), later(4800 * 2);
    c.strikes(1), c.add(first.data(), 4800, kRate);
    for (int k = 0; k < 7; k++) std::fill(later.begin(), later.end(), 0.0f), c.add(later.data(), 4800, kRate);
    CHECK(loud(first) > 0.05f);
    CHECK(loud(later) == 0);
    CHECK(HandSounds::kLever.taps.count == 0 && HandSounds::kPump.taps.count == 0 && HandSounds::kDoor.taps.count > 0);
    for (const auto& kind : {HandSounds::kLever, HandSounds::kDoor, HandSounds::kPump}) { // (a hand that takes it is heard only at a door, and less)
        Creak soft(kind), hard(kind);
        std::vector<float> tap(4800 * 2), blow(4800 * 2);
        hard.strikes(1), hard.add(blow.data(), 4800, kRate);
        soft.strikes(1, true), soft.add(tap.data(), 4800, kRate);
        CHECK(loud(tap) < loud(blow) && (loud(tap) > 0.002f) == (kind.taps.count > 0));
    }
}

TEST(creak_goes_on_for_as_long_as_the_hand) { // longer than any one recording, and with no gap where one goes over into the next
    for (const auto& kind : {HandSounds::kLever, HandSounds::kDoor, HandSounds::kPump}) {
        const auto s = at(kind, 2, 9);
        const size_t some = size_t(kRate * 0.25f) * 2;
        for (size_t i = some; i + some <= s.size(); i += some) CHECK(loud({s.begin() + long(i), s.begin() + long(i + some)}) > 0.001f);
    }
}

TEST(creak_of_a_lever_pulled_strikes_at_its_end) {
    Creak c(HandSounds::kLever);
    Going g;
    const float rest = 0.3f, end = 2.84f, dt = 1 / 72.0f;
    float a = rest, began = -1, there = -1;
    g.frame(c, false, a, rest, end, -1, 0, dt);
    for (int f = 0; f < 200; f++) {
        a = a > end - 0.75f ? std::min(a + 9 * dt, end) : a + 1.5f * dt; // (as Lever does it: the rest of its way alone)
        g.frame(c, true, a, rest, end, -1, 0, dt);
        if (c.struck() && began < 0) began = float(f) * dt;
        if (a >= end && there < 0) there = float(f) * dt;
    }
    CHECK(c.struck() == 1);
    CHECK(began == there);
    for (int f = 0; f < 72; f++) a = std::max(a - 5 * dt, rest), g.frame(c, a > rest + 0.001f, a, rest, end, -1, 0, dt);
    CHECK(c.struck() == 2); // (back at its rest)
}

TEST(creak_of_a_lever_left_alone_is_silent) { // she comes to one, and walks on: what is told of it goes from nothing to its rest and back to nothing
    Creak c(HandSounds::kLever);
    Going g;
    for (const float a : {0.0f, 0.3f, 0.3f, 0.0f, 0.0f}) g.frame(c, false, a, 0.3f, 2.84f, -1, 0, 1 / 72.0f);
    CHECK(c.struck() == 0);
}
