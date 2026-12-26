#pragma once
#include <stdint.h>
// Another level begun from the debug panel: the game's own way to load one anew, and of its developers' starts the one asked for.
void jump_begin(uint64_t (*call)(uint64_t to, const uint64_t with[8]), int (*aside)(void)); // aside: from here on another copy of the saves is used; 0: there is none
__attribute__((visibility("default"))) void game_jump(const char* level, const char* start); // from the headset, at any time: "Production\\HAB_Airport", "M4Pt01_FromExterior"
void jump_frame(void); // before a frame of the game: a level that is asked for is loaded, and then begun where it was asked to be
