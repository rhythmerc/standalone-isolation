// The Torrens' MU-TH-UR room. It is in the first level whole, behind the door that the Nostromo's is behind too; but its door is without power there,
// and ten fields of its wall are off. The level's script says so as it is read (world/commands.bin's data), each in a value of its own: these are set.
#include "muthr.h"
#include "../../../src/scene/muthr_text.h"
#include <string.h>

// A value in the data: the script, whose (and by which thing in it), which, and it itself.
enum { TORRENS = 0x00B8AEBB, DOOR = 0x1B5A724E, DOOR_ITSELF = 0x785D0DB6, LIGHT_ON = (int)0xB3BF63C0 }; // AYZ\LEVELS\TORRENS\TORRENS; AYZ\DOORS\DOOR_MOTHER_ROOM; light_on_reset
static const uint32_t values[][3] = {
    {DOOR, DOOR_ITSELF, 0xF9D5B9D1}, {DOOR, DOOR_ITSELF, 0x476D6600}, // powered_on_reset, and one whose name is not known: both are 1 where a level does not say otherwise
    {0x19BD8774, 0xE5F7066A, (uint32_t)LIGHT_ON}, {0x24C9AB19, 0xA1D3FA3C, (uint32_t)LIGHT_ON}, {0x460C8292, 0xBA325DD9, (uint32_t)LIGHT_ON}, {0x51D6C09E, 0x3150C22A, (uint32_t)LIGHT_ON},
    {0x5B212E77, 0x20C92052, (uint32_t)LIGHT_ON}, {0x7E33E8D2, 0xCFF3667C, (uint32_t)LIGHT_ON}, {0xA7661B9E, 0x43FED79B, (uint32_t)LIGHT_ON}, {0xB1B91E8A, 0x3568448D, (uint32_t)LIGHT_ON},
    {0xD60431E0, 0xE583E819, (uint32_t)LIGHT_ON}, {0xE5ABA099, 0xF0CDACA4, (uint32_t)LIGHT_ON},
};
int muthr_script(uint8_t* data, size_t size) {
    int changed = 0;
    for (size_t at = 0; at + 20 <= size; at += 4) {
        uint32_t w[5];
        memcpy(w, data + at, 4);
        if (w[0] != TORRENS) continue;
        memcpy(w, data + at, 20);
        for (size_t i = 0; i < sizeof values / sizeof *values; i++)
            if (w[1] == values[i][0] && w[2] == values[i][1] && w[3] == values[i][2] && !w[4]) { memcpy(data + at + 16, &(uint32_t){1}, 4), changed++; break; }
    }
    return changed;
}

// ---- her monitor ----
// AYZ\TECHNICAL\FEATURE_SML\MOTHER_CHAIR has a monitor of its own, 25 by 18 cm, switched off: material 2002 of the level, which nothing else there has. The level brings
// the materials of running monitors for each kind of place, too: 2027 is the one for this kind whose picture (screen_anim_non_25, 173 of the shared ones) no part of the level shows.
static const struct { uint32_t shader, at[3]; } dark = {527, {32240, 241072, 819328}}, lit = {528, {32640, 241072, 820592}};
static const LiveFilm on_it = {2, 173, 0};
void (*muthr_film)(const LiveFilm*, int, int, const uint8_t*);
static uint32_t places[4]; // the level's parts that are such a monitor
static int there, shown; // how many of those; its picture is with the app
void muthr_part(LivePart* p) {
    if (p->shader != dark.shader || memcmp(p->at, dark.at, sizeof dark.at)) return;
    p->shader = lit.shader, memcpy(p->at, lit.at, sizeof lit.at);
    for (int i = 0; i < there; i++) if (places[i] == p->part) return;
    if (there < 4) places[there++] = p->part;
}
void muthr_object(LiveObject* o) {
    static const struct { float tint[3], strength, bounce; uint32_t flags; } on = {{1, 1, 1}, 1, 0, 8}; // (as Emits, formats/level.h)
    if (o->type == 7 && o->count == 1) for (int i = 0; i < there; i++) if (places[i] == o->first) memcpy(o->constants + LIVE_EMITS, &on, sizeof on);
}
void muthr_level(void) { there = 0; }

void muthr_frame(void) {
    static uint8_t picture[MUTHR_WIDTH * MUTHR_HEIGHT * 4];
    if (!muthr_film || there == shown) return;
    for (size_t i = 3; i < sizeof picture; i += 4) picture[i] = 255; // (dark: what it shows once someone sits there is the app's, src/viewer/mother.h)
    muthr_film(&on_it, there ? MUTHR_WIDTH : 0, there ? MUTHR_HEIGHT : 0, there ? picture : NULL), shown = there;
}
