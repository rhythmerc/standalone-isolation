// The headset's controllers as the game's gamepad (viewer/touch_pad.h).
#include "test_framework.h"

#include "viewer/touch_pad.h"
#include "../tools/recomp/runtime/menu_stick.h"

using namespace iso;

namespace {

struct Hands {
    TouchPad touch;
    double now = 10;
    int panels = 0;
    Pad step(uint32_t buttons, int16_t x = 0, int16_t y = 0, int16_t left_y = 0) { // a frame, 36 a second
        Pad p;
        p.buttons = buttons, p.axes[1] = left_y, p.axes[2] = x, p.axes[3] = y;
        panels += touch.frame(p, now);
        now += 1 / 36.0;
        return p;
    }
};
constexpr uint32_t Start = TouchPad::Start, Back = TouchPad::Back, Click = TouchPad::RightClick, A = 1;

} // namespace

TEST(touch_pad_plain) {
    Hands h;
    const Pad p = h.step(A | Click, 20000, -20000, -32767);
    CHECK(p.buttons == (A | Click) && p.axes[2] == 20000 && p.axes[3] == -20000 && p.axes[1] == -32767);
}

TEST(touch_pad_menu_tapped_is_start) {
    Hands h;
    for (int i = 0; i < 4; i++) CHECK(h.step(Start).buttons == 0); // not yet known which it is
    int starts = 0;
    for (int i = 0; i < 20; i++) { const Pad p = h.step(0); CHECK(!(p.buttons & Back)); starts += (p.buttons & Start) != 0; }
    CHECK(starts >= 3 && starts <= 6);
}

TEST(touch_pad_menu_held_is_back) {
    Hands h;
    int backs = 0;
    for (int i = 0; i < 36; i++) { const Pad p = h.step(Start, 0, 0, -32767); CHECK(!(p.buttons & Start) && p.axes[1] == -32767); backs += (p.buttons & Back) != 0; }
    CHECK(backs > 15 && backs < 25);
    for (int i = 0; i < 20; i++) CHECK(h.step(0).buttons == 0);
}

TEST(touch_pad_menu_and_stick_is_the_dpad) {
    Hands h;
    h.step(Start);
    CHECK(h.step(Start, 32767, 3000).buttons == TouchPad::Right);
    CHECK(h.step(Start, -32767, 3000).buttons == TouchPad::Left);
    CHECK(h.step(Start, 0, -32767).buttons == TouchPad::Up);
    const Pad down = h.step(Start, 0, 32767);
    CHECK(down.buttons == TouchPad::Down && down.axes[3] == 0); // the camera stays
    for (int i = 0; i < 36; i++) CHECK(!(h.step(Start).buttons & Back)); // it was a modifier
    const Pad after = h.step(0, 32767, 0);
    CHECK(after.buttons == 0 && after.axes[2] == 0); // still pushed: not the camera's yet
    h.step(0);
    CHECK(h.step(0, 32767, 0).axes[2] == 32767);
}

TEST(touch_pad_menu_and_click_is_the_panel) {
    Hands h;
    h.step(Start);
    for (int i = 0; i < 5; i++) CHECK(h.step(Start | Click).buttons == 0);
    CHECK(h.panels == 1);
    CHECK(h.step(Click).buttons == 0);
    for (int i = 0; i < 20; i++) CHECK(h.step(0).buttons == 0); // and neither Start nor a crouch
    CHECK(h.panels == 1);
}

TEST(left_stick_is_the_dpad_in_a_menu) {
    MenuStick m{};
    CHECK(menu_stick(&m, 0, 0, -32767) == 0);     // as she walks
    CHECK(menu_stick(&m, 1, 0, -32767) == 0);     // still pushed as the menu comes
    CHECK(menu_stick(&m, 1, 0, 0) == 0);
    CHECK(menu_stick(&m, 1, 0, 14000) == 0 && menu_stick(&m, 1, 0, 16000) == MENU_DOWN);
    CHECK(menu_stick(&m, 1, 0, 11000) == MENU_DOWN && menu_stick(&m, 1, 0, 9000) == 0); // no flutter at the edge
    CHECK(menu_stick(&m, 1, 3000, -20000) == MENU_UP);
    CHECK(menu_stick(&m, 1, 21000, -20000) == MENU_UP && menu_stick(&m, 1, 30000, -20000) == MENU_RIGHT); // nor at a corner
    CHECK(menu_stick(&m, 1, 0, 32767) == MENU_DOWN); // straight through to another
    CHECK(menu_stick(&m, 1, -32768, 0) == MENU_LEFT);
    CHECK(menu_stick(&m, 0, -32767, 0) == 0 && menu_stick(&m, 1, -32767, 0) == 0);
    CHECK(MENU_UP == TouchPad::Up && MENU_DOWN == TouchPad::Down && MENU_LEFT == TouchPad::Left && MENU_RIGHT == TouchPad::Right);
}

TEST(touch_pad_right_grip_is_the_hands_in_play_and_a_button_in_menus) {
    TouchPad touch;
    const auto told = [&](uint32_t buttons, bool plays) { Pad p; p.buttons = buttons; touch.frame(p, 1, plays); return p.buttons; };
    constexpr uint32_t G = TouchPad::RightGrip;
    CHECK(told(G | A, true) == A);
    CHECK(told(G, false) == 0); // (a menu opens with it closed: that is no press there)
    CHECK(told(0, false) == 0);
    CHECK(told(G, false) == G);
    CHECK(told(G, true) == 0);  // (nor does one from a menu go on into play)
    CHECK(told(1u << 9, true) == 1u << 9); // (the left one is as it was)
}
