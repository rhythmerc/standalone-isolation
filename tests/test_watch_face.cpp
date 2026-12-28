// Her watch's face (render/watch_face.h).
#include "test_framework.h"

#include "render/watch_face.h"

using namespace iso;

TEST(watch_face_bar_goes_by_steps) {
    CHECK(WatchFace::steps(1) == 18 && WatchFace::steps(0.5f) == 9 && WatchFace::steps(0) == 0);
    CHECK(WatchFace::steps(0.001f) == 0 || WatchFace::steps(0.001f) == 1);
    CHECK(WatchFace::steps(0.01f) == 1 && WatchFace::steps(2) == 18 && WatchFace::steps(-1) == 0);
}

TEST(watch_face_is_in_the_middle) {
    int left = 99, right = -1, top = 99, bottom = -1;
    for (int y = 0; y < WatchFace::kDown; y++) for (int x = 0; x < WatchFace::kAcross; x++) if (WatchFace::dot(x, y, WatchFace::kSteps))
        left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
    CHECK(left == WatchFace::kAcross - 1 - right && top == WatchFace::kDown - 1 - bottom);
}

TEST(watch_face_shows_the_bar_on_the_lower_dial) {
    const std::vector<uint8_t> gray(16 * 16 * 4, 20);
    const WatchFace face(gray.data(), 16, 16);
    const auto full = face.picture(18), half = face.picture(9), plain = face.picture(-1);
    const auto at = [](const std::vector<uint32_t>& p, int dial, float u, float v) { return p[size_t(dial * WatchFace::kSide + int(v * WatchFace::kSide)) * WatchFace::kSide + size_t(u * WatchFace::kSide)]; };
    CHECK(full.size() == size_t(2 * WatchFace::kSide * WatchFace::kSide));
    int differ[2] = {}, dark = 0;
    for (size_t i = 0; i < full.size(); i++) differ[i >= full.size() / 2] += full[i] != half[i], dark += (full[i] >> 8 & 255) < 60 && i >= full.size() / 2 && (full[i] >> 24) > 150;
    CHECK(differ[0] == 0 && differ[1] > 1000 && dark > 2000);
    CHECK((at(full, 0, 0.5f, 0.45f) & 255) > 180 && at(full, 0, 0.5f, 0.45f) >> 24 == 0); // the upper one: cream, no light behind
    CHECK(at(full, 1, 0.5f, 0.6f) >> 24 > 200 && at(full, 1, 0.5f, 0.05f) >> 24 < 20);
    CHECK((plain[1000] & 0xFFFFFF) == 0x141414 && plain[1000] >> 24 == 0);
}

TEST(watch_face_light_goes_from_green_to_red) {
    const auto full = WatchFace::light(1), half = WatchFace::light(0.5f), low = WatchFace::light(0.2f);
    CHECK(full[1] > 4 * full[0] && full[1] > 2 * full[2]);
    CHECK(half[0] > 0.9f * half[1] && half[1] > 5 * half[2]);
    CHECK(low[0] > 20 * low[1] && low == WatchFace::light(0.01f));
}

TEST(watch_face_heart_beats_faster_the_less_health_there_is) {
    float last = 1e9f;
    for (float h = 1; h >= WatchFace::kLow; h -= 0.05f) { CHECK(WatchFace::beat(h) < last); last = WatchFace::beat(h); }
    CHECK(WatchFace::beat(1) > 1.5f * WatchFace::beat(0.5f) && WatchFace::beat(0.5f) > 1.9f * WatchFace::beat(0.2f));
    CHECK(WatchFace::beat(0) == WatchFace::beat(WatchFace::kLow) && WatchFace::beat(0) > 0.34f); // (under three a second: no flicker)
}

TEST(watch_face_only_its_heart_changes_as_it_blinks) {
    const std::vector<uint8_t> gray(16 * 16 * 4, 20);
    const WatchFace face(gray.data(), 16, 16);
    const auto with = face.picture(9, true), without = face.picture(9, false);
    const auto h = WatchFace::heart();
    int in = 0, out = 0;
    for (int y = 0; y < WatchFace::kSide; y++) for (int x = 0; x < WatchFace::kSide; x++) {
        const size_t i = size_t(WatchFace::kSide + y) * WatchFace::kSide + size_t(x);
        const float u = (float(x) + 0.5f) / WatchFace::kSide, v = (float(y) + 0.5f) / WatchFace::kSide;
        if (with[i] != without[i]) (u > h[0] && u < h[2] && v > h[1] && v < h[3] ? in : out)++;
    }
    CHECK(in > 800 && out == 0);
}

TEST(watch_face_without_its_heart_keeps_its_bar) {
    for (int y = 0; y < WatchFace::kDown; y++) for (int x = 0; x < WatchFace::kAcross; x++) CHECK(WatchFace::dot(x, y, 9, false) == (x >= 9 && WatchFace::dot(x, y, 9)));
}

TEST(watch_face_light_is_a_tint_in_a_lit_room) {
    const float dark = 8.7f * WatchFace::strength(8.7f), lit = 2.36f * WatchFace::strength(2.36f); // as shown
    CHECK(lit < 0.55f * dark && lit > 0.35f * dark);
    CHECK(WatchFace::strength(20) == WatchFace::strength(8.7f) && WatchFace::strength(0) < 2 * WatchFace::strength(8.7f));
}
