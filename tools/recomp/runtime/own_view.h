#pragma once
#include "../../../src/scene/live.h"
// The player's view and walk, ours instead of the game's: docs/SCENE.md ("The player").
uint64_t own_player(void);   // her object in the game; 0: there is none
int own_first_person(void);  // she looks out of her own eyes (no film, no scripted camera)
uint32_t own_doing(void);    // LiveFrame::doing
float own_pace(void);        // m/s, pushed all the way
int own_paused(void);        // time stands still
double own_clock(void); // seconds
void own_view_look(void);    // before the game's camera steps: where she looks
void own_view_step(void);    // before its characters are moved: that, and her step
__attribute__((visibility("default"))) void game_head(const LiveHead* head); // from the headset, whenever it has something new
void own_went(double out[2]); // LiveHead::went as she was last moved by it
void own_wait(void);         // before a frame of the game: until the headset has said something new
void own_uses(void), own_uses_after(void); // around the game's choice of what she can use: by her hand
uint32_t own_used(void);     // which that is, and 1; 0: nothing
uint32_t own_used_is(void);  // LIVE_SCREEN: that is one; or 0
void own_pickups(LivePickup to[LIVE_PICKUPS]); // what she can take along that is near, for a hand
int own_button(float at[3], float middle[3], int* off); // (off: only once she is nearer) the nearest button for a finger (terminal.h's by_touch) that can be pressed, by its number and 1, its icon's place and its thing's; 0: none is near
int own_dark(float at[3]);   // where that is; and 1: the game has nothing of it glow
uint32_t own_loads(void);    // LiveFrame::loads
void own_drawn(double seconds); // a picture of the world is made, at that time
// How far it is from her eyes to what stands still, along each axis of the world: +x, -x, up, down, +z, -z; 0: nothing within 32 m. Only while they are wanted. `call`: guest_call.
void own_walls(void (*to)(const float far[6]), int (*wanted)(void), uint64_t (*call)(uint64_t, uint64_t, uint64_t, uint64_t));
void own_ears(void (*to)(double right, double up, int mixed)); // is told where she looks as the headset says so, and (mixed) as the game's own ears are turned there
double own_heard(void);      // LiveHead::at of what this frame was made with
