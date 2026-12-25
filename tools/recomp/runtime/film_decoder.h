#pragma once
// The game decodes its films (VP8) with its own copy of libvpx, whose inner loops are written by hand for x86: lifted, they are too slow for
// 1080p. This is the same library built for the headset (tools/recomp/libraries.sh), put where the game's copy says what does the work.
int film_decoder_begin(void* library); // 0: the library has it not, or the game's table is not as known; its own goes on
