// The running game's scene, as tools/recomp/runtime/scene.c hands it over once a frame: docs/SCENE.md. Plain C, both sides.
#pragma once
#include <stdint.h>

enum { LIVE_MAGIC = 0x324F5349, LIVE_CONSTANTS = 180 };
enum { LIVE_OWN = 0x80 };         // in LiveObject::hidden: a part of the player's own body (the rest: the game does not show it)
enum { LIVE_FIRST_PERSON = 1, LIVE_PAUSED = 2 }; // in LiveFrame::flags: the player looks out of his own eyes (no film, no scripted camera); time stands still

typedef struct LiveObject {
    uint64_t id;    // its address in the game: who it is while it lives (and it may come to be another's later)
    uint32_t first; // its parts: this and the next count - 1 of the level's reds.bin
    uint8_t count, type, hidden, bones; // (bones: a character's, how many)
    float rows[12]; // its place: three rows of four
    uint8_t constants[LIVE_CONSTANTS]; // as Placement::constants (formats/level.h)
    uint32_t pose; // a character's first bone in the frame's
} LiveObject;

typedef struct LiveFrame {
    uint32_t magic, number, objects, changed, removed; // (then `changed` LiveObjects, `removed` ids and `bones` of 12 floats)
    float field;    // the camera's height over depth: 2 tan(half)
    uint32_t bones, flags;
    double seconds;
    float view[16], projection[16]; // rows, for row vectors: the world to the camera's space, and that to clip space
    float eye[4];
    char level[44]; // Production/BSP_Torrens
    float pace;     // m/s: how fast he goes now, as he walks, runs or crouches
    float body[4];  // where the player stands, and the way he faces (radians, to the right from z)
} LiveFrame;
// A bone: the mesh at rest to the world, three rows of four.

// The other way: how the player looks and walks in the headset, for the game to take over (tools/recomp/runtime/own_view.c).
typedef struct LiveHead {
    uint32_t on;
    float yaw, pitch; // radians: to the right from z, and up
    float walk[2];    // to the side and ahead of that, 1 at most together
} LiveHead;
