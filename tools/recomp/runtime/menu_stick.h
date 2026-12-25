#pragma once
// The left stick in the game's menus, as its D-pad. The game's own way with it (0xCD0010) is four buttons that are down past half of the
// way, and an axis that the film hears of besides; the D-pad's four are plain ones, and answer better. docs/QUEST.md.
#include <stdint.h>
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { MENU_UP = 1 << 11, MENU_DOWN = 1 << 12, MENU_LEFT = 1 << 13, MENU_RIGHT = 1 << 14 }; // SDL's buttons
typedef struct { int listens, rested; uint32_t down; } MenuStick;

// The D-pad's button for a stick at x, y (y down), or none. `listens`: a menu does. A stick that was pushed as the menu came has to be let
// go first; a direction holds until the stick is a good way back, or clearly goes another.
static inline uint32_t menu_stick(MenuStick* m, int listens, int x, int y) {
    enum { PUSHED = 15000, LET_GO = 10000 };
    const int across = abs(x), along = abs(y), most = across > along ? across : along;
    if (!listens) { m->listens = m->rested = 0, m->down = 0; return 0; }
    if (!m->listens) m->listens = 1, m->rested = 0;
    if (most < LET_GO) m->rested = 1, m->down = 0;
    if (!m->rested || most < (m->down ? LET_GO : PUSHED)) return m->down;
    const int sideways = m->down & (MENU_LEFT | MENU_RIGHT) ? across * 4 > along * 3 : m->down ? across * 3 > along * 4 : across > along;
    return m->down = sideways ? (x < 0 ? MENU_LEFT : MENU_RIGHT) : (y < 0 ? MENU_UP : MENU_DOWN);
}

// Whether one of the game's menus hears the D-pad now: the last of those that asked for its Up. By their classes, so that hacking, the
// map and the other games within the game keep the stick as it is.
static inline int menu_listens(void) {
    const uint64_t interface = *(const uint64_t*)(uintptr_t)0x4088C90, all = interface ? *(const uint64_t*)(uintptr_t)(interface + 0xE8) : 0;
    if (all < 0x10000 || all >> 47 || all & 7) return 0; // (as the game starts there may be nothing sensible there)
    const uint64_t up = all + 0x90 + 0x68 * 6, n = *(const uint64_t*)(uintptr_t)up; // how many, and 16 bytes for each
    if (!n || n > 6) return 0;
    const uint64_t layer = *(const uint64_t*)(uintptr_t)(up + 8 + 16 * (n - 1));
    if (layer < 0x10000 || layer >> 47 || layer & 7) return 0;
    switch (*(const uint64_t*)(uintptr_t)layer) {
    case 0x240E730: // the main menu
    case 0x240F210: // the pause menu
    case 0x240F390: // the game is over
    case 0x240F910: // a question over them
    case 0x240F510: // brightness
        return *(const uint8_t*)(uintptr_t)(layer + 0x44) != 0;
    }
    return 0;
}
#ifdef __cplusplus
}
#endif
