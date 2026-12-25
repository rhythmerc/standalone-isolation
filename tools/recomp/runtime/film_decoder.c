#include "film_decoder.h"
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

// libvpx's interface, as much of it as is used: today's and that of the game's (1.4). Both are of the same C, so the same on both machines.
typedef struct { const char* name; void* iface; int err; const char* detail; long flags; const void* config; void* priv; } Codec; // vpx_codec_ctx_t, both
typedef struct { unsigned threads, w, h; } Config; // vpx_codec_dec_cfg_t, both
typedef struct { // vpx_image_t since 1.5 or so
    int format, space, range;
    unsigned w, h, depth, shown_w, shown_h, meant_w, meant_h, x_shift, y_shift;
    uint8_t* planes[4];
    int stride[4], bits;
    void* user;
} Image;
typedef struct { // and the game's
    int format, space;
    unsigned w, h, depth, shown_w, shown_h, x_shift, y_shift;
    uint8_t* planes[4];
    int stride[4], bits;
    void *user, *data;
    int owner, self;
    void* buffer;
} GameImage;
_Static_assert(__builtin_offsetof(GameImage, shown_w) == 0x14 && __builtin_offsetof(GameImage, planes) == 0x28 && __builtin_offsetof(GameImage, stride) == 0x48, "as the game's film player reads it");

static void* (*vp8)(void);
static int (*begin)(Codec*, void*, const Config*, long, int);
static int (*decode)(Codec*, const uint8_t*, unsigned, void*, long);
static Image* (*picture)(Codec*, const void**);
static int (*end)(Codec*);

// What the game's own keeps of a decoder: it reads the first of it, what went wrong last, and whether there is any.
typedef struct { const char* detail; Codec codec; GameImage image; const void* at; double ms, worst; unsigned pictures; } Decoder;
enum { ABI = 12, MEMORY = 2 }; // VPX_DECODER_ABI_VERSION, VPX_CODEC_MEM_ERROR
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6; }

static int own_begin(Codec* game, void* other) {
    (void)other;
    Decoder* const d = calloc(1, sizeof *d);
    if (!d) return MEMORY;
    const Config config = {.threads = 4};
    const int wrong = begin(&d->codec, vp8(), &config, 0, ABI);
    if (wrong) return free(d), wrong;
    game->priv = d;
    return 0;
}
static int own_end(Decoder* d) {
    if (d->pictures) printf("film: %u pictures decoded, %.1f ms each, %.1f at most\n", d->pictures, d->ms / d->pictures, d->worst);
    end(&d->codec), free(d);
    return 0;
}
static int own_decode(Decoder* d, const uint8_t* data, unsigned size, void* user, long deadline) {
    const double from = now();
    const int wrong = decode(&d->codec, data, size, user, deadline);
    const double took = now() - from;
    d->ms += took, d->pictures++, d->at = NULL, d->detail = wrong ? d->codec.detail : NULL;
    if (took > d->worst) d->worst = took;
    return wrong;
}
static GameImage* own_picture(Decoder* d, const void** at) { // (`at` is the game's own mark of how far it is in a picture's images: there is one)
    const Image* const i = *at ? NULL : picture(&d->codec, &d->at);
    if (!i) return NULL;
    *at = i;
    GameImage* const g = &d->image;
    memset(g, 0, sizeof *g);
    g->format = i->format, g->space = i->space, g->w = i->w, g->h = i->h, g->depth = i->depth, g->shown_w = i->shown_w, g->shown_h = i->shown_h;
    g->x_shift = i->x_shift, g->y_shift = i->y_shift, g->bits = i->bits, g->user = i->user;
    memcpy(g->planes, i->planes, sizeof g->planes), memcpy(g->stride, i->stride, sizeof g->stride);
    return g;
}

int film_decoder_begin(void* library) {
    enum { TABLE = 0x2BD6B40 }; // vpx_codec_vp8_dx_algo: its name, its version, what it can do, then what does it
    uint64_t* const table = (uint64_t*)(uintptr_t)TABLE;
    if (!library || table[3] != 0x224CEB0 || table[4] != 0x224CE90 || table[8] != 0x224C5B0 || table[9] != 0x224CF60) return 0;
    vp8 = (void* (*)(void))dlsym(library, "vpx_codec_vp8_dx"), begin = (int (*)(Codec*, void*, const Config*, long, int))dlsym(library, "vpx_codec_dec_init_ver");
    decode = (int (*)(Codec*, const uint8_t*, unsigned, void*, long))dlsym(library, "vpx_codec_decode"), picture = (Image * (*)(Codec*, const void**))dlsym(library, "vpx_codec_get_frame");
    end = (int (*)(Codec*))dlsym(library, "vpx_codec_destroy");
    if (!vp8 || !begin || !decode || !picture || !end) return 0;
    table[3] = (uint64_t)(uintptr_t)own_begin, table[4] = (uint64_t)(uintptr_t)own_end, table[8] = (uint64_t)(uintptr_t)own_decode, table[9] = (uint64_t)(uintptr_t)own_picture;
    return 1;
}
