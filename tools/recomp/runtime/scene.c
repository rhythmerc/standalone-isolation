// Reads the game's scene where its renderer would: after the frame's list for the main view is made. docs/SCENE.md has the
// layouts. Only what changed since the last frame goes over (src/scene/live.h).
#include "scene.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WORLD = 0x4468320, VIEWS = WORLD + 0xF2B0, PARTS = WORLD + 0x1A50, BUCKETS = 0x455E2C0, BUCKET_COUNT = 0x45602C0, LEVEL = 0x402CCE0 };
#define AT(type, address) (*(const type*)(uintptr_t)(address))

typedef struct { LiveObject last; uint32_t seen; } Known;
static Known* known;       // open addressing by id; id 0: free
static uint32_t size, used, number;
static LiveObject* changed;
static uint64_t* removed;

static Known* find(uint64_t id) {
    uint32_t k = (uint32_t)((id * 0x9E3779B97F4A7C15ull) >> 40) & (size - 1);
    while (known[k].last.id && known[k].last.id != id) k = (k + 1) & (size - 1);
    return &known[k];
}
static void resize(uint32_t to) { // (drops the ones that are gone, too)
    Known* const was = known;
    const uint32_t n = size;
    known = calloc(to, sizeof *known);
    changed = realloc(changed, to * sizeof *changed);
    removed = realloc(removed, to * sizeof *removed);
    if (!known || !changed || !removed) abort();
    size = to, used = 0;
    for (uint32_t i = 0; i < n; i++) if (was[i].last.id && was[i].seen == number) *find(was[i].last.id) = was[i], used++;
    free(was);
}

int scene_read(LiveFrame* f, const LiveObject** objects, const uint64_t** gone) {
    const uint64_t views = AT(uint64_t, VIEWS), parts = AT(uint64_t, PARTS);
    if (!views || !parts) return 0;
    uint64_t view = 0;
    for (int i = 0; i < AT(uint8_t, views + 0x110) && !view; i++) {
        const uint64_t v = AT(uint64_t, views + 0x10 + 8 * (uint64_t)i);
        if ((AT(uint8_t, v + 0x393) & 0x90) == 0x90) view = v; // the main one, and in use
    }
    if (!view) return 0;
    if (!size) resize(1 << 15);
    if (used > size / 2) resize(AT(uint32_t, BUCKET_COUNT) ? size * 2 : size);
    memset(f, 0, sizeof *f);
    f->magic = LIVE_MAGIC, f->number = ++number;
    memcpy(f->view, (const void*)(uintptr_t)view, 64);
    memcpy(f->projection, (const void*)(uintptr_t)(view + 0x40), 64);
    memcpy(f->eye, (const void*)(uintptr_t)(view + 0xC0), 12);
    f->field = 2 / f->projection[5];
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    f->seconds = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
    const char* const level = (const char*)(uintptr_t)LEVEL; // data\env\Production\BSP_Torrens\ .
    if (!strncmp(level, "data\\env\\", 9)) for (int i = 0; i < 63 && level[9 + i]; i++) f->level[i] = level[9 + i] == '\\' ? '/' : level[9 + i];
    for (uint32_t b = 0; b < AT(uint32_t, BUCKET_COUNT); b++) {
        const uint64_t bucket = AT(uint64_t, BUCKETS + 8 * (uint64_t)b);
        const uint32_t count = AT(uint32_t, bucket + 0x10);
        if (!AT(uint32_t, bucket + 4)) continue; // (its places are not there)
        const uint64_t list = AT(uint64_t, bucket + 0x18), culling = AT(uint64_t, bucket + 0x30);
        for (uint32_t i = 0; i < count; i++) {
            const uint64_t at = AT(uint64_t, list + 8 * (uint64_t)i);
            if (!at) continue;
            const uint8_t type = AT(uint8_t, at + 0x30) & 15;
            if (type == 1 || type == 2) continue; // particles: laid out in another way
            const uint64_t red = AT(uint64_t, at + 0x38);
            if (red < parts || (red - parts) % 32 || used + 8 > size * 3 / 4) continue;
            LiveObject o;
            memset(&o, 0, sizeof o);
            o.id = at, o.first = (uint32_t)((red - parts) / 32), o.count = AT(uint8_t, at + 0x40), o.type = type;
            o.hidden = AT(uint8_t, culling + 8 * (uint64_t)i + 6) & 0x19;
            memcpy(o.rows, (const void*)(uintptr_t)at, sizeof o.rows);
            // (types that keep less than all of the constants have others' values after theirs: only what the type has)
            memcpy(o.constants, (const void*)(uintptr_t)(at + 0x50), type == 0 ? 112 : 80);
            Known* const k = find(at);
            f->objects++;
            if (!k->last.id) used++;
            else if (!memcmp(&k->last, &o, sizeof o)) { k->seen = number; continue; }
            k->last = o, k->seen = number;
            changed[f->changed++] = o;
        }
    }
    for (uint32_t i = 0; i < size; i++)
        if (known[i].last.id && known[i].seen == number - 1 && number > 1) removed[f->removed++] = known[i].last.id;
    *objects = changed, *gone = removed;
    return 1;
}
