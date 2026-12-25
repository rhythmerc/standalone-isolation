// The running game's scene, as tools/recomp/runtime/scene.c hands it over once a frame: docs/SCENE.md. Plain C, both sides.
#pragma once
#include <stdint.h>

enum { LIVE_MAGIC = 0x354F5349, LIVE_CONSTANTS = 180 };
enum { LIVE_OWN = 0x80 };         // in LiveObject::hidden: a part of the player's own body (the rest: the game does not show it)
enum { LIVE_FIRST_PERSON = 1, LIVE_PAUSED = 2 }; // in LiveFrame::flags: the player looks out of her own eyes (no film, no scripted camera); time stands still

typedef struct LiveObject {
    uint64_t id;    // its address in the game: who it is while it lives (and it may come to be another's later)
    uint32_t first; // its parts: this and the next count - 1 of the level's reds.bin
    uint8_t count, type, hidden, bones; // (bones: a character's, how many)
    float rows[12]; // its place: three rows of four
    uint8_t constants[LIVE_CONSTANTS]; // as Placement::constants (formats/level.h)
    uint32_t pose; // a character's first bone in the frame's
} LiveObject;

typedef struct LiveFrame {
    uint32_t magic, number, objects, changed, removed; // (LiveLists; in a recording they follow, in its order)
    float field;    // the camera's height over depth: 2 tan(half)
    uint32_t bones, flags;
    uint32_t parts;
    uint32_t doing; // what the player does, by the game's number (0x10 stands, 0x2E walks, 0x12 is moved by a scene)
    double seconds;
    float view[16], projection[16]; // rows, for row vectors: the world to the camera's space, and that to clip space
    float eye[4];
    char level[44]; // Production/BSP_Torrens
    float pace;     // m/s: how fast she goes now, as she walks, runs or crouches
    float body[4];  // where the player stands, and the way she faces (radians, to the right from z)
    double went[2]; // LiveHead::went as she had been moved by it
    double heard;   // LiveHead::at of the newest that this frame knew
} LiveFrame;

// A part of the level whose material is told: all of them at first, then those a script gave another (a screen that comes on).
typedef struct LivePart {
    uint32_t part, shader; // which of reds.bin; the material's shader,
    uint32_t at[3];        // and where its constants begin in level_models.cst: the first three kinds. It has no number of its own in the game
} LivePart;

// A texture of the level that a film is drawn into while it plays: a monitor's.
typedef struct LiveFilm { uint32_t source, index, texture; } LiveFilm; // as TextureRef (formats/materials.h); OpenGL's name for what it is drawn into

typedef struct LiveLists { // as many as the frame says
    const LiveObject* changed;
    const uint64_t* removed;
    const float* bones; // each: the mesh at rest to the world, three rows of four
    const LivePart* parts;
} LiveLists;

// The other way: how the player looks and walks in the headset, for the game to take over (tools/recomp/runtime/own_view.c).
typedef struct LiveHead {
    uint32_t on;
    float yaw, pitch; // radians: to the right from z, and up
    double went[2];   // how far the eyes have walked so far, over the world's x and z: she is moved by what is new of it
    double at;        // seconds: when this was said
    float clock;      // how many times as fast the game's time goes (0, 1: as ever)
} LiveHead;
