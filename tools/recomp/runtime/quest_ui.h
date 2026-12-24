#ifndef QUEST_UI_H
#define QUEST_UI_H
// The game's interface on a headset (quest_ui.c): of all it asks of OpenGL, the draws of its menus, films and on-screen text.
#include <stddef.h>
#include <stdint.h>

void* ui_find(const char* name); // what stands for a function of OpenGL, or NULL: not the interface's concern
int ui_number(uint32_t what, int32_t to[4]); // of glGetIntegerv: how many numbers it gave, 0: it does not know
void ui_bind_block(uint32_t target, uint32_t at, uint32_t buffer, uint64_t from);

// From quest_sdl.c: buffers, which have memory.
void* gl_memory(uint32_t buffer, size_t size); // at least so much of it
uint32_t gl_bound(uint32_t target); // on this thread
void gl_bind(uint32_t target, uint32_t buffer);
#endif
