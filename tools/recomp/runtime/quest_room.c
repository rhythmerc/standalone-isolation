// The game's mixer, Wwise, knows where each sound is, how high up as well, and has seven loudspeakers at ear height: a thing in a vent overhead comes
// from the wall. So as it mixes a sound into its bus (0x1c7f8f0, once per sound in each block of 1024 frames), the loudest of those that are at one
// place are taken out and kept by themselves. They go the way of the sound from there, from bus to bus with the loudness each has (0x1c7f690,
// 0x1c7c3b0), to the end (0x1cad120), so what the game turns down is turned down in them. There the eighth channel, for a low loudspeaker and as good
// as always silent, is made to say which block and which frame it is: quest_ears.c finds ours by that, and has each from where it is.
#include "quest_room.h"
#include <math.h>
#include <string.h>
#include <time.h>

#define AT(type, address) (*(type*)(uintptr_t)(address))
enum { BLOCK = 1024, KEPT = 32, SPEAKERS = 8, LISTENER = 0x4790520 };
// One that is under way through the buses: how loud it is by now as the block begins and as it ends.
typedef struct { uint64_t bus, of; unsigned who; int live; float then, now, to[3], far, rms; float made[BLOCK]; } Going;
static Going going[ROOM_SOUNDS];
typedef struct { uint32_t used; int low; RoomFacing facing; struct { unsigned who; float to[3], far; } is[ROOM_SOUNDS]; float made[ROOM_SOUNDS][BLOCK], bass[BLOCK]; } Block;
static Block kept[KEPT];
static unsigned blocks, whos; // made so far
static int goes = ROOM_MOST;
static float walls[ROOM_WALLS]; // metres; 0: none
static RoomSaid said;
static unsigned with_us, against_us;

// What was of each sound as the last block ended, so that it goes on from there: by the connection of sound and bus.
enum { SOUNDS = 1024 };
typedef struct { uint64_t of; unsigned block; int place; float single, loud; } Was; // (place: in `going`, -1: none; single: how much of it is by itself)
static Was was[SOUNDS];
static Was* was_of(uint64_t connection) {
    const unsigned from = (unsigned)(connection >> 4) * 2654435761u >> 22;
    Was* old = NULL;
    for (unsigned i = 0; i < 16; i++) {
        Was* const w = &was[(from + i) % SOUNDS];
        if (w->of == connection) return w;
        if (!old || w->block < old->block) old = w; // (the one unused for longest)
    }
    old->of = connection, old->block = 0, old->place = -1, old->single = old->loud = 0;
    return old;
}
// How loud what comes into a bus is at the end, as it was last seen; and how loud the last one of the last block that is to be by itself was.
static struct { uint64_t bus; float gain; } ways[64];
static float way_of(uint64_t bus) { for (int i = 0; i < 64; i++) if (ways[i].bus == bus) return ways[i].gain; return 1; }
static void way_is(uint64_t bus, float gain) {
    int at = (int)(bus >> 6) & 63;
    for (int i = 0; i < 64; i++) if (ways[i].bus == bus) at = i;
    ways[at].bus = bus, ways[at].gain = gain;
}
static float louds[256], enough;
static int many;

// Of a gain matrix's row, what a sound has in all (the mixer keeps that the same wherever it is): now, and as the last block ended, 8 further on.
static float power(const float* row) { float p = 0; for (int c = 0; c < SPEAKERS - 1; c++) p += row[c] * row[c]; return sqrtf(p); }
// And how much of that is in two of the speakers: all of it, if it is at one place, and less the wider the game wants it.
static float pointed(const float* row) {
    float all = 0, first = 0, second = 0;
    for (int c = 0; c < SPEAKERS - 1; c++) {
        const float p = row[c] * row[c];
        all += p;
        if (p > first) second = first, first = p; else if (p > second) second = p;
    }
    return all > 0 ? (first + second) / all : 0;
}
static int place_for(uint64_t connection, Was* w) {
    if (w->place >= 0 && going[w->place].of == connection) return w->place;
    for (int i = 0; i < ROOM_SOUNDS; i++) if (!going[i].of) { going[i].of = connection, going[i].who = ++whos; return w->place = i; }
    return w->place = -1;
}
// A sound, with its matrix of loudness: for each of its channels 8 speakers now, and 8 as the last block ended.
static void sound(uint64_t bus, uint64_t buffer, float* rows) {
    const int frames = AT(uint16_t, buffer + 0x12), most = AT(uint16_t, buffer + 0x10);
    const uint64_t voice = AT(uint64_t, buffer + 0x38), source = voice ? AT(uint64_t, voice + 0x18) : 0, playing = source ? AT(uint64_t, source + 0x18) : 0;
    if (!playing || !frames || frames > BLOCK || !(AT(uint8_t, playing + 0x173) & 3)) return; // (without a place: music, what is said over the radio)
    const uint64_t rays = AT(uint64_t, voice + 0x30); // (AkRayVolumeData, 0x24 bytes each: how far, the angles to the right and up, how loud)
    const int count = AT(int, voice + 0x38);
    if (!rays || count < 1 || count > 64) return;
    uint64_t ray = rays;
    float in_all = 0;
    for (int j = 0; j < count; j++) {
        const uint64_t r = rays + 0x24 * (uint64_t)j;
        if (!(AT(uint8_t, r + 0x10) & 2)) return;
        in_all += AT(float, r + 0x14) * AT(float, r + 0x14);
        if (AT(float, r + 0x14) > AT(float, ray + 0x14)) ray = r;
    }
    uint64_t connection = AT(uint64_t, voice + 0x68);
    while (connection && AT(uint64_t, connection + 0x250) != bus) connection = AT(uint64_t, connection + 0x248);
    if (!connection) return;
    const float right = AT(float, ray + 4), up = AT(float, ray + 8), far = fminf(fmaxf(AT(float, ray), .3f), 60);
    if (up > .26f) said.raised++; else if (up < -.26f) said.lowered++;
    said.sounds++, said.up = fmaxf(said.up, up), said.down = fminf(said.down, up);
    if (count == 1 && fabsf(sinf(right)) > .5f && fabsf(up) < .8f) {
        const float left_has = rows[0] * rows[0] + rows[3] * rows[3] + rows[5] * rows[5], right_has = rows[1] * rows[1] + rows[4] * rows[4] + rows[6] * rows[6];
        if (left_has != right_has) (right_has > left_has) == (sinf(right) > 0) ? with_us++ : against_us++;
    }
    int channels = 0;
    for (uint32_t m = AT(uint32_t, buffer + 8) & ~8u; m; m &= m - 1) channels++;
    channels = channels < 8 ? channels : 8;
    float rms = 0, wide = 1;
    for (int k = 0; k < channels; k++) {
        const float* const from = AT(const float*, buffer) + (size_t)k * (size_t)most;
        const float gain = power(rows + 16 * k);
        float sum[4] = {0}; // (four at a time)
        for (int i = 0; i + 4 <= frames; i += 4) for (int j = 0; j < 4; j++) sum[j] += from[i + j] * from[i + j];
        rms += (sum[0] + sum[1] + sum[2] + sum[3]) / BLOCK * gain * gain;
        if (gain > 0) wide = fminf(wide, pointed(rows + 16 * k));
    }
    rms = sqrtf(rms);
    // By itself: what is at one place and among the loudest. One that is already stays so a little longer. It goes over from one to the other within a
    // block, but at once out of silence: how a sound begins tells most of where it is. (What is near the game spreads over its speakers, all around if it
    // is very near: the alien's in a vent within 4 m, its cries within 10. At ear height it is left so. From above or below it would be at ear height
    // then, just as it is over her: so that comes from where it is, however wide.)
    Was* const w = was_of(connection);
    const int went_on = w->block == blocks && blocks, is = went_on && w->single > 0 && w->place >= 0 && going[w->place].of == connection;
    const float loud = rms * way_of(bus) * (is ? 1.6f : 1), whole = in_all > 0 ? AT(float, ray + 0x14) * AT(float, ray + 0x14) / in_all : 1;
    if (many < 256) louds[many++] = loud;
    int single = loud >= enough && whole > .6f && (wide > (is ? .7f : .8f) || fabsf(up) > (is ? .17f : .26f));
    const int at = single || is ? place_for(connection, w) : -1;
    if (at < 0) single = 0;
    const float after = (float)single, before = went_on && w->loud > 1e-6f ? w->single : after;
    if (at >= 0) {
        Going* const g = &going[at];
        const uint64_t l = LISTENER;
        const float x = cosf(up) * sinf(right), y = sinf(up), z = cosf(up) * cosf(right);
        for (int k = 0; k < 3; k++) g->to[k] = x * AT(float, l + 0x50 + 4 * (uint64_t)k) + y * AT(float, l + 0x5c + 4 * (uint64_t)k) + z * AT(float, l + 0x68 + 4 * (uint64_t)k);
        memset(g->made, 0, sizeof g->made);
        for (int k = 0; k < channels; k++) {
            const float* restrict const from = AT(const float*, buffer) + (size_t)k * (size_t)most;
            float* restrict const made = g->made;
            const float a = power(rows + 16 * k + 8) * before, by = (power(rows + 16 * k) * after - a) / BLOCK;
            for (int i = 0; i < frames; i++) made[i] += from[i] * (a + by * (float)i);
        }
        g->bus = bus, g->live = 1, g->then = g->now = 1, g->far = far, g->rms = rms, said.single++;
        for (int k = 0; k < channels; k++) for (int c = 0; c < SPEAKERS - 1; c++) rows[16 * k + 8 + c] *= 1 - before, rows[16 * k + c] *= 1 - after;
    }
    w->block = blocks + 1, w->single = after, w->loud = rms;
}
// A bus into the one above it, or into the last.
static void bus_up(uint64_t to, uint64_t buffer, int matrix, uint64_t from) {
    float then = AT(float, buffer + 0x18), now = AT(float, buffer + 0x14);
    if (matrix) now = power((const float*)(uintptr_t)from), then = power((const float*)(uintptr_t)from + 8);
    const int any = AT(uint16_t, buffer + 0x12) != 0;
    for (int i = 0; i < ROOM_SOUNDS; i++) if (going[i].live && going[i].bus == from - 0x200) going[i].bus = to, going[i].then *= then, going[i].now *= now, going[i].live = any;
    way_is(from - 0x200, now * way_of(to));
}
// The end: eight channels, side by side. What is ours is laid by, and the channel for the low says where.
static float* written;
static uint64_t last_bus;
static void ends(uint64_t settings, uint64_t to) {
    written = NULL;
    if (!goes) { for (int i = 0; i < ROOM_SOUNDS; i++) going[i].of = 0, going[i].live = 0; many = 0, enough = 0; return; } // (none is under way when they are wanted again)
    last_bus = settings - 0x418, written = AT(uint16_t, settings) == BLOCK ? AT(float*, to) : NULL;
}
static void ended(void) {
    if (!written) return;
    Block* const b = &kept[blocks % KEPT];
    b->used = 0;
    const uint64_t buffer = last_bus + 0x420, l = LISTENER;
    for (int i = 0; i < ROOM_SOUNDS; i++) {
        Going* const g = &going[i];
        if (!g->live) { g->of = 0; continue; } // (it was not in this block: its place is free)
        g->live = 0;
        if (g->bus != last_bus) continue;
        const float a = g->then * AT(float, buffer + 0x18), by = (g->now * AT(float, buffer + 0x14) - a) / BLOCK;
        for (int k = 0; k < BLOCK; k++) b->made[i][k] = g->made[k] * (a + by * (float)k);
        b->is[i].who = g->who, b->is[i].far = g->far, memcpy(b->is[i].to, g->to, sizeof g->to), b->used |= 1u << i;
    }
    way_is(last_bus, AT(float, buffer + 0x14));
    // How loud one has to be in the next block.
    enough = 0;
    const int most = goes;
    if (many > most) for (int n = 0; n < most; n++) {
        int top = n;
        for (int i = n + 1; i < many; i++) if (louds[i] > louds[top]) top = i;
        const float swap = louds[n];
        louds[n] = louds[top], louds[top] = swap, enough = louds[n];
    }
    many = 0;
    float low = 0;
    for (int i = 0; i < BLOCK; i++) low = fmaxf(low, fabsf(written[i * SPEAKERS + 3]));
    b->low = low > 1e-6f;
    if (b->low) for (int i = 0; i < BLOCK; i++) b->bass[i] = written[i * SPEAKERS + 3];
    for (int k = 0; k < 3; k++) b->facing.right[k] = AT(float, l + 0x50 + 4 * (uint64_t)k), b->facing.up[k] = AT(float, l + 0x5c + 4 * (uint64_t)k), b->facing.ahead[k] = AT(float, l + 0x68 + 4 * (uint64_t)k);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    for (int i = 0; i < BLOCK; i++) written[i * SPEAKERS + 3] = (1 + (float)(blocks % KEPT) / KEPT + (float)i / 65536) / 1024;
    blocks++, said.blocks++;
    written = NULL;
}
int room_find(float tag, int* block, int* frame) {
    const float is = (tag * 1024 - 1) * 65536;
    const int all = (int)lroundf(is);
    if (!(is > -.1f && is < 65536) || fabsf(is - (float)all) > .1f || all % 2048 >= BLOCK) return 0;
    *block = all / 2048, *frame = all % 2048;
    return 1;
}
int room_sound(int block, int place, RoomSound* sound) {
    const Block* const b = &kept[block];
    if (!(__atomic_load_n(&b->used, __ATOMIC_ACQUIRE) & 1u << place)) return 0;
    sound->who = b->is[place].who, sound->far = b->is[place].far, memcpy(sound->to, b->is[place].to, sizeof sound->to), sound->made = b->made[place];
    return 1;
}
const float* room_low(int block) { return kept[block].low ? kept[block].bass : NULL; }
const RoomFacing* room_facing(int block) { return &kept[block].facing; }
float room_far(int wall) { return walls[wall]; }
void room_goes(int most) { __atomic_store_n(&goes, most < 0 ? 0 : most > ROOM_MOST ? ROOM_MOST : most, __ATOMIC_RELAXED); }
RoomSaid room_said(void) {
    RoomSaid now = said;
    now.sides = with_us + against_us ? (float)with_us / (float)(with_us + against_us) : 1;
    memset(&said, 0, sizeof said), with_us = against_us = 0;
    return now;
}
static double seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
// Each time the game comes to one of the four (tools/recomp/lift_all.py, WATCHED), and (`after`) goes on from the last.
__attribute__((visibility("default"))) void player_mixes(int which, int after, const uint64_t with[5]) {
    enum { DI, SI, DX, CX, SP };
    if (which != 3 && (after || !goes)) return;
    const double began = seconds();
    if (which == 3) { if (after) ended(); else ends(with[DI], with[DX]); }
    else if (which) bus_up(with[DI], with[SI], (with[DX] & 0xff) == 1, with[CX]);
    else if (AT(uint64_t, with[SP]) == 0x1c7baf4) sound(with[DI], with[SI], (float*)(uintptr_t)with[DX]); // (not what it sends to an echo's bus)
    said.took += seconds() - began;
}
// How far the walls are, as the game's own rays have it, six times a second: they come near and go slowly, however ragged they are.
__attribute__((visibility("default"))) void player_walls(const float far[6]) {
    enum { GONE = 32 };
    for (int w = 0; w < ROOM_WALLS; w++) {
        const float to = far[w] > 0 ? fminf(far[w], GONE) : GONE;
        walls[w] = walls[w] > 0 ? walls[w] * powf(to / walls[w], .36f) : to;
    }
}
