// Each sound is heard by each ear as measured from its direction: later and duller by the one that is turned away, and coloured by the shape of the ear
// by how high up it is. What tells height is small, and is gone once a sound is spread over a few fixed places: so each is had from just where it is,
// and as she turns, or looks up or down, it stays there. What the game mixed for speakers comes from seven places at ear height.
#include "quest_ears.h"
#include "quest_ears_table.h"
#include "quest_room.h"
#include <math.h>
#include <string.h>

enum { PIECE = 128, TAPS = 80, USED = TAPS + 8, LONG = 128 }; // samples made at a time; of one ear's response; with what a part of a sample's delay adds; and the most that both are late
enum { SINGLE = ROOM_SOUNDS, SPEAKER = SINGLE, WALL = SPEAKER + EARS_IN - 1, SOURCES = WALL + ROOM_WALLS, LOW = 3 };
static const int speaker_of[EARS_IN - 1] = {0, 1, 2, 4, 5, 6, 7};
static const float speaker_at[EARS_IN - 1] = {-30, 30, 0, -150, 150, -90, 90}; // degrees to the right
static const float low_share = .5f;

// What is heard: each has what it last was, for as long as an ear's response is; where it is, in the world (length 1) and as she last heard it.
typedef struct { float ear[2][USED]; int late[2]; } Heard;
typedef struct { float past[LONG + PIECE], to[3], heard_at[3]; Heard heard; unsigned who; int fresh, quiet; } Source;
static Source sources[SOURCES];
static float table[EAR_HEIGHTS][EAR_AROUND][TAPS], parts[65][8]; // the left ear's; and a delay of so many 64ths of a sample
void ears_begin(float size) {
    // A larger ear has the same at lower pitches: its response is as much longer. (Eight points of a sinc on either side, faded.)
    size = fminf(fmaxf(size, .75f), 1.35f);
    const float most = size > 1 ? 1 / size : 1;
    double power = 0;
    for (int h = 0; h < EAR_HEIGHTS; h++) for (int a = 0; a < EAR_AROUND; a++) for (int t = 0; t < TAPS; t++) {
        const float at = (float)t * size;
        float sum = 0;
        for (int k = (int)at - 7; k <= (int)at + 8; k++) {
            if (k < 0 || k >= EAR_TAPS) continue;
            const float x = at - (float)k, w = fabsf(x) < 8 ? cosf(x / 8 * 1.5707963f) : 0, y = 3.1415927f * x * most;
            sum += (float)ear_response[h][a][k] * (fabsf(y) < 1e-4f ? 1 : sinf(y) / y) * w * w * most;
        }
        table[h][a][t] = sum * size * (t >= TAPS - 8 ? (float)(TAPS - t) / 9 : 1);
        if (h == EAR_HEIGHTS / 2) power += 2 * (double)table[h][a][t] * table[h][a][t] / EAR_AROUND;
    }
    // As loud in both ears together as a speaker would be by itself, over all directions at ear height.
    const float even = (float)sqrt(1 / power);
    for (int h = 0; h < EAR_HEIGHTS; h++) for (int a = 0; a < EAR_AROUND; a++) for (int t = 0; t < TAPS; t++) table[h][a][t] *= even;
    for (int s = 0; s < SOURCES; s++) memset(sources[s].heard_at, 0, sizeof sources[s].heard_at); // (each anew)
    for (int p = 0; p <= 64; p++) for (int k = 0; k < 8; k++) {
        const float x = (float)(k - 3) - (float)p / 64, w = cosf(x / 4.5f * 1.5707963f), y = 3.1415927f * x;
        parts[p][k] = (fabsf(y) < 1e-4f ? 1 : sinf(y) / y) * w * w;
    }
}
static void from(const float v[3], Heard* restrict heard) { // v: to the right, up, ahead of her head as it is now, length 1
    const float up = asinf(fminf(fmaxf(v[1], -1), 1)) * 57.29578f, right = atan2f(v[0], v[2]) * 57.29578f;
    const float high = fminf(fmaxf((up + 90) / 10, 0), EAR_HEIGHTS - 1.001f), part = high - floorf(high);
    const int h = (int)high;
    for (int e = 0; e < 2; e++) { // (the right ear has it as the left has what is as far to the other side)
        const float turn = (e ? -right : right) / 360, at = (turn - floorf(turn)) * EAR_AROUND, side = at - floorf(at);
        const int a = (int)at % EAR_AROUND, b = (a + 1) % EAR_AROUND;
        const float w[4] = {(1 - part) * (1 - side), (1 - part) * side, part * (1 - side), part * side};
        const float *const x = table[h][a], *const y = table[h][b], *const z = table[h + 1][a], *const u = table[h + 1][b];
        float one[TAPS];
        for (int t = 0; t < TAPS; t++) one[t] = w[0] * x[t] + w[1] * y[t] + w[2] * z[t] + w[3] * u[t];
        const float late = 4 + w[0] * ear_delay[h][a] + w[1] * ear_delay[h][b] + w[2] * ear_delay[h + 1][a] + w[3] * ear_delay[h + 1][b];
        const int whole = (int)late, fine = (int)lroundf((late - (float)whole) * 64);
        heard->late[e] = whole - 3 < LONG - USED ? whole - 3 : LONG - USED;
        memset(heard->ear[e], 0, sizeof heard->ear[e]);
        for (int k = 0; k < 8; k++) { const float p = parts[fine][k]; for (int t = 0; t < TAPS; t++) heard->ear[e][t + k] += p * one[t]; }
    }
}
static void add(const float* restrict x, const Heard* heard, int e, float* restrict to) { // x[-LONG + 1] on
    const float* const h = heard->ear[e];
    x -= heard->late[e];
    for (int t = 0; t < USED; t += 8) { // (eight at a time: what it adds to is read and written less often)
        const float a = h[t], b = h[t + 1], c = h[t + 2], d = h[t + 3], k = h[t + 4], l = h[t + 5], m = h[t + 6], n = h[t + 7];
        const float* const y = x - t;
        for (int i = 0; i < PIECE; i++) to[i] = to[i] + a * y[i] + b * y[i - 1] + c * y[i - 2] + d * y[i - 3] + k * y[i - 4] + l * y[i - 5] + m * y[i - 6] + n * y[i - 7];
    }
}

static float loud = 1; // what the end is turned down to, so as not to clip
static RoomFacing facing = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; // as what is heard was mixed
static unsigned asked, found;
static EarsSaid said;
EarsSaid ears_said(void) {
    EarsSaid now = said;
    now.found = asked ? (float)found / (float)asked : 0;
    asked = found = 0, memset(&said, 0, sizeof said);
    return now;
}

// The walls, each a mirror to each sound: from there it comes as much later as the way is longer, quieter and duller. As she hears the two together, the
// time between them tells how high up the thing is. What they give back goes on from wall to wall, duller each time.
enum { LINE = 4096, REACH = LINE - 2 * PIECE }; // samples
static float line[SINGLE][LINE + PIECE], far_of[SINGLE]; // (the first PIECE of them again at its end)
static struct { int late; float gain; } mirror[SINGLE][ROOM_WALLS];
static float echo[ROOM_WALLS][2 * LINE], dull[ROOM_WALLS], duller[ROOM_WALLS];
static int way[ROOM_WALLS];
static unsigned went;
static float peak(const float* x, int n) { // (these two four at a time)
    float p[4] = {0};
    for (int i = 0; i < n; i += 4) for (int j = 0; j < 4 && i + j < n; j++) { const float is = fabsf(x[i + j]); p[j] = is > p[j] ? is : p[j]; }
    return fmaxf(fmaxf(p[0], p[1]), fmaxf(p[2], p[3]));
}
static float energy(const float* x, int n) {
    float p[4] = {0};
    for (int i = 0; i < n; i += 4) for (int j = 0; j < 4 && i + j < n; j++) p[j] += x[i + j] * x[i + j];
    return p[0] + p[1] + p[2] + p[3];
}
static void walls(int frames, float room) {
    static const float apart[ROOM_WALLS] = {1, 1.09f, .93f, 1.04f, .97f, 1.13f}; // (two walls just as far are not to sound as one)
    const float kGives = .55f, kDull = .5f, kOn = .5f;
    static float first[ROOM_WALLS][PIECE], back[ROOM_WALLS][PIECE];
    static int silent;
    if (room <= 0) { // (none of it is made, and none is left for when it is wanted again)
        if (!silent) memset(line, 0, sizeof line), memset(mirror, 0, sizeof mirror), memset(echo, 0, sizeof echo), silent = 1;
        return;
    }
    silent = 0;
    float on[ROOM_WALLS], to[ROOM_WALLS][3] = {{0}};
    memset(first, 0, sizeof first);
    for (int s = 0; s < SINGLE; s++) {
        Source* const from = &sources[s];
        const int gone = from->quiet > REACH / PIECE + 8; // (all of its line is silent by now)
        if (!gone) {
            const int k = (int)(went % LINE), n = frames < LINE - k ? frames : LINE - k;
            memcpy(line[s] + k, from->past + LONG, (size_t)n * sizeof(float)), memcpy(line[s], from->past + LONG + n, (size_t)(frames - n) * sizeof(float));
            if (k < PIECE || n < frames) memcpy(line[s] + LINE, line[s], PIECE * sizeof(float));
        } else if (from->quiet == REACH / PIECE + 9) memset(line[s], 0, sizeof line[s]);
        if (gone) { memset(mirror[s], 0, sizeof mirror[s]); continue; }
        const float is = energy(from->past, LONG + frames) + 1e-9f;
        for (int w = 0; w < ROOM_WALLS; w++) {
            const float off = fmaxf(room_far(w), .3f), far = far_of[s];
            const float toward = (w & 1 ? -1 : 1) * from->to[w / 2] * far, stands = fmaxf(off, toward);
            const float past_it = 2 * stands - toward, longer = sqrtf(fmaxf(far * far - toward * toward, 0) + past_it * past_it);
            const float late = (longer - far) / 343 * 48000, before_it = fminf(fmaxf((off - toward) / .4f, 0), 1); // (what is in it or behind it, in a vent: it gives nothing of that back. Twice the sound with so little between would colour it, and that is what tells height)
            const float gain = room_far(w) > 0 ? kGives * before_it * far / longer * fminf(fmaxf((REACH - late) / 1024, 0), 1) * fminf(fmaxf((32 - off) / 8, 0), 1) : 0;
            const int now = late < 1 ? 1 : late > REACH ? REACH : (int)late, before = mirror[s][w].late ? mirror[s][w].late : now;
            const float a = mirror[s][w].late ? mirror[s][w].gain : gain, by = (gain - a) / (float)frames, step = 1 / (float)frames;
            mirror[s][w].late = now, mirror[s][w].gain = gain;
            if (a < 1e-4f && gain < 1e-4f) continue;
            const float *restrict const x = &line[s][(went - (unsigned)before) % LINE], *restrict const y = &line[s][(went - (unsigned)now) % LINE];
            float* restrict const sum = first[w];
            if (now == before) for (int i = 0; i < frames; i++) sum[i] += (a + by * (float)(i + 1)) * y[i];
            else for (int i = 0; i < frames; i++) { const float p = (float)(i + 1) * step; sum[i] += (a + by * (float)(i + 1)) * (x[i] + p * (y[i] - x[i])); }
            // It is heard from where most of what it gives back seems to be.
            for (int k = 0; k < 3; k++) to[w][k] += is * gain * gain * (k == w / 2 ? (w & 1 ? -past_it : past_it) : from->to[k] * far) / longer;
        }
    }
    for (int w = 0; w < ROOM_WALLS; w++) {
        Source* const wall = &sources[WALL + w];
        const float far = room_far(w), length = sqrtf(to[w][0] * to[w][0] + to[w][1] * to[w][1] + to[w][2] * to[w][2]);
        float n = 0;
        for (int k = 0; k < 3; k++) {
            const float straight = k == w / 2 ? w & 1 ? -1 : 1 : 0, wants = length > 1e-9f ? to[w][k] / length : straight;
            wall->to[k] += (wants - wall->to[k]) * .2f, n += wall->to[k] * wall->to[k];
        }
        if (n > 1e-6f) for (int k = 0; k < 3; k++) wall->to[k] /= sqrtf(n);
        int late = far > 0 ? (int)(far * 168 * apart[w]) : LINE; // (1.2 times as far, at 343 m/s)
        late = late < PIECE ? PIECE : late > LINE ? LINE : late;
        const int before = way[w] ? way[w] : late;
        way[w] = late;
        on[w] = far > 0 ? kOn * fminf(1, 6 / far) * fminf(1, fmaxf(32 - far, 0) / 8) : 0;
        for (int i = 0; i < frames; i++) {
            const float part = (float)(i + 1) / (float)frames;
            const float is = echo[w][(went + (unsigned)(i - before)) % (2 * LINE)] * (1 - part) + echo[w][(went + (unsigned)(i - late)) % (2 * LINE)] * part;
            dull[w] += kDull * (is - dull[w]) + 1e-20f, back[w][i] = dull[w];
            duller[w] += kDull * (first[w][i] - duller[w]) + 1e-20f, first[w][i] = duller[w];
        }
    }
    for (int i = 0; i < frames; i++) {
        float sum = 0;
        for (int w = 0; w < ROOM_WALLS; w++) sum += back[w][i];
        for (int w = 0; w < ROOM_WALLS; w++) {
            echo[w][(went + (unsigned)i) % (2 * LINE)] = first[w][i] + on[w] * (sum / (ROOM_WALLS / 2) - back[w][i]);
            sources[WALL + w].past[LONG + i] = (first[w][i] + on[w] * back[w][i]) * room;
        }
    }
    went += (unsigned)frames;
}
// What of ours belongs to a piece: found by the eighth channel, frame by frame, as the pieces are not the mixer's own.
static void ours(const float* in, int frames, float* low) {
    int faced = 0, many = 0;
    unsigned all = 0; // (a bit for each)
    for (int f = 0; f < frames;) {
        int block, frame, other, last, n = 1;
        const float tag = in[f * EARS_IN + LOW];
        if (!room_find(tag, &block, &frame)) { low[f] = fabsf(tag) > .004f ? tag : 0, f++; continue; }
        while (f + n < frames && frame + n < 1024) n++;
        if (n > 1 && (!room_find(in[(f + n - 1) * EARS_IN + LOW], &other, &last) || other != block || last != frame + n - 1)) n = 1; // (not all of one)
        if (!faced) facing = *room_facing(block), faced = 1;
        const float* const bass = room_low(block);
        if (bass) memcpy(low + f, bass + frame, (size_t)n * sizeof(float));
        for (int s = 0; s < ROOM_SOUNDS; s++) {
            RoomSound is;
            if (!room_sound(block, s, &is)) continue;
            Source* const to = &sources[s];
            if (to->who != is.who) to->who = is.who, to->fresh = 1;
            memcpy(to->to, is.to, sizeof is.to), far_of[s] = is.far, all |= 1u << s;
            memcpy(to->past + LONG + f, is.made + frame, (size_t)n * sizeof(float));
        }
        found += (unsigned)n, f += n;
    }
    asked += (unsigned)frames;
    for (int s = 0; s < ROOM_SOUNDS; s++) many += all >> s & 1 && !sources[s].quiet;
    said.most = many > said.most ? many : said.most;
}
// All of it at once can be more than two ears' worth: turned down at once, and up again within a second.
static void ends(float ears[2][PIECE], float* out, int frames) {
    const float most = fmaxf(peak(ears[0], frames), peak(ears[1], frames)), was = loud, up = loud + (float)frames / 48000 * 1.5f, may = most > .97f ? .97f / most : 1;
    loud = fminf(fminf(up, may), 1);
    for (int i = 0; i < frames; i++) {
        const float by = loud < was ? was + (loud - was) * fminf((float)(i + 1) / 32, 1) : was + (loud - was) * (float)(i + 1) / (float)frames;
        for (int e = 0; e < 2; e++) out[i * 2 + e] = fmaxf(fminf(ears[e][i] * by, 1), -1);
    }
}
static void piece(const float* in, float* out, int frames, EarsTurn turned, float room) {
    float ears[2][PIECE] = {{0}}, before[2][PIECE], after[2][PIECE], low[PIECE] = {0};
    for (int s = 0; s < SOURCES; s++) memmove(sources[s].past, sources[s].past + frames, LONG * sizeof(float)), memset(sources[s].past + LONG, 0, PIECE * sizeof(float));
    ours(in, frames, low);
    // Her head as it is now: what the game had, looked up from there and then turned.
    RoomFacing head = facing;
    const float cu = cosf(turned.up), su = sinf(turned.up), ct = cosf(turned.right);
    const float to_right = (facing.up[1] * facing.ahead[2] - facing.up[2] * facing.ahead[1]) * facing.right[0] + (facing.up[2] * facing.ahead[0] - facing.up[0] * facing.ahead[2]) * facing.right[1] + (facing.up[0] * facing.ahead[1] - facing.up[1] * facing.ahead[0]) * facing.right[2];
    const float st = to_right < 0 ? -sinf(turned.right) : sinf(turned.right); // (to the right as the game's own ears have it)
    for (int k = 0; k < 3; k++) head.ahead[k] = cu * facing.ahead[k] + su * facing.up[k], head.up[k] = cu * facing.up[k] - su * facing.ahead[k];
    float* const axes[3] = {head.right, head.up, head.ahead};
    for (int a = 0; a < 3; a++) { const float x = axes[a][0], z = axes[a][2]; axes[a][0] = x * ct + z * st, axes[a][2] = z * ct - x * st; }
    for (int c = 0; c < EARS_IN - 1; c++) {
        Source* const s = &sources[SPEAKER + c];
        const float x = sinf(speaker_at[c] / 57.29578f), z = cosf(speaker_at[c] / 57.29578f);
        for (int k = 0; k < 3; k++) s->to[k] = x * facing.right[k] + z * facing.ahead[k];
        for (int i = 0; i < frames; i++) s->past[LONG + i] = in[i * EARS_IN + speaker_of[c]];
    }
    for (int s = 0; s < WALL; s++) {
        sources[s].quiet = peak(sources[s].past + LONG, frames) > 1e-6f ? 0 : sources[s].quiet + 1;
    }
    walls(frames, room);
    for (int i = 0; i < frames; i++) ears[0][i] = ears[1][i] = low_share * low[i];
    for (int s = 0; s < SOURCES; s++) {
        Source* const is = &sources[s];
        const float* const x = is->past + LONG;
        if (s >= WALL) is->quiet = energy(x, frames) > 1e-10f ? 0 : is->quiet + 1;
        if (is->quiet > LONG / PIECE + 1) { is->fresh = 1; continue; } // (nothing of it is left to be heard)
        float v[3] = {0};
        for (int k = 0; k < 3; k++) v[0] += is->to[k] * head.right[k], v[1] += is->to[k] * head.up[k], v[2] += is->to[k] * head.ahead[k];
        if (s < SINGLE) { const float up = asinf(fminf(fmaxf(v[1], -1), 1)) * 57.29578f; said.up = fmaxf(said.up, up), said.down = fminf(said.down, up); }
        const float same = v[0] * is->heard_at[0] + v[1] * is->heard_at[1] + v[2] * is->heard_at[2];
        if (!is->fresh && same > .99997f) { add(x, &is->heard, 0, ears[0]), add(x, &is->heard, 1, ears[1]); continue; } // (within half a degree)
        const int fresh = is->fresh;
        const Heard was = is->heard;
        from(v, &is->heard), memcpy(is->heard_at, v, sizeof v), is->fresh = 0;
        if (fresh) { add(x, &is->heard, 0, ears[0]), add(x, &is->heard, 1, ears[1]); continue; }
        memset(before, 0, sizeof before), memset(after, 0, sizeof after);
        for (int e = 0; e < 2; e++) {
            add(x, &was, e, before[e]), add(x, &is->heard, e, after[e]);
            for (int i = 0; i < frames; i++) { const float part = (float)(i + 1) / (float)frames; ears[e][i] += before[e][i] + (after[e][i] - before[e][i]) * part; }
        }
    }
    ends(ears, out, frames);
}
// Two speakers: what is ahead goes to both, all else to the one on its side.
static void two(const float* in, float* out, int frames) {
    float ears[2][PIECE];
    for (int i = 0; i < frames; i++) {
        const float *const x = in + i * EARS_IN, low = fabsf(x[LOW]) > .004f ? x[LOW] * low_share : 0, both = x[2] * .70710678f + low; // (less than that is ours: quest_room.c)
        ears[0][i] = x[0] + x[4] + x[6] + both, ears[1][i] = x[1] + x[5] + x[7] + both;
    }
    ends(ears, out, frames);
}
void ears_hear(const float* in, float* out, int frames, EarsTurn turned, EarsWish wish) {
    static EarsTurn was; // (on from there evenly, not in steps of what is asked for at a time)
    static int plain;
    if (wish.plain && !plain) memset(sources, 0, sizeof sources), memset(line, 0, sizeof line), memset(echo, 0, sizeof echo); // (none of it is left for when it is wanted again)
    plain = wish.plain;
    for (int at = 0; at < frames; at += PIECE) {
        const int now = frames - at < PIECE ? frames - at : PIECE;
        const float part = (float)(at + now) / (float)frames;
        if (plain) two(in + at * EARS_IN, out + at * 2, now);
        else piece(in + at * EARS_IN, out + at * 2, now, (EarsTurn){was.right + (turned.right - was.right) * part, was.up + (turned.up - was.up) * part}, wish.room);
    }
    was = turned;
}
