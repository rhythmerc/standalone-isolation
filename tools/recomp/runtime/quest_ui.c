// The game's interface on a headset. The game asks OpenGL for its whole picture; ours comes from our own renderer (src/render), and
// what the game asks goes nowhere (quest_sdl.c), but for its interface: menus, films, subtitles, prompts. Those are the indexed draws
// onto the finished picture, the one it copies to its window at the end of a frame: some tens of small draws, each with one or two
// blocks of constants and up to a few textures; and before them all it draws into textures of 8 bits a color, which are the
// interface's alone: text with a shadow or a glow, and the screens inside the world. They are done here with the headset's OpenGL ES, into the surface the app gives
// (player_screen), which the headset shows as a layer of its own.
//
// All that is drawn comes from one thread, in order. State is only noted, and set for the draws that are done; the game's
// own shaders (it makes GLSL 4.6 at run time) are turned into ES 3.2 when they are first drawn with. ISO_UI=1 says what is done,
// ISO_UI_AT keeps pictures of it.
#include "quest_ui.h"
#include "wheel_alone.h"
#include "../../../src/scene/live.h"

#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <android/native_window.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SAY(...) dprintf(2, "interface: " __VA_ARGS__)
enum { NAMES = 1 << 20, UNITS = 16, ATTRIBUTES = 16, BLOCKS = 42, SHADER_MOST = 8192 }; // (BLOCKS: 14 for each kind of shader; longer shaders are the world's)
static int says;

// ---- What the game has said ----

typedef struct { uint32_t format; int32_t width, height, levels; GLuint real, target, stencil; void* packed; uint32_t of; uint8_t missed; } Texture; // target: a framebuffer onto it, once drawn into
typedef struct { uint8_t smallest, largest, wrap_s, wrap_t; } Sampler; // 1: linear; wrap 0 repeat, 1 clamp, 2 mirror
typedef struct { char* name; int32_t whole; float four[4]; uint8_t set; } Uniform; // set: 1 whole, 2 four
typedef struct { uint32_t shaders[4]; int count; Uniform* uniforms; int uniform_count; char* blocks[BLOCKS]; uint8_t block_at[BLOCKS]; int block_count; GLuint real; GLint over; int8_t made; } Program;
typedef struct { int32_t size; uint32_t type; uint8_t normal, whole, on; uint32_t buffer; uint64_t at; int32_t stride; } Attribute;

// By name; a page of each is made when a name in it is first used.
#define TABLE(T, table, get) \
    static T* table[NAMES >> 10]; \
    static T* get(uint32_t name) { \
        if (name >= NAMES) name = 0; \
        T** const page = &table[name >> 10]; \
        if (!*page && !(*page = calloc(1024, sizeof(T)))) abort(); \
        return &(*page)[name & 1023]; \
    }
TABLE(Texture, textures, texture_of)
TABLE(Sampler, samplers, sampler_of)
TABLE(Program, programs, program_of)
TABLE(char*, sources, source_of)
typedef struct { Attribute attributes[ATTRIBUTES]; uint32_t indices; } Vertices; // (a vertex array object: the game has a few)
TABLE(Vertices, arrays, vertices_of)

// The state, which each context has for itself (the game has three, each with a thread; one draws).
static __thread uint32_t unit, bound_texture[UNITS], bound_sampler[UNITS], program;
static __thread Attribute* attributes; // those of the vertex array that is bound
static __thread uint32_t vertex_array;
static __thread struct { uint32_t buffer; uint64_t at; } blocks[BLOCKS];
static __thread struct { uint8_t blend, scissor, stencil, cull; } on;
static __thread uint32_t blend[4] = {GL_ONE, GL_ZERO, GL_ONE, GL_ZERO}, blend_how[2] = {GL_FUNC_ADD, GL_FUNC_ADD};
static __thread uint32_t stencil_func[2][3] = {{GL_ALWAYS, 0, ~0u}, {GL_ALWAYS, 0, ~0u}}, stencil_op[2][3] = {{GL_KEEP, GL_KEEP, GL_KEEP}, {GL_KEEP, GL_KEEP, GL_KEEP}}, stencil_mask = ~0u;
static __thread uint8_t colour_mask[4] = {1, 1, 1, 1};
static __thread float viewport[4];
static __thread int32_t scissor[4], unpack_align = 4, unpack_row;
static __thread struct { uint32_t name, colour, depth; } drawn_to[8], read_from; // the framebuffers the game changes the pictures of
static __thread uint32_t draw_buffer;
static __thread uint32_t final_picture; // the texture copied to the window at the end of the last frame

// ---- The headset's OpenGL ES ----

static ANativeWindow* window; // from the app, before the game starts
static EGLDisplay display;
static EGLSurface surface;
static int state; // 0 not tried, 1 there, -1 not to be had
enum { PICTURE = 1080 }; // rows of the game's window. A surface with more has the same strip over and under it (viewer.cpp): what is shown at her hands
static int strip;
static int width, height, draws, last_draws, begun, into; // into: draws into textures
static unsigned shown; // frames with something on them
static GLuint block_buffer[BLOCKS];
static GLint block_most;

__attribute__((visibility("default"))) void player_screen(ANativeWindow* w) { window = w; }
// Frames of the interface shown until now; `now`: whether the last frame had any.
__attribute__((visibility("default"))) unsigned player_screen_shown(int* now) {
    if (now) *now = __atomic_load_n(&last_draws, __ATOMIC_RELAXED) > 0;
    return __atomic_load_n(&shown, __ATOMIC_RELAXED);
}

static int ready(void) {
    if (state) return state > 0;
    state = -1;
    if (!window) return 0;
    says = getenv("ISO_UI") != NULL;
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLConfig config;
    EGLint n = 0;
    const EGLint wants[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_STENCIL_SIZE, 8, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    if (!eglInitialize(display, NULL, NULL) || !eglChooseConfig(display, wants, &config, 1, &n) || n < 1) { SAY("no OpenGL ES (%#x)\n", eglGetError()); return 0; }
    const EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    surface = eglCreateWindowSurface(display, config, window, NULL);
    if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, context)) { SAY("no surface to draw on (%#x)\n", eglGetError()); return 0; }
    eglSwapInterval(display, 0); // the game has its own pace
    eglQuerySurface(display, surface, EGL_WIDTH, &width), eglQuerySurface(display, surface, EGL_HEIGHT, &height);
    strip = height > PICTURE ? (height - PICTURE) / 2 : 0;
    glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &block_most);
    glGenBuffers(BLOCKS, block_buffer);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glDisable(GL_DEPTH_TEST);
    SAY("%s, %dx%d, blocks of %d\n", (const char*)glGetString(GL_VERSION), width, height, block_most);
    state = 1;
    return 1;
}

// ---- Textures ----

static Texture* bound(uint32_t target) { return target == GL_TEXTURE_2D ? texture_of(bound_texture[unit]) : NULL; }

// BC1, BC2 and BC3, which the headset's OpenGL ES does not read: to RGBA.
static void unpack_block(const uint8_t* b, uint32_t format, uint8_t out[16][4]) {
    const uint8_t* const c = format == 0x83F0 || format == 0x83F1 ? b : b + 8;
    const uint32_t a = c[0] | c[1] << 8, z = c[2] | c[3] << 8;
    int p[4][4];
    for (int i = 0; i < 2; i++) {
        const uint32_t v = i ? z : a;
        const int r = v >> 11, g = v >> 5 & 63, bl = v & 31;
        p[i][0] = r << 3 | r >> 2, p[i][1] = g << 2 | g >> 4, p[i][2] = bl << 3 | bl >> 2, p[i][3] = 255;
    }
    const int four = a > z || c != b;
    for (int k = 0; k < 4; k++) {
        p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
        p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0;
    }
    if (!four) p[2][3] = 255; else p[2][3] = p[3][3] = 255;
    const uint32_t which = (uint32_t)c[4] | (uint32_t)c[5] << 8 | (uint32_t)c[6] << 16 | (uint32_t)c[7] << 24;
    for (int i = 0; i < 16; i++) for (int k = 0; k < 4; k++) out[i][k] = (uint8_t)p[which >> 2 * i & 3][k];
    if (c == b) return;
    if (format == 0x83F2) { for (int i = 0; i < 16; i++) out[i][3] = (uint8_t)((b[i / 2] >> 4 * (i & 1) & 15) * 17); return; }
    int e[8] = {b[0], b[1]};
    for (int i = 2; i < 8; i++) e[i] = e[0] > e[1] ? ((8 - i) * e[0] + (i - 1) * e[1]) / 7 : i < 6 ? ((6 - i) * e[0] + (i - 1) * e[1]) / 5 : i == 6 ? 0 : 255;
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << 8 * i;
    for (int i = 0; i < 16; i++) out[i][3] = (uint8_t)e[bits >> 3 * i & 7];
}

static size_t packed_size(const Texture* t) { return (size_t)((t->width + 3) / 4) * (size_t)((t->height + 3) / 4) * (t->format == 0x83F0 || t->format == 0x83F1 ? 8 : 16); }
static int is_packed(uint32_t format) { return format >= 0x83F0 && format <= 0x83F3; }

// Where the bytes a call points at are: in a buffer, if one is bound for it.
static const uint8_t* pixels(const void* from, size_t size) {
    const uint32_t buffer = gl_bound(0x88EC);
    return buffer ? (const uint8_t*)gl_memory(buffer, (size_t)(uintptr_t)from + size) + (uintptr_t)from : from;
}

static GLuint onto; // the framebuffer that is bound (0: the surface)
static void drop(Texture* t) {
    if (t->real && state > 0) glDeleteTextures(1, &t->real);
    if (t->target && state > 0) glDeleteFramebuffers(1, &t->target), glDeleteRenderbuffers(1, &t->stencil), onto = ~0u;
    free(t->packed); memset(t, 0, sizeof *t);
}

static void tex_storage(uint32_t target, int32_t levels, uint32_t format, int32_t w, int32_t h) {
    Texture* const t = bound(target);
    if (!t) return;
    drop(t);
    t->format = format, t->width = w, t->height = h, t->levels = levels;
}
static void allocate(Texture* t) {
    const GLenum as = t->format == 0x8229 || t->format == GL_RED ? GL_R8 : t->format == 0x822B ? GL_RG8 : GL_RGBA8; // (what the shaders see is as stored: no sRGB)
    glGenTextures(1, &t->real);
    glBindTexture(GL_TEXTURE_2D, t->real);
    glTexStorage2D(GL_TEXTURE_2D, 1, as, t->width, t->height);
}
static void tex_sub(uint32_t target, int32_t level, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type, const void* from) {
    Texture* const t = bound(target);
    if (!t || level || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > t->width || y + h > t->height) return;
    const int each = format == GL_RED ? 1 : format == GL_RG ? 2 : 4;
    if ((type != GL_UNSIGNED_BYTE && type != 0x8367) || (format != GL_RED && format != GL_RG && format != GL_RGBA && format != 0x80E1)) return; // (floats and halves: the world's)
    if ((t->format != 0x8229) != (each != 1) || (t->format == 0x822B) != (each == 2)) return;
    if ((!from && !gl_bound(0x88EC)) || !ready()) return;
    const int row = unpack_row ? unpack_row : w, stride = (row * each + unpack_align - 1) / unpack_align * unpack_align;
    const uint8_t* const at = pixels(from, (size_t)stride * (size_t)h);
    if (!t->real) allocate(t); else glBindTexture(GL_TEXTURE_2D, t->real);
    uint8_t* turned = NULL;
    if (format == 0x80E1 || stride != w * each) {
        if (!(turned = malloc((size_t)w * (size_t)h * (size_t)each))) return;
        for (int j = 0; j < h; j++) {
            uint8_t* const to = turned + (size_t)j * (size_t)w * (size_t)each;
            memcpy(to, at + (size_t)j * (size_t)stride, (size_t)w * (size_t)each);
            if (format == 0x80E1) for (int i = 0; i < w; i++) { const uint8_t b = to[4 * i]; to[4 * i] = to[4 * i + 2], to[4 * i + 2] = b; }
        }
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, format == 0x80E1 ? GL_RGBA : format, GL_UNSIGNED_BYTE, turned ? turned : at);
    free(turned);
}
static void tex_image(uint32_t target, int32_t level, int32_t inside, int32_t w, int32_t h, int32_t border, uint32_t format, uint32_t type, const void* from) {
    (void)border;
    if (level) return;
    tex_storage(target, 1, (uint32_t)inside, w, h);
    tex_sub(target, 0, 0, 0, w, h, format, type, from);
}
static void tex_packed_sub(uint32_t target, int32_t level, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, int32_t size, const void* from) {
    Texture* const t = bound(target);
    if (!t || level || t->levels != 1 || !window || !is_packed(t->format)) return; // (those with smaller levels are the world's)
    if (!t->packed && !(t->packed = calloc(1, packed_size(t)))) return;
    const size_t each = format == 0x83F0 || format == 0x83F1 ? 8 : 16, across = (size_t)(w + 3) / 4, whole = (size_t)(t->width + 3) / 4;
    if (x < 0 || y < 0 || x + w > ((t->width + 3) & ~3) || y + h > ((t->height + 3) & ~3)) return;
    const uint8_t* const at = pixels(from, (size_t)size);
    for (size_t j = 0; j < (size_t)(h + 3) / 4 && (j + 1) * across * each <= (size_t)size; j++) memcpy((uint8_t*)t->packed + (((size_t)y / 4 + j) * whole + (size_t)x / 4) * each, at + j * across * each, across * each);
    if (t->real && state > 0) glDeleteTextures(1, &t->real), t->real = 0;
}
static GLuint real_texture(uint32_t name) {
    Texture* t = texture_of(name);
    if (t->of) t = texture_of(t->of);
    if (!t->real && t->packed) {
        uint8_t* const rgba = malloc((size_t)t->width * (size_t)t->height * 4);
        const size_t each = packed_size(t) / ((size_t)((t->width + 3) / 4) * (size_t)((t->height + 3) / 4)), whole = (size_t)(t->width + 3) / 4;
        for (int y = 0; rgba && y < t->height; y += 4) for (int x = 0; x < t->width; x += 4) {
            uint8_t b[16][4];
            unpack_block((const uint8_t*)t->packed + ((size_t)y / 4 * whole + (size_t)x / 4) * each, t->format, b);
            for (int j = 0; j < 4 && y + j < t->height; j++) for (int i = 0; i < 4 && x + i < t->width; i++) memcpy(rgba + ((size_t)(y + j) * (size_t)t->width + (size_t)(x + i)) * 4, b[j * 4 + i], 4);
        }
        allocate(t);
        if (rgba) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, t->width, t->height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
    }
    if (!t->real && !t->missed) t->missed = 1, SAY("texture %u is not here: format %#x, %dx%d, %d levels\n", name, t->format, t->width, t->height, t->levels);
    return t->real;
}
static void texture_view(uint32_t name, uint32_t target, uint32_t of, uint32_t format, uint32_t level, uint32_t levels, uint32_t layer, uint32_t layers) {
    (void)target, (void)format, (void)level, (void)levels, (void)layer, (void)layers;
    Texture* const t = texture_of(name);
    const uint32_t first = texture_of(of)->of;
    drop(t);
    t->of = first ? first : of;
}
static void delete_textures(int32_t n, const uint32_t* names) { for (int i = 0; i < n; i++) drop(texture_of(names[i])); }
static void active_texture(uint32_t which) { unit = (which - GL_TEXTURE0) % 192; if (unit >= UNITS) unit = UNITS - 1; }
static void bind_texture(uint32_t target, uint32_t name) { if (target == GL_TEXTURE_2D) bound_texture[unit] = name; }
static void bind_sampler(uint32_t at, uint32_t name) { if (at < UNITS) bound_sampler[at] = name; }
static void sampler_whole(uint32_t name, uint32_t what, int32_t v) {
    Sampler* const s = sampler_of(name);
    const uint8_t wrap = v == GL_REPEAT ? 0 : v == GL_MIRRORED_REPEAT ? 2 : 1;
    if (what == GL_TEXTURE_MIN_FILTER) s->smallest = (v & 1) != 0;
    if (what == GL_TEXTURE_MAG_FILTER) s->largest = v == GL_LINEAR;
    if (what == GL_TEXTURE_WRAP_S) s->wrap_s = wrap;
    if (what == GL_TEXTURE_WRAP_T) s->wrap_t = wrap;
}
static void pixel_store(uint32_t what, int32_t v) { if (what == GL_UNPACK_ALIGNMENT) unpack_align = v; if (what == GL_UNPACK_ROW_LENGTH) unpack_row = v; }

// ---- Programs ----

static void shader_source(uint32_t name, int32_t count, const char* const* text, const int32_t* length) {
    char** const to = source_of(name);
    size_t size = 0;
    for (int i = 0; i < count; i++) size += length && length[i] >= 0 ? (size_t)length[i] : strlen(text[i]);
    free(*to), *to = NULL;
    if (!window || size > SHADER_MOST || !(*to = calloc(1, size + 1))) return;
    char* at = *to;
    for (int i = 0; i < count; i++) { const size_t n = length && length[i] >= 0 ? (size_t)length[i] : strlen(text[i]); memcpy(at, text[i], n), at += n; }
}
static void attach_shader(uint32_t name, uint32_t shader) { Program* const p = program_of(name); if (p->count < 4) p->shaders[p->count++] = shader; }
static void use_program(uint32_t name) { program = name; }
static int32_t uniform_at(uint32_t name, const char* what) {
    Program* const p = program_of(name);
    for (int i = 0; i < p->uniform_count; i++) if (!strcmp(p->uniforms[i].name, what)) return i;
    Uniform* const more = realloc(p->uniforms, (size_t)(p->uniform_count + 1) * sizeof(Uniform));
    if (!more) return -1;
    p->uniforms = more;
    more[p->uniform_count] = (Uniform){.name = strdup(what)};
    return p->uniform_count++;
}
static uint32_t block_index(uint32_t name, const char* what) {
    Program* const p = program_of(name);
    for (int i = 0; i < p->block_count; i++) if (!strcmp(p->blocks[i], what)) return (uint32_t)i;
    if (p->block_count >= BLOCKS) return 0;
    p->blocks[p->block_count] = strdup(what);
    return (uint32_t)p->block_count++;
}
static void block_binding(uint32_t name, uint32_t block, uint32_t at) { if (block < BLOCKS) program_of(name)->block_at[block] = (uint8_t)(at % BLOCKS); }
static Uniform* uniform(int32_t at) { Program* const p = program_of(program); return at >= 0 && at < p->uniform_count ? &p->uniforms[at] : NULL; }
static void uniform_whole(int32_t at, int32_t v) { Uniform* const u = uniform(at); if (u) u->whole = v, u->set = 1; }
static void uniform_four(int32_t at, int32_t count, const float* v) { Uniform* const u = uniform(at); if (u && count > 0) memcpy(u->four, v, sizeof u->four), u->set = 2; }

// The game's GLSL 4.6 as ES 3.2: another first line, precisions, and the count of instances (a global made from what changes).
static GLuint compile(const char* source) {
    const int vertex = strstr(source, "vs_5_0") != NULL;
    const char* const rest = strchr(source, '\n');
    char* const text = calloc(1, strlen(source) + 1024);
    if (!rest || !text) { free(text); return 0; }
    strcpy(text, "#version 320 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n");
    static const char instance[] = " = uvec4(gl_InstanceID);";
    const char* const at = strstr(rest, instance);
    if (at) {
        const char* line = at;
        while (line > rest && line[-1] != '\n') line--;
        const char* const name = strstr(line, "uvec4 ") + 6;
        strncat(text, rest, (size_t)(line - rest));
        sprintf(text + strlen(text), "#define %.*s uvec4(gl_InstanceID)\n", (int)(at - name), name);
        strcat(text, at + sizeof instance - 1);
    } else strcat(text, rest);
    // (A picture drawn into a texture has its top in the first row, as those that are uploaded: for ES it is turned over.)
    char* const start = vertex ? strstr(text, "void main()") : NULL;
    if (start) memcpy(start, "void Main()", 11), strcat(text, "\nuniform float iso_over;\nvoid main() { Main(); gl_Position.y *= iso_over; }\n");
    for (char* m = text; (m = strstr(m, "-1 * ")); m++) memcpy(m, "-1.* ", 5); // (ES makes no float of a whole number by itself)
    const GLuint s = glCreateShader(vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const char* const whole = text;
    glShaderSource(s, 1, &whole, NULL), glCompileShader(s);
    GLint good = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) { char log[800] = ""; glGetShaderInfoLog(s, sizeof log, NULL, log); SAY("a shader is not to be had: %s\n", log); if (says) dprintf(2, "%s\n", text); }
    free(text);
    return s;
}
static int use(uint32_t name, int inside) {
    Program* const p = program_of(name);
    if (!p->made) {
        p->made = -1, p->real = glCreateProgram();
        for (int i = 0; i < p->count; i++) {
            const char* const source = *source_of(p->shaders[i]);
            if (!source) { SAY("program %u has a shader that is too long\n", name); return 0; }
            const GLuint s = compile(source);
            glAttachShader(p->real, s), glDeleteShader(s);
        }
        glLinkProgram(p->real);
        GLint good = 0;
        glGetProgramiv(p->real, GL_LINK_STATUS, &good);
        if (!good) { char log[800] = ""; glGetProgramInfoLog(p->real, sizeof log, NULL, log); SAY("program %u is not to be had: %s\n", name, log); return 0; }
        for (int i = 0; i < p->block_count; i++) {
            const GLuint b = glGetUniformBlockIndex(p->real, p->blocks[i]);
            if (b != GL_INVALID_INDEX) glUniformBlockBinding(p->real, b, p->block_at[i]);
        }
        p->over = glGetUniformLocation(p->real, "iso_over");
        p->made = 1;
    }
    if (p->made < 0) return 0;
    glUseProgram(p->real);
    glUniform1f(p->over, inside ? -1 : 1), glFrontFace(inside ? GL_CW : GL_CCW);
    for (int i = 0; i < p->uniform_count; i++) {
        const Uniform* const u = &p->uniforms[i];
        const GLint at = u->set ? glGetUniformLocation(p->real, u->name) : -1;
        if (at >= 0) { if (u->set == 1) glUniform1i(at, u->whole); else glUniform4fv(at, 1, u->four); }
    }
    return 1;
}

// ---- The rest of the state ----

static void able(uint32_t what, uint8_t is) {
    if (what == GL_BLEND) on.blend = is;
    if (what == GL_SCISSOR_TEST) on.scissor = is;
    if (what == GL_STENCIL_TEST) on.stencil = is;
}
static void enable(uint32_t what) { able(what, 1); }
static void disable(uint32_t what) { able(what, 0); }
static void enable_i(uint32_t what, uint32_t i) { if (!i) able(what, 1); }
static void disable_i(uint32_t what, uint32_t i) { if (!i) able(what, 0); }
static void blend_func(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { blend[0] = a, blend[1] = b, blend[2] = c, blend[3] = d; }
static void blend_func_i(uint32_t i, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { if (!i) blend_func(a, b, c, d); }
static void blend_equation(uint32_t a, uint32_t b) { blend_how[0] = a, blend_how[1] = b; }
static void blend_equation_i(uint32_t i, uint32_t a, uint32_t b) { if (!i) blend_equation(a, b); }
static void sides(uint32_t face, uint32_t of[2][3], uint32_t a, uint32_t b, uint32_t c) { for (int i = 0; i < 2; i++) if (face == GL_FRONT_AND_BACK || face == (i ? GL_BACK : GL_FRONT)) of[i][0] = a, of[i][1] = b, of[i][2] = c; }
static void stencil_func_side(uint32_t face, uint32_t how, int32_t ref, uint32_t mask) { sides(face, stencil_func, how, (uint32_t)ref, mask); }
static void stencil_op_side(uint32_t face, uint32_t a, uint32_t b, uint32_t c) { sides(face, stencil_op, a, b, c); }
static void stencil_mask_all(uint32_t mask) { stencil_mask = mask; }
static void colour_mask_all(uint8_t r, uint8_t g, uint8_t b, uint8_t a) { colour_mask[0] = r, colour_mask[1] = g, colour_mask[2] = b, colour_mask[3] = a; }
static void colour_mask_i(uint32_t i, uint8_t r, uint8_t g, uint8_t b, uint8_t a) { if (!i) colour_mask_all(r, g, b, a); }
static void viewport_all(uint32_t first, int32_t count, const float* v) { if (!first && count > 0) memcpy(viewport, v, sizeof viewport); }
static void scissor_all(int32_t x, int32_t y, int32_t w, int32_t h) { scissor[0] = x, scissor[1] = y, scissor[2] = w, scissor[3] = h; }

static Attribute* attribute_of(uint32_t i) {
    if (!attributes) attributes = vertices_of(vertex_array)->attributes;
    return &attributes[i];
}
static void attribute(uint32_t i, int32_t size, uint32_t type, uint8_t normal, uint8_t whole, int32_t stride, uint64_t at) {
    if (i >= ATTRIBUTES) return;
    Attribute* const a = attribute_of(i);
    a->size = size, a->type = type, a->normal = normal, a->whole = whole, a->stride = stride, a->at = at, a->buffer = gl_bound(GL_ARRAY_BUFFER);
}
static void attribute_real(uint32_t i, int32_t size, uint32_t type, uint8_t normal, int32_t stride, const void* at) { attribute(i, size, type, normal, 0, stride, (uintptr_t)at); }
static void attribute_whole(uint32_t i, int32_t size, uint32_t type, int32_t stride, const void* at) { attribute(i, size, type, 0, 1, stride, (uintptr_t)at); }
static void bind_vertex_array(uint32_t name) {
    vertices_of(vertex_array)->indices = gl_bound(GL_ELEMENT_ARRAY_BUFFER);
    vertex_array = name;
    attributes = vertices_of(name)->attributes;
    gl_bind(GL_ELEMENT_ARRAY_BUFFER, vertices_of(name)->indices);
}
static void attribute_on(uint32_t i) { if (i < ATTRIBUTES) attribute_of(i)->on = 1; }
static void attribute_off(uint32_t i) { if (i < ATTRIBUTES) attribute_of(i)->on = 0; }
static void vertex_buffer(uint32_t i, uint32_t buffer, intptr_t at, int32_t stride) { if (i < ATTRIBUTES) attribute_of(i)->buffer = buffer, attribute_of(i)->at = (uint64_t)at, attribute_of(i)->stride = stride; }

static void framebuffer(uint32_t target, uint32_t name) {
    if (target == GL_READ_FRAMEBUFFER || target == GL_FRAMEBUFFER) read_from.name = name;
    if (target == GL_READ_FRAMEBUFFER) return;
    draw_buffer = name;
}
static uint32_t slot(uint32_t name) { return name % 8; }
static void framebuffer_texture(uint32_t target, uint32_t at, uint32_t texture, int32_t level) {
    (void)level;
    if (target == GL_READ_FRAMEBUFFER) { if (at == GL_COLOR_ATTACHMENT0) read_from.colour = texture; return; }
    if (at == GL_COLOR_ATTACHMENT0) drawn_to[slot(draw_buffer)].colour = texture;
    else if (at == GL_DEPTH_STENCIL_ATTACHMENT || at == GL_STENCIL_ATTACHMENT) drawn_to[slot(draw_buffer)].depth = texture;
}
// ---- Films on the world's monitors ----

// A film that a monitor shows is drawn as the interface is, but into a texture of the world's kind: scene.c says which those are.
// Each new picture goes to the app, which shows it on that monitor.
enum { FILMS = 16 };
typedef struct { LiveFilm is; Texture* on; GLuint read; GLsync done; uint8_t* last; int32_t width, height; uint8_t drawn; } Film;
static Film films[FILMS];
static LiveFilm films_in[FILMS];
static int films_wanted, films_changed;
static pthread_mutex_t films_lock = PTHREAD_MUTEX_INITIALIZER;
static void (*film_shown)(const LiveFilm*, int, int, const uint8_t*);

__attribute__((visibility("default"))) void player_films_in(const LiveFilm* in, int n) {
    pthread_mutex_lock(&films_lock);
    if (n > FILMS) n = FILMS;
    if (n != films_wanted || memcmp(films_in, in, (size_t)n * sizeof *in)) memcpy(films_in, in, (size_t)n * sizeof *in), films_wanted = n, films_changed = 1;
    pthread_mutex_unlock(&films_lock);
}
// `to`: called with each new picture, four bytes a pixel from the top (none: the film is over), on the thread that draws.
__attribute__((visibility("default"))) void player_films(void (*to)(const LiveFilm*, int, int, const uint8_t*)) { film_shown = to; }
// A monitor's picture that the game does not draw (muthr.c), to the same place.
__attribute__((visibility("default"))) void player_film(const LiveFilm* is, int width, int height, const uint8_t* rgba) { if (film_shown) film_shown(is, width, height, rgba); }

static Texture* whole_texture(uint32_t name) { Texture* const t = texture_of(name); return t->of ? texture_of(t->of) : t; }
static Film* film_on(const Texture* t) { for (int i = 0; i < FILMS; i++) if (films[i].on == t) return &films[i]; return NULL; }
static void follow_films(void) {
    pthread_mutex_lock(&films_lock);
    if (films_changed) {
        films_changed = 0;
        for (int i = 0; i < FILMS; i++) if (films[i].on) {
            int k = 0;
            while (k < films_wanted && memcmp(&films_in[k], &films[i].is, sizeof(LiveFilm))) k++;
            if (k < films_wanted) continue;
            if (film_shown) film_shown(&films[i].is, 0, 0, NULL);
            if (says) SAY("the film on texture %u of %u is over\n", films[i].is.index, films[i].is.source);
            if (films[i].done) glDeleteSync(films[i].done);
            if (films[i].read) glDeleteBuffers(1, &films[i].read);
            free(films[i].last), memset(&films[i], 0, sizeof films[i]);
        }
        for (int k = 0; k < films_wanted; k++) {
            int i = 0, free_one = -1;
            for (; i < FILMS; i++) { if (films[i].on && !memcmp(&films_in[k], &films[i].is, sizeof(LiveFilm))) break; if (!films[i].on && free_one < 0) free_one = i; }
            if (i < FILMS || free_one < 0) continue;
            films[free_one].is = films_in[k], films[free_one].on = whole_texture(films_in[k].texture);
            if (says) SAY("a film on texture %u of %u, drawn into %u\n", films_in[k].index, films_in[k].source, films_in[k].texture);
        }
    }
    pthread_mutex_unlock(&films_lock);
    for (int i = 0; i < FILMS; i++) {
        Film* const f = &films[i];
        if (!f->on) continue;
        if (f->done) { // (what was asked for a frame ago or more)
            const GLenum is = glClientWaitSync(f->done, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
            if (is != GL_ALREADY_SIGNALED && is != GL_CONDITION_SATISFIED) continue;
            glDeleteSync(f->done), f->done = NULL;
            const size_t bytes = (size_t)f->width * (size_t)f->height * 4;
            glBindBuffer(GL_PIXEL_PACK_BUFFER, f->read);
            const uint8_t* const p = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, (GLsizeiptr)bytes, GL_MAP_READ_BIT);
            if (p && f->last && memcmp(f->last, p, bytes)) { memcpy(f->last, p, bytes); if (film_shown) film_shown(&f->is, f->width, f->height, p); }
            if (p) glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }
        if (!f->drawn || !f->on->target) continue;
        f->drawn = 0;
        if (!f->read || f->width != f->on->width || f->height != f->on->height) {
            f->width = f->on->width, f->height = f->on->height;
            free(f->last), f->last = calloc((size_t)f->width * (size_t)f->height, 4);
            if (!f->read) glGenBuffers(1, &f->read);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, f->read);
            glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)f->width * f->height * 4, NULL, GL_STREAM_READ);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, onto = f->on->target);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, f->read);
        glReadPixels(0, 0, f->width, f->height, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        f->done = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    }
}

// ---- Drawing ----

static int telling; // this frame's draws are said and its pictures kept (keep_picture)
static uint32_t drawn_into[64]; // the textures it drew into
static int drawn_into_count;

static void begin(void) {
    if (begun) return;
    begun = 1;
    if (onto) glBindFramebuffer(GL_FRAMEBUFFER, onto = 0);
    glDisable(GL_SCISSOR_TEST), glColorMask(1, 1, 1, 1), glStencilMask(~0u);
    glClearColor(0, 0, 0, 0), glClearStencil(0), glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}
// What a draw goes to: the surface (0), a texture of the interface's, or neither (below 0: the world's).
static int aim(void) {
    const uint32_t name = drawn_to[slot(draw_buffer)].colour;
    if (!final_picture || !draw_buffer || !name) return -1;
    GLuint to = 0;
    Texture* t = NULL;
    Film* film = NULL;
    if (name != final_picture) {
        t = texture_of(name);
        if (t->of) t = texture_of(t->of);
        film = film_on(t);
        if ((t->format != GL_RGBA8 && (!film || t->format != 0x8C43)) || t->levels != 1) {
            if (says) { // (each kind once)
                static uint32_t told[64][4];
                int i = 0;
                while (i < 64 && told[i][0] && (told[i][0] != t->format || told[i][1] != (uint32_t)t->width || told[i][2] != (uint32_t)t->height || told[i][3] != (uint32_t)t->levels)) i++;
                if (i < 64 && !told[i][0]) told[i][0] = t->format, told[i][1] = (uint32_t)t->width, told[i][2] = (uint32_t)t->height, told[i][3] = (uint32_t)t->levels, SAY("left alone: draws into texture %u, %#x %dx%d, %d levels, by program %u\n", name, t->format, t->width, t->height, t->levels, program);
            }
            return -1;
        }
    }
    if (!ready()) return -1;
    if (t && !t->target) {
        if (says) SAY("texture %u, %dx%d, is drawn into\n", name, t->width, t->height);
        if (!t->real) allocate(t);
        glGenFramebuffers(1, &t->target), glBindFramebuffer(GL_FRAMEBUFFER, t->target);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->real, 0);
        glGenRenderbuffers(1, &t->stencil), glBindRenderbuffer(GL_RENDERBUFFER, t->stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, t->width, t->height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t->stencil);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) SAY("texture %u (%dx%d) cannot be drawn into\n", name, t->width, t->height);
        onto = t->target;
        glDisable(GL_SCISSOR_TEST), glColorMask(1, 1, 1, 1), glStencilMask(~0u);
        glClearColor(0, 0, 0, 0), glClearStencil(0), glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }
    if (t) to = t->target;
    if (film) film->drawn = 1;
    if (to != onto) glBindFramebuffer(GL_FRAMEBUFFER, onto = to);
    if (!to) begin();
    return to != 0;
}
static void switched(GLenum what, int is) { if (is) glEnable(what); else glDisable(what); }

// Whether a draw shows a texture the interface drew into. Those without indices onto the finished picture are else the world's.
static int shows_ours(void) {
    const Program* const p = program_of(program);
    for (int i = 0; i < p->uniform_count; i++) if (p->uniforms[i].set == 1 && p->uniforms[i].whole >= 0 && p->uniforms[i].whole < UNITS && bound_texture[p->uniforms[i].whole]) {
        const Texture* t = texture_of(bound_texture[p->uniforms[i].whole]);
        if (t->of) t = texture_of(t->of);
        if (t->target) return 1;
    }
    return 0;
}

// What of the interface is shown at her hand, the prompt with its button: drawn into the strips instead of where the game has it, by its own means, so that it
// fades as ever. Known by where it is drawn and how large it is there. Its texture only has the same rows: the game has these from a pool, and gives a wider one when
// those of its size are taken. (Her health was the other; its bar is never drawn now: carried.c, health_hidden.)
typedef struct { int wide, high, left, top, to; } AtHand; // left, top: in the game's window; to: where in the strip
static const AtHand at_hand_is = {736, 64, 658, 642, 0};
// Whether it covers their corner is asked of each draw anew: the game has its small textures from a pool, so one that held the prompt holds
// something else in the next frame. All that is drawn from one is a square of 1, placed by two rows of the shader's constants: the third and
// fourth of the six that the first vertex's second attribute counts.
static int covers(const Program* p, const AtHand* a) {
    const Attribute* const which = attribute_of(1);
    for (int i = 0; i < p->block_count; i++) if (!strcmp(p->blocks[i], "cb_vs0") && blocks[p->block_at[i]].buffer) {
        const uint32_t six = which->on && which->buffer ? *((const uint8_t*)gl_memory(which->buffer, which->at + 4) + which->at) : 0;
        const uint64_t at = blocks[p->block_at[i]].at + (six * 6 + 2) * 16;
        const float* const row = (const float*)(const void*)((const uint8_t*)gl_memory(blocks[p->block_at[i]].buffer, at + 32) + at);
        const float x = (row[3] + 1) / 2 * viewport[2] + viewport[0], y = (1 - row[7]) / 2 * viewport[3] + viewport[1], wide = row[0] / 2 * viewport[2], high = -row[5] / 2 * viewport[3];
        static float last[2];
        static int times;
        if ((last[0] != x || last[1] != y) && times++ < 40) last[0] = x, last[1] = y, SAY("%dx%d drawn at %.1f %.1f, %.1f x %.1f\n", a->wide, a->high, (double)x, (double)y, (double)wide, (double)high);
        return x > (float)a->left - 6 && x < (float)a->left + 6 && y > (float)a->top - 6 && y < (float)a->top + 6 && wide > 0.85f * (float)a->wide && wide < (float)a->wide + 2 && high > 0.7f * (float)a->high && high < (float)a->high + 2;
    }
    return 0;
}
static const AtHand* at_hand(void) {
    const Program* const p = program_of(program);
    if (strip) for (int i = 0; i < p->uniform_count; i++) if (p->uniforms[i].set == 1 && p->uniforms[i].whole >= 0 && p->uniforms[i].whole < UNITS && bound_texture[p->uniforms[i].whole]) {
        const Texture* t = texture_of(bound_texture[p->uniforms[i].whole]);
        if (t->of) t = texture_of(t->of);
        if (t->target && t->width >= at_hand_is.wide && t->height == at_hand_is.high && covers(p, &at_hand_is)) return &at_hand_is;
    }
    return NULL;
}

// The game's wheel at a hand: wheel_alone.h. Its own picture is the one that is drawn into first with all of the wheel in it, nearly as large as the finished one.
static WheelAlone wheel;
static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
__attribute__((visibility("default"))) void player_wheel(int up) { wheel_up(&wheel, up, now_ms()); }
__attribute__((visibility("default"))) int player_wheel_seen(void) { return wheel_seen(&wheel); }
static int beside_wheel(void) {
    if (wheel_lets(&wheel, 0, now_ms())) return 0;
    const Program* const p = program_of(program);
    for (int i = 0; i < p->uniform_count; i++) if (p->uniforms[i].set == 1 && p->uniforms[i].whole >= 0 && p->uniforms[i].whole < UNITS && bound_texture[p->uniforms[i].whole]) {
        const Texture* t = texture_of(bound_texture[p->uniforms[i].whole]);
        if (t->of) t = texture_of(t->of);
        if (t->target && t->width * 10 > width * 9 && t->height * 10 > (height - 2 * strip) * 7 && t->height < height - 2 * strip) return !wheel_lets(&wheel, 1, 0);
    }
    return 1;
}

static void draw(uint32_t mode, int32_t count, uint32_t type, const void* indices, int32_t instances, int32_t base) {
    if (count <= 0 || (type && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT)) return; // (type 0: without indices, from vertex `base`)
    if (!type && drawn_to[slot(draw_buffer)].colour == final_picture && !shows_ours()) return;
    const int inside = aim();
    if (inside < 0 || (!inside && beside_wheel()) || !use(program, inside)) return;
    const size_t each = type == GL_UNSIGNED_SHORT ? 2 : 4;
    const uint8_t* const list = !type ? NULL : (const uint8_t*)gl_memory(gl_bound(GL_ELEMENT_ARRAY_BUFFER), (size_t)(uintptr_t)indices + (size_t)count * each) + (uintptr_t)indices;
    uint32_t most = type ? 0 : (uint32_t)count - 1;
    for (int i = 0; type && i < count; i++) { const uint32_t v = each == 2 ? ((const uint16_t*)(const void*)list)[i] : ((const uint32_t*)(const void*)list)[i]; if (v > most) most = v; }
    for (GLuint i = 0; i < ATTRIBUTES; i++) { // (from the game's memory: the driver takes what a draw needs)
        const Attribute* const a = attribute_of(i);
        if (!a->on || !a->buffer) { glDisableVertexAttribArray(i); continue; }
        const uint64_t first = a->at + (uint64_t)((int64_t)a->stride * base);
        const void* const at = (const uint8_t*)gl_memory(a->buffer, first + (uint64_t)a->stride * most + 16) + first;
        if (a->whole) glVertexAttribIPointer(i, a->size, a->type, a->stride, at); else glVertexAttribPointer(i, a->size, a->type, a->normal, a->stride, at);
        glEnableVertexAttribArray(i);
    }
    const Program* const p = program_of(program);
    for (int i = 0; i < p->block_count; i++) {
        const uint32_t b = p->block_at[i];
        glBindBuffer(GL_UNIFORM_BUFFER, block_buffer[b]);
        glBufferData(GL_UNIFORM_BUFFER, block_most, NULL, GL_STREAM_DRAW);
        if (blocks[b].buffer) glBufferSubData(GL_UNIFORM_BUFFER, 0, 0x4000, (const uint8_t*)gl_memory(blocks[b].buffer, blocks[b].at + 0x4000) + blocks[b].at);
        glBindBufferBase(GL_UNIFORM_BUFFER, b, block_buffer[b]);
    }
    for (int i = 0; i < p->uniform_count; i++) if (p->uniforms[i].set == 1 && p->uniforms[i].whole >= 0 && p->uniforms[i].whole < UNITS) {
        const int u = p->uniforms[i].whole;
        if (glGetUniformLocation(p->real, p->uniforms[i].name) < 0) continue;
        glActiveTexture(GL_TEXTURE0 + (GLenum)u);
        const GLuint t = bound_texture[u] ? real_texture(bound_texture[u]) : 0;
        glBindTexture(GL_TEXTURE_2D, t);
        if (!t) continue;
        const Sampler s = *sampler_of(bound_sampler[u]);
        static const GLint wraps[] = {GL_REPEAT, GL_CLAMP_TO_EDGE, GL_MIRRORED_REPEAT};
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, s.smallest ? GL_LINEAR : GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, s.largest ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wraps[s.wrap_s]), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wraps[s.wrap_t]);
    }
    glActiveTexture(GL_TEXTURE0);
    switched(GL_BLEND, on.blend), switched(GL_SCISSOR_TEST, on.scissor), switched(GL_STENCIL_TEST, on.stencil);
    // What covers the world is kept as alpha, whatever the game does with its own: its window has none.
    if (inside) glBlendFuncSeparate(blend[0], blend[1], blend[2], blend[3]);
    else glBlendFuncSeparate(blend[0], blend[1], blend[1] == GL_ONE_MINUS_SRC_ALPHA ? GL_ONE : blend[2], blend[1] == GL_ONE_MINUS_SRC_ALPHA ? GL_ONE_MINUS_SRC_ALPHA : blend[3]);
    glBlendEquationSeparate(blend_how[0], blend_how[1]);
    glColorMask(colour_mask[0], colour_mask[1], colour_mask[2], inside ? colour_mask[3] : colour_mask[0] | colour_mask[3]);
    glStencilMask(stencil_mask);
    for (int i = 0; i < 2; i++) {
        glStencilFuncSeparate(i ? GL_BACK : GL_FRONT, stencil_func[i][0], (GLint)stencil_func[i][1], stencil_func[i][2]);
        glStencilOpSeparate(i ? GL_BACK : GL_FRONT, stencil_op[i][0], stencil_op[i][1], stencil_op[i][2]);
    }
    // The game counts rows from the top, and so does what it draws: its clip space's top is this surface's.
    // (A texture's rows are as the game has them.)
    glViewport((GLint)viewport[0], inside ? (GLint)viewport[1] : height - strip - (GLint)(viewport[1] + viewport[3]), (GLsizei)viewport[2], (GLsizei)viewport[3]);
    glScissor(scissor[0], inside ? scissor[1] : height - strip - scissor[1] - scissor[3], scissor[2], scissor[3]);
    if (telling) {
        dprintf(2, "interface: draw %d%s: program %u, %d indices, %d instances, base %d; view %g %g %g %g, cut %d (%d %d %d %d); blend %d %#x %#x, stencil %d %#x %u op %#x, mask %d%d%d%d\n", inside ? into : draws, inside ? " into a texture" : "", program, count, instances, base, (double)viewport[0], (double)viewport[1],
                (double)viewport[2], (double)viewport[3], on.scissor, scissor[0], scissor[1], scissor[2], scissor[3], on.blend, blend[0], blend[1], on.stencil, stencil_func[0][0], stencil_func[0][1], stencil_op[0][2], colour_mask[0], colour_mask[1], colour_mask[2], colour_mask[3]);
        for (int i = 0; i < ATTRIBUTES; i++) if (attributes[i].on) dprintf(2, "interface:   %d: %d of %#x%s, buffer %u from %#lx, each %d\n", i, attributes[i].size, attributes[i].type, attributes[i].whole ? " whole" : "", attributes[i].buffer, (unsigned long)attributes[i].at, attributes[i].stride);
        for (int i = 0; i < p->uniform_count; i++) if (p->uniforms[i].set == 1) { const uint32_t n = bound_texture[p->uniforms[i].whole % UNITS]; const Texture* const x = texture_of(n); dprintf(2, "interface:   %s = unit %d: texture %u (of %u) %#x %dx%d real %u\n", p->uniforms[i].name, p->uniforms[i].whole, n, x->of, x->format, x->width, x->height, x->real); }
        for (int i = 0; i < p->block_count; i++) { const float* const c = (const float*)(const void*)((const uint8_t*)gl_memory(blocks[p->block_at[i]].buffer, 0x4000) + blocks[p->block_at[i]].at); dprintf(2, "interface:   %s = %d: buffer %u:", p->blocks[i], p->block_at[i], blocks[p->block_at[i]].buffer); for (int k = 0; k < 16; k++) dprintf(2, " %.4g", (double)c[k]); dprintf(2, "\n"); }
        const Attribute* const a = &attributes[p->uniform_count == 3 ? 1 : 0];
        const float* const v = (const float*)(const void*)((const uint8_t*)gl_memory(a->buffer, a->at + 64) + a->at);
        if (a->type == GL_FLOAT) dprintf(2, "interface:   first %g %g\n", (double)v[0], (double)v[1]);
    }
    if (!type && !inside) {
        const AtHand* const a = at_hand();
        if (a) {
            glEnable(GL_SCISSOR_TEST);
            for (int k = 0; k < 2; k++) { // (both the same way up: whichever end the headset counts the rows from)
                const int foot = k ? height - strip : 0;
                glScissor(a->to, foot, a->wide, strip < a->high ? strip : a->high);
                glViewport((GLint)viewport[0] + a->to - a->left, foot + a->top + a->high - (GLint)(viewport[1] + viewport[3]), (GLsizei)viewport[2], (GLsizei)viewport[3]);
                glDrawArrays(mode, 0, count);
            }
            draws++;
            return;
        }
    }
    if (!type) { if (instances > 1) glDrawArraysInstanced(mode, 0, count, instances); else glDrawArrays(mode, 0, count); }
    else if (instances > 1) glDrawElementsInstanced(mode, count, type, list, instances); else glDrawElements(mode, count, type, list);
    if (says) { const GLenum e = glGetError(); static int errors; if (e && errors++ < 8) SAY("error %#x in program %u: blend %#x %#x %#x %#x, %#x %#x; stencil %#x %#x %#x %#x; mode %#x, type %#x\n", e, program, blend[0], blend[1], blend[2], blend[3], blend_how[0], blend_how[1], stencil_func[0][0], stencil_op[0][0], stencil_op[0][1], stencil_op[0][2], mode, type); }
    if (inside) into++; else draws++;
    if (inside && telling) {
        const uint32_t name = drawn_to[slot(draw_buffer)].colour;
        int i = 0;
        while (i < drawn_into_count && drawn_into[i] != name) i++;
        if (i == drawn_into_count && i < 64) drawn_into[drawn_into_count++] = name;
    }
}
static void draw_elements(uint32_t mode, int32_t count, uint32_t type, const void* indices) { draw(mode, count, type, indices, 1, 0); }
static void draw_elements_base(uint32_t mode, int32_t count, uint32_t type, const void* indices, int32_t base) { draw(mode, count, type, indices, 1, base); }
static void draw_elements_instances(uint32_t mode, int32_t count, uint32_t type, const void* indices, int32_t instances) { draw(mode, count, type, indices, instances, 0); }
static void draw_elements_instances_base(uint32_t mode, int32_t count, uint32_t type, const void* indices, int32_t instances, int32_t base) { draw(mode, count, type, indices, instances, base); }
static void draw_arrays(uint32_t mode, int32_t first, int32_t count) { draw(mode, count, 0, NULL, 1, first); }
static void clear_stencil(int32_t to) {
    if (state <= 0) return;
    const int inside = drawn_to[slot(draw_buffer)].colour != final_picture;
    if (inside ? aim() < 1 : !begun || !draws || aim()) return; // (once the interface is being drawn, only its own masks are cleared)
    glDisable(GL_SCISSOR_TEST), glStencilMask(~0u), glClearStencil(to), glClear(GL_STENCIL_BUFFER_BIT);
}
static void clear_whole(uint32_t what, int32_t which, const int32_t* v) { (void)which; if (what == GL_STENCIL) clear_stencil(*v); }
static void clear_real(uint32_t what, int32_t which, const float* v) { // (the finished picture's color is the world's)
    if (what != GL_COLOR || which || drawn_to[slot(draw_buffer)].colour == final_picture || aim() < 1) return;
    glDisable(GL_SCISSOR_TEST), glColorMask(1, 1, 1, 1), glClearBufferfv(GL_COLOR, 0, v);
}
static void clear_both(uint32_t what, int32_t which, float depth, int32_t v) { (void)what, (void)which, (void)depth; clear_stencil(v); }

static void keep(const char* path, GLuint from, int w, int h) { // (the surface's rows are from the bottom, a texture's as they are)
    uint8_t* const p = malloc((size_t)w * (size_t)h * 4);
    FILE* const f = p ? fopen(path, "wb") : NULL;
    if (f) {
        glBindFramebuffer(GL_FRAMEBUFFER, onto = from);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) fwrite(p + ((size_t)(from ? y : h - 1 - y) * (size_t)w + (size_t)x) * 4, 1, 3, f);
        fclose(f);
    }
    free(p);
}

// ISO_UI_AT="24 66": the interface at those seconds after its first frame, as ui_<second>.ppm in the home folder, the textures it drew into beside it, and what it is drawn with.
static void keep_picture(void) {
    static char* rest;
    static double next, began, look;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const double now = (double)t.tv_sec + (double)t.tv_nsec / 1e9;
    if (!rest) rest = strdup(getenv("ISO_UI_AT") ? getenv("ISO_UI_AT") : ""), next = *rest ? strtod(rest, &rest) : 1e18, began = now;
    if (telling) {
        telling = 0;
        char path[512];
        snprintf(path, sizeof path, "%s/ui_%g.ppm", getenv("HOME"), next);
        keep(path, 0, width, height);
        for (int i = 0; i < drawn_into_count; i++) {
            Texture* t = texture_of(drawn_into[i]);
            if (t->of) t = texture_of(t->of);
            snprintf(path, sizeof path, "%s/ui_%g_%u.ppm", getenv("HOME"), next, drawn_into[i]);
            if (t->target) keep(path, t->target, t->width, t->height);
        }
        drawn_into_count = 0;
        next = *rest ? strtod(rest, &rest) : 1e18;
        if (next == 0) next = 1e18;
    } else if (now - began >= next) telling = 1; // (the next frame)
    else if (says && now >= look) { // (and whenever a file ui_ask appears there)
        look = now + 0.5;
        char path[512];
        snprintf(path, sizeof path, "%s/ui_ask", getenv("HOME"));
        if (!unlink(path)) telling = 1;
    }
}

// A frame is over.
static void present(void) {
    if (!ready()) return;
    keep_picture();
    follow_films();
    if (onto) glBindFramebuffer(GL_FRAMEBUFFER, onto = 0);
    if (draws || last_draws) { // (one empty frame, so that nothing of the last stays)
        begin();
        eglSwapBuffers(display, surface);
        __atomic_fetch_add(&shown, 1, __ATOMIC_RELAXED);
        wheel_frame_done(&wheel);
    }
    if (says) {
        GLenum e;
        static int errors;
        while ((e = glGetError())) if (errors++ < 20) SAY("error %#x\n", e);
        if (!!draws != !!last_draws) SAY("%d draws\n", draws);
    }
    __atomic_store_n(&last_draws, draws, __ATOMIC_RELAXED);
    draws = begun = into = 0;
}

// The finished picture goes to the window: the last the game does in a frame. (It tells SDL of the frame's end on another thread.)
static void blit(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t X0, int32_t Y0, int32_t X1, int32_t Y1, uint32_t what, uint32_t how) {
    (void)x0, (void)y0, (void)x1, (void)y1, (void)X0, (void)Y0, (void)X1, (void)Y1, (void)how;
    if (draw_buffer || !(what & GL_COLOR_BUFFER_BIT) || !read_from.name) return;
    if (says && final_picture != read_from.colour) SAY("the finished picture is texture %u\n", read_from.colour);
    final_picture = read_from.colour;
    present();
}

void ui_bind_block(uint32_t target, uint32_t i, uint32_t buffer, uint64_t at) { if (target == GL_UNIFORM_BUFFER && i < BLOCKS) blocks[i].buffer = buffer, blocks[i].at = at; }

// What the game asks back, to put it as it was after a job of its own (it does so around films).
int ui_number(uint32_t what, int32_t to[4]) {
    switch (what) {
    case GL_VERTEX_ARRAY_BINDING: to[0] = (int32_t)vertex_array; return 1;
    case GL_ARRAY_BUFFER_BINDING: to[0] = (int32_t)gl_bound(GL_ARRAY_BUFFER); return 1;
    case GL_ELEMENT_ARRAY_BUFFER_BINDING: to[0] = (int32_t)gl_bound(GL_ELEMENT_ARRAY_BUFFER); return 1;
    case GL_UNIFORM_BUFFER_BINDING: to[0] = (int32_t)gl_bound(GL_UNIFORM_BUFFER); return 1;
    case GL_PIXEL_UNPACK_BUFFER_BINDING: to[0] = (int32_t)gl_bound(GL_PIXEL_UNPACK_BUFFER); return 1;
    case GL_PIXEL_PACK_BUFFER_BINDING: to[0] = (int32_t)gl_bound(GL_PIXEL_PACK_BUFFER); return 1;
    case GL_CURRENT_PROGRAM: to[0] = (int32_t)program; return 1;
    case GL_ACTIVE_TEXTURE: to[0] = (int32_t)(GL_TEXTURE0 + unit); return 1;
    case GL_TEXTURE_BINDING_2D: to[0] = (int32_t)bound_texture[unit]; return 1;
    case GL_SAMPLER_BINDING: to[0] = (int32_t)bound_sampler[unit]; return 1;
    case GL_DRAW_FRAMEBUFFER_BINDING: to[0] = (int32_t)draw_buffer; return 1;
    case GL_READ_FRAMEBUFFER_BINDING: to[0] = (int32_t)read_from.name; return 1;
    case GL_UNPACK_ALIGNMENT: to[0] = unpack_align; return 1;
    case GL_UNPACK_ROW_LENGTH: to[0] = unpack_row; return 1;
    case GL_BLEND_SRC_RGB: to[0] = (int32_t)blend[0]; return 1;
    case GL_BLEND_DST_RGB: to[0] = (int32_t)blend[1]; return 1;
    case GL_BLEND_SRC_ALPHA: to[0] = (int32_t)blend[2]; return 1;
    case GL_BLEND_DST_ALPHA: to[0] = (int32_t)blend[3]; return 1;
    case GL_BLEND_EQUATION_RGB: to[0] = (int32_t)blend_how[0]; return 1;
    case GL_BLEND_EQUATION_ALPHA: to[0] = (int32_t)blend_how[1]; return 1;
    case GL_VIEWPORT: if (viewport[2] <= 0) return 0; for (int i = 0; i < 4; i++) to[i] = (int32_t)viewport[i]; return 4;
    case GL_SCISSOR_BOX: if (scissor[2] <= 0) return 0; memcpy(to, scissor, sizeof scissor); return 4;
    }
    return 0;
}
static uint8_t is_enabled(uint32_t what) { return what == GL_BLEND ? on.blend : what == GL_SCISSOR_TEST ? on.scissor : what == GL_STENCIL_TEST ? on.stencil : 0; }

void* ui_find(const char* name) {
    static const struct { const char* name; void* here; } all[] = {
#define F(name, here) {name, (void*)(here)}
        F("glTexStorage2D", tex_storage), F("glTexSubImage2D", tex_sub), F("glTexImage2D", tex_image), F("glCompressedTexSubImage2D", tex_packed_sub), F("glTextureView", texture_view), F("glDeleteTextures", delete_textures),
        F("glActiveTexture", active_texture), F("glBindTexture", bind_texture), F("glBindSampler", bind_sampler), F("glSamplerParameteri", sampler_whole), F("glPixelStorei", pixel_store),
        F("glShaderSource", shader_source), F("glAttachShader", attach_shader), F("glUseProgram", use_program), F("glGetUniformLocation", uniform_at), F("glGetUniformBlockIndex", block_index), F("glUniformBlockBinding", block_binding),
        F("glUniform1i", uniform_whole), F("glUniform4fv", uniform_four),
        F("glIsEnabled", is_enabled), F("glEnable", enable), F("glDisable", disable), F("glEnablei", enable_i), F("glDisablei", disable_i), F("glBlendFuncSeparate", blend_func), F("glBlendFuncSeparatei", blend_func_i), F("glBlendFuncSeparateiARB", blend_func_i),
        F("glBlendEquationSeparate", blend_equation), F("glBlendEquationSeparatei", blend_equation_i), F("glBlendEquationSeparateiARB", blend_equation_i),
        F("glStencilFuncSeparate", stencil_func_side), F("glStencilOpSeparate", stencil_op_side), F("glStencilMask", stencil_mask_all), F("glColorMask", colour_mask_all), F("glColorMaski", colour_mask_i),
        F("glViewportArrayv", viewport_all), F("glScissor", scissor_all),
        F("glVertexAttribPointer", attribute_real), F("glVertexAttribIPointer", attribute_whole), F("glEnableVertexAttribArray", attribute_on), F("glDisableVertexAttribArray", attribute_off), F("glBindVertexBuffer", vertex_buffer),
        F("glBindVertexArray", bind_vertex_array), F("glBindFramebuffer", framebuffer), F("glFramebufferTexture", framebuffer_texture), F("glBlitFramebuffer", blit), F("glClearBufferiv", clear_whole), F("glClearBufferfi", clear_both),
        F("glDrawArrays", draw_arrays), F("glClearBufferfv", clear_real), F("glDrawElements", draw_elements), F("glDrawElementsBaseVertex", draw_elements_base), F("glDrawElementsInstanced", draw_elements_instances), F("glDrawElementsInstancedBaseVertex", draw_elements_instances_base),
#undef F
    };
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) if (!strcmp(all[i].name, name)) return all[i].here;
    return NULL;
}
