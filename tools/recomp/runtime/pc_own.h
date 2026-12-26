// Between the PC's lifted game (pc.c, pc_own.c) and the viewer beside it (pc_live.c).
#pragma once
#include "../../../src/scene/live.h"
#include <stdint.h>
enum { PC_HEAD = 1, PC_JUMP, PC_SOUND, PC_PAD };
typedef struct { uint32_t kind, none; union { LiveHead head; char names[2][64]; struct { int16_t axes[6]; uint32_t buttons; } pad; } is; } PcSays; // to the game; from it come the frames, as in a recording (LiveFrame, then its lists)
void pc_own_begin(void);
// As quest.c has them, by pc.c:
int guest_around(uint64_t to, void (*before)(void), void (*after)(void));
int guest_instead(uint64_t to, void (*other)(void));
uint64_t guest_call(uint64_t to, uint64_t a, uint64_t b, uint64_t c), guest_call_with(uint64_t to, const uint64_t with[8]);
void guest_floats(float a, float b); // for the next call alone
uint64_t guest_first(void); // the first thing the game gave that function
void pc_probe_scene(const LiveFrame* f, const LiveLists* l);
void pc_draws(int frames);
void pc_probe(void); // at a frame's start: pc_probe.c
