// The game's sound as two ears hear it: the loudest of its sounds each from where it is (quest_room.h), and what it mixed for eight speakers around the
// player (docs/RECOMP.md, "Sound").
#pragma once
enum { EARS_IN = 8 }; // front left, front right, centre, low, back left, back right, side left, side right: the order of a WAVE file
typedef struct { float right, up; } EarsTurn;     // radians: how far she has turned and looked up since what is heard was mixed
typedef struct { int plain; float room; } EarsWish; // plain: as two speakers would have it, which costs next to nothing; room: how much of what the walls give back is heard, 1: all
void ears_begin(float size); // size: of the ears against those measured, as the pitch of what tells height by them: .89 is a larger ear. At any time again.
void ears_hear(const float* in, float* out, int frames, EarsTurn turned, EarsWish wish); // `out`: 2 a frame, `in`: EARS_IN a frame
typedef struct { float found, up, down; int most; } EarsSaid; // since it was last asked: of the frames, how many quest_room.c's sounds were found for (0 to 1); how high and low, in degrees, one was heard from as she held her head; and how many at a time
EarsSaid ears_said(void);
