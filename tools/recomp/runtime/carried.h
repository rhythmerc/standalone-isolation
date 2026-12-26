#pragma once
#include "../../../src/scene/live.h"
void carried_begin(uint64_t (*how)(uint64_t, const uint64_t[8]), void (*floats)(float, float)); // floats: the first two of the next call
void carried_step(const LiveHead* head); // once a frame, by the game's own thread, as she is in control
LiveHeld carried_now(void);
