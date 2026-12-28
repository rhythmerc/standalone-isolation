// The time on her wrist watch (render/watch.h).
#include "test_framework.h"

#include "render/watch.h"

using namespace iso;

namespace {
// Two dials in a plane, one `apart` below the other (or above it: below 0), a triangle each with the glass's middle in it.
Mesh dials(float apart) {
    Mesh m;
    for (int k = 0; k < 2; k++) {
        for (const auto& [x, y] : {std::array{0.0f, 0.0f}, std::array{2.0f, 0.0f}, std::array{0.0f, 2.0f}}) {
            m.positions.push_back({x, -y - apart * float(k), 0}), m.normals.push_back({0, 0, 1}), m.uvs.push_back({x, y});
            m.bones.push_back({8, 0, 0, 0}), m.weights.push_back({255, 0, 0, 0});
        }
        for (int i = 0; i < 3; i++) m.indices.push_back(uint16_t(k * 3 + i));
    }
    return m;
}
int red(const std::vector<uint32_t>& p, int x, int y) { return int(p[size_t(y * watch::kWidth + x)] & 255); }
}

TEST(watch_knows_german_time) {
    CHECK(watch::german_offset(1767225600) == 3600);                                                  // 2026-01-01 00:00 UTC
    CHECK(watch::german_offset(1774745999) == 3600 && watch::german_offset(1774746000) == 7200);      // 2026-03-29 01:00 UTC
    CHECK(watch::german_offset(1792889999) == 7200 && watch::german_offset(1792890000) == 3600);      // 2026-10-25 01:00 UTC
    CHECK(watch::german_offset(1806195599) == 3600 && watch::german_offset(1806195600) == 7200);      // 2027-03-28 01:00 UTC
    CHECK(watch::times(1767221940)[1] == 23 * 60 + 59 && watch::times(1767222000)[1] == 0);           // midnight there: 23:00 UTC
}

TEST(watch_has_a_window_over_each_dial) {
    for (const float apart : {3.0f, -3.0f}) { // the upper one first, and last
        const Mesh w = watch::windows(dials(apart));
        CHECK(w.positions.size() == 8 && w.indices.size() == 12 && w.bones.size() == 8 && w.weights.size() == 8);
        if (w.positions.size() != 8) continue;
        const size_t upper = apart > 0 ? 0 : 4, lower = 4 - upper;
        CHECK(w.uvs[upper][1] == 0 && w.uvs[upper + 2][1] == 0.5f && w.uvs[lower][1] == 0.5f && w.uvs[lower + 2][1] == 1);
        CHECK(w.positions[upper][1] > w.positions[lower][1]);
        CHECK(std::abs(w.positions[0][0] - watch::kGlass[0]) < 1e-5f && std::abs(w.positions[0][1] + watch::kGlass[1]) < 1e-5f && w.positions[0][2] > 0);
    }
    Mesh one = dials(3);
    one.indices.resize(3);
    CHECK(watch::windows(one).positions.empty() && watch::windows(Mesh{}).positions.empty());
}

TEST(watch_shows_both_times) {
    const std::vector<uint32_t> drawn = watch::pieces(), a = watch::picture(drawn, {0, 23 * 60 + 59}), b = watch::picture(drawn, {23 * 60 + 59, 0});
    const size_t half = size_t(watch::kWidth * watch::kHeight);
    CHECK(a.size() == half * 2);
    CHECK(std::equal(a.begin(), a.begin() + ptrdiff_t(half), b.begin() + ptrdiff_t(half)) && std::equal(b.begin(), b.begin() + ptrdiff_t(half), a.begin() + ptrdiff_t(half)));
    CHECK(red(a, 30, 40) < 60 && red(b, 30, 40) > 200); // the first digit's middle: out for a 0, lit for a 2
    for (int x = 0; x < watch::kWidth; x++) CHECK(red(a, x, watch::kHeight - 1) < 40 && red(a, x, watch::kHeight) < 40); // dark where the two meet
    for (int d = 0; d < 10; d++) { // each digit is the same in every place, but for its neighbours' light
        const std::vector<uint32_t> p = watch::picture(drawn, {d * 60 + d, 0});
        for (int y = 0; y < watch::kHeight; y++) for (int x = 4; x < 36; x++) CHECK(std::abs(red(p, watch::kAt[1] + x, y) - red(p, watch::kAt[3] + x, y)) < 8);
    }
}
