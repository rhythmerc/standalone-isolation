// Reads the game's scene where its renderer would: after the frame's list for the main view is made. docs/SCENE.md has the
// layouts. Only what changed since the last frame goes over (src/scene/live.h).
#include "scene.h"
#include "muthr.h"
#include "carried.h"
#include "own_view.h"
#include "terminal.h"
#include "ladder.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WORLD = 0x4468320, VIEWS = WORLD + 0xF2B0, PARTS = WORLD + 0x1A50, MATERIALS = WORLD + 0x1900, CONSTANTS = WORLD + 0x1888, TEXTURES = WORLD + 0x1948, DRAWN = 0x4786DE8, MOST_FILMS = 16, BUCKETS = 0x455E2C0, BUCKET_COUNT = 0x45602C0, LEVEL = 0x402CCE0, CHARACTERS = 0x4024F60, MOST_BONES = 7200, MOST_PARTS = 1 << 20, CLOCK = 0x40254A0, FADE = 0x415DF88, EMITS = 0x4464E00 };
#define AT(type, address) (*(const type*)(uintptr_t)(address))

typedef struct { LiveObject last; uint32_t seen; } Known;
static Known* known;       // open addressing by id; id 0: free
static uint32_t size, used, number;
static LiveObject* changed;
static uint64_t* removed;
static float bones[MOST_BONES][12];
static uint64_t* told;     // by part: its material
static LivePart* swapped;

// How a thing glows: its number leads to a record of 36 bytes, in the first of two lists or the second; what lights it (a lamp it is
// tied to, a script) writes there. 0xFFFF: it has none, its material says it all. (flags: 8, Emits::Known)
static void emits(uint8_t* to, uint32_t number) {
    static const struct { float tint[3], strength, bounce; uint32_t flags; } none = {{1, 1, 1}, 1, 0, 16};
    const uint64_t first = AT(uint64_t, EMITS + 0x28), list = AT(uint64_t, EMITS + (number < first ? 0x20 : 0));
    if (number == 0xFFFF || !list) { memcpy(to, &none, sizeof none); return; }
    const uint64_t at = list + 36 * (uint64_t)(number < first ? number : number - first) + 8;
    memcpy(to, (const void*)(uintptr_t)at, 20);
    const uint32_t flags = (AT(uint32_t, at + 20) & 7) | 8;
    memcpy(to + 20, &flags, 4);
}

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

// Every character's bones, where the game itself would have them in its one buffer: an object's own offset is into that.
static uint32_t read_bones(void) {
    const uint64_t holder = AT(uint64_t, CHARACTERS), all = holder ? AT(uint64_t, holder + 0xF8) : 0;
    if (!all) return 0;
    const uint64_t list = AT(uint64_t, all + 8);
    uint32_t end = 0;
    for (uint32_t i = 0; i < AT(uint32_t, all + 0x10); i++) {
        const uint64_t one = AT(uint64_t, list + 8 * (uint64_t)i), from = one ? AT(uint64_t, one + 0x150) : 0;
        if (!from) continue;
        const uint32_t first = AT(uint32_t, one + 0x114) / 48, count = AT(uint32_t, one + 0x130);
        if (count > MOST_BONES || first > MOST_BONES - count) continue;
        const float* m = (const float*)(uintptr_t)from; // (four rows of four, for row vectors)
        for (uint32_t b = first; b < first + count; b++, m += 16)
            for (int r = 0; r < 3; r++) for (int k = 0; k < 4; k++) bones[b][r * 4 + k] = m[k * 4 + r];
        if (first + count > end) end = first + count;
    }
    return end;
}

// The parts whose material is another than last told; a quarter of them looked at each frame.
static uint32_t read_parts(uint64_t parts) {
    static uint64_t of[2];
    static uint32_t many, from;
    const uint32_t count = AT(uint32_t, PARTS + 8), materials = AT(uint32_t, MATERIALS + 8);
    const uint64_t first = AT(uint64_t, MATERIALS), constants = AT(uint64_t, CONSTANTS);
    if (!first || !constants || !count || count > MOST_PARTS) return 0;
    if (of[0] != parts || of[1] != constants || many != count) { // another level
        told = realloc(told, count * sizeof *told), swapped = realloc(swapped, count * sizeof *swapped);
        if (!told || !swapped) abort();
        memset(told, 0, count * sizeof *told);
        of[0] = parts, of[1] = constants, many = count, from = 0;
        muthr_level();
    }
    uint32_t n = 0;
    const uint32_t to = from + (count + 3) / 4 < count ? from + (count + 3) / 4 : count;
    for (uint32_t i = from; i < to; i++) {
        const uint64_t m = AT(uint64_t, parts + 32 * (uint64_t)i + 8);
        if (m == told[i]) continue;
        told[i] = m;
        if (m < first || (m - first) % 200 || (m - first) / 200 >= materials) continue;
        LivePart* const p = &swapped[n++];
        p->part = i, p->shader = AT(uint16_t, m + 0xB6);
        for (uint32_t k = 0; k < 3; k++) p->at[k] = (uint32_t)(AT(uint64_t, m + 0x88 + 8 * (uint64_t)k) - constants);
        muthr_part(p);
    }
    from = to < count ? to : 0;
    return n;
}

// A texture's record (128 bytes) has the number of what is shown for it, and of what is shown in its place: while a film plays on a
// monitor, what that is drawn into. The level's own come first, then those all levels share. A quarter looked at each frame.
void (*scene_films)(const LiveFilm*, int);
static uint32_t film_in(uint64_t record) {
    const uint32_t shown = AT(uint16_t, record + 0x5E);
    const uint64_t all = AT(uint64_t, DRAWN);
    if (!shown || shown >= 0x1000 || AT(uint32_t, record + 0x58) != ~0u || !all) return 0;
    const uint64_t view = AT(uint64_t, all + 0x267278 + 32 * (uint64_t)shown + 8);
    return view ? AT(uint32_t, view + 0xD0) : 0;
}
static void read_films(void) {
    static uint64_t of;
    static uint32_t many, from, at[MOST_FILMS], count;
    const uint64_t first = AT(uint64_t, TEXTURES);
    const uint32_t all = AT(uint32_t, TEXTURES + 8), shared = AT(uint32_t, TEXTURES + 0x14);
    if (first != of || all != many) of = first, many = all, from = count = 0;
    if (!first || all > 1 << 16) return;
    const uint32_t to = from + (all + 3) / 4 < all ? from + (all + 3) / 4 : all;
    for (uint32_t i = from; i < to; i++) if (count < MOST_FILMS && film_in(first + 128 * (uint64_t)i)) {
        uint32_t k = 0;
        while (k < count && at[k] != i) k++;
        if (k == count) at[count++] = i;
    }
    from = to < all ? to : 0;
    LiveFilm films[MOST_FILMS];
    uint32_t n = 0;
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t i = at[k], texture = film_in(first + 128 * (uint64_t)i);
        if (texture) films[n] = (LiveFilm){i < shared ? 0 : 2, i < shared ? i : i - shared, texture}, at[n++] = i;
    }
    scene_films(films, (int)(count = n));
}

// The particles that the processor moves (smoke in a room, steam): their manager has up to 80 systems, each with the object it is of and its particles
// as of this frame, 52 bytes each: LivePuff's first nine numbers, a tenth, and where it began.
enum { CLOUDS = 0x4189DA0, CLOUD = 0x70, MOST_CLOUDS = 80, MOST_PUFFS = 3600 };
static LiveCloud clouds[MOST_CLOUDS];
static LivePuff puffs[MOST_PUFFS];
static void read_clouds(LiveFrame* f) {
    const uint64_t own = CLOUDS + 0xAFE8, most = 0x2D000; // (where they are kept: two of so many bytes, by turns)
    const uint32_t count = AT(uint32_t, CLOUDS + 0x45E4);
    for (uint32_t i = 0; i < count && i < MOST_CLOUDS; i++) {
        const uint64_t e = CLOUDS + 0x5770 + CLOUD * (uint64_t)i, of = AT(uint64_t, e + 0x48), from = AT(uint64_t, e + 0x40);
        const uint32_t n = AT(uint32_t, e + 0x60);
        if (!of || !n || n > MOST_PUFFS - f->puffs || from < own || from + n * 52ull > own + 0x168000 + most) continue;
        clouds[f->clouds++] = (LiveCloud){of + 8, f->puffs, n};
        for (uint32_t k = 0; k < n; k++) memcpy(&puffs[f->puffs++], (const void*)(uintptr_t)(from + 52 * (uint64_t)k), sizeof(LivePuff));
    }
}

int scene_read(LiveFrame* f, LiveLists* lists) {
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
    f->clock = AT(double, CLOCK);
    const float share = AT(float, FADE + 4);
    switch (AT(uint32_t, FADE)) { case 1: f->shade = 1; break; case 2: f->shade = 1 - share; break; case 3: f->shade = share; break; }
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    f->seconds = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
    const char* const level = (const char*)(uintptr_t)LEVEL; // data\env\Production\BSP_Torrens\ .
    if (!strncmp(level, "data\\env\\", 9)) for (int i = 0; i < 43 && level[9 + i]; i++) f->level[i] = level[9 + i] == '\\' ? '/' : level[9 + i];
    uint32_t own_first = 0, own_count = 0; // the bones of the player's own body
    const uint64_t player = own_player();
    own_drawn(f->seconds);
    f->loads = own_loads();
    f->terminal = *terminal_now();
    if (player) {
        const uint64_t own = AT(uint64_t, player + 0x8D0);
        if (own) own_first = AT(uint32_t, own + 0x114) / 48, own_count = AT(uint32_t, own + 0x130);
        memcpy(f->body, (const void*)(uintptr_t)(player + 0x70), 12);
        f->body[3] = AT(float, player + 0x174);
        f->pace = own_pace();
        f->doing = own_doing();
        own_went(f->went);
        f->heard = own_heard();
        f->dark = (uint32_t)own_dark(f->use);
        own_pickups(f->pickups);
        f->held = carried_now(), f->wheel = wheel_now();
        f->ladder = ladder_near(f->body);
        int off;
        f->button = (uint32_t)own_button(f->button_at, f->button_middle, &off);
        f->flags = (own_first_person() ? LIVE_FIRST_PERSON : 0) | (own_paused() ? LIVE_PAUSED : 0) | (off ? LIVE_FAR : 0) | own_used_is() | own_used() << LIVE_USES;
    }
    for (uint32_t b = 0; b < AT(uint32_t, BUCKET_COUNT); b++) {
        const uint64_t bucket = AT(uint64_t, BUCKETS + 8 * (uint64_t)b);
        const uint32_t count = AT(uint32_t, bucket + 0x10);
        if (!AT(uint32_t, bucket + 4)) continue; // (its places are not there)
        const uint64_t list = AT(uint64_t, bucket + 0x18), culling = AT(uint64_t, bucket + 0x30);
        for (uint32_t i = 0; i < count; i++) {
            const uint64_t at = AT(uint64_t, list + 8 * (uint64_t)i);
            if (!at) continue;
            const uint8_t type = AT(uint8_t, at + 0x30) & 15;
            if (type == 2) continue; // (particles, as its processor has laid them out)
            const uint64_t red = AT(uint64_t, at + 0x38);
            if (red < parts || (red - parts) % 32 || used + 8 > size * 3 / 4) continue;
            LiveObject o;
            memset(&o, 0, sizeof o);
            o.id = at, o.first = (uint32_t)((red - parts) / 32), o.count = AT(uint8_t, at + 0x40), o.type = type;
            o.hidden = AT(uint8_t, culling + 8 * (uint64_t)i + 6) & 0x19;
            if (AT(uint16_t, at + 0x34) & 0x100) o.hidden |= LIVE_GLOWS;
            memcpy(o.rows, (const void*)(uintptr_t)at, sizeof o.rows);
            if (type == 4) { // a character's part: its tints are colors alone, what follows each is another's
                static const float plain[20] = {1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0};
                memcpy(o.constants, plain, sizeof plain);
                memcpy(o.constants, (const void*)(uintptr_t)(at + 0x50), 12), memcpy(o.constants + 16, (const void*)(uintptr_t)(at + 0x60), 12);
                o.pose = AT(uint32_t, at + 0xD0) / 48, o.bones = AT(uint8_t, at + 0xD8);
                if (o.pose - own_first < own_count) o.hidden |= LIVE_OWN;
            } else if (type == 1) memcpy(o.constants, (const void*)(uintptr_t)(at + 0x88), 96); // particles its GPU moves
            else
            // (types that keep less than all of the constants have others' values after theirs: only what the type has)
            memcpy(o.constants, (const void*)(uintptr_t)(at + 0x50), type == 0 ? 112 : 80);
            if (type == 7) emits(o.constants + LIVE_EMITS, AT(uint16_t, at + 0xAA));
            muthr_object(&o);
            Known* const k = find(at);
            f->objects++;
            if (!k->last.id) used++;
            else if (k->seen == number - 1 && !memcmp(&k->last, &o, sizeof o)) { k->seen = number; continue; } // (one that was gone is told again, however alike)
            k->last = o, k->seen = number;
            changed[f->changed++] = o;
        }
    }
    for (uint32_t i = 0; i < size; i++)
        if (known[i].last.id && known[i].seen == number - 1 && number > 1) removed[f->removed++] = known[i].last.id;
    f->bones = read_bones();
    f->parts = read_parts(parts);
    if (scene_films) read_films();
    muthr_frame();
    read_clouds(f);
    *lists = (LiveLists){changed, removed, bones[0], swapped, clouds, puffs};
    return 1;
}
