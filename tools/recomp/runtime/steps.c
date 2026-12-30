// The steps the game's main thread takes each frame (docs/SCENE.md): how long each is, and which are left out.
//   ISO_STEPS=1            says every five seconds what each took
//   ISO_FAR=<metres>      people farther from her than that take turns at the costly half of their animation (40; 0: nobody does)
//   ISO_LEAVE_OUT="name …"  leaves out others than the usual (a name of the table; "none": none)
#include "steps.h"
#include "quest.h"
#include "own_view.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const struct { uint32_t at; const char* name; } steps[] = {
    {0xb99a30, "start_next_frame"}, {0xb99a60, "player_camera_update"}, {0xbf98f0, "camera_update"}, {0xb99aa0, "camera_pre_update"},
    {0xb99b60, "matrixstack_transfer_open"}, {0xb99b80, "matrixstack_transfer_close"}, {0xb99b20, "scaleform_update"},
    {0xc35890, "character_build_start_primary_animation"}, {0xb99270, "character_build_wait_for_primary_animation"},
    {0xc358e0, "character_build_secondary_animation"}, {0xb99280, "character_build_finalise_animation"}, {0xc35930, "character_ik_and_ragdoll"},
    {0xb99260, "character_process_synchronize"}, {0xb99bc0, "animation_manager_update"}, {0xb99c00, "character_transfer_setup"},
    {0xb99c20, "character_transfer_copy"}, {0xb99c50, "controller_update"}, {0xb9b8f0, "ai_start_think"}, {0xc19860, "ai_process_activities"},
    {0xc23060, "ai_combat_manager_main"}, {0xb9bbd0, "ai_character_loco_pre_havok"}, {0xb9bfd0, "ai_character_loco_post_havok"},
    {0xb9b8b0, "ai_end_think"}, {0xc35a90, "ai_character_display_actions"}, {0xb99cd0, "net_ai_update"}, {0xb99cf0, "netz_dispatch"},
    {0xc37e40, "ai_character_logic_actions"}, {0xc35b70, "main_thread_character_processing"}, {0xc28c30, "havok_pre_character_update"},
    {0xb9bd00, "havok_update_dynamic_objects"}, {0xb9bda0, "havok_process_raycasts"}, {0xb9c000, "havok_update_world"},
    {0xc33c00, "havok_post_character_update"}, {0xb99e20, "effect_manager_update"}, {0xb99e50, "calculate_povs"}, {0xb99e80, "software_z_kick"},
    {0xb99ea0, "software_z_wait"}, {0xb99ec0, "build_pre_main_render_lists"}, {0xb99f80, "sort_pre_main_render_lists"},
    {0xb99f00, "build_main_render_list"}, {0xb99fa0, "sort_main_render_list"}, {0xb99f40, "build_shadows_render_lists"},
    {0xb99fd0, "sort_shadows_render_lists"}, {0xb9af80, "build_shadow_context_commandlist0"}, {0xb9b000, "build_shadow_context_commandlist1"},
    {0xb9b080, "build_shadow_context_commandlist2"}, {0xb9b100, "build_shadow_context_commandlist3"}, {0xb9a240, "radiosity_prepare_common"},
    {0xb9a260, "radiosity_prepare_direct"}, {0xb9a280, "radiosity_prepare_indirect"}, {0xb9a020, "render_begin_scene"},
    {0xb9a050, "render_extract_probes"}, {0xb9a070, "render_pre_main_pov"}, {0xb99290, "render_shadows_pov"}, {0xb9a090, "render_begin_main_pov"},
    {0xb9a0b0, "render_gather_lights_main_pov"}, {0xb9a0d0, "render_solids_main_pov"}, {0xb9a160, "render_lights_main_pov"},
    {0xb9a180, "render_distorsion_main_pov"}, {0xb9a1a0, "render_velocity_main_pov"}, {0xb9a1c0, "render_alpha_main_pov"},
    {0xb9a1e0, "render_end_main_pov"}, {0xb9a340, "render_stereo_eye"}, {0xb9a200, "render_end_scene"}, {0xb99930, "process_rsx_audio_pass_1"},
    {0xb9a220, "cpu_light_sampler_update"}, {0xb99980, "entity_manager_tick"}, {0xc269f0, "pickup_manager_tick"}, {0xb99d50, "entity_manager"},
    {0xb9aed0, "zone_manager"}, {0xb9a390, "effect_update"}, {0xb99d10, "dynamic_effects_update"}, {0xbcddf0, "pause_mode_process"},
    {0xb99df0, "file_io_update"}, {0xba3900, "main_frame_end"}, {0xb9a3c0, "cover_per_frame_update"}, {0xb99dd0, "pathfinding_path_queue_update"},
    {0xb999a0, "sound_update"}, {0xb9a720, "ai_job_system_update"}, {0xb99ba0, "defragment_and_compact_heaps"}, {0xc2b660, "platform_update"},
};
enum { STEPS = sizeof steps / sizeof *steps };
// What only its own picture of the world needs. We draw that ourselves, and nothing of it is ever seen.
static const char usual[] = "render_solids_main_pov render_lights_main_pov render_alpha_main_pov render_velocity_main_pov render_distorsion_main_pov render_extract_probes "
                            "render_gather_lights_main_pov build_shadows_render_lists sort_shadows_render_lists render_shadows_pov "
                            "radiosity_prepare_common radiosity_prepare_direct radiosity_prepare_indirect software_z_kick";

// Its solid objects, but for the drawing: others wait for what is opened and closed around that.
static uint64_t (*guest)(uint64_t, uint64_t, uint64_t, uint64_t);
static void no_solids(void) {
    const uint64_t lock = *(const uint64_t*)0x4786DE8, view = *(const uint32_t*)0x4024D50;
    guest(0x181C970, lock, 0, 0);
    guest(0x1228440, guest(0x1233E60, 0, 0, 0) + 0xE300, 0, 0);
    guest(0x11A3470, view, 0, 0);
    guest(0x11A3250, view, 0, 0);
    guest(0x1228510, guest(0x1233E60, 0, 0, 0) + 0xE300, 0, 0);
    guest(0x181CA10, lock, 0, 0);
}

// The light that goes round, but for the working out. A level that has it in several pieces (the second one, first of all) reads them as she comes
// near, each into the same few buffers, and waits in the middle of a frame until the last piece was taken out of them. Only that is done.
static void no_bounce(void) { guest(0x1241720, guest(0x1233E60, 0, 0, 0) + 0x1A80, 0, 0); }

// What hides what: it has its workers draw the level's occluders in software, for each of its views, and the main thread waits for them (software_z_wait), so as to
// leave out of its lists what is behind them. Those lists are for the picture that nobody sees. So it is done as the game does with that switched off: each view is told
// that nothing is hidden, no work is given out, and there is nothing to wait for.
static void none_hidden(void) {
    const uint64_t views = *(const uint64_t*)(guest(0x1233E60, 0, 0, 0) + 0xF2B0);
    for (int i = 0; views && i < *(const uint8_t*)(views + 0x110); i++) {
        const uint64_t view = *(const uint64_t*)(views + 0x10 + 8ul * i), hides = view ? *(const uint64_t*)(view + 0x328) : 0;
        if (hides) *(uint8_t*)(hides + 0xD0) = 0;
    }
}

// The game finishes everybody's pose each frame (what goes over the first animation, then feet, hands and cloth), wherever in the level they are: in the
// second one five people, 90 to 180 m off, and her. Of those that are far one has their turn each frame. Their first animation and all they do goes on as ever.
// A step takes those that are in state 3; the others are in another for as long as it goes.
enum { PEOPLE = 0x4024F60, IS_THERE = 3, NOT_NOW = 0x7003, MOST = 18 };
static float far_off = 40;
static uint32_t* put_aside[MOST];
static int aside, turn, on_turn, were_far;
static void some_wait(int first) {
    const uint64_t her = own_player(), all = *(const uint64_t*)PEOPLE, list = all ? *(const uint64_t*)(all + 0x10) : 0;
    aside = 0;
    if (!her || !list) return;
    const float* const at = (const float*)(her + 0x70);
    const uint32_t count = *(const uint32_t*)(list + 0x5560);
    if (first) turn++, on_turn = were_far ? turn % were_far : 0;
    int is_far = 0;
    for (uint32_t i = 0; i < count && i < 64; i++) {
        const uint32_t which = *(const uint32_t*)(list + 0x5564 + 8ul * i + 4);
        uint32_t* const state = (uint32_t*)(list + 0x460 + 0x240ul * which);
        if (*state != IS_THERE) continue;
        const uint64_t who = *(const uint64_t*)((uint64_t)state + 0x190); // (the person itself, as own_player() gives her: its place is at +0x70)
        if (!who || who == her) continue;
        const float* const is = (const float*)(who + 0x70);
        const float x = is[0] - at[0], y = is[1] - at[1], z = is[2] - at[2];
        if (x * x + y * y + z * z < far_off * far_off) continue;
        if (is_far++ != on_turn && aside < MOST) put_aside[aside++] = state, *state = NOT_NOW;
    }
    were_far = is_far;
}
static void secondary_begins(void) { some_wait(1); }
static void ik_begins(void) { some_wait(0); }
static void all_again(void) { while (aside) if (*put_aside[--aside] == NOT_NOW) *put_aside[aside] = IS_THERE; }

static double wall(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static double began, spent[STEPS], said;
static int times[STEPS];
static void begin(void) { began = wall(); }
static void end(int i) {
    const double now = wall();
    spent[i] += now - began, times[i]++;
    if (i || now - said < 5000) return;
    double all = 0;
    for (int k = 0; k < STEPS; k++) all += spent[k];
    dprintf(2, "steps: %d frames, %.1f ms of steps each:", times[0], all / times[0]);
    for (int most, n = 0; n < 24; n++) {
        most = 0;
        for (int k = 1; k < STEPS; k++) if (spent[k] > spent[most]) most = k;
        if (spent[most] / times[0] < 0.05) break;
        dprintf(2, " %s %.2f", steps[most].name, spent[most] / times[0]), spent[most] = 0;
    }
    dprintf(2, "\n");
    memset(spent, 0, sizeof spent), memset(times, 0, sizeof times), said = now;
}
#define END(i) static void end_##i(void) { if (i < STEPS) end(i); }
#define ENDS(t) END(t##0) END(t##1) END(t##2) END(t##3) END(t##4) END(t##5) END(t##6) END(t##7) END(t##8) END(t##9)
END(0) END(1) END(2) END(3) END(4) END(5) END(6) END(7) END(8) END(9) ENDS(1) ENDS(2) ENDS(3) ENDS(4) ENDS(5) ENDS(6) ENDS(7) ENDS(8)
#define NAMES(t) end_##t##0, end_##t##1, end_##t##2, end_##t##3, end_##t##4, end_##t##5, end_##t##6, end_##t##7, end_##t##8, end_##t##9
static void (*const ends[])(void) = {end_0, end_1, end_2, end_3, end_4, end_5, end_6, end_7, end_8, end_9, NAMES(1), NAMES(2), NAMES(3), NAMES(4), NAMES(5), NAMES(6), NAMES(7), NAMES(8)};

static int named(const char* list, const char* name) {
    const size_t n = strlen(name);
    for (const char* at = list; (at = strstr(at, name)); at += n) if ((at == list || at[-1] == ' ') && (at[n] == ' ' || !at[n])) return 1;
    return 0;
}
int steps_begin(int (*around)(uint64_t, void (*)(void), void (*)(void)), int (*instead)(uint64_t, void (*)(void)), uint64_t (*call)(uint64_t, uint64_t, uint64_t, uint64_t)) {
    const char* const list = getenv("ISO_LEAVE_OUT") ? getenv("ISO_LEAVE_OUT") : usual;
    guest = call;
    if (getenv("ISO_FAR")) far_off = (float)atof(getenv("ISO_FAR"));
    if (far_off > 0 && (!around(0xc358e0, secondary_begins, all_again) || !around(0xc35930, ik_begins, all_again))) dprintf(2, "steps: everybody is animated in full\n");
    for (int i = 0; i < STEPS; i++) {
        void (*const all)(void) = !strcmp(steps[i].name, "render_solids_main_pov") ? no_solids : !strcmp(steps[i].name, "radiosity_prepare_common") ? no_bounce : !strcmp(steps[i].name, "software_z_kick") ? none_hidden : NULL;
        if (named(list, steps[i].name) && !instead(steps[i].at, all)) return dprintf(2, "steps: no %s\n", steps[i].name), 0;
        if (getenv("ISO_STEPS") && !around(steps[i].at, begin, ends[i])) dprintf(2, "steps: %s is not measured\n", steps[i].name);
    }
    return 1;
}
