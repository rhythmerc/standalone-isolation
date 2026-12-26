// The game's curve and exposure (render/grade.h), against what the running game was seen to make.
#include "render/grade.h"
#include "test_framework.h"

using namespace iso;

namespace {
bool near(float a, float b, float by) { return std::abs(a - b) <= by * std::max(std::abs(b), 1e-3f); }
}

TEST(the_curve_rises_and_goes_back) {
    CHECK(Grade::curve(0) == 0 && Grade::curve(Grade::kWhite) > 0.9999f && Grade::curve(100) == 1);
    for (float x = 0.001f, was = 0; x < 9.5f; x *= 1.1f) {
        const float y = Grade::curve(x);
        CHECK(y > was && near(Grade::light_of(y), x, 2e-3f));
        was = y;
    }
}

TEST(the_curve_is_the_games) { // half as bright as can be at exp(-0.712) of its own scale, and three more
    const auto at = [](float log) { return Grade::curve(std::exp(log) * 5.5f / 6); };
    CHECK(near(at(-0.712f), 0.5f, 0.02f) && near(at(-2.228f), 0.1f, 0.02f) && near(at(0.388f), 0.8f, 0.02f) && near(at(1.504f), 0.95f, 0.02f));
}

TEST(the_exposure_is_the_games) { // (its state, and what it made of it)
    CHECK(near(Exposure::of(0.086889f), 5.5f / 0.848476f, 1e-3f) && near(Exposure::of(0.300193f), 5.5f / 1.15882f, 1e-3f) && near(Exposure::of(2.89f), 5.5f / 2.32727f, 1e-3f));
    CHECK(near(Exposure().now(), Exposure::kUsual, 0.02f));
}

TEST(the_eyes_get_used_to_it) {
    Exposure eyes;
    const float began = eyes.now();
    eyes.frame(1);
    CHECK(eyes.now() == began); // (nothing seen yet)
    eyes.look(0.02f);
    eyes.frame(1 / 36.0f);
    CHECK(eyes.now() < began && eyes.now() > 1.01f * Exposure::of(2.2f));
    for (int i = 0; i < 200; i++) eyes.frame(1 / 36.0f);
    CHECK(near(eyes.now(), Exposure::of(2.2f), 1e-3f));
}

TEST(the_brightest_tenth_is_not_asked) {
    std::vector<float> seen(100, 1.0f);
    for (size_t i = 0; i < 10; i++) seen[i * 7] = 1000;
    CHECK(near(Exposure::mean_of(seen), 1, 1e-4f));
}

TEST(a_grey_stays_grey_and_a_colour_goes_white) {
    const Grade g;
    const Rgb grey = g.of({0.3f, 0.3f, 0.3f}), dim = g.of({0.3f, 0.03f, 0.03f}), much = g.of({40, 4, 4});
    CHECK(near(grey.r, grey.g, 1e-4f) && near(grey.b, Grade::curve(0.3f), 1e-3f));
    CHECK(dim.r > 5 * dim.g && much.g > 0.95f * much.r);
}

TEST(the_table_is_the_grade) {
    const Grade g;
    const auto t = g.table(true);
    CHECK(t.size() == size_t(Grade::kSide) * Grade::kSide * Grade::kSide && t[0] == 3u << 30);
    const int r = 20, gr = 9, b = 13;
    const uint32_t is = t[size_t(b * Grade::kSide * Grade::kSide + gr * Grade::kSide + r)];
    const Rgb want = g.of({Grade::light_at(r), Grade::light_at(gr), Grade::light_at(b)});
    const float red = float(is & 1023) / 1023;
    CHECK(near(red * red, want.r, 5e-3f) && near(Grade::light_at(Grade::kSide - 1), Grade::kMost, 1e-3f));
}

TEST(a_fade_is_as_it_was) {
    CHECK(Exposure::faded(1) == 1 && Exposure::faded(0) == 0);
    for (float l = 0.1f, was = 0; l < 1; l += 0.1f) {
        const float f = Exposure::faded(l);
        CHECK(f > was && f < 1);
        const float before = Grade::plain({0.15f * l}).r / Grade::plain({0.15f}).r, now = Grade::curve(0.05f * Exposure::kUsual * f) / Grade::curve(0.05f * Exposure::kUsual);
        CHECK(near(now, before, 1e-2f));
        was = f;
    }
}
