#pragma once
#include "../../../src/scene/live.h"
// Fills in the frame; 0: the game has no main view now. The lists stay until the next call.
int scene_read(LiveFrame* frame, const LiveObject** changed, const uint64_t** removed, const float** bones);
