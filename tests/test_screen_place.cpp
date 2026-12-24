// Where the game's interface hangs (viewer/screen_place.h).
#include "test_framework.h"

#include "viewer/screen_place.h"

using namespace iso;

TEST(screen_place_is_straight_ahead_at_first) {
    ScreenPlace s;
    s.frame(0, 0, 1, 0, 0.03f, false);
    CHECK(std::abs(s.x(2)) < 1e-5f && std::abs(s.y() - 1) < 1e-5f && std::abs(s.z(2) + 2) < 1e-5f);
    s.frame(1.5707963f, 0, 1, 0, 0.03f, true); // to the left: along -x
    CHECK(std::abs(s.x(2) + 2) < 1e-4f && std::abs(s.z(2)) < 1e-4f);
}

TEST(screen_place_stays_while_one_looks_about_it) {
    ScreenPlace s;
    s.frame(0, 0, 0, 0, 0.03f, false);
    for (int i = 0; i < 100; i++) s.frame(0.6f * std::sin(float(i) * 0.2f), 0.1f, 0, 0, 0.03f, false);
    CHECK(s.yaw() == 0 && s.x(2) == 0);
}

TEST(screen_place_comes_all_the_way_round) {
    ScreenPlace s;
    s.frame(3.0f, 0, 0, 0, 0.03f, false);
    for (int i = 0; i < 100; i++) s.frame(-2.3f, 0, 0, 0, 0.03f, false); // the short way, past half a turn
    CHECK(std::abs(std::remainder(s.yaw() + 2.3f, 6.2831853f)) < ScreenPlace::kNear);
    CHECK(s.yaw() > 3.0f);
}
