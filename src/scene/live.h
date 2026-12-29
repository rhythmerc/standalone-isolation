// The running game's scene, as tools/recomp/runtime/scene.c hands it over once a frame: docs/SCENE.md. Plain C, both sides.
#pragma once
#include <stdint.h>

enum { LIVE_BEFORE = 0x354F5349, LIVE_BUTTONLESS = 0x374F5349, LIVE_CLOUDLESS = 0x394F5349, LIVE_PICKLESS = 0x3A4F5349, LIVE_HANDLESS = 0x3B4F5349, LIVE_WHEELLESS = 0x3C4F5349, LIVE_LADDERLESS = 0x3D4F5349, LIVE_VENTLESS = 0x3E4F5349, LIVE_HEALTHLESS = 0x3F4F5349, LIVE_MAGIC = 0x404F5349, LIVE_CONSTANTS = 180, LIVE_EMITS = 80 }; // LIVE_EMITS: from there on how it glows, as Emits (formats/level.h), of what is no light and no particles
enum { LIVE_GLOWS = 0x40 };       // in LiveObject::hidden too: the game has it glow, as something she can use
enum { LIVE_OWN = 0x80 };         // in LiveObject::hidden: a part of the player's own body (the rest: the game does not show it)
enum { LIVE_USES = 8 };            // LiveFrame::flags from this bit on: what her hand points at to use, by the game's number and 1 (0: nothing)
enum { LIVE_FIRST_PERSON = 1, LIVE_PAUSED = 2, LIVE_FAR = 8, LIVE_SCREEN = 16, LIVE_LEFT = 32, LIVE_AT_LEFT = 64, LIVE_AT_RIGHT = 128 }; // in LiveFrame::flags: the player looks out of her own eyes (no film, no scripted camera); time stands still; `button` can be used only once she is nearer; what her hand points at to use is a terminal
// LIVE_LEFT: it is the left hand that points at what can be used; LIVE_AT_LEFT, LIVE_AT_RIGHT: that hand is at something, met by the game yet or not.

typedef struct LiveObject {
    uint64_t id;    // its address in the game: who it is while it lives (and it may come to be another's later)
    uint32_t first; // its parts: this and the next count - 1 of the level's reds.bin
    uint8_t count, type, hidden, bones; // (bones: a character's, how many)
    float rows[12]; // its place: three rows of four
    uint8_t constants[LIVE_CONSTANTS]; // as Placement::constants (formats/level.h); of type 1, a system of particles: its first 96 bytes, with its end and its start
    uint32_t pose; // a character's first bone in the frame's
} LiveObject;

// A terminal she is at, whose screen is worked by hand (tools/recomp/runtime/terminal.c). Its film's stage is 960 by 720, from the top left.
typedef struct LiveTerminal {
    uint32_t state;   // 0: she is at none; 1: it comes on; 2: it is on; 3: it goes out
    float at[3];      // where it is
    uint32_t over;    // what the hand is at: 0 nothing, 1 what can be clicked, 2 a page that can be scrolled:
    float box[4];     // from its left and top to its right and bottom
    uint32_t folders, folder, page, opened, picture; // how many it has, the one it is at, what its page is (0 locked, 1 open, 2 a code is asked for), whether that is open; the film's picture
} LiveTerminal;

enum { LIVE_PICKUPS = 6 };
// A small thing that she can take along, near her: the game's number of it and 1, and where its icon is.
typedef struct LivePickup { uint32_t number; float at[3]; } LivePickup;

// What she has in her hand of what she carries (tools/recomp/runtime/carried.c), and what the player's hand would do with it: one thing at a time, until the
// frame says that it was done.
typedef struct LiveHeld { uint32_t is, lit, count, did; float left, begins; } LiveHeld; // 1: a flare, 0: nothing that we know; how many she has; LiveAsk::number of the last that was done; seconds it still burns; seconds until one taken up burning does so by itself again (carried.c)
enum { ASK_NOTHING, ASK_GIVE, ASK_HOLD, ASK_LIGHT, ASK_THROW, ASK_AWAY, ASK_DROP, ASK_TAKE, ASK_SPEND, ASK_LAY, ASK_END }; // one more in her pockets; into her hand; lit (and into her hand before that); thrown, burning; back into her pockets; out of her hand and no longer hers; one that was thrown into her hand again, burning on
typedef struct LiveAsk { uint32_t number, what; float rows[12], goes[3]; uint32_t of; float left; } LiveAsk; // thrown: from where, its z the way its burning end is, and how fast, m/s; of: the number that the one to take was thrown by
// ASK_SPEND: one of those in her pockets is used up; ASK_LAY: one lies burning at `rows`, for `left` seconds more, unseen (for whoever looks for her, and to be heard); ASK_END: that one, `of`, is gone.

// The ladder near her, if any (tools/recomp/runtime/ladder.c): its foot, on the floor in the plane of its rungs. What it is like is in the level's own things (LevelRenderer::ladders).
typedef struct LiveLadder { uint32_t is; float foot[3]; uint32_t may; } LiveLadder; // is: its number and 1; may: it can be used now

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
    // (Recordings of LIVE_BEFORE end here.)
    float use[3];   // where what her hand points at to use is (LIVE_USES)
    uint32_t dark;  // 1: the game has nothing of it glow
    uint32_t loads; // how many times a level has been begun: a save loaded, or another level, or the same
    LiveTerminal terminal;
    // (Those of LIVE_BUTTONLESS here.)
    uint32_t button;  // the nearest button that only a finger on it works, by the game's number and 1; 0: none is near, or it cannot be pressed now
    float button_at[3], button_middle[3]; // its icon's place, its thing's middle
    float shade;      // how black the game has its picture, 0..1: it fades to and from its films and loads (0 in older recordings)
    double clock;     // the game's own, in seconds: what its particles' start and end are told in
    // (Those of LIVE_CLOUDLESS here.)
    uint32_t clouds, puffs; // the systems of particles that its processor moves, and the particles of all of them
    // (Those of LIVE_PICKLESS here.)
    LivePickup pickups[LIVE_PICKUPS]; // the nearest first; number 0: no more of them
    // (Those of LIVE_HANDLESS here.)
    LiveHeld held;
    // (Those of LIVE_WHEELLESS here.)
    uint32_t wheel;  // the game's wheel of what she carries is up: 1, and over it which it is at, as a number that any other has not
    uint32_t keypad; // the one she is at (LiveHead::pad) wants numbers, not a card: 1 not begun, 2 it hears them, 3 they were wrong, 4 it is open, 5 it has no power; 0: none does
    // (Those of LIVE_LADDERLESS here.)
    LiveLadder ladder; // the nearest
    // (Those of LIVE_VENTLESS here.)
    uint32_t vent;     // 1: she is in one; 2: the nearest opening in a wall, within 2.5 m, is open
    // (Those of LIVE_HEALTHLESS here.)
    float health;      // hers, 0..1 of what she can have; below 0: not known
    uint32_t unused;
} LiveFrame;

// A part of the level whose material is told: all of them at first, then those a script gave another (a screen that comes on).
typedef struct LivePart {
    uint32_t part, shader; // which of reds.bin; the material's shader,
    uint32_t at[3];        // and where its constants begin in level_models.cst: the first three kinds. It has no number of its own in the game
} LivePart;

// A texture of the level that a film is drawn into while it plays: a monitor's.
typedef struct LiveFilm { uint32_t source, index, texture; } LiveFilm; // as TextureRef (formats/materials.h); OpenGL's name for what it is drawn into

// A system of particles that the processor moves: an object of type 1, and which of the puffs are its. They are told anew each frame, in the object's own space.
typedef struct LiveCloud { uint64_t id; uint32_t first, count; } LiveCloud;
typedef struct LivePuff {
    float at[3], goes[3], number; // where, how fast (m/s), its random number (0..1)
    float age, life;              // seconds
    float unused;
} LivePuff;

typedef struct LiveLists { // as many as the frame says
    const LiveObject* changed;
    const uint64_t* removed;
    const float* bones; // each: the mesh at rest to the world, three rows of four
    const LivePart* parts;
    const LiveCloud* clouds;
    const LivePuff* puffs;
} LiveLists;

// The other way: how the player looks and walks in the headset, for the game to take over (tools/recomp/runtime/own_view.c).
typedef struct LiveHead {
    uint32_t on;
    float yaw, pitch; // radians: to the right from z, and up
    double went[2];   // how far the eyes have walked so far, over the world's x and z: she is moved by what is new of it
    double at;        // seconds: when this was said
    float clock;      // how many times as fast the game's time goes (0, 1: as ever)
    uint32_t points;  // what she uses is what a hand points at, not what she looks at: 1 the left one, 2 the right one, 3 either;
    float hand[2][3], along[2][3]; // where they are, in the game's world, and the way they point (length 1)
    uint32_t wants;   // 1 or 2: that hand is to have the pointer, if it is at anything (its button was pressed)
    uint32_t card;    // 1: what is used at `slot` takes her card, and nothing else; 2: the card is in it, so it is what is used now
    float slot[3];
    uint32_t screen;  // a hand at the terminal's screen, by a finger or a ray: 1 is at it, which does nothing, 2 presses there;
    float spot[2];    // where, on its film's stage
    float roll;       // the stick: 1 all the way up
    uint32_t presses; // how many times what the hand is at has been used without the pad (a finger on a screen),
    float touch[3];   // and where that finger is
    uint32_t picks[LIVE_PICKUPS]; // the pickups (LivePickup::number) that a hand takes, and so nothing else
    float wish[2];    // how she is meant to walk, m/s over the world's x and z, whatever stops her
    LiveAsk ask;
    uint32_t wheel;   // 1: as the game's wheel closes, what it is at stays in her pockets (the hand points at nothing in it)
    uint32_t flares;  // 1: a flare is lit and thrown by the player's own hand: the game's hints of how to are not for them; and 2: one burns in a hand, and others see its light
    uint32_t climbs;  // 1: she goes to `climb` with nothing to stop her, and does not fall (hand over hand on a ladder); 2: and is crouched;
    float climb[3];   // where her feet are to be
    uint32_t ladders; // 1: the ladder she is at is climbed by hand: the game does not offer it
    uint32_t pad;     // 1: she is at a door's keypad, whose numbers are pressed by a finger;
    float pad_at[3];  // the middle of its numbers;
    uint32_t keyed, key; // how many have been pressed so far, and the last of them
    uint32_t crawls;  // 1: vents are gone into and through by hand (src/viewer/crawl.h): she does not walk in; and 2: a hand has hold of one now
    uint32_t bar;     // 1: the turned lever nearest to her, of a generator or a door, is pulled down by a hand: what is used there is not for A;
    float bar_at[3];  // its hinge
} LiveHead;
