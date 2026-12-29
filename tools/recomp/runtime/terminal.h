#pragma once
#include <stddef.h>
#include "../../../src/scene/live.h"
// The terminals, worked by hand and with her own eyes: docs/SCENE.md ("Terminals").
void terminal_vanilla(int is); // from the next level on: the scripts stay as they are, and all is used by the game's button (docs/DEV_ROOM.md)
int terminal_script(uint8_t* data, size_t size); // a level's script as it was read (world/commands.bin's data): their use without its animation and camera; how many links were changed
void terminal_begin(uint64_t (*call)(uint64_t to, const uint64_t with[8])); // how the game's functions are called
void terminal_press(const LiveHead* h); // before what can be used is looked at: a finger has touched one that is off
int is_pickup(uint64_t record);
int by_hand(const LiveHead* h, uint64_t record, int which); // a pickup, the so-manieth of what can be used, that a hand of the headset's takes
int is_vent(uint64_t record); // a vent's opening in a wall: it is told of by where its prefab begins, under the floor; what is used is kVentUp above that
int is_terminal(uint64_t record);
float use_up(uint64_t record); // how far above where it is told of a locker to hide in has its handle: who points at that points far past the other. 0: as told
int is_open_vent(uint64_t record); // one to climb into, neither locked nor without power
int is_locker(uint64_t record); // one for a space suit
void vent_falls(uint64_t player); // first of all in a step: whatever it is, she falls again unless vent_step says otherwise
int she_floats(uint64_t player); // for this step she does not fall, and nothing stops her; 0: she did not stand on her own feet
float vent_step(const LiveHead* h, uint64_t player, float by[2]); // before she is moved: at an open vent she crouches, and stands up again after it; how far up her feet are to go (metres); `by`: her step over the floor, which it may bend a little
uint32_t vent_now(uint64_t player); // LiveFrame::vent
int fence_step(uint64_t player, float by[2]); // before she is moved: before the fence's button she may go on to the floor's edge; `by`: her step, kept there; 1: it is all that moves her
int by_touch(uint64_t record); // of what can be used (docs/SCENE.md): a button that only a finger on it works
void terminal_step(const LiveHead* hand, const float eye[3]); // once a frame of the game, eye: where she looks from (NULL: not out of her own eyes)
void terminal_roll(void), terminal_rolled(void); // around the game's step of its picture (0xd000c0)
const LiveTerminal* terminal_now(void);
void keypad_step(const LiveHead* h, const float eye[3]); // each frame, with terminal_step: a door's keypad under her finger
uint32_t keypad_now(void);                               // LiveFrame::keypad
void prompt_hand(int left);                             // each frame that a hand is on something: whose button the prompt is to show, A or the left hand's X
int by_keypad(uint64_t use);                             // that is what the one she is at would be used by: a finger does
// Not to be told of the pad, as she walks about with it: 0xcd5270 and 0xcd5660 are to do nothing.
