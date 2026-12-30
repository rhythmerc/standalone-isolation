#pragma once
#include <stdint.h>
// The game's own sounds, for what hands do that its animations did: by the name of the event, as its scripts have them (soundeventdata.dat).
void sounds_begin(uint64_t (*call)(uint64_t to, const uint64_t with[8]));
__attribute__((visibility("default"))) void game_sound(const char* event); // from the headset, at any time; a name that lasts
// "-NAME": what that event plays fades out, in 0.35 s, or "-NAME@500": in so many milliseconds.
void sounds_frame(void); // before a frame of the game: those asked for since are begun
void sounds_file(const char* name); // the game opens a file, by its last name; from any of its threads
