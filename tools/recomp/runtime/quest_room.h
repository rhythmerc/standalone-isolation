// Each of the game's sounds by itself, and where it is, up and down as well (docs/RECOMP.md, "Sound").
#pragma once
#include <stdint.h>
enum { ROOM_SOUNDS = 24, ROOM_MOST = 16, ROOM_WALLS = 6 }; // places for one; as many as are to have one at a time; and the walls: +x, -x, overhead, underfoot, +z and -z of the world
typedef struct { float right[3], up[3], ahead[3]; } RoomFacing; // the game's ears as it was mixed, in the world
typedef struct { unsigned who; float to[3], far; const float* made; } RoomSound; // which it is (a number of its own as long as it goes on), the way to it in the world, metres, and its 1024 frames
int room_find(float tag, int* block, int* frame);                 // what the eighth channel says a frame is; 0: nothing
int room_sound(int block, int place, RoomSound* sound);           // 0: none there
const float* room_low(int block);                                 // the mixer's own for a low loudspeaker; NULL: silent
const RoomFacing* room_facing(int block);
float room_far(int wall);                                          // metres to it; 0: none
void room_goes(int most);                                         // so many sounds at a time by themselves, ROOM_MOST at the most; 0: all as the game's mixer has it, at ear height, and nothing is done here
typedef struct { unsigned blocks, sounds, raised, lowered, single; float up, down, sides; double took; } RoomSaid; // since it was last asked: seconds in all, on the mixer's thread; sounds with a place, of them above and below 15 degrees, by themselves; the furthest up and down; how often a sound to the right is mixed to the right
RoomSaid room_said(void);
