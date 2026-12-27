// Between runtime/quest.c (the lifted code's side) and runtime/quest_run.c (what the game's imports find on Android).
#pragma once
#include <pthread.h>
#include <stdint.h>
#define GUEST_SLOT(stub) ((stub) + 6 + (uint64_t)(int64_t)*(const int32_t*)(uintptr_t)((stub) + 2)) // what a stub of an import jumps through
#define SHARED __attribute__((visibility("default")))
// One recompiled binary: the game, or a library it comes with. Written by lift_all.py into table.c.
typedef struct { uint32_t count; const uint32_t* at; void (*const* lifted)(); const uint64_t *text, *plt; } GuestImage;
SHARED int guest_map(const char* path, uint64_t base, const GuestImage* code); // the game first; code may be NULL: data only
SHARED int guest_link(uint64_t (*resolve)(const char* name, uint64_t data, uint64_t bytes), int keep_going); // all of them, to each other and to Android
SHARED void guest_construct(int count, char** given, char** environment, int verbose);
SHARED uint64_t guest_call(uint64_t to, uint64_t a, uint64_t b, uint64_t c);
SHARED uint64_t guest_call_with(uint64_t to, const uint64_t with[8]); // six in registers, two on its stack
SHARED void guest_floats(float a, float b); // the first two of the next such call
SHARED void guest_longjmp(void* buffer, int value);
SHARED uint64_t guest_thread_at(void); // this thread's fs:0
SHARED uint64_t* guest_third(void); // the third, for what is called before it: what it is changed to there is what the function gets
SHARED uint64_t guest_first(void); // the first thing the game gave its function, for what is called before it
SHARED int guest_around(uint64_t to, void (*before)(void), void (*after)(void)); // calls them (either may be NULL) each time around the game's function there; a hundred at most, before it runs
SHARED int guest_instead(uint64_t to, void (*other)(void)); // the game's function there does that, or nothing (NULL), and gives 0, where it is called through a pointer
SHARED double guest_paused(void); // ms that this thread has waited for others, turning on the spot or napping
SHARED void guest_watch(void (*by)(int which, int after, const uint64_t with[5])); // told of each call to the functions that tools/recomp/lift_all.py has in WATCHED, by their number there
SHARED int guest_tid(void); // gettid, as the game is to see it
