#pragma once
#include <stdint.h>
int steps_begin(int (*around)(uint64_t, void (*)(void), void (*)(void)), int (*instead)(uint64_t, void (*)(void)), uint64_t (*call)(uint64_t, uint64_t, uint64_t, uint64_t)); // before the game runs; 0: a step is not there
