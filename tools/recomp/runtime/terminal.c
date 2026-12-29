// The terminals with text. The game has her play an animation, holds a camera at the screen and gives the pad to a Flash film. In a
// headset she stands as she is, points or taps, and walks away when done. All of them are one script (ARCHETYPES\GAMEPLAY\
// TERMINAL_INTERACTION, the same in every level), so what of it plays the animation and moves the camera is unlinked as a level's
// script is read; and the film is told what the hand does, by its own keys and functions.
#include "terminal.h"
#include "own_view.h"
#include "radios.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AT(type, address) (*(type*)(uintptr_t)(address))
enum { LAYERS = 0x4088C90, LAYER_CALLED = 0xCAA230, LOCK = 0x9238E0, UNLOCK = 0x9239D0, THREAD = 0x15E3050, SET_ALLOCATOR = 0x15E7DB0, KEY = 0xCD4A10, USE = 0xC13DE0, VALUE = 0x1D63E00, VALUE_END = 0xD0C310,
       USES = 0x4024C60, WORLD = 0x4468320 };

// ---- its script ----
// A link in the data: the script, the link's number, from whom (and of what kind), when, to whom (and of what kind), what.
enum { SCRIPT = 0x985DE9EE, SHOWER = 0x1F30303E, VENT = (int)0xD69F566E }; // (and the bunk room with the shower: TORRENS\COMPOSITES\BUNK_ROOM; and a vent's opening in a wall: ARCHETYPES\TRAVERSAL\VENT_Y075)
enum { ICON = 0x023A6349, USED = 0x830C2104, ENABLE = 0x2B1E8456, GATE = 0x46B702F4, LEFT = 0xE99B26F6, FALSE = 0xD2B3CC2B };
enum { VENT_BEFORE = 0x57D19E06, VENT_INSIDE = (int)0xB7C00CF8, VENT_BARRIER = 0x6E1B7DB3, VENT_ITSELF = (int)0x87AA09FD, BOX_ENTERED = (int)0x98678B2B, ENTERED = (int)0xAF66AD73, DISABLE = 0x300D495E, ENTER = (int)0x92A3D98F };
enum { SHOWER_ICON = 0x4183E21A, SHOWER_USED = 0x06D322FB, SHOWER_HUD = 0x5346BA84, SHOWER_SWITCH = 0xD8362560 };
// The button on the switch box of the second level's fence: AYZ\CONTROLS\PUSHBUTTON_A, and the part of that level it is in. The same button is in other levels, where it is
// as it was: only a script that has that part is changed.
enum { PUSH = 0x77EF54E0, FENCE = 0x48A8EE82, PUSH_ASKED = (int)0xB96C0FC4, PUSH_ASKS = (int)0x8F6A281E, PUSH_ONCE = 0x1312514D, PUSH_MAY = (int)0xDE4F553F, PUSH_HUD = 0x675500EB, PUSH_WHO = 0x6CF5C55A, PUSH_GRIPS = (int)0xE1A577B9, PUSH_HOLSTER = (int)0xF87678E0, PUSH_BUSY = (int)0xF36FD11D, PUSH_DONE = 0x404725E0 };
// A generator in a wall, whose lever is pumped three times and whose button then starts it: AYZ\CONTROLS\WALL_GENERATOR. It has a counter of three, which lights a lamp and sounds for each.
enum { GEN = (int)0xA493A82B, GEN_ICON = 0x65FD8C1C, GEN_BUSY = (int)0xCEDDCC0B, GEN_COUNT = 0x064CC972, GEN_STEP = (int)0xE19E0D96, GEN_PUSH = 0x3CE2272D, GEN_FIRST = (int)0x85A15F2E, GEN_PILOT = 0x339DB392, GEN_MAP = (int)0xDDF82717, GEN_BEEPS = 0x7213BA62, GEN_ACT = 0x381C9B9D };
enum { UP = 0x539D4314, UNDER = (int)0xBACA1CEE, AT_LIMIT = 0x39BE64DA, OVER = 0x369A29E8, AGAIN = 0x3AC0B851, TRIGGER = (int)0xD9D0CA29, STARTED = (int)0xFBB3171D, ENDED = 0x050A8E4E, SUCCESS = (int)0xDE4F553F };
// A door's keypad, or what takes a card there: ARCHETYPES\GAMEPLAY\KEYPADKEYCARD. (Only the numbers' way through it is changed: a card goes as it did.)
enum { PAD = 0x2B7753F2, PAD_FILM = (int)0xCC0BFD4F, PAD_USED = 0x08CB14C9, PAD_ENDS = (int)0xC23513AC, PAD_HUD = (int)0x95B2B3C7, ON_TRUE = (int)0x91D86A0D, STOP_USE = 0x04004FE5 };
// The generator that stands on the floor, a script of its own that does the same: AYZ\_PROPS_\INTERACTIVE\GENERIC\POWER_GENERATOR_CONTROL.
enum { GEN2 = 0x1A410713, GEN2_ICON = (int)0xA887855F, GEN2_BUSY = 0x294AD1E7, GEN2_COUNT = (int)0xCBF16A45, GEN2_STEP = (int)0x8D5F9CE9, GEN2_PUSH = 0x055E8B03, GEN2_FIRST = (int)0xFADC6FBC };
// What a door is opened by: ARCHETYPES\MISC_SUBARCHETYPES\DOOR_MECHANISM. Which of its two levers it has picks what is told to be pulled: the second, AYZ\CONTROLS\LEVER_2, is the generators'.
enum { MECH = 0x143A5B75, MECH_LEVERS = 0x69AE453D, MECH_SECOND = 0x5A253B9E, MECH_LEVER_2 = (int)0xE0AF976F, MECH_LOCKED = 0x09DE34AE };
typedef struct { uint32_t to, kind, what; } End; // (to 0: as it was)
static const struct { uint32_t script, from, when, to; End instead; uint32_t of, at; } links[] = { // (of, at: from whom and when instead, if not 0)
    // As its icon is used: not the animation (an "Interaction" with its two switches, and the character's part), nor the camera, nor what follows her aim. A flag is put down once more instead.
    {SCRIPT, ICON, USED, 0x93F931EA, {0x2FDD8C40, 0, FALSE}}, {SCRIPT, ICON, USED, 0x057EC4B9, {0x2FDD8C40, 0, FALSE}}, {SCRIPT, ICON, USED, 0x1A05FEAE, {0x2FDD8C40, 0, FALSE}}, {SCRIPT, ICON, USED, 0x5987A302, {0x2FDD8C40, 0, FALSE}},
    // As its film is over: not the animation of leaving, but what comes after it: it can be used again, and the interface is as before.
    {SCRIPT, GATE, LEFT, 0x5316FCA4, {ICON, 0, ENABLE}}, {SCRIPT, GATE, LEFT, 0x93F931EA, {0x7C68AF63, 0, 0}},
    // The shower's button, pressed by her own finger: not the animation at whose end the switch is thrown, but the switch; and the interface is not put away.
    {SHOWER, SHOWER_ICON, SHOWER_USED, 0xB27B202F, {SHOWER_SWITCH, 0, 0x539D4314}}, {SHOWER, SHOWER_ICON, SHOWER_USED, SHOWER_HUD, {SHOWER_HUD, 0, 0xC9AE9127}},
    // A keypad: as it is used its film hears numbers at once, not at the end of putting her weapon away, an animation and a camera; and as that is over she is not said to be
    // busy with it, instead of being shown to aim; with which the interface is as before.
    {PAD, 0x83897F62, (uint32_t)ON_TRUE, 0x02F9BB29, {(uint32_t)PAD_FILM, 0, (uint32_t)TRIGGER}}, {PAD, 0xE72677CA, (uint32_t)PUSH_GRIPS, 0x0FFB5016, {PAD_USED, 0, STOP_USE}},
    {PAD, (uint32_t)PAD_ENDS, (uint32_t)PUSH_GRIPS, 0xA7DE8870, {(uint32_t)PAD_HUD, 0, 0x73ADC603}},
    // A vent: as she steps on the floor before it, the barrier in its opening is not put up, so that she can walk in as she can walk out; and once she is inside,
    // she is told to be in a vent there, not at the end of the animation of climbing in. (What that link did is done as she steps on that floor, too.)
    {(uint32_t)VENT, VENT_BEFORE, (uint32_t)BOX_ENTERED, VENT_BARRIER, {VENT_BARRIER, 0, DISABLE}}, {(uint32_t)VENT, (uint32_t)VENT_INSIDE, (uint32_t)ENTERED, 0x3541C1CF, {(uint32_t)VENT_ITSELF, 0, (uint32_t)ENTER}},
    // The fence's button: pressed at once, instead of her weapon being put away for the animation at whose end it would be (what comes before that has its sound begin); the interface stays; and she is not said to be busy with it.
    {PUSH, PUSH_WHO, (uint32_t)PUSH_GRIPS, (uint32_t)PUSH_HOLSTER, {PUSH_DONE, 0, 0xDABD2BBF}}, {PUSH, PUSH_ONCE, (uint32_t)PUSH_MAY, PUSH_HUD, {PUSH_HUD, 0, 0xC9AE9127}},
    {PUSH, (uint32_t)PUSH_ASKED, (uint32_t)PUSH_ASKS, (uint32_t)PUSH_BUSY, {(uint32_t)PUSH_BUSY, 0, 0x04004FE5}},
    // A generator: each time it is used counts as one stroke of its lever, and it can be used again; not her own go at it, nor is the counter set back.
    {(uint32_t)GEN, GEN_ICON, SHOWER_USED, (uint32_t)GEN_BUSY, {GEN_COUNT, 0, UP}}, {(uint32_t)GEN, GEN_COUNT, (uint32_t)UNDER, (uint32_t)GEN_STEP, {GEN_ICON, 0, AGAIN}},
    {(uint32_t)GEN, GEN_COUNT, AT_LIMIT, (uint32_t)GEN_STEP, {GEN_ICON, 0, AGAIN}}, {(uint32_t)GEN, GEN_COUNT, AT_LIMIT, GEN_COUNT, {(uint32_t)GEN_MAP, 0, (uint32_t)TRIGGER}},
    // With the first its green lamp goes out and is heard no more. Once more after the third is the button, and does all that her pressing it began and ended with.
    {(uint32_t)GEN, GEN_PUSH, 0x762336A0, GEN_PILOT, {0}, (uint32_t)GEN_FIRST, (uint32_t)SUCCESS}, {(uint32_t)GEN, GEN_PUSH, ENDED, GEN_ACT, {GEN_BEEPS, 0, FALSE}, (uint32_t)GEN_FIRST, (uint32_t)SUCCESS},
    {(uint32_t)GEN, GEN_PUSH, (uint32_t)STARTED, 0x52AC66B1, {0}, GEN_COUNT, OVER}, {(uint32_t)GEN, GEN_PUSH, ENDED, 0x6CBC209E, {0}, GEN_COUNT, OVER}, {(uint32_t)GEN, GEN_PUSH, ENDED, 0x68DD0133, {0}, GEN_COUNT, OVER},
    {(uint32_t)GEN, GEN_PUSH, ENDED, 0xA283DBE3, {0}, GEN_COUNT, OVER}, {(uint32_t)GEN, GEN_PUSH, ENDED, 0x658B4187, {0}, GEN_COUNT, OVER},
    // The other generator, link by link the same. (Its counter is not set back at its limit by itself.)
    {GEN2, (uint32_t)GEN2_ICON, SHOWER_USED, GEN2_BUSY, {(uint32_t)GEN2_COUNT, 0, UP}}, {GEN2, (uint32_t)GEN2_COUNT, (uint32_t)UNDER, (uint32_t)GEN2_STEP, {(uint32_t)GEN2_ICON, 0, AGAIN}},
    {GEN2, (uint32_t)GEN2_COUNT, AT_LIMIT, (uint32_t)GEN2_STEP, {(uint32_t)GEN2_ICON, 0, AGAIN}},
    {GEN2, GEN2_PUSH, 0x762336A0, 0x5D70F6D6, {0}, (uint32_t)GEN2_FIRST, (uint32_t)SUCCESS}, {GEN2, GEN2_PUSH, ENDED, 0x0DC09F7B, {0xCA851174, 0, FALSE}, (uint32_t)GEN2_FIRST, (uint32_t)SUCCESS},
    {GEN2, GEN2_PUSH, (uint32_t)STARTED, 0x05F1C8B2, {0}, (uint32_t)GEN2_COUNT, OVER}, {GEN2, GEN2_PUSH, (uint32_t)STARTED, 0xB1100C07, {0}, (uint32_t)GEN2_COUNT, OVER},
    {GEN2, GEN2_PUSH, ENDED, 0x6D8A6D6E, {0}, (uint32_t)GEN2_COUNT, OVER}, {GEN2, GEN2_PUSH, ENDED, 0x015B27F0, {0}, (uint32_t)GEN2_COUNT, OVER}, {GEN2, GEN2_PUSH, ENDED, 0xE567F97A, {0}, (uint32_t)GEN2_COUNT, OVER},
    {GEN2, GEN2_PUSH, ENDED, 0xB4D0757F, {0}, (uint32_t)GEN2_COUNT, OVER}, {GEN2, GEN2_PUSH, 0x762336A0, 0xCA51C839, {0}, (uint32_t)GEN2_COUNT, OVER},
    // A door with that lever: as it is used it is unlocked, as at the end of the animation of pulling it.
    {MECH, MECH_LEVERS, MECH_SECOND, (uint32_t)MECH_LEVER_2, {MECH_LOCKED, 0, FALSE}},
};
enum { LINKS = sizeof links / sizeof *links };
static uint32_t word(const uint8_t* at) { uint32_t v; memcpy(&v, at, 4); return v; }
static int script_by(uint8_t* data, size_t size, size_t step, int* loose) {
    End ends[LINKS];
    int changed = 0, fence = 0, known[LINKS]; // (known: what is at the other end; its kind is 0 in the dev room's script, which CathodeLib has written)
    for (size_t at = 0; at + 4 <= size && !fence; at += step) fence = word(data + at) == FENCE;
    for (int i = 0; i < LINKS; i++) ends[i] = links[i].instead, known[i] = !ends[i].to;
    // Twice: what the other ends are is in links of its own.
    for (int pass = 0; pass < 2; pass++)
        for (size_t at = 0; at + 32 <= size; at += step) {
            const uint32_t script = word(data + at);
            if (script != SCRIPT && script != SHOWER && script != (uint32_t)VENT && script != (uint32_t)GEN && script != GEN2 && script != MECH && script != PAD && !(fence && script == PUSH)) continue;
            uint8_t* const d = data + at;
            const uint32_t from = word(d + 8), when = word(d + 16), to = word(d + 20), kind = word(d + 24), what = word(d + 28);
            for (int i = 0; i < LINKS; i++) {
                if (links[i].script != script) continue;
                if (!pass && ends[i].to && to == ends[i].to && (!ends[i].what || what == ends[i].what) && !known[i] && !(from == links[i].from && when == links[i].when && to == links[i].to)) ends[i].kind = kind, ends[i].what = what, known[i] = 1;
                if (pass && from == links[i].from && when == links[i].when && to == links[i].to && known[i]) {
                    if (!kind) *loose = 1;
                    if (ends[i].to) memcpy(d + 20, &ends[i], 12);
                    if (links[i].of) memcpy(d + 8, &links[i].of, 4), memcpy(d + 16, &links[i].at, 4);
                    changed++;
                    break;
                }
            }
        }
    return changed;
}
// The game's own links are at multiples of four bytes. The dev room's are anywhere, and in it the kind of what is at a link's end is not filled in, which tells it.
static int vanilla;
void terminal_vanilla(int is) { vanilla = is; }
int terminal_script(uint8_t* data, size_t size) {
    if (vanilla) return 0;
    int loose = 0;
    const int changed = script_by(data, size, 4, &loose);
    return changed && !loose ? changed : changed + script_by(data, size, 1, &loose);
}

// ---- its film ----
static uint64_t (*call)(uint64_t to, const uint64_t with[8]);
void terminal_begin(uint64_t (*how)(uint64_t, const uint64_t[8])) { call = how; }
static uint64_t run(uint64_t to, uint64_t a, uint64_t b, uint64_t c) { return call(to, (const uint64_t[8]){a, b, c}); }
#define P(x) ((uint64_t)(uintptr_t)(x))
// A value of Scaleform's (GFx::Value, and what Feral keeps after it): whose it is, its kind, and it.
typedef struct { uint64_t owner; uint32_t kind, none; union { double number; int32_t integer; uint64_t at; } is; uint8_t more[0xA0]; } Value;
enum { BOOL = 2, INT = 3, UINT = 4, NUMBER = 5, STRING = 6, HELD = 0x40, KIND = 0x8F, SHOWN = 10 };
static void value(Value* v) { memset(v, 0, sizeof *v), run(VALUE, P(v->more), 0, 0); }
static void value_end(Value* v) { run(VALUE_END, P(v), 0, 0); }
static uint64_t its(const Value* v, uint64_t way) { return AT(uint64_t, AT(uint64_t, v->owner) + way); }
static int object(const Value* v) { return v->owner && (v->kind & KIND) > STRING; }
static int member(const Value* of, const char* name, Value* to) {
    value(to);
    return object(of) && (call(its(of, 0x28), (const uint64_t[8]){of->owner, of->is.at, P(name), P(to), (of->kind & KIND) == SHOWN}) & 1);
}
static void invoke(const Value* of, const char* name, const double* with, Value* to) {
    if (!object(of)) return;
    Value v;
    value(&v);
    v.kind = NUMBER, v.is.number = with ? *with : 0;
    call(its(of, 0x38), (const uint64_t[8]){of->owner, of->is.at, P(to), P(name), with ? P(&v) : 0, with ? 1 : 0, (of->kind & KIND) == SHOWN});
    value_end(&v);
}
static double number(const Value* v, double other) {
    switch (v->kind & KIND) {
        case BOOL: return v->is.integer & 1;
        case INT: return v->is.integer;
        case UINT: return (uint32_t)v->is.integer;
        case NUMBER: return v->is.number;
        default: return other;
    }
}
static double number_of(const Value* of, const char* name, double other) {
    Value v;
    member(of, name, &v);
    const double n = number(&v, other);
    value_end(&v);
    return n;
}
static double ask(const Value* of, const char* name, double other) {
    Value v;
    value(&v), invoke(of, name, NULL, &v);
    const double n = number(&v, other);
    value_end(&v);
    return n;
}
static uint64_t layer(void) { const uint64_t all = AT(uint64_t, LAYERS); return all ? run(LAYER_CALLED, all, P("terminal_interaction"), 0) : 0; }
// Its film is used by one thread at a time, which says so to it first, as the game does.
static void enter(uint64_t it) {
    run(LOCK, AT(uint64_t, LAYERS) + 8, 0, 0);
    const uint64_t film = AT(uint64_t, it + 0x10), ways = AT(uint64_t, film);
    run(AT(uint64_t, ways + 0xE0), film, run(THREAD, 0, 0, 0) & 0xFFFFFFFF, 0);
    run(SET_ALLOCATOR, run(AT(uint64_t, ways + 0x188), film, 0, 0), 0, 0);
}
static void leave(void) { run(UNLOCK, AT(uint64_t, LAYERS) + 8, 0, 0); }

// ---- the hand at it ----
// Where things are in the film, whose stage is 960 by 720.
typedef struct { float x0, y0, x1, y1; } Box;
static const Box kPage = {288, 198, 935, 691};
static Box folder_box(int i) { return (Box){22, 183 + 128.7f * (float)i, 224, 305 + 128.7f * (float)i}; }
static Box part_box(int i) { return (Box){288, 77 + 58.f * (float)i, 875, 127 + 59.f * (float)i}; }
static Box key_box(int digit) {
    if (!digit) return (Box){570, 543, 636, 612};
    const float x = 492 + 76.f * (float)((digit - 1) % 3), y = 464 - 78.f * (float)((digit - 1) / 3);
    return (Box){x, y, x + 66, y + 69};
}
static int in(Box b, float x, float y) { return x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1; }

enum { KEY_UP = 6, KEY_DOWN = 7, KEY_A = 8, KEY_B = 9 }; // (the game's numbers of its buttons, as 0xcd4a10 takes them)
enum { LOCKED = 0, OPEN = 1, KEYS = 2 };                 // what the page is: the film's own numbers
enum { HOLDS = 90 };                                     // the picture it stays at, once it has come on
static const float kFar = 2.1f; // m from her eyes: she has left
static LiveTerminal now;
const LiveTerminal* terminal_now(void) { return &now; }
static int opened;                 // a folder of it is
static int part;                   // which of its two parts is shown
static int page_was = -1, lit = -1; // what the page was; the key that a finger is on
static uint32_t touching;          // how the hand was at it
static float grabbed;              // where the page is held (down the stage), below 0: it is not
static float roll;
static double ended;

static void key(uint64_t it, int which) { run(KEY, it, (uint64_t)which, 1), run(KEY, it, (uint64_t)which, 0); }
static void shine(const Value* list, const char* what, int i, const char* how) {
    char name[40];
    const size_t l = strlen(what);
    memcpy(name, what, l), name[l] = (char)('0' + i), name[l + 1] = 0;
    Value v;
    if (member(list, name, &v)) invoke(&v, how, NULL, NULL);
    value_end(&v);
}
// Its folders, by the layer: how many, and which one the film is at, by its name.
static uint64_t folder_at[4];
static int folders(uint64_t it, const Value* list, int* at) {
    Value v;
    value(&v), invoke(list, "get_currently_highlighted_foldername", NULL, &v);
    const char* const name = (v.kind & KIND) != STRING ? NULL : v.kind & HELD ? AT(const char*, v.is.at) : (const char*)(uintptr_t)v.is.at;
    int n = 0;
    *at = 0;
    const uint64_t all = AT(uint64_t, it + 0x1B8);
    for (uint32_t i = 0; all && i < AT(uint32_t, it + 0x1C0) && i < 4; i++) {
        const uint64_t one = AT(uint64_t, all + 8 * (uint64_t)i), its_name = one ? AT(uint64_t, one + 8) : 0;
        if (!its_name || !AT(char, its_name)) continue;
        if (name && !strcmp(name, (const char*)(uintptr_t)its_name)) *at = n;
        folder_at[n++] = one;
    }
    value_end(&v);
    return n;
}
// A folder has two parts at most (+0x18, +0x20). One without a title is none (+0x10), and one that did something once (+1, +0) and has (+4) is passed over.
static int there_is(uint64_t folder, int i) {
    const uint64_t one = AT(uint64_t, folder + 0x18 + 8 * (uint64_t)i), title = one ? AT(uint64_t, one + 0x10) : 0;
    return title && AT(char, title) && !(AT(uint8_t, one + 1) && AT(uint8_t, one) && AT(uint8_t, one + 4));
}
static void over(Box b, uint32_t what) { now.over = what, now.box[0] = b.x0, now.box[1] = b.y0, now.box[2] = b.x1, now.box[3] = b.y1; }

static float apart(const float* a, const float* b) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }

static void touch(uint64_t it, const LiveHead* h, const float eye[3]) {
    Value list, page;
    const Value* const film = (const Value*)(uintptr_t)AT(uint64_t, it + 0xA0);
    const int at_it = h->screen > 0 && apart(eye, now.at) <= kFar, pressed = h->screen == 2 && touching != 2, held = h->screen == 2;
    const float x = h->spot[0], y = h->spot[1];
    int keys[16], n = 0; // (sent when the film is let go of)
    enter(it);
    now.picture = (uint32_t)number_of(film, "currentFrame", 0);
    member(film, "m_folder_list", &list), member(film, "m_content_page", &page);
    int at = 0;
    const int count = folders(it, &list, &at);
    int is = (int)ask(&page, "get_current_state", LOCKED);
    now.folders = (uint32_t)count, now.folder = (uint32_t)at, now.page = (uint32_t)is, now.opened = (uint32_t)opened;
    now.over = 0;
    const int ready = now.picture == HOLDS;
    if (ready && now.state < 2) now.state = 2;
    // As it comes on the film shows its first folder's page with that folder not open yet. A part or a key of it that is pressed opens it first.
    int on_it = 0;
    if (is == OPEN) for (int i = 0; i < 2; i++) on_it |= count && in(part_box(i), x, y) && there_is(folder_at[at], i);
    if (is == KEYS) for (int d = 0; d < 10; d++) on_it |= in(key_box(d), x, y);
    if (ready && at_it && pressed && !opened && on_it) {
        leave(), key(it, KEY_A), enter(it);
        opened = 1, part = 0, is = (int)ask(&page, "get_current_state", LOCKED);
    }
    static int was_open;
    if (is == KEYS && (page_was != KEYS || opened != was_open)) { // (it has one shine for the pad)
        Value pad;
        if (member(&page, "keycode_root_mc", &pad)) invoke(&pad, "unhighlight_active_button", NULL, NULL);
        value_end(&pad);
    }
    page_was = is, was_open = opened;
    if (count && opened && !there_is(folder_at[at], part) && there_is(folder_at[at], !part)) part = !part; // (as the film itself does)
    int folder = -1, digit = -1;
    if (ready && at_it) {
        for (int i = 0; i < count; i++) if (in(folder_box(i), x, y)) folder = i, over(folder_box(i), 1);
        if (opened && is == KEYS) for (int d = 0; d < 10; d++) if (in(key_box(d), x, y)) digit = d, over(key_box(d), 1);
        if (is == OPEN) { // (its text goes along whether it is open or not)
            for (int i = 0; i < 2; i++) if (count && in(part_box(i), x, y) && there_is(folder_at[at], i)) {
                over(part_box(i), 1);
                if (pressed && i == part) keys[n++] = KEY_A;
                else if (pressed) keys[n++] = i ? KEY_DOWN : KEY_UP, part = i;
            }
            if (in(kPage, x, y)) over(kPage, 2);
        }
    }
    if (!opened && folder >= 0 && pressed) for (int k = 0; k < count && k < 4 && (at + k) % count != folder; k++) keys[n++] = KEY_DOWN;
    if (folder >= 0 && pressed) {
        if (opened && folder != at) {
            keys[n++] = KEY_B;
            for (int k = 0; k < 4 && (at + k) % count != folder; k++) keys[n++] = KEY_DOWN;
        }
        if (!opened || folder != at) keys[n++] = KEY_A, opened = 1, part = 0; // (one that is locked does not open: seen below)
    }
    static int struck;
    if (pressed) struck = digit;
    const int shown = held && digit == struck ? digit : -1; // (a key that a finger is on, for as long as it is)
    if (is == KEYS && (shown != lit || (digit >= 0 && pressed))) {
        Value pad;
        if (member(&page, "keycode_root_mc", &pad)) {
            if (lit >= 0 && lit != shown) shine(&pad, "keypad_button_mc_", lit, "idle");
            if (shown >= 0) shine(&pad, "keypad_button_mc_", shown, pressed ? "select" : "highlight");
            const double which = digit;
            if (digit >= 0 && pressed) invoke(&pad, "add_digit_to_code", &which, NULL);
        }
        value_end(&pad);
    }
    lit = is == KEYS ? shown : -1;
    // The page goes along with a finger or a held button.
    if (now.over == 2 && pressed) grabbed = y;
    if (!held || !at_it || is != OPEN) grabbed = -1;
    if (grabbed >= 0 && fabsf(y - grabbed) > .5f) { const double by = y - grabbed; invoke(&page, "scroll_up", &by, NULL), grabbed = y; }
    value_end(&page), value_end(&list);
    leave();
    for (int i = 0; i < n; i++) key(it, keys[i]);
    if (n && opened && keys[n - 1] == KEY_A) { // did it open?
        enter(it);
        member(film, "m_content_page", &page);
        if ((int)ask(&page, "get_current_state", LOCKED) == LOCKED) opened = 0;
        value_end(&page);
        leave();
    }
    touching = h->screen;
    roll = ready && at_it && is == OPEN ? h->roll : 0;
}
// What was used last, and where: the game tells its id for a frame (+0x2C0D8), long before the film is there. Without it, what is nearest.
static float used_at[3];
static double used_when = -1e9;
static void look_for_used(double seconds) {
    const uint64_t uses = AT(uint64_t, USES), id = uses ? AT(uint64_t, uses + 0x2C0D8) : 0;
    for (int i = 0; id && i < 1024; i++) {
        const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
        if ((AT(uint8_t, r + 0xA6) & 4) && AT(uint64_t, r + 0x58) == id) { memcpy(used_at, (const void*)(uintptr_t)(r + 0x40), 12), used_when = seconds; return; }
    }
}
static void where(const float eye[3], double seconds) {
    if (seconds - used_when < 5 && apart(used_at, eye) < kFar) { memcpy(now.at, used_at, 12); return; }
    float least = 1e9f;
    const uint64_t uses = AT(uint64_t, USES);
    memcpy(now.at, eye, 12);
    for (int i = 0; uses && i < 1024; i++) {
        const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
        const float far = apart((const float*)(uintptr_t)(r + 0x40), eye);
        if ((AT(uint8_t, r + 0xA6) & 5) == 5 && far < least) least = far, memcpy(now.at, (const void*)(uintptr_t)(r + 0x40), 12);
    }
}
static int is_of(uint64_t record, uint32_t id) { return AT(uint32_t, record + 0x58) == id || AT(uint32_t, record + 0x5C) == id; }
static int terminal_icon(uint64_t record) { return is_of(record, ICON); }
int is_terminal(uint64_t record) { return terminal_icon(record); }
// (The documents at the end of the first level are taken in the hand (src/viewer/moments.h), which uses them so, too.)
// (Every button's icon is the same one of ARCHETYPES\GAMEPLAY\USE; what follows its id is made of where it is among the level's scripts.)
// (That of the lockers for a space suit is their own: a lever pulled by hand. All that can be taken along has one of its own, too: REQUIRED_ASSETS\PICKUPS\PICKUP_COMMON.)
enum { SUIT_ICON = 0x1CD39A0C, PICKUP_ICON = 0x1321FBF7, BUTTON_ICON = 0x447656CD, SHOWER_WHERE = (int)0xE22CEC2E, DOCUMENTS_WHERE = (int)0xCC3A9A6A,
       FENCE_ICON = (int)0xA4126B28, FENCE_WHERE = (int)0xF0A2581B }; // (the fence's: ARCHETYPES\MISC_SUBARCHETYPES\WALL_CONTROL_PACKAGE has one of its own, told of by the foot of its box)
// (the generators', of all levels; the last is the dev room's)
static int is_generator(uint32_t where) { return where == 0x865969D0 || where == 0x21E1D348 || where == 0xFE0D980B || where == 0x7AE5E5C0 || where == 0x3DCD739B || where == 0x92656BE7; }
static int is_fence(uint64_t record) { return AT(uint32_t, record + 0x58) == (uint32_t)FENCE_ICON && AT(uint32_t, record + 0x5C) == (uint32_t)FENCE_WHERE; }
int is_pickup(uint64_t record) { return AT(uint32_t, record + 0x58) == PICKUP_ICON; }
int by_hand(const LiveHead* h, uint64_t record, int which) {
    if (h->on && is_pickup(record)) for (int k = 0; k < LIVE_PICKUPS; k++) if (h->picks[k] == (uint32_t)which + 1) return 1;
    return 0;
}
// A lever for a hand that she is at (src/viewer/pump.h), of a generator or a door: whatever is used right there is used by it.
enum { SWITCH_ICON = (int)0xD95EAF5A }; // (of ARCHETYPES\MISC_SUBARCHETYPES\WALL_CONTROL_PACKAGE, which has a door's lever or button on a wall)
static struct { uint32_t is; float at[3]; } bar;
static int at_bar(uint64_t record) {
    const uint32_t is = AT(uint32_t, record + 0x58);
    return bar.is && (is == BUTTON_ICON || is == (uint32_t)SWITCH_ICON) && apart((const float*)(uintptr_t)(record + 0x40), bar.at) < .35f;
}
int is_locker(uint64_t record) { return AT(uint32_t, record + 0x58) == SUIT_ICON; }
int by_touch(uint64_t record) { return !vanilla && (is_fence(record) || at_bar(record) || AT(uint32_t, record + 0x58) == SUIT_ICON || (AT(uint32_t, record + 0x58) == BUTTON_ICON && (AT(uint32_t, record + 0x5C) == (uint32_t)SHOWER_WHERE || AT(uint32_t, record + 0x5C) == (uint32_t)DOCUMENTS_WHERE || is_radio(AT(uint32_t, record + 0x5C)) || is_recorder(AT(uint32_t, record + 0x5C)) || is_generator(AT(uint32_t, record + 0x5C))))); }
// (ARCHETYPES\TRAVERSAL\VENT_Y075: to climb in once its iris is open, and what it says while it has no power or is locked. The game shows the first only
// as she stands on the floor before it, open; used, a scripted animation takes her in, and until then a barrier keeps her out. Here there is neither: see its links above.)
enum { VENT_ICON = 0x046A82A5, VENT_POWER = 0x50096612, VENT_LOCK = (int)0xE8767FC5 };
int is_vent(uint64_t record) { const uint32_t is = AT(uint32_t, record + 0x58); return is == VENT_ICON || is == VENT_POWER || is == (uint32_t)VENT_LOCK; }
// (AYZ\CONTROLS\HIDING_CUPBOARD and its like begin half a metre under the floor. The trolley to hide in is told of right.)
float use_up(uint64_t record) { const uint32_t is = AT(uint32_t, record + 0x58); return is == 0x5DC33E3Eu ? 1.6f : 0; }
int is_open_vent(uint64_t record) { return !vanilla && AT(uint32_t, record + 0x58) == VENT_ICON; }
// With nothing in the opening she walks in as she walks out (docs/SCENE.md), if she is low enough: so she crouches as she comes to it, and stands up again once she
// has come out, unless she was crouched before. Its floor is 0.4 m over the room's: her feet go up to it, and down from it, over the last steps before it, instead
// of her being caught at its edge. All of it is her own walk: she can stop in it and turn back.
static const float kDucks = 1.6f, kClear = 1.2f, kRises = 1.15f, kUpThere = .5f, kStandsAt = .505f, kVentFloor = .4f, kStep = .06f; // metres from where it begins: she crouches, has room to stand, her feet begin to rise, are up; her body's place over its floor; the edge; in a step at most
// Her body falls by itself (+0x26B), keeps to the floor, and hears nothing of what its step says of up and down; the game's own climbs switch that off for as long as they
// last, and have it climb (+0x26F: Havok's state of climbing, which goes as it is told), and so does this.
static uint64_t floats;
void vent_falls(uint64_t player) { // (not one who is gone with her level, nor in a climb of the game's own that has begun since: +0x270)
    if (floats && floats == player && !AT(uint8_t, player + 0x270)) AT(uint8_t, player + 0x26B) = 1, AT(uint8_t, player + 0x26F) = 0;
    floats = 0;
}
int she_floats(uint64_t player) {
    if (!AT(uint8_t, player + 0x26B)) return 0;
    AT(uint8_t, player + 0x26B) = 0, AT(uint8_t, player + 0x26F) = 1, floats = player;
    return 1;
}
// Climbing so, none of her nine shapes meets anything, and she would walk through the wall beside it and fall out of the level. So the one for
// crouching is given back to what her body meets, the way the game does it for its other states (0xC7FFC0; which one: 0xC7FCF0, there only after a while).
static void vent_meets(uint64_t player) {
    enum { MOVERS = 0x4086F80, MOVER = 0xF8, MOVERS_END = 0x40880F0, SHAPE = 0xC7FF10, FILTERED = 0x20139B0, WORLD = 0x4086550, CLIMBS = 5, NOTHING = 0x12 };
    static uint32_t meets = 0x19;
    uint64_t one = MOVERS;
    while (one < MOVERS_END && AT(uint64_t, one) != player) one += MOVER;
    if (one >= MOVERS_END || !AT(uint64_t, one + 0x18)) return;
    if (AT(uint32_t, one + 0xD4) != CLIMBS) { if (AT(uint32_t, one + 0xE4) != NOTHING) meets = AT(uint32_t, one + 0xE4); return; }
    const uint64_t body = AT(uint64_t, AT(uint64_t, one + 0x18) + 0x20);
    if (AT(uint32_t, body + 0x4C) != NOTHING) return;
    AT(uint32_t, body + 0x4C) = meets;
    run(SHAPE, one, AT(uint8_t, player + 0x2B4) ? 3 : 2, meets);
    call(FILTERED, (const uint64_t[8]){AT(uint64_t, WORLD), body, 0, 1});
}
// The nearest opening to where she stands, within 2.5 m; how far off, and where from her. 0: there is none.
static uint64_t vent_near(const float* body, float* far, float to[2]) {
    const uint64_t uses = AT(uint64_t, USES);
    uint64_t one = 0;
    *far = 2.5f, to[0] = to[1] = 0;
    for (int i = 0; uses && i < 1024; i++) {
        const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
        if (!(AT(uint8_t, r + 0xA6) & 4) || !is_open_vent(r) || fabsf(AT(float, r + 0x44) + kStandsAt - body[1]) > 1) continue;
        const float x = AT(float, r + 0x40) - body[0], z = AT(float, r + 0x48) - body[2], off = sqrtf(x * x + z * z);
        if (off < *far) *far = off, one = r, to[0] = x, to[1] = z;
    }
    return one;
}
// (Its icon can be used only while she stands on the floor before it: lifted from that by a hand, and in it, it is open to her still, for as long as she is low there.)
uint32_t vent_now(uint64_t player) {
    static uint64_t open;
    float far, to[2];
    const uint64_t one = own_first_person() ? vent_near((const float*)(uintptr_t)(player + 0x70), &far, to) : 0;
    if (one && (AT(uint8_t, one + 0xA6) & 0x47) == 7) open = one;
    else if (one != open || far > kDucks || !AT(uint8_t, player + 0x2B3)) open = 0;
    return (AT(uint8_t, player + 0x2B8) ? 1 : 0) | (open ? 2 : 0);
}
float vent_step(const LiveHead* h, uint64_t player, float by[2]) {
    enum { CROUCH = 0xC14390, STAND = 0xC14410 };
    static int ours, led;
    static double toward_when;
    const int crouched = AT(uint8_t, player + 0x2B3), in = AT(uint8_t, player + 0x2B8), has = h->crawls & 2; // (has: a hand holds on to it, and pulls her in or out, however slowly)
    const float* const body = (const float*)(uintptr_t)(player + 0x70);
    const float fast = sqrtf(h->wish[0] * h->wish[0] + h->wish[1] * h->wish[1]);
    float far, to[2];
    const uint64_t one = vent_near(body, &far, to);
    if (!call) return 0;
    if (!crouched) ours = 0;
    const int toward = one && (has || (fast > .4f && to[0] * h->wish[0] + to[1] * h->wish[1] > .82f * far * fast)); // (within 35 degrees)
    if (toward) toward_when = h->at;
    if (toward && !crouched && !in && far < kDucks && (AT(uint8_t, one + 0xA6) & 0x47) == 7) run(CROUCH, player, 0, 0), ours = 1; // (it is open, and she stands before it)
    else if (ours && !in && (!one || (far > kClear && h->at - toward_when > .3))) run(STAND, player, 0, 0), ours = 0;
    if (!one || far > kRises || !AT(uint8_t, player + 0x2B3)) led = 0;
    else if (in || has || (toward && !(h->crawls & 1) && (AT(uint8_t, one + 0xA6) & 0x47) == 7)) led = 1;
    if (!led || in || !she_floats(player)) return 0;
    const float long_ = sqrtf(by[0] * by[0] + by[1] * by[1]); // (and not quite at its middle she is taken towards that, instead of being caught on its frame)
    if (long_ > .005f && far < .95f && to[0] * by[0] + to[1] * by[1] > 0) {
        const float along = (to[0] * by[0] + to[1] * by[1]) / (long_ * long_), aside[2] = {to[0] - along * by[0], to[1] - along * by[1]}, off = sqrtf(aside[0] * aside[0] + aside[1] * aside[1]);
        if (off > .001f && off < .45f) for (int k = 0; k < 2; k++) by[k] += aside[k] * fminf(1, .5f * long_ / off);
    }
    vent_meets(player);
    const float x = fminf((kRises - far) / (kRises - kUpThere), 1), floor = AT(float, one + 0x44) + kStandsAt;
    float up = floor + kVentFloor * x * x * (3 - 2 * x) - body[1];
    // (Pulled in by a hand, and slowly, she would come against the edge before she is over it: so for each step in she goes up as far, and never back down.)
    if (has && long_ > .0005f && to[0] * by[0] + to[1] * by[1] > 0) up = fmaxf(up, fmaxf(fminf(long_, floor + kVentFloor - body[1]), 0));
    return fminf(fmaxf(up, -kStep), kStep);
}
// The box with the fence's button stands behind a gutter, and an unseen wall keeps her 1.14 m from it, though the floor goes on for 0.45 m: too far for a finger. Straight before
// it she may go on, over the gutter too, as if the floor did. Nothing of the game's stops her there or has her fall (see she_floats), so she is kept in that piece by this alone.
static const float kWall = 1.14f, kEdge = .42f, kHalf = .55f, kSlack = .03f; // metres from the box: where the wall has her, and how near she may come (the floor ends at 0.72); to either side of its middle
static const float kFenceWay[2] = {-.5f, .866f}; // from there to the box, over the floor
int fence_step(uint64_t player, float by[2]) {
    static float box[2], height;
    static uint64_t led;
    const float* const body = (const float*)(uintptr_t)(player + 0x70);
    if (led != player) {
        const uint64_t uses = AT(uint64_t, USES);
        led = 0;
        for (int i = 0; uses && i < 1024; i++) {
            const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
            if (AT(uint8_t, r + 0xA6) & 4 && is_fence(r) && fabsf(AT(float, r + 0x44) + kStandsAt - body[1]) < .6f) { led = player, box[0] = AT(float, r + 0x40), box[1] = AT(float, r + 0x48), height = body[1]; break; }
        }
        if (!led) return 0;
    }
    const float x = box[0] - body[0], z = box[1] - body[2], off = x * kFenceWay[0] + z * kFenceWay[1], aside = x * kFenceWay[1] - z * kFenceWay[0];
    const float in = by[0] * kFenceWay[0] + by[1] * kFenceWay[1], along = by[0] * kFenceWay[1] - by[1] * kFenceWay[0];
    // In it, or at the wall and on her way in.
    const int inside = off < kWall - kSlack && off > kEdge - .1f && fabsf(aside) < kHalf + .1f, enters = off < kWall + 2 * kSlack && in > 0 && fabsf(aside - along) < kHalf;
    if (!(inside || enters) || fabsf(height - body[1]) > .2f || !she_floats(player)) { led = 0; return 0; }
    const float to = fmaxf(off - in, kEdge), beside = to < kWall ? fminf(fmaxf(aside - along, -kHalf), kHalf) : aside - along;
    const float goes = off - to, across = aside - beside;
    by[0] = goes * kFenceWay[0] + across * kFenceWay[1], by[1] = goes * kFenceWay[1] - across * kFenceWay[0];
    return 1;
}

// ---- a door's keypad ----
// Two films: what it shows, and its numbers. They are those of the one she is near; the first says by its picture (KEYPAD_DISPLAY.GFX) what it waits for.
enum { USE_ICON = 0x447656CD, DENIED = 0x10 };
enum { KEYS_MOST = 8 };
static struct { uint32_t state, heard; float at[3]; int is, keys[KEYS_MOST], count, begun, lit; double asked, shone; } pad;
uint32_t keypad_now(void) { return pad.state; }
int by_keypad(uint64_t use) {
    if (vanilla) return 0;
    const float* const at = (const float*)(uintptr_t)(use + 0x40);
    return pad.is && pad.state && hypotf(at[0] - pad.at[0], at[2] - pad.at[2]) < .3f && fabsf(at[1] - pad.at[1]) < 1.9f; // (its own, and the door's, at the foot)
}
static uint32_t pad_picture(int is) {
    return is >= 19 && is < 34 ? 1 : is >= 111 && is < 121 ? 2 : is >= 50 && is < 77 ? 3 : (is >= 77 && is < 111) || (is >= 121 && is < 154) ? 4 : 0;
}
static uint64_t pad_film(const char* name) {
    const uint64_t all = AT(uint64_t, LAYERS), it = all ? run(LAYER_CALLED, all, P(name), 0) : 0;
    return it && AT(uint8_t, it + 0x18) && AT(uint64_t, it + 0x10) && AT(uint64_t, it + 0xA0) ? it : 0;
}
static void shine_key(const Value* film, int key, const char* how) { const double n = key; invoke(film, how, &n, NULL); }
void keypad_step(const LiveHead* h, const float eye[3]) {
    bar.is = h->bar, memcpy(bar.at, h->bar_at, 12);
    const uint64_t shows = call && eye && (h->pad || pad.begun) ? pad_film("keypad_display") : 0, takes = shows ? pad_film("keypad_control") : 0;
    const int fresh = h->pad && h->keyed != pad.heard;
    if (h->pad) pad.heard = h->keyed, memcpy(pad.at, h->pad_at, 12);
    pad.is = h->pad != 0;
    if (!takes) { pad.state = 0; if (eye) pad.count = pad.begun = 0; return; }
    enter(shows);
    const uint32_t was = pad.state;
    pad.state = pad_picture((int)number_of((const Value*)(uintptr_t)AT(uint64_t, shows + 0xA0), "currentFrame", 0));
    leave();
    if (pad.state != was) {
        fprintf(stderr, "keypad: %u after %u\n", pad.state, was);
        if (pad.state == 2) pad.lit = 5, pad.shone = 0; // (the film lights that one as it begins)
    }
    if (fresh && pad.count < KEYS_MOST && h->key < 10 && (pad.state == 1 || pad.state == 2)) pad.keys[pad.count++] = (int)h->key;
    if (pad.state == 1 && !pad.begun && h->pad && (pad.count || (apart(eye, pad.at) < 1.4f && h->at - pad.asked > 1.5))) {
        // As she comes to it, or by its first number, it begins, as its icon being used would have it: also if she has not found the numbers yet, for which the game would refuse her.
        const uint64_t uses = AT(uint64_t, USES), player = own_player(), over = run(LAYER_CALLED, AT(uint64_t, LAYERS), P("pickupOverlay"), 0);
        uint64_t one = 0;
        float least = .4f;
        for (int i = 0; uses && i < 1024; i++) {
            const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
            const float far = apart((const float*)(uintptr_t)(r + 0x40), pad.at);
            if (AT(uint8_t, r + 0xA6) & 4 && AT(uint32_t, r + 0x58) == USE_ICON && far < least) least = far, one = r;
        }
        if (one && over && player) {
            uint8_t* const is = &AT(uint8_t, one + 0xA6);
            const uint8_t kept_ = *is & DENIED;
            *is &= (uint8_t)~DENIED, AT(uint8_t, over + 0x46C) = 1, run(USE, uses, player, one), *is |= kept_;
            pad.begun = 1, pad.lit = 5, pad.shone = 0, pad.asked = h->at;
        } else pad.count = 0;
    }
    if (pad.begun && pad.state == 1 && h->at - pad.asked > 3) pad.begun = pad.count = 0; // (it is over, or did not begin)
    if (pad.state == 2 && pad.begun) {
        const Value* const film = (const Value*)(uintptr_t)AT(uint64_t, takes + 0xA0);
        enter(takes);
        // The film has one number lit, for a stick that would go from it: here only what was pressed is, for a moment.
        if (pad.lit >= 0 && h->at - pad.shone > .2) shine_key(film, pad.lit, "SetButtonIdle"), pad.lit = -1;
        if (!h->pad || apart(eye, pad.at) > 1.75f) invoke(film, "onBack", NULL, NULL), pad.asked = h->at - 2, pad.count = 0; // (she has walked off)
        else if (pad.count) {
            // (The film hears nothing at first, nor while it says that a code was wrong, and does not tell so: the layer counts what it was given, and is asked again until it does.)
            const uint32_t had = AT(uint32_t, takes + 0x1A8);
            const int key = pad.keys[0];
            shine_key(film, key, "SelectButton");
            if (AT(uint32_t, takes + 0x1A8) != had) {
                memmove(pad.keys, pad.keys + 1, sizeof pad.keys - sizeof *pad.keys), pad.count--;
                if (pad.lit >= 0) shine_key(film, pad.lit, "SetButtonIdle");
                shine_key(film, 5, "SetButtonIdle"), shine_key(film, key, "SetButtonHover");
                pad.lit = key, pad.shone = h->at;
            }
        }
        leave();
    }
    if (pad.state >= 3) pad.count = 0;
    if (pad.state == 4) pad.begun = 0;
}
// ---- the prompt's button ----
// Before the prompt is a field of its own with a word in it that its film shows as the picture of a button: that of using things, A. The left hand's is X, which the film knows from
// reloading: its word is put there instead, and back.
void prompt_hand(int left) {
    static const char* const word_of[2] = {"#use#", "#wpn_rld#"};
    const uint64_t it = call ? pad_film("pickupOverlay") : 0;
    if (!it) return;
    enter(it);
    Value part[4];
    const Value* of = (const Value*)(uintptr_t)AT(uint64_t, it + 0xA0);
    static const char* const way[4] = {"staticPrompt_mc", "mc", "glyph_txt", "text"};
    int got = 0;
    for (; got < 4; got++) if (!member(of, way[got], &part[got])) { got++; break; } else of = &part[got];
    if (got == 4 && (part[3].kind & KIND) == STRING) {
        const char* const is = part[3].kind & HELD ? *(const char* const*)(uintptr_t)part[3].is.at : (const char*)(uintptr_t)part[3].is.at;
        static char told[256];
        if (getenv("ISO_USES") && is && strncmp(told, is, sizeof told - 1)) snprintf(told, sizeof told, "%s", is), fprintf(stderr, "prompt: '%s'\n", is);
        const char* const at = is ? strstr(is, word_of[!left]) : NULL;
        char now_[256];
        if (at && strlen(is) + 8 < sizeof now_) {
            Value v;
            value(&v);
            snprintf(now_, sizeof now_, "%.*s%s%s", (int)(at - is), is, word_of[left], at + strlen(word_of[!left]));
            v.kind = STRING, v.is.at = P(now_);
            call(its(&part[2], 0x30), (const uint64_t[8]){part[2].owner, part[2].is.at, P("text"), P(&v), (part[2].kind & KIND) == SHOWN});
        }
    }
    while (got--) value_end(&part[got]);
    leave();
}
// A finger on the screen of one that is off, or on a button of the world, uses it as the pad's button would, if it can be used now.
void terminal_press(const LiveHead* h) {
    static uint32_t heard;
    const uint64_t uses = AT(uint64_t, USES), all = AT(uint64_t, LAYERS), player = own_player();
    if (h->presses == heard) return;
    heard = h->presses;
    if (!call || !uses || !all || !player || !own_first_person() || own_paused() || !h->on || AT(int32_t, uses + 0x2C0E0) == 6) return;
    uint64_t one = 0;
    float least = .7f;
    for (int i = 0; i < 1024; i++) {
        const uint64_t r = uses + 0x78 + 0xB0 * (uint64_t)i;
        const float far = apart((const float*)(uintptr_t)(r + 0x40), h->touch);
        if ((AT(uint8_t, r + 0xA6) & 0x47) == 7 && (terminal_icon(r) || by_touch(r) || by_hand(h, r, i)) && far < least) least = far, one = r;
    }
    const uint64_t over = run(LAYER_CALLED, all, P("pickupOverlay"), 0);
    if (one && over) AT(uint8_t, over + 0x46C) = 1, run(USE, uses, player, one); // (it takes that as the button's)
}
void terminal_step(const LiveHead* h, const float eye[3]) {
    roll = 0;
    if (call) look_for_used(h->at);
    const uint64_t it = call && eye ? layer() : 0;
    const int on = it && AT(uint8_t, it + 0x44) && AT(uint8_t, it + 0x18) && AT(uint64_t, it + 0x10) && AT(uint64_t, it + 0xA0);
    if (!on) {
        if (eye) memset(&now, 0, sizeof now), opened = part = 0, page_was = lit = -1, grabbed = -1, touching = h->screen, ended = 0;
        return;
    }
    if (!now.state) now.state = 1, where(eye, h->at);
    if (now.state == 3 || (now.state == 2 && apart(eye, now.at) > kFar)) {
        // She has walked off: a folder is closed and then it, as its button does. (While it comes on nothing closes it: that is waited for.)
        if (now.state == 3 && h->at - ended < 2) return;
        ended = h->at;
        if (opened) key(it, KEY_B);
        key(it, KEY_B);
        opened = 0, now.state = 3, now.over = 0;
        return;
    }
    // The bar that tells which button does what: gone, as the game itself has it go (0xCC2F20). No button does.
    const uint64_t over = run(LAYER_CALLED, AT(uint64_t, LAYERS), P("pickupOverlay"), 0);
    if (over && AT(uint8_t, over + 0x4AA)) AT(uint8_t, over + 0x4AC) = 0, AT(uint8_t, over + 0x4AD) = 1, AT(uint8_t, over + 0x4AA) = 0;
    touch(it, h, eye);
    if (now.state == 1 && now.picture <= 2 && apart(eye, now.at) > kFar) enter(it), invoke((const Value*)(uintptr_t)AT(uint64_t, it + 0xA0), "Close", NULL, NULL), leave(); // (it has not begun: that closes it)
}
// The game tells it how far the right stick is pushed, once that is another than before.
static float stick_kept;
static uint64_t stick(void) { const uint64_t pad = AT(uint64_t, WORLD + 0x1878); return pad ? pad + 0x1688 : 0; }
void terminal_roll(void) {
    const uint64_t at = stick();
    if (at) stick_kept = AT(float, at), AT(float, at) = roll;
}
void terminal_rolled(void) { const uint64_t at = stick(); if (at) AT(float, at) = stick_kept; }
