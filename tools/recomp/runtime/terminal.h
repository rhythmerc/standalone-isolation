#pragma once
#include <stddef.h>
#include "../../../src/scene/live.h"
// The terminals, worked by hand and with her own eyes: docs/SCENE.md ("Terminals").
int terminal_script(uint8_t* data, size_t size); // a level's script as it was read (world/commands.bin's data): their use without its animation and camera; how many links were changed
void terminal_begin(uint64_t (*call)(uint64_t to, const uint64_t with[8])); // how the game's functions are called
void terminal_press(const LiveHead* h); // before what can be used is looked at: a finger has touched one that is off
int is_pickup(uint64_t record);
int by_hand(const LiveHead* h, uint64_t record, int which); // a pickup, the so-manieth of what can be used, that a hand of the headset's takes
int is_vent(uint64_t record); // a vent's opening in a wall: it is told of by where its prefab begins, under the floor; what is used is kVentUp above that
int vent_step(const LiveHead* h, int pointed); // the stick pushed at an open one climbs in; `pointed`: it is what the button would use. 1: that has just begun
int by_touch(uint64_t record); // of what can be used (docs/SCENE.md): a button that only a finger on it works
void terminal_step(const LiveHead* hand, const float eye[3]); // once a frame of the game, eye: where she looks from (NULL: not out of her own eyes)
void terminal_roll(void), terminal_rolled(void); // around the game's step of its picture (0xd000c0)
const LiveTerminal* terminal_now(void);
// Not to be told of the pad, as she walks about with it: 0xcd5270 and 0xcd5660 are to do nothing.
