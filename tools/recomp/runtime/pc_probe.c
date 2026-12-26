// For work on the PC alone (pc_own.c): the game's memory read and its functions called while it runs, by a file of orders, ISO_PROBE. As the file is
// there it is read, taken away and done at the start of the game's next frame; what it says goes to the log. A line is worked through from left to
// right, with a stack: HEX puts a number there; "text" its address; name what was kept as that; @ @4 @1 what is at an address (8, 4, 1 bytes); + - *
// adds, takes away, multiplies; =name keeps it; !8 !4 !1 (value, address) and !f (a float is ~1.5) write; call:N calls a function (its N arguments, then its address; `floats`, before it: it gets the two numbers there as well); . says it;
// x:N says N words of memory as numbers and as floats; watch:N says for N frames what moves within so many metres of her; draws:N, what is drawn (pc_own.c); #... is a remark; each:N at the line's beginning does it in N frames, one after the other.
#include "pc_own.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { char name[16]; uint64_t is; } kept[64];
static struct { char line[480]; int more; } lines[64];
static int count;
static char texts[64][80];
static int text;
static float around;
static int watched;

static void does(const char* line) {
    uint64_t s[32] = {0};
    int n = 0;
    char out[1024] = "";
#define NEED(k) if (n < (k)) { printf("probe: too little for %s\n", w); return; }
    while (*line) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') break;
        char w[80];
        int k = 0;
        if (*line == '"') {
            for (line++; *line && *line != '"' && k < 79; line++) w[k++] = *line;
            if (*line) line++;
            w[k] = 0;
            char* const t = texts[text++ % 64];
            strcpy(t, w), s[n++ & 31] = (uint64_t)(uintptr_t)t;
            continue;
        }
        while (*line && *line != ' ' && *line != '\t' && k < 79) w[k++] = *line++;
        w[k] = 0;
        if (w[0] == '@') {
            NEED(1)
            if (s[n - 1] < 0x10000) { printf("probe: %s nothing there (%lx): %s\n", out, s[n - 1], w); return; }
            const void* const at = (const void*)(uintptr_t)s[n - 1];
            s[n - 1] = w[1] == '4' ? *(const uint32_t*)at : w[1] == '1' ? *(const uint8_t*)at : *(const uint64_t*)at;
        } else if (!strcmp(w, "+") || !strcmp(w, "-") || !strcmp(w, "*")) { NEED(2) n--; s[n - 1] = w[0] == '+' ? s[n - 1] + s[n] : w[0] == '-' ? s[n - 1] - s[n] : s[n - 1] * s[n]; }
        else if (w[0] == '=') {
            NEED(1)
            for (int i = 0; i < 64; i++) if (!kept[i].name[0] || !strncmp(kept[i].name, w + 1, 15)) { snprintf(kept[i].name, 16, "%.15s", w + 1), kept[i].is = s[n - 1]; break; }
        } else if (w[0] == '~') { const float f = (float)atof(w + 1); uint32_t b; memcpy(&b, &f, 4), s[n++ & 31] = b; }
        else if (w[0] == '!') {
            NEED(2)
            n -= 2;
            void* const at = (void*)(uintptr_t)s[n + 1];
            if (s[n + 1] < 0x10000) { printf("probe: %s nowhere to put it (%lx): %s\n", out, s[n + 1], w); return; }
            if (w[1] == '8') *(uint64_t*)at = s[n]; else if (w[1] == '1') *(uint8_t*)at = (uint8_t)s[n]; else *(uint32_t*)at = (uint32_t)s[n];
        } else if (!strcmp(w, "floats")) { NEED(2) n -= 2; float f[2]; memcpy(&f[0], &s[n], 4), memcpy(&f[1], &s[n + 1], 4), guest_floats(f[0], f[1]);
        } else if (!strncmp(w, "call:", 5)) {
            const int a = atoi(w + 5);
            NEED(a + 1)
            uint64_t with[8] = {0};
            for (int i = 0; i < a && i < 8; i++) with[i] = s[n - 1 - a + i];
            const uint64_t to = s[n - 1];
            n -= a + 1, s[n++] = guest_call_with(to, with);
        } else if (!strncmp(w, "watch:", 6)) { NEED(1) n--; const uint32_t b = (uint32_t)s[n]; memcpy(&around, &b, 4), watched = atoi(w + 6); }
        else if (!strncmp(w, "draws:", 6)) pc_draws(atoi(w + 6));
        else if (!strcmp(w, ".")) { NEED(1) snprintf(out + strlen(out), sizeof out - strlen(out), " %lx", s[--n]); }
        else if (!strncmp(w, "x:", 2)) {
            NEED(1)
            const uint64_t at = s[--n];
            if (at < 0x10000) { printf("probe: %s nothing there (%lx): %s\n", out, at, w); return; }
            printf("probe:%s %lx:\n", out, at), out[0] = 0;
            for (int i = 0; i < atoi(w + 2); i++) { const void* const p = (const void*)(uintptr_t)(at + 4 * (uint64_t)i); printf("%s%08x %-10.4g", i % 4 ? "  " : i ? "\n    " : "    ", *(const uint32_t*)p, (double)*(const float*)p); }
            printf("\n");
        } else {
            int found = 0;
            for (int i = 0; i < 64 && !found; i++) if (!strcmp(kept[i].name, w) && kept[i].name[0]) s[n++ & 31] = kept[i].is, found = 1;
            char* end;
            if (!found) { const uint64_t v = strtoull(w, &end, 16); if (*end) { printf("probe: what is %s?\n", w); return; } s[n++ & 31] = v; }
        }
        if (n > 30) { printf("probe: too much\n"); return; }
    }
    if (out[0]) printf("probe:%s\n", out);
}
void pc_probe_scene(const LiveFrame* f, const LiveLists* l) { // (watch:N, with a distance before it)
    if (watched <= 0) return;
    watched--;
    for (uint32_t i = 0; i < f->changed; i++) {
        const float* r = l->changed[i].rows, at[3] = {r[3], r[7], r[11]}, x = at[0] - f->body[0], y = at[1] - f->body[1], z = at[2] - f->body[2];
        if (x * x + y * y + z * z < around * around) printf("probe: %u %lx at %.3f %.3f %.3f hidden %x type %u\n", f->number, (unsigned long)l->changed[i].id, (double)at[0], (double)at[1], (double)at[2], l->changed[i].hidden, l->changed[i].type);
    }
}
void pc_probe(void) {
    static const char* path;
    static int asked;
    if (!asked) asked = 1, path = getenv("ISO_PROBE");
    if (!path) return;
    FILE* f = fopen(path, "r");
    if (f) {
        count = 0;
        while (count < 64 && fgets(lines[count].line, sizeof lines[0].line, f)) {
            char* const l = lines[count].line;
            l[strcspn(l, "\r\n")] = 0, lines[count].more = 1;
            if (!strncmp(l, "each:", 5)) { char* rest; lines[count].more = (int)strtol(l + 5, &rest, 10), memmove(l, rest, strlen(rest) + 1); }
            if (l[0]) count++;
        }
        fclose(f), remove(path);
    }
    for (int i = 0; i < count; i++) if (lines[i].more > 0) lines[i].more--, does(lines[i].line);
}
