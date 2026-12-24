#pragma once
#include "../../../src/scene/live.h"
// The player's view and walk, ours instead of the game's: docs/SCENE.md ("The player").
uint64_t own_player(void);   // his object in the game; 0: there is none
int own_first_person(void);  // he looks out of his own eyes (no film, no scripted camera)
float own_pace(void);        // m/s, pushed all the way
int own_paused(void);        // time stands still
void own_view_look(void);    // before the game's camera steps: where he looks
void own_view_step(void);    // before its characters are moved: that, and his step
__attribute__((visibility("default"))) void game_head(const LiveHead* head); // from the headset, whenever it has something new
