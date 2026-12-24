// The running game's scene, as tools/recomp/runtime/scene.c hands it over once a frame: docs/SCENE.md. Plain C, both sides.
#pragma once
#include <stdint.h>

enum { LIVE_MAGIC = 0x324F5349, LIVE_CONSTANTS = 180 };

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
    uint32_t bones, spare;
    double seconds;
    float view[16], projection[16]; // rows, for row vectors: the world to the camera's space, and that to clip space
    float eye[4];
    char level[64]; // Production/BSP_Torrens
} LiveFrame;
// A bone: the mesh at rest to the world, three rows of four.
