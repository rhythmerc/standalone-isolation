#pragma once
#include "../../../src/scene/live.h"
// Fills in the frame; 0: the game has no main view now. The lists stay until the next call.
extern void (*scene_films)(const LiveFilm* films, int count); // told each frame, when set: the textures that films are drawn into
int scene_read(LiveFrame* frame, LiveLists* lists);
