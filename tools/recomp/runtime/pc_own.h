// Between the PC's lifted game (pc.c, pc_own.c) and the viewer beside it (pc_live.c).
#pragma once
#include "../../../src/scene/live.h"
#include <stdint.h>
enum { PC_HEAD = 1, PC_JUMP, PC_SOUND };
typedef struct { uint32_t kind, none; union { LiveHead head; char names[2][64]; } is; } PcSays; // to the game; from it come the frames, as in a recording (LiveFrame, then its lists)
void pc_own_begin(void);
// As quest.c has them, by pc.c:
int guest_around(uint64_t to, void (*before)(void), void (*after)(void));
int guest_instead(uint64_t to, void (*other)(void));
uint64_t guest_call(uint64_t to, uint64_t a, uint64_t b, uint64_t c), guest_call_with(uint64_t to, const uint64_t with[8]);
uint64_t guest_first(void); // the first thing the game gave that function
