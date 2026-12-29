#pragma once
#include <stdint.h>
// Where the radios are, in all of the game's levels: one prefab (AYZ\_PROPS_\DYNAMIC\HABITATION\BOOMBOX), and a record's +0x5C for the icon of each. That is made of the numbers of
// the entities it is in, from the level down (docs/SCENE.md, "Buttons for a finger"). In order. (0x1697B2D7, and 0x6FE1C26E of the recorders, are the dev room's: docs/DEV_ROOM.md.)
static const uint32_t radios[] = {
    0x0D983926, 0x0DAFE007, 0x0EBFC67A, 0x11EA5B22, 0x14D8828F, 0x1697B2D7, 0x174B2C81, 0x1AA8340A, 0x2181DD81, 0x22B68CBF, 0x23BAC233,
    0x298FBB05, 0x29D0CB04, 0x2A6CB84E, 0x30560923, 0x316E6808, 0x39DAD2CA, 0x40C6A3E6, 0x40E13D56, 0x44C48FFC, 0x45ADBD23,
    0x468F3CB7, 0x5324C91C, 0x590C67DD, 0x5B0536A2, 0x5D126336, 0x63051D03, 0x638F4405, 0x6CBFCAEC, 0x6F36218E, 0x6FDD2427,
    0x8097F0B7, 0x86E802CE, 0x88D49D1A, 0x8B29CD80, 0x8D9778AA, 0x96FEB386, 0x9733DC6B, 0x9B089FCC, 0x9D6EE63B, 0xA7710CCB,
    0xABD54BAB, 0xAC5299C4, 0xAF9BE129, 0xB610F91E, 0xBC86089B, 0xBF927E27, 0xC5173EDB, 0xCA0AE5A6, 0xD2ECB439, 0xDB557F63,
    0xDDA553B4, 0xE71E1896, 0xEDF23007, 0xF8296F61, 0xFB47CB5D, 0xFEBDA1AF,
};
// The tape recorders with a log on them, the same way (ARCHETYPES\GAMEPLAY\PICKUPS\LOGS\AUDIOLOG_RECORDER, its USE 3e5cf73d): 27 and the dev room's, in order.
static const uint32_t recorders[] = {
    0x1C6CCE5B, 0x2093EC52, 0x2589C3C1, 0x391E1143, 0x48FDE0AE, 0x4A390234, 0x51701B0D, 0x593CD392, 0x614362A5, 0x6888AAA4,
    0x6B670945, 0x6FE1C26E, 0x7D1718AA, 0x81D6F747, 0x88AEDE89, 0x9D5B84CA, 0xA21D1650, 0xA4F2C641, 0xAE56C7DA, 0xAEAE6050, 0xD351A84B,
    0xD7E599DE, 0xDDBA3EA9, 0xDEFCF488, 0xE3285ECB, 0xE789B6D6, 0xF11AD875, 0xFE60DBC9,
};
static int is_in(const uint32_t* list, int to, uint32_t where) {
    int from = 0;
    while (from < to) {
        const int half = (from + to) / 2;
        if (list[half] == where) return 1;
        if (list[half] < where) from = half + 1; else to = half;
    }
    return 0;
}
static int is_radio(uint32_t where) { return is_in(radios, (int)(sizeof radios / sizeof *radios), where); }
static int is_recorder(uint32_t where) { return is_in(recorders, (int)(sizeof recorders / sizeof *recorders), where); }
