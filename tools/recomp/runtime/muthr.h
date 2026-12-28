#pragma once
#include "../../../src/scene/live.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// The Torrens' MU-TH-UR room (muthr.c). `data`: a level's world/commands.bin, or a part of it: its door gets power and its wall lights up. Returns how many values that were.
int muthr_script(uint8_t* data, size_t size);
// The monitor at her chair has no film in this level. A part's material as it is told to the app: that monitor's becomes one that glows, with a picture that no other part has.
void muthr_part(LivePart* part);
void muthr_object(LiveObject* object); // what is placed as it is told to the app: that monitor is switched on (nothing in the game does)
void muthr_level(void); // another level: it is not known yet to have that monitor
void muthr_frame(void); // once a frame: the monitor's picture goes to the app when it is another
extern void (*muthr_film)(const LiveFilm* is, int width, int height, const uint8_t* rgba); // where to
#ifdef __cplusplus
}
#endif
