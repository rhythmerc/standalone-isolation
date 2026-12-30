// The map viewer: a level of the player's install in a window. WASD and the mouse or a gamepad; Space and Ctrl up and
// down, Shift faster, - and = the exposure, L the lights off. --shot takes a picture and ends. --xr: in the headset, the
// left stick to move where the head looks, the right one to turn and to rise and sink.
#include "render/dynamic_resolution.h"
#include "render/gpu_timer.h"
#include "render/grade.h"
#include "render/meter.h"
#include "render/smoothing.h"
#include "viewer/levels.h"
#include "viewer/debug_panel.h"
#include "viewer/game_host.h"
#include "viewer/screen_place.h"
#include "viewer/first_person.h"
#include "viewer/moments.h"
#include "viewer/touch_pad.h"
#include "viewer/crawl.h"
#include "viewer/labels.h"
#include "viewer/ladder.h"
#include "viewer/wheel.h"
#include "viewer/hint.h"
#include "viewer/use_hands.h"
#if GT3R_XR
#include "xr/xr_session.h"
#endif

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#ifdef SDL_PLATFORM_ANDROID
#include <android/native_window_jni.h>
#include <unistd.h>
#endif

using namespace iso;

namespace {
constexpr const char* kKept = "display.txt"; // (the Quest app's, in its files)

struct Options { Effects effects; float health = -1, health_beat = -1, health_frame = 0; bool own_fire = false, missing = false, late = false; float exposure = 0; /* 0: as the game finds it */ std::filesystem::path level; std::string shot, live, people, game, player; std::vector<std::string> game_settings; std::string press, go, orders, try_hands, try_moves, try_thing, try_screen, try_use, try_grips; double try_particles = 0, try_stop = 0; float try_button[2] = {}; Quality quality = kHere; int live_at = 0, live_run = 0, try_scroll = 0; std::string shot_motion; bool movers = true, moves_everywhere = false; gr::Vec3 at; float heading = 0, pitch = 0; int width = 1600, height = 900, msaa = 4, frames = 0, foveation = 0; float eye_scale = 1; int check = 0; bool xr = false, half_rate = true; bool taa = false, space_warp = false, check_shimmer = false, panel = false, check_display = false, dynamic = false, check_dynamic = false, made_head = false, still = false; float field = 0; bool check_sizes = false; float check_turn = 0; bool upscale = false; float dynamic_room = 0.1f, dynamic_least = 0.5f, part = 0, shown = 1; Sharpening sharpening = Sharpening::Off; float rcas = 0.5f; bool qsr_quality = true; std::string trace; Comfort comfort; SmoothingOptions temporal; Culling culling; int bounce_parts = 8; Look look; ShadowOptions shadows; bool torch = false, lenses = true; float try_lenses = 0; int refresh = 72; };

// What a quality says, where it is used.
void use(Options& o) {
    o.temporal.particles = o.quality.particles, o.temporal.smoke = o.quality.smoke, o.temporal.least_smoke = o.quality.least_smoke, o.temporal.coarse_edges = o.quality.coarse_edges, o.temporal.corners = o.quality.samples == 9;
    o.shadows.lamp_side = o.quality.lamp_map, o.shadows.by_turns = o.quality.lamp_turns, o.culling.smallest = o.quality.smallest, o.culling.lamps = o.quality.lamps;
}

Options read_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&] { if (++i >= argc) throw std::runtime_error(a + " needs a value"); return argv[i]; };
        if (a == "--shot") o.shot = next();
        else if (a == "--at") { if (std::sscanf(next(), "%f,%f,%f", &o.at.x, &o.at.y, &o.at.z) != 3) throw std::runtime_error("--at x,y,z"); }
        else if (a == "--game") o.game = next(), o.player = next(); // the game's libraries, the install
        else if (a == "--game-set") o.game_settings.push_back(next());
        else if (a == "--trace") o.trace = next(); // (a line a frame: where the eyes are, and where the game's camera is)
        else if (a == "--press") o.press = next(); // the controllers, by themselves: "62:up*3 66:menu 68:a*0.2" (seconds from the start; class Presses)
        else if (a == "--go") o.go = next(); // walks by itself while the player has control, with --turn smooth: "4.3,10.4 5.6,10.2*8" (x and z, seconds to stay)
        else if (a == "--orders") o.orders = next(); // a file looked at while it runs: a line "go <as --go>" "press <as --press, own+ from now>", "look <degrees up, for the game>" or "movers 0" does that next
        else if (a == "--live") o.live = next();
        else if (a == "--own-fire") o.own_fire = true; // (with --live)
        else if (a == "--live-run") o.live_run = std::atoi(next()); // so many of its last frames drawn one after another
        else if (a == "--missing") o.missing = true; // lists what the game shows and we do not draw: in a recording (--live), else of all that the level's files place
        else if (a == "--no-movers") o.movers = false;
        else if (a == "--moves-everywhere") o.moves_everywhere = true; // (Smoothing::everywhere)
        else if (a == "--people") o.people = next(); // (put_people, at --live-at)
        else if (a == "--field") o.field = std::strtof(next(), nullptr);
        else if (a == "--live-at") o.live_at = std::atoi(next());
        else if (a == "--heading") o.heading = std::strtof(next(), nullptr);
        else if (a == "--pitch") o.pitch = std::strtof(next(), nullptr);
        else if (a == "--exposure") o.exposure = std::max(std::strtof(next(), nullptr), 0.01f);
        else if (a == "--grade") { const std::string how = next(); if (how != "game" && how != "plain") throw std::runtime_error("--grade game or plain"); o.look.graded = how == "game"; }
        else if (a == "--ambient") o.look.ambient = std::strtof(next(), nullptr);
        else if (a == "--msaa") o.msaa = std::atoi(next());
        else if (a == "--frames") o.frames = std::atoi(next());
        else if (a == "--size") { if (std::sscanf(next(), "%dx%d", &o.width, &o.height) != 2) throw std::runtime_error("--size WxH"); }
        else if (a == "--no-occlusion") o.culling.occlusion = false;
        else if (a == "--forms") o.culling.forms = std::clamp(std::atoi(next()), 0, 3);
        else if (a == "--no-lods") o.culling.lods = false;
        else if (a == "--no-face-culling") o.culling.faces = false;
        else if (a == "--lod-scale") o.culling.lod_scale = std::strtof(next(), nullptr);
        else if (a == "--check-culling") o.check = std::atoi(next());
        else if (a == "--taa") o.taa = true;
        else if (a == "--no-taa") o.taa = false;
        else if (a == "--space-warp") o.space_warp = true;
        else if (a == "--no-space-warp") o.space_warp = false;
        else if (a == "--upscale") o.upscale = true;
        else if (a == "--no-upscale") o.upscale = false;
        else if (a == "--enlarge") next(); // (gone: how much larger at most the picture was made than it is drawn; a kept display.txt may have it)
        else if (a == "--up-near") o.temporal.up_near = std::strtof(next(), nullptr);
        else if (a == "--taa-blend") o.temporal.blend = std::strtof(next(), nullptr);
        else if (a == "--taa-moving") o.temporal.moving = std::strtof(next(), nullptr);
        else if (a == "--taa-speed") o.temporal.speed = std::strtof(next(), nullptr);
        else if (a == "--taa-keep") o.temporal.keep = std::strtof(next(), nullptr);
        else if (a == "--sharpen") {
            const std::string how = next();
            if (how != "off" && how != "rcas" && how != "qsr") throw std::runtime_error("--sharpen off, rcas or qsr");
            o.sharpening = how == "rcas" ? Sharpening::Rcas : how == "qsr" ? Sharpening::Qsr : Sharpening::Off;
        }
        else if (a == "--rcas") o.rcas = std::strtof(next(), nullptr);
        else if (a == "--qsr-quality") o.qsr_quality = true;
        else if (a == "--qsr-fast") o.qsr_quality = false;
        else if (a == "--dynamic") o.dynamic = true;
        else if (a == "--no-dynamic") o.dynamic = false;
        else if (a == "--dynamic-least") o.dynamic_least = std::strtof(next(), nullptr);
        else if (a == "--faint-turns") next(); // (gone; a kept display.txt may have it)
        else if (a == "--shown") o.shown = std::strtof(next(), nullptr); // (--check-shimmer: and enlarged to so much of a side only, which a compositor stretches)
        else if (a == "--part") o.part = std::strtof(next(), nullptr); // (held at this scale, whatever the load)
        else if (a == "--check-dynamic") o.check_dynamic = true;       // (another size every 8 frames)
        else if (a == "--made-head") o.made_head = true; // (turning by the frame's number, so that two runs can be compared)
        else if (a == "--panel") o.panel = true;
        else if (a == "--check-display") o.check_display = true;
        else if (a == "--shot-motion") o.shot_motion = next(); // (space warp's picture of motion, with --shot and --taa)
        else if (a == "--taa-fall") o.temporal.fall = std::strtof(next(), nullptr);
        else if (a == "--taa-trusted") o.temporal.trusted = std::strtof(next(), nullptr);
        else if (a == "--taa-floor") o.temporal.floor = std::strtof(next(), nullptr);
        else if (a == "--taa-spread") o.temporal.spread = std::strtof(next(), nullptr);
        else if (a == "--texture-bias") o.temporal.bias = std::strtof(next(), nullptr);
        else if (a == "--check-sizes") o.check_sizes = o.taa = true, o.check_turn = std::strtof(next(), nullptr);
        else if (a == "--check-shimmer") o.check = std::atoi(next()), o.check_shimmer = true;
        else if (a == "--xr") o.xr = true;
        else if (a == "--full-rate") o.half_rate = false;
        else if (a == "--eye-scale") o.eye_scale = std::strtof(next(), nullptr);
        else if (a == "--foveation") o.foveation = std::atoi(next());
        else if (a == "--turn") o.comfort.snap = std::string(next()) != "smooth";
        else if (a == "--turn-step") o.comfort.step = std::strtof(next(), nullptr);
        else if (a == "--turn-speed") o.comfort.turn_speed = std::strtof(next(), nullptr);
        else if (a == "--walk-straight") o.comfort.straight = std::strtof(next(), nullptr);
        else if (a == "--walk-by") { const std::string by = next(); o.comfort.walk_by = by == "off" ? 1 : by == "primary" ? 2 : 0; }
        else if (a == "--torch") o.torch = true;
        else if (a == "--no-torch") o.torch = false;
        else if (a == "--refresh") o.refresh = std::atoi(next());
        else if (a == "--body") o.comfort.body = true;
        else if (a == "--no-body") o.comfort.body = false;
        else if (a == "--hands") o.comfort.hands = true;
        else if (a == "--no-hands") o.comfort.hands = false;
        else if (a == "--flat-scenes") o.comfort.flat = true;
        else if (a == "--blink") o.comfort.blink = true;
        else if (a == "--no-blink") o.comfort.blink = false;
        else if (a == "--cards") o.comfort.cards = true;
        else if (a == "--no-cards") o.comfort.cards = false;
        else if (a == "--things") o.comfort.things = true;
        else if (a == "--no-things") o.comfort.things = false;
        else if (a == "--wheel") o.comfort.wheel = true;
        else if (a == "--no-wheel") o.comfort.wheel = false;
        else if (a == "--no-ladders") o.comfort.ladders = false;
        else if (a == "--ladder-shift") o.comfort.ladder_shift = true;
        else if (a == "--no-solid-ladders") o.comfort.ladder_solid = false;
        else if (a == "--ladder-blink") o.comfort.ladder_shift = false;
        else if (a == "--crawl") o.comfort.vents = true;
        else if (a == "--no-crawl") o.comfort.vents = false;
        else if (a == "--crawl-stick") o.comfort.vent_stick = true;
        else if (a == "--knows-vents") o.comfort.knows_vents = true;
        else if (a == "--eyes-crawling") o.comfort.crawling = std::clamp(std::strtof(next(), nullptr), 0.4f, 0.9f);
        else if (a == "--wheel-ray") o.comfort.wheel_ray = true;
        else if (a == "--wheel-to-hand") o.comfort.wheel_to_hand = true;
        else if (a == "--wheel-to-eyes") o.comfort.wheel_to_hand = false;
        else if (a == "--calls") o.comfort.calls = true;
        else if (a == "--no-calls") o.comfort.calls = false;
        else if (a == "--no-wheel-ray") o.comfort.wheel_ray = false;
        else if (a == "--no-creaks") o.comfort.creaks = false;
        else if (a == "--creak-loud") o.comfort.creak_loud = std::clamp(std::stof(next()), 0.0f, 1.0f);
        else if (a == "--knows-flares") o.comfort.knows_flares = true;
        else if (a == "--knows-stash") o.comfort.knows_stash = true;
        else if (a == "--flares") o.comfort.flares = true;
        else if (a == "--no-flares") o.comfort.flares = false;
        else if (a == "--own-flares") o.comfort.own_flares = true;
        else if (a == "--game-flares") o.comfort.own_flares = false;
        else if (a == "--hand-size") o.comfort.hand_size = std::clamp(std::strtof(next(), nullptr), 0.8f, 1.5f);
        else if (a == "--eyes-standing") o.comfort.standing = std::clamp(std::strtof(next(), nullptr), 1.0f, 2.0f);
        else if (a == "--eyes-crouched") o.comfort.crouched = std::clamp(std::strtof(next(), nullptr), 0.4f, 1.2f);
        else if (a == "--hand-lean") o.comfort.hand_lean = std::strtof(next(), nullptr);
        else if (a == "--try-grips") o.try_grips = next(); // (a folder: a picture of every loose thing of the level in the right hand, from two sides)
        else if (a == "--still") o.still = true; // (on the headset: the eyes stay where --at and --heading have them, whatever the head does, to measure one picture)
        else if (a == "--try-button") { if (std::sscanf(next(), "%f,%f", &o.try_button[0], &o.try_button[1]) != 2) throw std::runtime_error("--try-button MILLIMETRES,GLOW"); } // (without the game: the buttons for a finger so far in, and shining so much)
        else if (a == "--try-stop") o.try_stop = std::strtod(next(), nullptr); // (with the next: they are stopped then)
        else if (a == "--try-particles") o.try_particles = std::strtod(next(), nullptr); // (without the game: every system of particles that can be drawn, so many seconds after its start, going on with --frames)
        else if (a == "--try-use") o.try_use = next(); // (X,Y,Z: what can be used there, in the game's world, glows)
        else if (a == "--try-thing") o.try_thing = next(); // (NAME,near|held|far|drop|throw[,left]: a hand goes to the nearest loose thing of that name; the picture is of it then)
        else if (a == "--try-scroll") o.try_scroll = std::atoi(next()); // (and its pattern goes up by so many lines a frame, to be where it is without this in the last)
        else if (a == "--try-screen") o.try_screen = next(); // (X,Y,D: the nearest terminal shows a pattern of its stage, and the right hand points at that place of it from D metres; 0 touches it)
        else if (a == "--try-hands") o.try_hands = next(); // (without a headset: the left and the right hand before the eyes, their fingers bent so far, and a card in the right, so opaque: "0,1,0.4")
        else if (a == "--try-moves") o.try_moves = next(); // (the same, moving through --frames: "grip", "wave", or "over", which ends with the card before the hand; "grip,held": how that ends, still)
        else if (a == "--albedo") o.look.albedo = true;
        else if (a == "--particles") o.quality.particles = std::clamp(std::strtof(next(), nullptr), 0.1f, 1.0f); // (water and the like: their picture's size, of what is shown, a side)
        else if (a == "--anisotropy") o.quality.anisotropy = std::atoi(next());
        else if (a == "--cell-lamps") o.quality.lamps = std::clamp(std::atoi(next()), 1, 1024);
        else if (a == "--lamp-map") { const int n = std::atoi(next()); if (n != 512 && n != 1024 && n != 2048) throw std::runtime_error("--lamp-map 512, 1024 or 2048"); o.quality.lamp_map = n; }
        else if (a == "--samples") { const int n = std::atoi(next()); if (n != 5 && n != 9) throw std::runtime_error("--samples 5 or 9"); o.quality.samples = n; }
        else if (a == "--smoke-cover") o.quality.smoke = std::max(std::strtof(next(), nullptr), 0.0f); // (how many times over smoke may cover the view before its picture gets smaller; 0: as often as it likes)
        else if (a == "--least-smoke") o.quality.least_smoke = std::clamp(std::strtof(next(), nullptr), 0.2f, 1.0f); // (and how small, a side, of what it is else)
        else if (a == "--puffs") o.quality.puffs = std::clamp(std::strtof(next(), nullptr), 0.1f, 1.0f); // (and what share of its puffs is drawn there)
        else if (a == "--lamp-turns") o.quality.lamp_turns = std::atoi(next()) != 0;
        else if (a == "--coarse-edges") o.quality.coarse_edges = std::atoi(next()) != 0;
        else if (a == "--smallest") o.quality.smallest = std::clamp(std::strtof(next(), nullptr), 0.0f, 0.1f);
        else if (a == "--movement") { const std::string to = next(); if (to != "half" && to != "whole") throw std::runtime_error("--movement half or whole"); o.quality.movement = to == "whole"; }
        else if (a == "--glow") o.quality.glow = std::clamp(std::strtof(next(), nullptr), 0.1f, 1.0f); // (a flare's in the hand: how far out it is drawn, of its ball)
        else if (a == "--no-lenses") o.lenses = false; // (what no lens shows is drawn too)
        else if (a == "--try-lenses") o.try_lenses = std::strtof(next(), nullptr); // (as if they showed a circle, of this tangent, and no more)
        else if (a == "--quality") { const std::string to = next(); if (to != "quest" && to != "pc") throw std::runtime_error("--quality quest or pc"); o.quality = to == "pc" ? kPc : kQuest; }
        else if (a == "--bounce") o.look.bounce = std::strtof(next(), nullptr);
        else if (a == "--bounce-ambient") o.look.bounce_ambient = std::strtof(next(), nullptr);
        else if (a == "--shadows") o.shadows.lamps = std::atoi(next()) != 0;
        else if (a == "--torch-shadows") o.shadows.torch = std::atoi(next()) != 0;
        else if (a == "--torch-map") { const int side = std::atoi(next()); o.shadows.torch_side = side < 768 ? 512 : side < 1536 ? 1024 : 2048; }
        else if (a == "--shadow-filter") { const std::string how = next(); if (how != "sharp" && how != "soft") throw std::runtime_error("--shadow-filter sharp or soft"); o.shadows.filter = how == "soft"; }
        else if (a == "--no-particles") o.effects.particles = false;
        else if (a == "--no-smoke-shadows") o.effects.smoke_shadows = false;
        else if (a == "--round-smoke") o.effects.round_smoke = true;
        else if (a == "--flare-smoke") o.effects.flare_smoke = true;
        else if (a == "--flare-parts") o.effects.flare = std::stoi(next()); // (Effects::FlarePart)
        else if (a == "--no-fog") o.effects.fog = false;
        else if (a == "--no-air") o.effects.air = false;
        else if (a == "--no-shafts") o.effects.shafts = false;
        else if (a == "--no-clothes") o.effects.clothes = false;
        else if (a == "--no-helmet-shade") o.effects.helmet = false;
        else if (a == "--no-housings") o.effects.housings = false;
        else if (a == "--no-face-shade") o.effects.face_shade = false;
        else if (a == "--no-planets") o.effects.planets = false;
        else if (a == "--no-watch") o.effects.watch = false;
        else if (a == "--health") std::sscanf(next(), "%f,%f,%f", &o.health, &o.health_beat, &o.health_frame); // (for a look at her watch: in place of the game's; and at which moment of its heart's beat, 0..1; which goes on by so much with each frame)
        else if (a == "--no-probes") o.effects.probes = false;
        else if (a == "--no-mixed") o.temporal.mixed = false;
        else if (a == "--smoke-first") o.temporal.smoke_first = std::atoi(next()) != 0;
        else if (a == "--wafts") o.temporal.wafts = std::strtof(next(), nullptr);
        else if (a == "--fog-first") o.temporal.fog_first = std::atoi(next()) != 0;
        else if (a == "--sparks") o.temporal.sparks = std::clamp(std::atoi(next()), 0, 2);
        else if (a == "--dynamic-room") o.dynamic_room = std::clamp(float(std::atof(next())), 0.02f, 0.4f);
        else if (a == "--smoke-depths") o.temporal.depths = std::clamp(std::atoi(next()), 0, 3);
        else if (a == "--late-scenes") o.late = true;
        else if (a == "--no-labels") o.effects.labels = false;
        else if (a == "--no-steady-smoke") o.effects.steady_smoke = false;
        else if (a == "--no-smoke-stays") o.effects.smoke_stays = false;
        else if (a == "--bounce-parts") o.bounce_parts = std::atoi(next());
        else if (a == "--reflections") {
            const std::string how = next();
            if (how != "off" && how != "game" && how != "room") throw std::runtime_error("--reflections off, game or room");
            o.look.reflections = how == "off" ? Reflections::Off : how == "game" ? Reflections::AsGame : Reflections::InRoom;
        }
        else if (a[0] == '-') throw std::runtime_error("unknown option " + a);
        else o.level = a;
    }
    if (o.level.empty() && o.game.empty()) throw std::runtime_error("viewer <level folder> [--at x,y,z] [--heading d] [--pitch d] [--exposure e] [--grade game|plain] [--ambient a] [--albedo] [--reflections off|game|room] [--bounce strength] [--bounce-ambient a] [--bounce-parts frames] [--shot out.ppm] [--no-occlusion] [--no-lods] [--no-face-culling] [--lod-scale s] [--check-culling spots] [--taa] [--taa-blend share] [--taa-fall f] [--sharpen off|rcas|qsr] [--rcas strength] [--check-shimmer spots] [--xr [--full-rate] [--eye-scale s] [--foveation 0..3] [--turn snap|smooth] [--turn-step degrees] [--turn-speed degrees] [--body] [--space-warp] [--upscale] [--dynamic] [--dynamic-least scale] [--part scale] [--check-dynamic] [--panel] [--check-display]]");
    use(o);
    if (o.sharpening == Sharpening::Rcas) o.temporal.sharpen = o.rcas;
    return o;
}

// The game's world is left-handed, y up, at heading 0 looking along z; the engine's views are right-handed.
float g_field = 0; // --field: how high a picture sees, radians (0: as a screen would; a headset sees 1.7 and more)

Views view_from(gr::Vec3 eye, float heading, float pitch, float aspect) {
    const float h = heading * 0.0174533f, p = pitch * 0.0174533f;
    Views v;
    v.eye[0] = eye;
    v.view_proj[0] = gr::perspective(g_field > 0 ? g_field : 1.22f, aspect, 0.05f, 2000) * gr::scale({1, 1, -1}) * gr::rotate_x(p) * gr::rotate_y(-h) * gr::translate(-eye);
    return v;
}

// A recorded run of the game (ISO_SCENE, tools/recomp/runtime/quest_run.c), frame after frame.
// Writes the game's scenes to a file that Recording reads, from the order "record FILE SCENES" on. It has to have heard of all there is by then, so it listens from the start (with --orders).
class Recorder {
    std::unordered_map<uint64_t, LiveObject> all_;
    std::ofstream file_;
    std::string to_;
    int left_ = 0;

public:
    void begin(const std::string& to, int scenes) { to_ = to, left_ = scenes; }
    void hear(const LiveFrame& frame, const LiveLists& l) {
        for (uint32_t i = 0; i < frame.removed; i++) all_.erase(l.removed[i]);
        for (uint32_t i = 0; i < frame.changed; i++) all_[l.changed[i].id] = l.changed[i];
        if (left_ <= 0) return;
        LiveFrame f = frame;
        std::vector<LiveObject> its(l.changed, l.changed + f.changed);
        if (!to_.empty()) {
            file_.open(to_, std::ios::binary), to_.clear(), its.clear();
            for (const auto& [id, o] : all_) its.push_back(o);
            f.changed = uint32_t(its.size()), f.removed = 0;
        }
        const auto put = [&](const void* p, size_t n) { file_.write(static_cast<const char*>(p), std::streamsize(n)); };
        put(&f, sizeof f), put(its.data(), its.size() * sizeof(LiveObject)), put(l.removed, f.removed * sizeof(uint64_t)), put(l.bones, f.bones * 12ul * sizeof(float));
        put(l.parts, f.parts * sizeof(LivePart)), put(l.clouds, f.clouds * sizeof(LiveCloud)), put(l.puffs, f.puffs * sizeof(LivePuff));
        if (!--left_) std::printf("record: %s\n", file_ ? "done" : "NOT WRITTEN"), file_.close();
    }
};

struct Recording {
    std::ifstream file;
    LiveFrame frame{};
    std::vector<LiveObject> changed;
    std::vector<uint64_t> removed;
    std::vector<float> bones;
    std::vector<LivePart> parts;
    std::vector<LiveCloud> clouds;
    std::vector<LivePuff> puffs;
    LiveLists lists() const { return {changed.data(), removed.data(), bones.data(), parts.data(), clouds.data(), puffs.data()}; }
    explicit Recording(const std::string& path) : file(path, std::ios::binary) { if (!file) throw std::runtime_error("no " + path); }
    bool next() {
        constexpr size_t before = offsetof(LiveFrame, use);
        frame = {};
        if (!file.read(reinterpret_cast<char*>(&frame), before)) return false;
        const size_t all = frame.magic == LIVE_BEFORE ? before : frame.magic == LIVE_BUTTONLESS ? (offsetof(LiveFrame, button) + 7) / 8 * 8 : frame.magic == LIVE_CLOUDLESS ? offsetof(LiveFrame, clouds) : frame.magic == LIVE_PICKLESS ? offsetof(LiveFrame, pickups) : frame.magic == LIVE_HANDLESS ? offsetof(LiveFrame, held) : frame.magic == LIVE_WHEELLESS ? offsetof(LiveFrame, wheel) : frame.magic == LIVE_LADDERLESS ? offsetof(LiveFrame, ladder) : frame.magic == LIVE_VENTLESS ? (offsetof(LiveFrame, vent) + 7) / 8 * 8 : frame.magic == LIVE_HEALTHLESS ? (offsetof(LiveFrame, health) + 7) / 8 * 8 : sizeof frame; // (its end filled up to eight)
        const bool healthless = frame.magic != LIVE_MAGIC;
        if (frame.magic == LIVE_HEALTHLESS || frame.magic == LIVE_BEFORE || frame.magic == LIVE_BUTTONLESS || frame.magic == LIVE_CLOUDLESS || frame.magic == LIVE_PICKLESS || frame.magic == LIVE_HANDLESS || frame.magic == LIVE_WHEELLESS || frame.magic == LIVE_LADDERLESS || frame.magic == LIVE_VENTLESS) frame.magic = LIVE_MAGIC;
        file.read(reinterpret_cast<char*>(&frame) + before, std::streamsize(all - before));
        if (all <= offsetof(LiveFrame, button_middle)) frame.button = 0;
        if (healthless) frame.health = -1;
        if (frame.magic != LIVE_MAGIC || frame.changed > 1000000 || frame.removed > 1000000 || frame.bones > 1000000 || frame.parts > 1000000 || frame.clouds > 1000 || frame.puffs > 100000) throw std::runtime_error("not a recording of the game's scene");
        changed.resize(frame.changed);
        removed.resize(frame.removed);
        file.read(reinterpret_cast<char*>(changed.data()), std::streamsize(changed.size() * sizeof(LiveObject)));
        file.read(reinterpret_cast<char*>(removed.data()), std::streamsize(removed.size() * 8));
        bones.resize(size_t(frame.bones) * 12);
        file.read(reinterpret_cast<char*>(bones.data()), std::streamsize(bones.size() * 4));
        parts.resize(frame.parts);
        file.read(reinterpret_cast<char*>(parts.data()), std::streamsize(parts.size() * sizeof(LivePart)));
        clouds.resize(frame.clouds), puffs.resize(frame.puffs);
        file.read(reinterpret_cast<char*>(clouds.data()), std::streamsize(clouds.size() * sizeof(LiveCloud)));
        file.read(reinterpret_cast<char*>(puffs.data()), std::streamsize(puffs.size() * sizeof(LivePuff)));
        return bool(file);
    }
};

// The GPU's clock now, MHz (a Quest's; 0 where an app may not read it): the same frame takes 640/492 as long at 492 as at 640.
int gpu_clock() {
    std::ifstream in("/sys/class/kgsl/kgsl-3d0/gpuclk");
    long long hz = 0;
    return in >> hz ? int(hz / 1000000) : 0;
}

// All that a level's files place, as if the game showed it.
std::vector<LiveObject> all_placed(const std::filesystem::path& folder) {
    const Level all = load_level(folder);
    const Materials materials = load_materials(folder);
    std::vector<LiveObject> objects;
    for (const Placement& p : all.placements) {
        if (p.count <= 0 || p.cull & 4) continue; // (4: not rendered)
        const Renderable& r = all.renderables[size_t(p.first)];
        const int family = r.material < 0 || r.material_source ? 0 : materials.shaders[size_t(materials.materials[size_t(r.material)].shader)].family;
        LiveObject x{};
        x.id = objects.size() + 1, x.first = uint32_t(p.first), x.count = uint8_t(p.count);
        x.type = family == 27 ? 0 : family == 12 ? 1 : r.model >= 0 && !r.model_source && !all.submeshes[size_t(r.model)].bones.empty() ? 4 : 3;
        for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) x.rows[a * 4 + k] = p.transform[k * 4 + a];
        std::memcpy(x.constants, p.constants.data(), sizeof x.constants);
        objects.push_back(x);
    }
    return objects;
}

// The people of a moment of a recording, in a level that is otherwise as its files have it: all its lamps lit, whichever of them the game had on.
void put_people(LevelRenderer& level, const std::filesystem::path& folder, const std::string& path, int at) {
    Recording r(path);
    std::map<uint64_t, LiveObject> all;
    while (r.frame.number < uint32_t(at) && r.next()) {
        for (const uint64_t id : r.removed) all.erase(id);
        for (const LiveObject& o : r.changed) if (o.type == 4) all[o.id] = o; else all.erase(o.id);
    }
    std::vector<LiveObject> people = all_placed(folder);
    std::erase_if(people, [](const LiveObject& o) { return o.type == 1 || o.type == 4; });
    const size_t things = people.size();
    for (const auto& [id, o] : all) people.push_back(o);
    LiveFrame f = r.frame;
    f.changed = uint32_t(people.size()), f.removed = f.parts = f.clouds = f.puffs = 0;
    level.follow(f, {people.data(), nullptr, r.bones.data(), nullptr, nullptr, nullptr});
    std::printf("people: %zu parts of theirs\n", people.size() - things);
}

// The game's own camera; `aspect`: ours.
Views view_from(const LiveFrame& f, float aspect) {
    gr::Mat4 view;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) view.at(r, c) = f.view[c * 4 + r];
    Views v;
    v.eye[0] = {f.eye[0], f.eye[1], f.eye[2]};
    v.view_proj[0] = gr::perspective(g_field > 0 ? g_field : 2 * std::atan(f.field / 2), aspect, 0.05f, 2000) * gr::scale({1, 1, -1}) * view;
    return v;
}

// The controllers worked by a list instead of hands (--press).
class Presses {
public:
    explicit Presses(const std::string& list) {
        static const std::map<std::string, std::array<int, 3>> names = { // axis, how far; or button
            {"left", {0, -32767, -1}}, {"right", {0, 32767, -1}}, {"up", {1, -32767, -1}}, {"down", {1, 32767, -1}},
            {"look-left", {2, -32767, -1}}, {"look-right", {2, 32767, -1}}, {"look-up", {3, -32767, -1}}, {"look-down", {3, 32767, -1}},
            {"lt", {4, 32767, -1}}, {"rt", {5, 32767, -1}}, {"a", {-1, 0, 0}}, {"b", {-1, 0, 1}}, {"x", {-1, 0, 2}}, {"y", {-1, 0, 3}},
            {"menu", {-1, 0, 6}}, {"ls", {-1, 0, 7}}, {"rs", {-1, 0, 8}}, {"lb", {-1, 0, 9}}, {"rb", {-1, 0, 10}}};
        std::istringstream in(list);
        for (std::string one; in >> one;) {
            const size_t colon = one.find(':'), star = one.find('*');
            const auto it = colon == std::string::npos ? names.end() : names.find(one.substr(colon + 1, star == std::string::npos ? star : star - colon - 1));
            if (it == names.end()) throw std::runtime_error("--press: " + one);
            const bool own = one.starts_with("own+");
            all_.push_back({std::stod(own ? one.substr(4) : one), star == std::string::npos ? 0.15 : std::stod(one.substr(star + 1)), it->second, one, false, own});
        }
    }
    // `since`: when the player got control; the seconds of "own+3:up" count from then.
    void add(Pad& pad, double seconds, double since) {
        if (began_ < 0) began_ = seconds;
        for (One& p : all_) {
            const double t = seconds - (p.own ? since : began_) - p.at;
            if (t < 0 || t >= p.held) continue;
            if (!p.said) p.said = true, std::printf("press: %s\n", p.text.c_str());
            if (p.what[0] >= 0) pad.axes[p.what[0]] = int16_t(p.what[1]);
            else pad.buttons |= 1u << p.what[2];
        }
    }
private:
    struct One { double at, held; std::array<int, 3> what; std::string text; bool said, own; };
    std::vector<One> all_;
    double began_ = -1;
};

struct Target {
    SDL_GPUTexture *color = nullptr, *samples = nullptr, *depth = nullptr;
    int w = 0, h = 0;
    void release(SDL_GPUDevice* d) { for (auto** t : {&color, &samples, &depth}) { if (*t) SDL_ReleaseGPUTexture(d, *t); *t = nullptr; } }
    // `drawn`: the format of what is drawn, when that is not `color` itself but temporal antialiasing's.
    void make(gr::GpuContext& gpu, int width, int height, SDL_GPUTextureFormat drawn = gr::GpuContext::kColorFormat, SDL_GPUTextureFormat shown = gr::GpuContext::kColorFormat) {
        release(gpu.device());
        w = width; h = height;
        auto texture = [&](SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, SDL_GPUSampleCount count) {
            SDL_GPUTextureCreateInfo i{SDL_GPU_TEXTURETYPE_2D, format, usage, Uint32(w), Uint32(h), 1, 1, count, 0};
            SDL_GPUTexture* t = SDL_CreateGPUTexture(gpu.device(), &i);
            if (!t) throw std::runtime_error(SDL_GetError());
            return t;
        };
        color = texture(shown, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1);
        if (gpu.msaa() > 1) samples = texture(drawn, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, gpu.sample_count());
        depth = texture(gpu.depth_format(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, gpu.sample_count());
    }
};

DrawStats draw(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Target& t, const Views& views, const Look& look, SDL_GPUTexture* into = nullptr, const SDL_Rect* part = nullptr) {
    if (!into) into = t.color;
    level.prepare(cmd, views, look);
    SDL_GPUColorTargetInfo c{};
    c.texture = t.samples ? t.samples : into;
    c.load_op = SDL_GPU_LOADOP_CLEAR;
    c.clear_color = {0, 0, 0, look.depth_in_alpha ? 0.0f : 1.0f};
    c.store_op = t.samples ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
    c.resolve_texture = t.samples ? into : nullptr;
    SDL_GPUDepthStencilTargetInfo d{};
    d.texture = t.depth;
    d.load_op = SDL_GPU_LOADOP_CLEAR;
    d.store_op = SDL_GPU_STOREOP_DONT_CARE;
    d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &c, 1, &d);
    if (!pass) throw std::runtime_error(SDL_GetError());
    if (part) {
        const SDL_GPUViewport view{float(part->x), float(part->y), float(part->w), float(part->h), 0, 1};
        SDL_SetGPUViewport(pass, &view);
        SDL_SetGPUScissor(pass, part);
    }
    const DrawStats stats = level.draw(cmd, pass, views, look);
    SDL_EndGPURenderPass(pass);
    return stats;
}

std::vector<Uint8> read_texture(gr::GpuContext& gpu, SDL_GPUTexture* texture, int w, int h, int texel, Uint32 layer = 0) {
    SDL_GPUDevice* device = gpu.device();
    const Uint32 bytes = Uint32(w * h * texel);
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes, 0};
    SDL_GPUTransferBuffer* down = SDL_CreateGPUTransferBuffer(device, &ti);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion from{};
    from.texture = texture; from.layer = layer; from.w = Uint32(w); from.h = Uint32(h); from.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = down;
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_WaitForGPUIdle(device);
    const auto* px = static_cast<const Uint8*>(SDL_MapGPUTransferBuffer(device, down, false));
    if (!px) throw std::runtime_error(SDL_GetError());
    std::vector<Uint8> out(px, px + bytes);
    SDL_UnmapGPUTransferBuffer(device, down);
    SDL_ReleaseGPUTransferBuffer(device, down);
    return out;
}

std::vector<Uint8> read_picture(gr::GpuContext& gpu, const Target& t, Uint32 layer = 0) { return read_texture(gpu, t.color, t.w, t.h, 4, layer); }

void write_picture(gr::GpuContext& gpu, const Target& t, const std::string& path, Uint32 layer = 0, bool blue_first = false) {
    const std::vector<Uint8> px = read_picture(gpu, t, layer);
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << t.w << " " << t.h << "\n255\n";
    for (size_t i = 0; i < size_t(t.w) * size_t(t.h); i++) {
        const char rgb[3] = {char(px[i * 4 + (blue_first ? 2 : 0)]), char(px[i * 4 + 1]), char(px[i * 4 + (blue_first ? 0 : 2)])};
        out.write(rgb, 3);
    }
}

#if GT3R_XR
// What the options ask of the picture, as the debug panel has it.
Display display_of(const Options& o) {
    Display d;
    d.msaa = o.msaa, d.taa = o.taa, d.fall = o.temporal.fall, d.blend = o.temporal.blend, d.scale = o.eye_scale, d.upscale = o.upscale, d.dynamic = o.dynamic, d.room = o.dynamic_room, d.forms = o.culling.forms, d.sparks = o.temporal.sparks, d.fog_first = o.temporal.fog_first, d.smoke_first = o.temporal.smoke_first, d.least = o.dynamic_least;
    d.sharpening = o.sharpening, d.rcas = o.rcas, d.qsr_quality = o.qsr_quality, d.space_warp = o.space_warp, d.foveation = o.foveation, d.reflections = int(o.look.reflections), d.quality = o.quality, d.effects = o.effects, d.mixed = o.temporal.mixed, d.lenses = o.lenses, d.depths = o.temporal.depths, d.graded = o.look.graded, d.bounce = o.look.bounce > 0, d.shadows = o.shadows, d.torch = o.torch, d.refresh = o.refresh, d.comfort = o.comfort;
    return d;
}

// The game's interface has a strip over it and the same one under it (tools/recomp/runtime/quest_ui.c): in it is what is shown over the hand that points, the prompt
// with its button, turned to her eyes.
constexpr int kStrip = 64; // rows
void at_hand(gt3r::xr::Session& session, int hand, int screen, float alpha) {
    constexpr gt3r::xr::Session::PicturePart kPart = {0, 0, 736, kStrip};
    constexpr float kWidth = 0.32f, kMiddle = 0.39f, kUp = 0.09f; // kMiddle: of what is in it, over its width; kUp: metres from the hand
    gt3r::xr::Pose at;
    if (!session.hand(hand, at)) return;
    const gr::Vec3 middle = at.pos + gr::Vec3{0, kUp, 0}, to = session.head().pos - middle;
    const float yaw = std::atan2(to.x, to.z) / 2, pitch = -std::atan2(to.y, std::hypot(to.x, to.z)) / 2;
    gt3r::xr::Pose pose;
    pose.qw = std::cos(yaw) * std::cos(pitch), pose.qx = std::cos(yaw) * std::sin(pitch), pose.qy = std::sin(yaw) * std::cos(pitch), pose.qz = -std::sin(yaw) * std::sin(pitch);
    pose.pos = middle + gr::Vec3{std::cos(2 * yaw), 0, -std::sin(2 * yaw)} * ((0.5f - kMiddle) * kWidth);
    session.show_picture(screen, pose, kWidth, alpha, kPart);
}

// A picture in space, by the way its right, its top and its face look.
gt3r::xr::Pose facing_pose(const gr::Vec3& at, const gr::Vec3& x, const gr::Vec3& y, const gr::Vec3& z) {
    gt3r::xr::Pose p;
    p.pos = at;
    float q[4] = {1 + x.x + y.y + z.z, 1 + x.x - y.y - z.z, 1 - x.x + y.y - z.z, 1 - x.x - y.y + z.z}; // 4 w w, 4 x x...
    int most = 0;
    for (int k = 1; k < 4; k++) if (q[k] > q[most]) most = k;
    const float r = std::sqrt(q[most]) / 2, s = 0.25f / r;
    if (most == 0) p.qw = r, p.qx = (y.z - z.y) * s, p.qy = (z.x - x.z) * s, p.qz = (x.y - y.x) * s;
    else if (most == 1) p.qx = r, p.qw = (y.z - z.y) * s, p.qy = (y.x + x.y) * s, p.qz = (z.x + x.z) * s;
    else if (most == 2) p.qy = r, p.qw = (z.x - x.z) * s, p.qx = (y.x + x.y) * s, p.qz = (z.y + y.z) * s;
    else p.qz = r, p.qw = (x.y - y.x) * s, p.qx = (z.x + x.z) * s, p.qy = (z.y + y.z) * s;
    return p;
}

// Where the game has its wheel on its picture: its middle and how far from it things are, and what is cut out of the picture, without what stands beside it.
constexpr float kWheelX = 960, kWheelRing = 325;
constexpr gt3r::xr::Session::PicturePart kWheelPart = {540, kStrip + 122, 840, 836};

// --orders "climb up|down|top [METRES] [both] [let]": hand over hand on the ladder she is at, so far, or to where a place to step to is shown, and there both let go. top: from the upper floor, a hand
// takes hold of it first. both: the second hand grips before the first lets go; let: they let go wherever they are.
struct TryClimb {
    float at = -1, far = 1e9f, done = 0;
    bool down = false, top = false, both = false;
    int hand = 1, phase = 0;
    gr::Vec3 from, other;
    Ladder::Hand is[2]; // as they were last
    TryClimb() = default;
    explicit TryClimb(const std::string& how) {
        std::istringstream in(how);
        for (std::string w; in >> w;) if (w == "down") down = true; else if (w == "top") top = down = true; else if (w == "both") both = true; else if (std::isdigit(static_cast<unsigned char>(w[0]))) far = std::stof(w);
        at = 0;
    }
    // Each pull: the hand reaches for a rung, grips it, and goes the other way for 0.4 m in 0.7 s, as an arm would before the body (so in the room, not in the world).
    void act(Ladder::Hand (&by)[2], const Ladder& ladder, const Ladder::Shape& s, const gr::Vec3& eye, float dt) {
        constexpr float kReach = 0.25f, kPull = 0.7f, kRest = 0.15f, kGo = 0.4f;
        const auto& r = s.rungs;
        at += dt;
        const gr::Vec3 aside = s.side * (hand ? -0.15f : 0.15f);
        if (top && at < 0.6f) { // points at it from the upper floor, and closes
            const gr::Vec3 p = eye + gr::Vec3{0, -0.35f, 0}, to = gr::Vec3{s.foot.x, s.top + 0.1f, s.foot.z};
            by[1] = {true, true, p, p, gr::normalize(to - p), at > 0.4f ? 1.0f : 0.0f}, by[0].is = false;
            hand = 1, from = p - eye, phase = 1;
            return;
        }
        if (top) { top = false, at = 0, phase = 2; } // (it hangs by that hand)
        const bool end = done >= far || (!down && ladder.spot() > 0.9f && done > 0.3f);
        if (phase == 2) { // in the dark, and until it hangs
            by[1] = {true, true, eye + from, eye + from, s.out * -1.0f, 1}, by[0].is = false;
            if (at > 0.7f) phase = 0, hand = 0, at = 0, other = eye + from;
            return;
        }
        if (phase == 3) { by[0].grip = by[1].grip = 0, by[0].at = by[1].at = eye + s.out * 0.2f + gr::Vec3{0, -0.6f, 0}; if (at > 0.5f) *this = TryClimb(); return; }
        // the next rung for this hand: 0.1 over the eyes going up, 0.7 under them going down
        const float cycle = kReach + kPull + kRest, now = std::fmod(at, cycle);
        const bool held = ladder.holds(1 - hand);
        if (now < dt * 1.5f || from.y == 0) {
            const float want = eye.y + (down ? -0.75f : 0.05f);
            size_t best = 0;
            for (size_t i = 1; i < r.size(); i++) if (std::abs(r[i] - want) < std::abs(r[best] - want)) best = i;
            from = gr::Vec3{s.foot.x, r[best], s.foot.z} + aside + s.out * 0.03f;
        }
        const float pulled = std::clamp((now - kReach) / kPull, 0.0f, 1.0f) * kGo;
        // The hand in the world as it would be with nothing gripped: the eyes are what the room is known by.
        gr::Vec3 is = from;
        if (now > kReach) is = ladder.holds(hand) ? from + gr::Vec3{0, down ? 1.0f : -1.0f, 0} * (pulled - before) : from;
        by[hand] = {true, true, is, is, s.out * -1.0f, now > kReach * 0.8f ? 1.0f : 0.0f};
        before = ladder.holds(hand) ? pulled : 0;
        const bool keeps = held && (both ? now < kReach + 0.2f : now < kReach + 0.06f);
        by[1 - hand] = {true, true, ladder.holds(1 - hand) ? other : eye + gr::Vec3{0, -0.5f, 0}, eye, s.out * -1.0f, keeps ? 1.0f : 0.0f};
        if (now + dt >= cycle) done += kGo, hand = 1 - hand, other = from; // (where it is in the world while it has its rung)
        if (end) phase = 3, at = 0;
    }
    float before = 0;
};
// --orders "crawl DEGREES PULLS": hand after hand, that way over the world (0: along z, 90: along x): at a vent's front, and then on its floor; "crawl DEGREES PULLS push": and each presses down as it pulls.
struct TryCrawl {
    float at = -1;
    int left = 0, hand = 1;
    bool push = false, had = false;
    gr::Vec3 way, target, first;
    Crawl::Hand is[2]; // as they were last
    TryCrawl() = default;
    explicit TryCrawl(const std::string& how) {
        std::istringstream in(how);
        float round = 0;
        std::string w;
        in >> round >> left >> w, push = w == "push", way = {std::sin(round * 0.0174533f), 0, std::cos(round * 0.0174533f)}, at = 0;
    }
    void act(Crawl::Hand (&by)[2], const Crawl& crawl, const Crawl::Opening* near, const gr::Vec3& eyes, const gr::Vec3& bare, const SolidAbout& solid, float dt) {
        constexpr float kReach = 0.3f, kPull = 0.7f, kRest = 0.15f, kGo = 0.5f;
        const gr::Vec3 right = gr::cross(gr::Vec3{0, 1, 0}, way);
        if (at == 0) { // where it goes this time
            const float aside = hand ? 0.17f : -0.17f;
            target = eyes + way * 0.42f + right * aside, had = false;
            float y = 0;
            if (near && gr::dot(way, near->out) < -0.5f && near->local(eyes).x > near->front - 0.1f) target = near->at(near->front, aside, near->sill);
            else if (Crawl::ground(target, 0, 1.2f, solid, y)) target.y = y + 0.03f;
        }
        at += dt;
        gr::Vec3 is_ = target, bare_ = target - (eyes - bare);
        if (crawl.holds(hand) && !had) had = true, first = target - eyes;
        const float gone = std::clamp((at - kReach) / kPull, 0.0f, 1.0f);
        const gr::Vec3 rel = first - way * (gone * kGo) - gr::Vec3{0, push ? 0.2f * gone : 0.0f, 0};
        if (had) is_ = eyes + rel, bare_ = bare + rel;
        by[hand] = {true, true, is_, bare_, had ? rel.y : 0.0f, at > kReach * 0.8f && at < kReach + kPull + kRest * 0.5f ? 1.0f : 0.0f};
        by[hand].room = push && had ? rel.y : 0;
        const gr::Vec3 rests = eyes + right * (hand ? -0.2f : 0.2f) + gr::Vec3{0, -0.3f, 0} + way * 0.2f;
        by[1 - hand] = {true, true, rests, rests, 0, 0};
        if (at >= kReach + kPull + kRest) { at = 0, hand = 1 - hand; if (--left <= 0) at = -1; }
        std::copy_n(by, 2, is);
    }
};
// --orders "wheel right|left DEGREES|middle [back] [grip] [SECONDS]": the hand has the wheel open for so long, points so far round from its top (and back to its middle), and lets go of the button, or closes its grip.
struct TryWheel {
    float at = -1, round = 0, lasts = 2;
    int hand = 1;
    bool middle = false, grip = false, back = false;
    gr::Vec3 from;
    TryWheel() = default;
    explicit TryWheel(const std::string& how) : at(0) {
        std::istringstream in(how);
        int numbers = 0;
        for (std::string w; in >> w;) if (w == "left" || w == "right") hand = w == "right"; else if (w == "middle") middle = true, numbers = 1; else if (w == "grip") grip = true; else if (w == "back") back = true; else (numbers++ ? lasts : round) = std::stof(w);
    }
    void act(Wheel::Hand (&by)[2], uint32_t& buttons, const Wheel& wheel, const gr::Vec3& head, float dt) {
        from = head + gr::Vec3{hand ? 0.2f : -0.2f, -0.35f, -0.3f};
        const float a = round * 0.0174533f;
        const gr::Vec3 to = !wheel.shown() ? from + gr::Vec3{0, 0.2f, -1} : wheel.middle() + (middle || at < 0.8f || (back && at > lasts * 0.6f) ? gr::Vec3{} : (wheel.right() * std::sin(a) + wheel.top() * std::cos(a)) * Wheel::kRing);
        by[hand] = {true, by[hand].free, from, gr::normalize(to - from), grip && at > lasts - 0.3f ? 1.0f : 0.0f};
        if (at < lasts) buttons |= Wheel::kButton[hand];
        if ((at += dt) > lasts + 2) at = -1;
    }
};

// The cross of the wheel, and of the rays at a terminal: blocks, as the game's terminals would have it.
int cross_picture(gt3r::xr::Session& session) {
    constexpr int kSide = 48, kBlock = 4;
    std::vector<uint8_t> part(size_t(kSide * kSide) * 4);
    const auto block = [&](int x, int y) {
        for (int j = 0; j < kBlock; j++) for (int i = 0; i < kBlock; i++) std::copy_n(std::array<uint8_t, 4>{190, 255, 205, 255}.data(), 4, &part[size_t((22 + y * kBlock + j) * kSide + 22 + x * kBlock + i) * 4]);
    };
    block(0, 0);
    for (int k = 2; k <= 5; k++) block(k, 0), block(-k, 0), block(0, k), block(0, -k);
    return session.add_picture(part.data(), kSide, kSide);
}

int run_headset(Options& o) {
    gr::GpuOptions go;
    go.xr = go.xr_multiview = true;
    go.msaa = o.msaa;
    go.anisotropy = o.quality.anisotropy;
    const std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(nullptr, go);
    if (!gpu || !gpu->xr()) throw std::runtime_error(std::string("no headset: ") + SDL_GetError());
    gt3r::xr::Settings settings;
    settings.refresh_hz = o.refresh;
    settings.foveation = std::max(o.foveation, 1); // (above 0 as the session begins, so that it can be turned on later)
    settings.hud_distance = 1.1f, settings.hud_width = 0.95f, settings.hud_drop = 0.35f; // the debug panel
    settings.half_rate = o.half_rate;
    settings.space_warp = o.space_warp;
    const std::unique_ptr<gt3r::xr::Session> session = gt3r::xr::Session::create(gpu->device(), gpu->renderer2d(), gpu->xr_request(), settings);
    if (!session) throw std::runtime_error("no VR session");
    if (!session->multiview()) throw std::runtime_error("the device cannot draw both eyes in a pass");
    SDL_GPUDevice* device = gpu->device();
    const SDL_GPUTextureFormat format = session->eye_format();
    const bool srgb = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    o.look.srgb_target = o.look.depth_in_alpha = true;
    o.look.bias = o.temporal.bias;
    Display display, wanted;
    wanted = display_of(o);
    wanted.msaa = gpu->msaa();
    DebugPanel::Facts facts;
    facts.width = session->eye(0).width, facts.height = session->eye(0).height, facts.msaa = gpu->msaa_levels(), facts.qsr = session->can_sharpen(), facts.half_rate = o.half_rate;
    for (const float hz : session->refresh_rates()) facts.rates.push_back(int(hz + 0.5f));
    if (!o.game.empty()) for (int i = 0; i < int(std::size(kLevelStarts)); i++) {
        std::string there = kLevelStarts[i].level;
        std::transform(there.begin(), there.end(), there.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        std::error_code none;
        if (std::filesystem::is_directory(std::filesystem::path(o.player) / "share/data/data/env/production" / there, none)) facts.starts.push_back(i);
    }
    std::unique_ptr<LevelRenderer> level; // (large: not for a thread's stack)
    Exposure eyes; // what they are used to
    Meter meter(*gpu);
    auto load = [&](const std::filesystem::path& folder) {
        eyes = {}, meter.restart();
        const Uint64 began = SDL_GetTicksNS();
        level.reset();
        level = std::make_unique<LevelRenderer>(*gpu, folder, gr::Temporal::kColor, gpu->depth_format(), gpu->sample_count(), 2, session->foveated(), !o.game.empty() || !o.live.empty() || !o.people.empty(), o.shadows);
        level->culling = o.culling, level->shadows = o.shadows, level->thin = {o.quality.smoke, o.quality.puffs}, level->glow_reach = o.quality.glow, level->try_torch = display.torch, level->cards = display.comfort.cards, level->effects = o.effects;  level->bounce_parts = o.look.bounce > 0 ? o.bounce_parts : 0;
        level->set_labels(labels_of(folder));
        std::printf("%s in %.1f s: %s\n", folder.filename().c_str(), double(SDL_GetTicksNS() - began) / 1e9, level->summary().c_str());
    };
    std::printf("%s; eyes %d x %d\n", session->runtime_name().c_str(), facts.width, facts.height);
    if (o.game.empty()) load(o.level);
    if (o.game.empty() && !o.people.empty()) put_people(*level, o.level, o.people, o.live_at);
    std::unique_ptr<Recording> plays; // --live-run: so many of its frames up to --live-at, one with each drawn
    if (o.game.empty() && !o.live.empty()) { // a moment of a recording, to time it: it stands still
        plays = std::make_unique<Recording>(o.live);
        Recording& r = *plays;
        while (r.frame.number + uint32_t(o.live_run) < uint32_t(o.live_at) && r.next()) level->follow(r.frame, r.lists());
        std::printf("live: frame %u, she stands at %.2f %.2f %.2f\n", r.frame.number, double(r.frame.eye[0]), double(r.frame.eye[1]), double(r.frame.eye[2]));
    }
    Recorder recorder;
    // The game's own frames, when it runs here: its camera, and the level it is in.
    // Its menus, films and on-screen text go to a layer of their own (tools/recomp/runtime/quest_ui.c), as large as its window.
    int screen = -1;
    void* window = nullptr;
#ifdef SDL_PLATFORM_ANDROID
    if (void* surface = nullptr; !o.game.empty()) {
        screen = session->add_surface_picture(1920, 1080 + 2 * kStrip, &surface);
        JNIEnv* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (screen >= 0 && surface) window = ANativeWindow_fromSurface(env, static_cast<jobject>(surface));
        if (!window) std::printf("no layer for the game's interface\n");
    }
#endif
    ScreenPlace place;
    struct { bool is = false; gr::Vec3 from, along; } points[2]; // her hands, in the game's world
    UseHands use_hands;
    uint32_t told_buttons = 0;  // (--orders: said as they change)
    uint32_t pointed = 0; // as it was last said
    Uint64 last_scene = 0;
    bool was_dark = true;
    GameHost* const game = o.game.empty() ? nullptr : &GameHost::start(o.game, o.player, o.game_settings, window);
    LiveFrame live{};
    std::string live_level;
    std::map<std::pair<int, int>, GameHost::Film> films; // on the monitors now
    bool screen_press[2] = {};  // the hands' buttons for a terminal's screen, and the stick
    float screen_roll = 0;
    int scenes = 0;
    double follow_ms = 0;
    FirstPerson person;
    HandSounds hand_sounds;
    Moments moments;
    moments.heard_by(&hand_sounds);
    if (game) hand_sounds.open(); // (now, while nothing is shown yet: it may take a frame or two)
    const int cross = cross_picture(*session);
    std::vector<std::pair<int, gr::Mat4>> worn; // what is on her head (a helmet), each with where it is before the game's eye
    std::map<int, gr::Mat4> sits; // and where that is as nothing moves it: so it is fixed to the head
    std::FILE* const trace = o.trace.empty() ? nullptr : std::fopen(o.trace.c_str(), "w");
    FirstPerson::Head scripted; // where the head was as the game's own camera took over: that looks from there
    // Everything is drawn through this, with its blending or not: space warp and the sharpening come from it too.
    std::unique_ptr<Smoothing> temporal;
    SDL_GPUTexture *samples = nullptr, *depth = nullptr, *shot = nullptr;
    int w = 0, h = 0;
    float full = 1; // the scale the pictures are made at
    gr::DynamicResolution dynamic;
    gr::GpuTimer timer;
    constexpr float kSizeTag = 10000; // (a frame's size goes along with its command buffer as a whole number)
    double gpu_ms = 0, moving_shares = 0;
    int timed = 0;
    auto release = [&] {
        for (SDL_GPUTexture** t : {&samples, &depth, &shot}) if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
    };
    // `wanted` taken up, between frames.
    auto apply = [&] {
        const bool first = !temporal;
        if (!first && wanted == display) return;
        if (!first && wanted.msaa != display.msaa) gpu->set_msaa(wanted.msaa), wanted.msaa = gpu->msaa(), level ? level->set_samples(gpu->sample_count()) : void();
        // (All that has to do with how the picture is made is made anew, and nothing of the last frames taken over: also what could go on with the same pictures.)
        const bool anew = first || wanted.msaa != display.msaa || wanted.scale != display.scale || wanted.quality.movement != display.quality.movement || wanted.taa != display.taa || wanted.upscale != display.upscale ||
                          wanted.dynamic != display.dynamic || (wanted.sharpening == Sharpening::Rcas) != (display.sharpening == Sharpening::Rcas);
        if (anew) {
            const float scale = std::min({wanted.scale, float(session->most_eye_width()) / float(facts.width), float(session->most_eye_height()) / float(facts.height)});
            full = scale;
            w = std::max(int(float(facts.width) * scale / 8) * 8, 64), h = std::max(int(float(facts.height) * scale / 8) * 8, 64);
            SDL_WaitForGPUIdle(device);
            release();
            session->set_eye_array_size(w, h);
            temporal.reset();
            temporal = std::make_unique<Smoothing>(*gpu, format, srgb, 2, w, h, wanted.quality.movement, session->foveated());
            temporal->everywhere = o.moves_everywhere;
            temporal->density = [&](SDL_GPUCommandBuffer* cmd) { return session->use_foveation(cmd); };
            auto both_eyes = [&](SDL_GPUTextureFormat f, SDL_GPUTextureUsageFlags usage, SDL_GPUSampleCount count) {
                const SDL_GPUTextureCreateInfo i{SDL_GPU_TEXTURETYPE_2D_ARRAY, f, usage, Uint32(w), Uint32(h), 2, 1, count, 0};
                SDL_GPUTexture* t = SDL_CreateGPUTexture(device, &i);
                if (!t) throw std::runtime_error(SDL_GetError());
                return t;
            };
            if (gpu->msaa() > 1) samples = both_eyes(gr::Temporal::kColor, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, gpu->sample_count());
            depth = both_eyes(gpu->depth_format(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, gpu->sample_count());
            if (!o.shot.empty() || !o.orders.empty()) shot = both_eyes(format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1);
        }
        if (anew || display.space_warp != wanted.space_warp || display.refresh != wanted.refresh) dynamic.restart();
        display = wanted;
        o.temporal.fall = display.fall, o.temporal.blend = display.blend, o.temporal.moving = std::max(display.blend, 0.2f);
        o.temporal.spread = display.taa ? -1.0f : 0.0f;
        o.temporal.sharpen = display.sharpening == Sharpening::Rcas ? display.rcas : 0;
        settings.sharpening = display.sharpening == Sharpening::Qsr ? display.qsr_quality ? 2 : 1 : 0;
        settings.refresh_hz = display.refresh;
        // (The game held to a little more than is drawn, 40 for 36: so it is the headset that sets the pace.)
        if (game && std::getenv("ISO_FPS")) game->pace(display.refresh / (display.space_warp || o.half_rate ? 2.0 : 1.0) * 40 / 36);
        settings.space_warp = display.space_warp, settings.foveation = display.foveation;
        o.look.reflections = Reflections(display.reflections), o.look.graded = display.graded;
        o.look.bounce = display.bounce ? o.look.bounce > 0 ? o.look.bounce : 1 : 0;
        o.quality = display.quality, o.shadows = display.shadows, use(o);
        o.culling.forms = display.forms;
        if (level) level->culling = o.culling, level->shadows = o.shadows, level->thin = {o.quality.smoke, o.quality.puffs}, level->glow_reach = o.quality.glow, level->try_torch = display.torch, level->cards = display.comfort.cards, level->effects = o.effects = display.effects;
        o.temporal.mixed = display.mixed, o.temporal.depths = display.depths, o.temporal.sparks = display.sparks, o.temporal.fog_first = display.fog_first, o.temporal.smoke_first = display.smoke_first;
        if (level) level->bounce_parts = display.bounce ? o.bounce_parts : 0;
        session->set_settings(settings);
        std::printf("display: %d x %d", w, h);
        for (const std::string& option : display.options()) std::printf(" %s", option.c_str());
        std::printf("\n");
    };
    apply();
    DebugPanel panel(gpu->renderer2d());
    bool panel_open = o.panel;
    Lenses lenses;
    int lens_changes = -1;
    constexpr float kLensMargin = 0.04f; // (tangents: some two degrees; at its sides the picture has none to spare at all)
    UseRay ray[2];
    const gr::Vec3 kBeam{0.93f, 0.95f, 0.98f};
    // --check-display: every kind of change while it runs, a few frames each.
    std::vector<Display> checks;
    if (o.check_display) {
        for (int msaa : {1, 2, 4}) for (bool taa : {true, false}) for (Sharpening sharpening : {Sharpening::Off, Sharpening::Rcas, Sharpening::Qsr}) {
            Display d;
            d.dynamic = false, d.msaa = msaa, d.taa = taa, d.sharpening = sharpening, d.scale = msaa == 1 ? 1 : msaa == 2 ? 0.7f : 1.3f, d.foveation = taa ? 2 : 0, d.space_warp = sharpening != Sharpening::Rcas;
            checks.push_back(d);
        }
        checks.push_back({});
        o.frames = int(checks.size()) * 12;
    }
    std::vector<SDL_Gamepad*> pads; // all of them: the controllers' own is seldom the first a headset has
    bool turned = false, open = true;
    TouchPad touch;
    Presses presses(o.press);
    float fell_from[3] = {}; // her eyes, as the floor gave way
    double own_since = 0, stay_until = 0;
    std::vector<std::array<float, 3>> way; // x, z, seconds to stay
    size_t way_at = 0;
    const auto walk_to = [&](const std::string& list) {
        way.clear(), way_at = 0, stay_until = 0;
        std::istringstream in(list);
        for (std::string one; in >> one;) {
            std::array<float, 3> to{};
            if (std::sscanf(one.c_str(), "%f,%f*%f", &to[0], &to[1], &to[2]) >= 2) way.push_back(to);
        }
    };
    walk_to(o.go);
    Presses ordered("");
    Hint hint;
    int hint_hand = 1;
    Hint stash_hint;
    int stash_hand = 1;
    struct Words { int is; float wide; }; // a picture of the session's; metres
    const auto words = [&](const Hint::Picture& p) { return Words{session->add_picture(p.rgba.data(), p.wide, p.high), p.metres()}; };
    const Words hint_is[2] = {words(Hint::picture("LT", false, {"IGNITE"})), words(Hint::picture("RT", true, {"IGNITE"}))};
    const Words stash_is[2] = {words(Hint::picture(nullptr, false, {"STASH", "AT CHEST"}, Hint::kViolet)), words(Hint::picture(nullptr, false, {"LET GO"}, Hint::kViolet))};
    const auto keep_display = [&] {
#ifdef SDL_PLATFORM_ANDROID
        std::ofstream kept(kKept);
        for (const std::string& option : wanted.options()) kept << option << "\n";
#endif
    };
    Wheel wheel;
    TryWheel try_wheel;
    TryClimb try_climb;
    TryCrawl try_crawl;
    float raised[3] = {}, raised_for = 0, wrist_for = 0; // --orders "raise", "watch"
    struct { gr::Vec3 at; float lasts = 0; bool on = false; } points_to[2]; // --orders "point"
    std::array<uint32_t, 5> told_screen{};
    std::array<float, 2> try_touch{}; // and "touch": where
    std::string try_type; float try_typed = 0; // --orders "type": the numbers; seconds since
    float try_poke = -1, poke_to = 0; // --orders "poke": seconds since; how far from the button the finger goes
    Ladder ladder;
    const LevelRenderer::Rungs* rungs = nullptr; // the ladder she is near, and climbs by hand,
    Ladder::Shape rungs_are;
    uint32_t rungs_of = 0;                       // LiveLadder::is
    float rungs_looks = 0;                       // seconds until its top is looked for (below 0: found)
    size_t rungs_solid = 0;
    const auto no_ladder = [&] { if (rungs_of) rungs = nullptr, rungs_of = 0, ladder.clear(), moments.ladder(nullptr, nullptr), level->landing.much = 0; };
    Crawl crawl; // the vent she is before or in, gone through by hand
    SolidAbout vent_solid;                   // what is solid about her there,
    gr::Vec3 vent_solid_at;                  // as it was from here,
    float vent_solid_age = 0;                // so many seconds ago
    int vent_of = -1;                        // which of the level's: LevelRenderer::vents
    Crawl::Opening vent_is;
    bool vent_stops = false;                 // the stick is not to walk her: as of the last frame
    float vent_facing = 0, vent_solid_ms = 0;
    const auto no_vent = [&](float dt) { crawl.leaves(dt), vent_of = -1, vent_solid.clear(), vent_stops = false, moments.vent(nullptr, {}, nullptr), person.keeps(&crawl.kept().x); };
    // Ladders whose use a level's script waits for: gas let out, barriers moved. Those stay the game's own, by its button. (By how high they are: no other there is as high.)
    const auto scripts_wait = [&](float high) {
        static constexpr struct { const char* level; float high; } kThose[] = {{"ENG_TowPlatform", 2.39f}, {"SCI_AndroidLab", 2.8f}, {"SCI_AndroidLab", 6.8f}};
        std::string is = live_level;
        for (char& c : is) c = char(std::tolower(static_cast<unsigned char>(c)));
        for (const auto& t : kThose) {
            std::string one = t.level;
            for (char& c : one) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (is.find(one) != std::string::npos && std::abs(high - t.high) < 0.08f) return true;
        }
        return false;
    };
    // The ladder near her, before her eyes are put anywhere this frame. True: she is on it, and they go as it says.
    const auto climb_on_ladder = [&](const FirstPerson::Head& at_head, float dt) {
        const bool still = (live.flags & LIVE_PAUSED) || panel_open;
        if (!level || !display.comfort.ladders || !live.ladder.is) { no_ladder(); return false; }
        if (live.ladder.is != rungs_of && !ladder.on()) { // another one: what it is like, and where it leads
            rungs_of = live.ladder.is, rungs = nullptr, ladder.clear();
            const auto& foot = live.ladder.foot;
            for (const auto& l : level->ladders()) if (std::hypot(l.at.x - foot[0], l.at.z - foot[2]) < 0.4f && l.top > foot[1] + 1 && l.up.front() < foot[1] + 1.5f && !scripts_wait(l.top - foot[1])) rungs = &l;
            if (rungs) {
                rungs_are = {{rungs->at.x, foot[1], rungs->at.z}, rungs->out, rungs->side, {}, rungs->top, {}, false, 0};
                for (const float y : rungs->up) if (y > foot[1] + 0.1f && y < rungs->top) rungs_are.rungs.push_back(y);
                Ladder::find_top(rungs_are, {}), rungs_looks = 0;
                std::printf("ladder: %zu rungs, %.2f m\n", rungs_are.rungs.size(), double(rungs_are.top - foot[1]));
            }
        }
        const bool open = rungs && (ladder.on() || live.ladder.may); // (a script may have shut it)
        moments.ladder(open ? &ladder : nullptr, open ? &rungs->places : nullptr);
        if (!rungs) return false;
        if (still) return ladder.on() ? (person.led(&ladder.eyes().x, at_head), true) : false;
        const auto world = [&](const gr::Vec3& p) { float from[3]; person.origin(from); return gr::Vec3{from[0] + person.across(p.x, p.z), from[1] + p.y, from[2] + person.along(p.x, p.z)}; };
        Ladder::Hand by[2];
        for (int h = 0; h < 2; h++) if (gt3r::xr::Pose at; session->hand(h, at)) {
            by[h] = {true, moments.free_for_ladder(h) && wheel.hand() != h, world(at.pos), world(at.pos), {}, session->grip(h)};
            if (gt3r::xr::Pose aim; session->aim(h, aim)) by[h].from = world(aim.pos), by[h].along = gr::normalize(world(aim.matrix().transform_point({0, 0, -1})) - by[h].from);
        }
        float eye[3], middle[3];
        person.eyes(at_head, eye), person.middle(at_head, middle);
        if (float off[2]; ladder.on()) person.aside(at_head, off), middle[0] -= off[0], middle[2] -= off[1];
        ladder.shift = display.comfort.ladder_shift;
        // (What is up there is known only once the game shows it: asked for as she nears it, until there is a floor.)
        if (rungs_looks >= 0 && eye[1] > rungs_are.top - 1.6f && (rungs_looks -= dt) <= 0) {
            std::vector<Ladder::Triangle> solid;
            level->solid_near(rungs_are.foot - rungs_are.out * 0.9f + gr::Vec3{0, rungs_are.top - rungs_are.foot.y + 1, 0}, 2.2f, solid);
            const bool found = Ladder::find_top(rungs_are, solid);
            rungs_looks = found ? -1.0f : 0.3f, ladder.leads(rungs_are);
            if (found || solid.size() != rungs_solid) std::printf("ladder: %s %.2f %.2f %.2f%s, %.2f m of room, of %zu triangles\n", found ? "up to" : "no floor known, so up to", double(rungs_are.lands.x), double(rungs_are.lands.y), double(rungs_are.lands.z), rungs_are.low ? ", crouched" : "", double(rungs_are.roof - rungs_are.lands.y), solid.size());
            rungs_solid = solid.size();
        }
        const bool was = ladder.on();
        const float light = ladder.light();
        if (try_climb.at >= 0) try_climb.act(by, ladder, rungs_are, {eye[0], eye[1], eye[2]}, dt), std::copy_n(by, 2, try_climb.is);
        ladder.upright = display.comfort.standing, ladder.crouched = display.comfort.crouched;
        ladder.frame(dt, open ? &rungs_are : nullptr, person.on() && (live.flags & LIVE_FIRST_PERSON) && !moments.stays(), by, {eye[0], eye[1], eye[2]}, {middle[0], middle[1], middle[2]}, {live.body[0], live.body[1], live.body[2]});
        if (ladder.turns()) person.begin(ladder.way() + at_head.left, at_head);
        if (ladder.turns() || (light <= 0 && ladder.light() > 0)) temporal->restart();
        if (ladder.ticks() >= 0) session->vibrate(ladder.ticks(), ladder.strength(), 0, ladder.strength() > 0.5f ? 0.04f : 0.02f);
        if (ladder.gripped() >= 0) game->sound("Play_ladder_handgrab");
        if (ladder.stepped()) game->sound("play_ladder_footstep");
        level->landing = {rungs_are.lands, rungs_are.roof, ladder.spot()};
        if (was != ladder.on()) std::printf("ladder: %s, the eyes at %.2f %.2f %.2f\n", ladder.on() ? "on it" : ladder.falls() ? "let go of" : "off it", double(eye[0]), double(eye[1]), double(eye[2]));
        if (ladder.on()) person.led(&ladder.eyes().x, at_head);
        else if (was) person.under(at_head);
        return ladder.on();
    };
    // A vent: before her walk is told of. `wish`: how she would walk by the stick; and after it, how she is to.
    const auto crawl_in_vent = [&](const FirstPerson::Head& at_head, float dt, float (&wish)[2]) {
        const bool in = live.vent & 1, open = live.vent & 2;
        if (!level || !display.comfort.vents || !person.on() || ladder.on() || (!in && level->vents().empty())) { no_vent(dt); return; }
        const gr::Vec3 body{live.body[0], live.body[1], live.body[2]};
        int near = -1;
        float least = 2.6f;
        for (size_t i = 0; i < level->vents().size(); i++) {
            const gr::Vec3 d = level->vents()[i].at - body;
            if (const float far = std::hypot(d.x, d.z); far < least && d.y > 0 && d.y < 1.4f) least = far, near = int(i);
        }
        if (near < 0 && !in) { no_vent(dt); return; }
        if ((live.flags & LIVE_PAUSED) || panel_open) { wish[0] = wish[1] = 0; return; } // (all stays as it is)
        if (near >= 0 && near != vent_of) {
            const auto& v = level->vents()[size_t(near)];
            vent_is = {v.at, v.out, gr::cross(gr::Vec3{0, 1, 0}, v.out * -1.0f), 0.69f, v.at.y - 0.46f};
            std::vector<Crawl::Triangle> all;
            level->solid_near(v.at + v.out * 0.4f, 0.9f, all);
            SolidAbout about;
            about.set(std::move(all), v.at + v.out * 0.4f, 0.9f);
            const bool found = Crawl::find_front(vent_is, about);
            std::printf("vent: %d, its front %s%.2f m out, %.2f m over the room\n", near, found ? "" : "not found, so ", double(vent_is.front), double(vent_is.sill - body.y));
        }
        vent_of = near;
        const auto looks = person.heading(at_head);
        gr::Vec3 way{std::sin(looks), 0, std::cos(looks)};
        if (near >= 0 && vent_is.local(body).x > 0.2f && gr::dot(way, vent_is.out) < 0.3f) way = vent_is.out * -1.0f;
        if ((vent_solid_age += dt) > 1.5f || vent_solid.empty() || gr::length(body - vent_solid_at) > 0.35f) {
            constexpr float kAbout = 1.25f; // (an arm from the eyes, and what she has gone meanwhile)
            const Uint64 began = SDL_GetTicksNS();
            std::vector<Crawl::Triangle> all;
            level->solid_near(body + gr::Vec3{0, 0.6f, 0}, kAbout, all), vent_solid.set(std::move(all), body, kAbout), vent_solid_at = body, vent_solid_age = 0;
            if (const float ms = float(SDL_GetTicksNS() - began) / 1e6f; ms > vent_solid_ms) vent_solid_ms = ms, std::printf("vent: %zu triangles about her, found in %.2f ms\n", vent_solid.size(), double(ms));
        }
        float eye[3];
        person.eyes(at_head, eye);
        const gr::Vec3 eyes{eye[0], eye[1], eye[2]}, bare = eyes - crawl.kept();
        Crawl::Hand by[2];
        for (int h = 0; h < 2; h++) if (gt3r::xr::Pose at; session->hand(h, at)) {
            float from[3];
            person.origin(from);
            const gr::Vec3 is{from[0] + person.across(at.pos.x, at.pos.z), from[1] + at.pos.y, from[2] + person.along(at.pos.x, at.pos.z)};
            by[h] = {true, (moments.free_for_ladder(h) || crawl.takes(h)) && wheel.hand() != h, is, is - crawl.kept(), at.pos.y, session->grip(h)};
        }
        const Crawl::Opening* const one = near >= 0 ? &vent_is : nullptr;
        if (try_crawl.at >= 0) try_crawl.act(by, crawl, one, eyes, bare, vent_solid, dt);
        const bool was = crawl.on(), was_in = crawl.in(), turned = std::abs(std::remainder(person.facing() - vent_facing, 6.2831853f)) > 1e-5f;
        vent_facing = person.facing();
        crawl.frame(dt, one, open, in, (live.flags & LIVE_FIRST_PERSON) && !moments.stays() && !moments.falls(), by, eyes, bare, body, way, turned, !display.comfort.knows_vents, vent_solid);
        person.keeps(&crawl.kept().x);
        if (crawl.ticks() >= 0) session->vibrate(crawl.ticks(), crawl.strength(), 0, crawl.strength() > 0.5f ? 0.04f : 0.02f);
        if (crawl.gripped() >= 0) game->sound(crawl.held(crawl.gripped()).edge ? "Play_ladder_handgrab" : "play_ladder_footstep");
        if (crawl.taught() && !wanted.comfort.knows_vents) wanted.comfort.knows_vents = true, keep_display(), std::printf("the floor of a vent was taken by both hands: no more telling how\n");
        if (was != crawl.on() || was_in != crawl.in()) std::printf("vent: %s, %s, the eyes at %.2f %.2f %.2f, she at %.2f %.2f %.2f\n", crawl.in() ? "in" : "before it", crawl.on() ? "held" : "let go of", double(eye[0]), double(eye[1]), double(eye[2]), double(body.x), double(body.y), double(body.z));
        vent_stops = false;
        if (crawl.on()) { if (dt > 0) wish[0] = crawl.step().x / dt, wish[1] = crawl.step().z / dt; vent_stops = true; }
        else if (!display.comfort.vent_stick) vent_stops = Crawl::stops(one, open, in, body, wish);
        moments.vent(&crawl, way, &vent_solid);
    };
    float put[3] = {}, puts = 0; // --orders put, and for how much longer at most
    bool wheel_there = false; // the game's wheel is on its picture by itself, to be shown
    uint32_t wheel_at = 0; // LiveFrame::wheel, while the hand points at something in it
    double ordered_since = 0, orders_next = 0;
    float look_up = 10; // (none: as the head is)
    float nod = 0;      // --orders nod, radians: the pictures look so much further up than the headset, as one without a head on a PC does not
    std::filesystem::file_time_type orders_at{};
    const auto jump_to = [&](int which, bool seen) { // (the panel's Levels tab)
        if (!game || which < 0 || which >= int(std::size(kLevelStarts))) return;
        const LevelStart& to = kLevelStarts[which];
        std::printf("jump: %s, its opening %s\n", to.shown, seen ? "seen" : "not seen");
        moments.unseen(seen ? "" : std::string("Production/") + to.level), game->jump(to.level, to.start);
    };
    const auto in_dev_room = [&] { return std::string_view(live.level).starts_with("Production/BSP_Torens"); };
    float enters = 0; // seconds since she is taken to the dev room's entrance, unseen (0: she is not)
    const auto to_entrance = [&] { // (as she came in, whatever has her: all else in the room stays as it is)
        if (!game || !in_dev_room()) return;
        std::printf("to the entrance: from %.2f %.2f %.2f\n", live.body[0], live.body[1], live.body[2]);
        puts = 0, enters = 0.001f, game->jump("", "Dev_Room");
    };
    bool flat = false; // a scene is on a flat screen, there
    gt3r::xr::Pose flat_at;
    std::string shot_next;
    int chart = -1;
    SDL_GPUTexture* charted = nullptr;
    bool shot_taken = false;
    const auto pictures = [&](const std::string& name) {
        if (shot) for (int eye = 0; eye < 2; eye++) {
            Target t;
            t.color = shot; t.w = temporal->shown_width(); t.h = temporal->shown_height();
            write_picture(*gpu, t, name + (eye ? ".right.ppm" : ".left.ppm"), Uint32(eye), format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM);
        }
    };
    std::deque<std::string> sounds_asked; // (they last)
    const auto take_orders = [&](double now) { // --orders
        if (o.orders.empty() || now < orders_next) return;
        orders_next = now + 0.5;
        std::error_code none;
        const auto at = std::filesystem::last_write_time(o.orders, none);
        if (none || at == orders_at) return;
        orders_at = at;
        std::ifstream in(o.orders);
        for (std::string line; std::getline(in, line);) try {
            if (line.starts_with("go ")) walk_to(line.substr(3));
            else if (line.starts_with("put ")) puts = std::sscanf(line.c_str() + 4, "%f %f %f", &put[0], &put[1], &put[2]) == 3 ? 10 : 0; // "put X Y Z": her feet there, through whatever is between, and then let go of
            else if (line.starts_with("nod ")) nod = std::stof(line.substr(4)) * 0.0174533f;
            else if (line.starts_with("look ")) look_up = std::stof(line.substr(5)) * 0.0174533f;
            else if (line.starts_with("water ")) o.try_particles = std::stod(line.substr(6)); // (as --try-particles)
            else if (line.starts_with("movers ")) o.movers = line.substr(7) == "1";
            else if (line.starts_with("set ") || line.starts_with("fresh ")) { // what the debug panel sets, by the options' names: beside what is set now, or what was at the start
                static const std::vector<std::string> first = display.options();
                std::vector<std::string> all = line[0] == 'f' ? first : display.options();
                std::istringstream more(line.substr(line.find(' ')));
                for (std::string word; more >> word;) all.push_back(word);
                all.insert(all.begin(), {"viewer", "--game", "-", "-"});
                std::vector<char*> given;
                for (std::string& word : all) given.push_back(word.data());
                Options as = read_options(int(given.size()), given.data());
                wanted = display_of(as), o.late = as.late, o.part = as.part;
            }
            else if (line.starts_with("chart ")) chart = std::stoi(line.substr(6)); // (stripes in place of the picture, by which tools/lens_area.py finds what the lenses show; -1: none)
            else if (line == "card") moments.try_card();
            else if (line == "documents") moments.try_documents();
            else if (line == "lever" || line == "lever left") moments.try_lever(line == "lever"); // (left: of a generator, by that hand)
            else if (line.starts_with("wheel ")) try_wheel = TryWheel(line.substr(6));
            else if (line.starts_with("poke")) try_poke = 0, poke_to = line.size() > 5 ? std::stof(line.substr(5)) / 1000 : -0.012f; // "poke [MILLIMETRES]": the nearest button for a finger, pressed by one; or it stops so far before it
            else if (line.starts_with("touch ")) { // "touch ACROSS DOWN": the terminal she is at, there on its screen (0..1)
                if (std::sscanf(line.c_str() + 6, "%f %f", &try_touch[0], &try_touch[1]) == 2) try_type = "t", try_typed = 0;
            }
            else if (line.starts_with("type ")) try_type = line.substr(5), try_typed = 0; // "type NUMBERS": on the keypad she is at, by the right hand's first finger
            else if (line.starts_with("point ")) { // "point left|right X Y Z [SECONDS]": that hand, before her, points there; "point left|right on ACROSS DOWN 0 [SECONDS]": on the terminal's screen (0..1)
                auto& to = points_to[line.find("left") == line.npos];
                to.lasts = 5, to.on = line.find(" on ") != line.npos, std::sscanf(line.c_str() + line.find_first_of("-0123456789"), "%f %f %f %f", &to.at.x, &to.at.y, &to.at.z, &to.lasts);
            }
            else if (line.starts_with("watch ")) wrist_for = std::stof(line.substr(6)); // "watch SECONDS": the left wrist held before the eyes, for its watch
            else if (line.starts_with("raise ")) { // "raise ACROSS UP AHEAD [SECONDS]": both hands held so far from the head, palms to the eyes
                raised_for = 10;
                if (std::sscanf(line.c_str() + 6, "%f %f %f %f", &raised[0], &raised[1], &raised[2], &raised_for) < 3) raised_for = 0;
            }
            else if (line.starts_with("crawl ")) try_crawl = TryCrawl(line.substr(6));
            else if (line.starts_with("climb ")) try_climb = TryClimb(line.substr(6));
            else if (line == "flare" || line.starts_with("flare ")) {
                const auto says = [&](const char* w) { return line.find(w) != line.npos; };
                const size_t number = line.find_first_of("0123456789");
                moments.try_flare(!says("back") && !says("unlit"), number == line.npos ? 3.5f : std::stof(line.substr(number)), says("back"), says("take"), says("drop"), says("over") ? 170.0f : says("tilt") ? 90.0f : 0.0f);
                moments.try_catch(says("quick") ? 3 : says("toss") ? 1 : says("pass") ? 2 : says("swap") ? 4 : 0, says("wrong"));
                if (says("both")) moments.try_both(); // (what they have is for "give flare left|right" and "strike left|right")
            }
            else if (line.starts_with("record ")) { char to[400]; int n = 300; if (std::sscanf(line.c_str() + 7, "%399s %d", to, &n) >= 1) recorder.begin(to, n); }
            else if (line.starts_with("shot ")) shot_next = line.substr(5); // (a picture of both eyes, as it goes on)
            else if (line.starts_with("solid ") && level) { // "solid X Y Z RADIUS FILE": the triangles that are solid there, nine floats each, to find a way through them
                std::istringstream in(line.substr(6));
                gr::Vec3 at;
                float radius = 0;
                std::string to;
                in >> at.x >> at.y >> at.z >> radius >> to;
                std::vector<std::array<gr::Vec3, 3>> near;
                level->solid_near(at, radius, near);
                if (std::FILE* const f = std::fopen(to.c_str(), "wb")) {
                    for (const auto& t : near) for (const gr::Vec3& c : t) std::fwrite(&c.x, 4, 1, f), std::fwrite(&c.y, 4, 1, f), std::fwrite(&c.z, 4, 1, f);
                    std::fclose(f), std::printf("solid: %zu triangles\n", near.size());
                }
            }
            else if (line.starts_with("give flare")) moments.give_flare(line.ends_with("left") ? 0 : line.ends_with("right") ? 1 : -1);
            else if (line.starts_with("strike")) moments.try_strike(line.ends_with("left") ? 0 : 1);
            else if (line.starts_with("sound ") && game) game->sound(sounds_asked.emplace_back(line.substr(6)).c_str()); // (as game_sound has it)
            else if (line == "entrance") to_entrance();
            else if (line.starts_with("jump ")) jump_to(std::stoi(line.substr(5)), line.ends_with(" seen")); // which of kLevelStarts
            else if (line.starts_with("press ")) ordered = Presses(line.substr(6)), ordered_since = now;
            std::printf("--orders: %s\n", line.c_str());
        } catch (const std::exception& error) { std::printf("--orders: %s\n", error.what()); }
    };
    Uint64 last_frame = 0;
    double last_cpu_ms = 0;
    float hand_left = 0; // the way the hand that leads points
    int drawn = 0;
    double busy = 0, record_ms = 0, cull_ms = 0;
    int loads = 0;
    size_t draws = 0, triangles = 0, lean = 0, changes = 0;
    int64_t was_shown_at = 0;
    double clock_was[2] = {};
    struct Steps { // each: how far a clock went from picture to picture, of the time between those
        double least = 1e9, most = 0, off = 0; int n = 0, none = 0, twice = 0;
        void put(double by) { if (by >= 0 && by < 9) least = std::min(least, by), most = std::max(most, by), off += (by - 1) * (by - 1), n++, none += by < 0.25, twice += by > 1.75; }
    } steps[2]; // the smoke's, the game's
    struct { double record = 0, cull = 0; size_t draws = 0, triangles = 0; int scenes = 0; double follow = 0; size_t lean = 0, changes = 0; } before;
    int said = 0;
    Uint64 since = SDL_GetTicksNS();
    const int most = o.shot.empty() ? o.frames : std::max(o.frames, 10);
    while (open && !session->exit_requested() && (most == 0 || drawn < most)) {
        session->poll();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) open = false;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED)
                if (SDL_Gamepad* p = SDL_OpenGamepad(e.gdevice.which)) pads.push_back(p), std::printf("gamepad: %s (the window %s the keyboard)\n", SDL_GetGamepadName(p), SDL_GetKeyboardFocus() ? "has" : "does not have");
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED)
                std::erase_if(pads, [&](SDL_Gamepad* p) { return SDL_GetGamepadID(p) == e.gdevice.which && (SDL_CloseGamepad(p), true); });
            if (!game && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH || e.gbutton.button == SDL_GAMEPAD_BUTTON_START)) panel_open = !panel_open;
        }
        if (!session->begin_frame()) { SDL_Delay(5); continue; }
        const float dt = float(session->frame_interval()) * float(session->refreshes_per_frame());
        session->set_a_clicks(panel_open);
        session->update_input(dt, panel_open);
        SDL_UpdateGamepads(); // (what that was told of the controllers is theirs now, not at the next frame's events)
        if (!checks.empty()) wanted = checks[std::min(size_t(drawn / 12), checks.size() - 1)];
        apply();
        { // The part drawn this frame.
            const Uint64 now = SDL_GetTicksNS();
            const double budget = 1000 * session->frame_interval() * session->refreshes_per_frame();
            dynamic.set_most(full, std::min(display.least / full, 1.0f)), dynamic.set_room(display.room);
            const float before_size = dynamic.size();
            for (const gr::GpuTimer::Time& t : timer.take(device)) dynamic.drawn(t.ms, float(t.tag) / kSizeTag, false), gpu_ms += t.ms, timed++;
            const float share = last_frame ? dynamic.frame(double(now - last_frame) / 1e6, budget, last_cpu_ms) : dynamic.share();
            last_frame = now;
            if (display.dynamic && dynamic.size() != before_size) std::printf("eyes %.3f to %.3f: %s\n", double(before_size), double(dynamic.size()), dynamic.why());
            facts.now = o.check_dynamic ? full * (1 - 0.05f * float(drawn / 8 % 8)) : o.part > 0 ? std::min(o.part, full) : display.dynamic ? full * share : full;
            const int pw = std::min(int(float(facts.width) * facts.now / 8 + 0.01f) * 8, w), ph = std::min(int(float(facts.height) * facts.now / 8 + 0.01f) * 8, h);
            const bool upscale = display.upscale && display.taa;
            // (Enlarged it is always to the whole of the size chosen. For a while it was to 1.5 times what is drawn at most, which costs less: but then the size the
            // headset is handed goes up and down with the load, and that was to be seen in it.)
            temporal->set_part(pw, ph, upscale ? w : 0, upscale ? h : 0);
            session->set_eye_array_area(temporal->shown_width(), temporal->shown_height());
            session->set_drawn_size(display.dynamic ? pw : 0, display.dynamic ? ph : 0); // (as drawn, not as enlarged: by it the headset knows that the size follows the load, and gives the GPU its highest clocks)
            o.look.bias = temporal->bias(o.temporal);
        }
        auto stick = [&](SDL_GamepadAxis a) { // the one pushed farthest
            float most = 0;
            for (SDL_Gamepad* p : pads) if (const float v = float(SDL_GetGamepadAxis(p, a)) / 32767; std::abs(v) > std::abs(most)) most = v;
            return std::abs(most) < 0.15f ? 0.0f : most;
        };
        float turning = 0, walk[2] = {};
        static double heard_age = 0, heard_most = 0; // since the last report: how old what the game knew was, as its frame came
        static int heard_scenes = 0;
        if (game) {
            Pad all;
            auto add = [&](const Pad& p) { // (of two that push a stick, the one pushed farthest)
                for (int a = 0; a < 6; a++) if (std::abs(int(p.axes[a])) > std::abs(int(all.axes[a]))) all.axes[a] = p.axes[a];
                all.buttons |= p.buttons;
            };
            Pad held; // the headset's own controllers
            const double seconds = double(SDL_GetTicksNS()) / 1e9;
            for (SDL_Gamepad* p : pads) {
                Pad one;
                for (int a = 0; a < 6; a++) one.axes[a] = SDL_GetGamepadAxis(p, SDL_GamepadAxis(a));
                for (int b = 0; b < 15; b++) one.buttons |= uint32_t(SDL_GetGamepadButton(p, SDL_GamepadButton(b))) << b;
                if (SDL_GamepadHasButton(p, SDL_GAMEPAD_BUTTON_DPAD_UP)) add(one); // (a whole one)
                else held = one;
            }
            presses.add(held, seconds, person.on() ? own_since : 1e18);
            take_orders(seconds);
            ordered.add(held, seconds, ordered_since);
            if (Pad p; moments.skips_film() && std::fmod(seconds, 4) < 3.6) p.buttons = 1, add(p); // (A, held: the game's own way past a film of its story)
            if (touch.frame(held, seconds, (live.flags & LIVE_FIRST_PERSON) && !(live.flags & LIVE_PAUSED))) panel_open = !panel_open;
            { // what she carries, chosen at the hand
                Wheel::Hand by[2];
                for (int h = 0; h < 2; h++) if (gt3r::xr::Pose at; by[h].free = !moments.holds_other(h), session->aim(h, at)) by[h] = {true, by[h].free, at.pos, gr::normalize(at.matrix().transform_point({0, 0, -1}) - at.pos), session->grip(h)};
                const gr::Vec3 head = session->head().pos;
                if (try_wheel.at >= 0) try_wheel.act(by, held.buttons, wheel, head, dt);
                wheel.to_hand = display.comfort.wheel_to_hand;
                wheel.frame(dt, held.buttons, by, head, display.comfort.wheel && person.on() && (live.flags & LIVE_FIRST_PERSON) && !(live.flags & LIVE_PAUSED) && !panel_open && !moments.stays() && !moments.at_screen());
                wheel.mask(held.buttons);
                if (const int h = wheel.chosen(); h >= 0) moments.wheel_gives(h), session->vibrate(h, 0.5f, 0, 0.03f);
                if (wheel.shown() && wheel.points() && live.wheel != wheel_at && wheel_at && live.wheel) session->vibrate(wheel.hand(), 0.2f, 0, 0.012f); // (from one to the next)
                wheel_at = wheel.shown() && wheel.points() ? live.wheel : 0;
                moments.wheel_at(wheel.hand());
            }
            add(held);
            const float rolled = float(all.axes[3]) / -32767;
            if (person.on() && !(live.flags & LIVE_PAUSED)) { // the right stick turns, and nothing else
                if (!panel_open) turning = float(all.axes[2]) / 32767, walk_from(float(all.axes[0]) / 32767, float(all.axes[1]) / -32767, display.comfort.straight, walk);
                if (display.comfort.wheel || !live.wheel) all.axes[2] = all.axes[3] = 0;
                wheel.pad(all.axes, all.buttons);
            }
            if (vent_stops) all.axes[0] = all.axes[1] = 0; // (nor does the game believe that she walks)
            if (person.on() && way_at < way.size() && seconds > stay_until) all.axes[1] = -32767; // (--go: the game waits to see the stick pushed)
            screen_press[0] = all.buttons & 4, screen_press[1] = all.buttons & 1, screen_roll = 0;
            if (person.on() && !(live.flags & LIVE_PAUSED) && !panel_open && !moments.stays()) { // (each hand's own button is the game's A for what that hand is at)
                const auto b = use_hands.frame(dt, {screen_press[0], screen_press[1]}, {(live.flags & LIVE_AT_LEFT) != 0, (live.flags & LIVE_AT_RIGHT) != 0}, live.flags & LIVE_LEFT ? 0 : 1, (live.flags >> LIVE_USES) != 0);
                all.buttons = (all.buttons & ~5u) | uint32_t(b.a) | uint32_t(b.x) * 4;
            } else use_hands.clear();
            if (moments.at_screen() && person.on()) { // what the terminal hears of, and nothing else
                all.buttons &= ~5u;
                if (live.terminal.over == 2 && std::abs(rolled) > std::abs(turning)) screen_roll = std::abs(rolled) > 0.2f ? rolled : 0, turning = 0;
            }
            for (int h = 0; h < 2; h++) if (moments.busy(h)) all.buttons &= ~(1u << (9 + h)); // (a grip that takes hold of something of ours)
            if (moments.has_flare()) all.axes[4] = all.axes[5] = 0; // (lit and thrown by the hand that has it)
            if (moments.games_flare()) all.buttons &= ~4u; // (X lights it, or has it aimed and put down, by the game's own arms, behind the hand's back)
            if (moments.presses()) all.buttons |= 1;
            wheel_there = game->wheel(wheel.shown()); // (before it is asked for it)
            game->pad(panel_open ? Pad{} : all);
            if (!o.orders.empty() && ((all.buttons ^ told_buttons) & 5)) told_buttons = all.buttons, std::printf("buttons: the game is told%s%s\n", all.buttons & 1 ? " A" : "", all.buttons & 4 ? " X" : "");
        }
        const float turn = game ? 0 : stick(SDL_GAMEPAD_AXIS_RIGHTX);
        if (std::abs(turn) > 0.6f && !turned) {
            o.heading += turn > 0 ? 30.0f : -30.0f, turned = true;
            temporal->restart();
        }
        if (std::abs(turn) < 0.3f) turned = false;
        FirstPerson::Head at_head;
        float head_up = 0;
        if (game) {
            const gt3r::xr::Pose at = session->head();
            const gr::Mat4 m = at.matrix();
            at_head = {at.pos.x, at.pos.y, at.pos.z, std::atan2(m.at(0, 2), m.at(2, 2))}, head_up = std::asin(std::clamp(-m.at(1, 2), -1.0f, 1.0f));
        }
        if (person.on() && way_at < way.size() && double(SDL_GetTicksNS()) / 1e9 > stay_until) { // --go
            const float dx = way[way_at][0] - live.body[0], dz = way[way_at][1] - live.body[2];
            const float off = std::remainder(std::atan2(dx, dz) - person.heading(at_head), 6.2831853f);
            if (std::hypot(dx, dz) < 0.25f) stay_until = double(SDL_GetTicksNS()) / 1e9 + double(way[way_at][2]), std::printf("--go: at %.2f %.2f\n", live.body[0], live.body[2]), way_at++;
            else turning = std::clamp(off * 2, -1.0f, 1.0f), walk[1] = std::abs(off) < 0.15f ? 1.0f : 0.0f;
        }
        const bool late = o.late && (drawn % 5 == 2 || drawn % 7 == 3); // (--late-scenes: as where the game is the slower of the two, to see what that does)
        if (game && !late) for (GameHost::Scene& s : game->take()) {
            float game_view[16], game_eye[3]; // (as they are, whatever is kept in place of them)
            std::copy_n(s.frame.view, 16, game_view), std::copy_n(s.frame.eye, 3, game_eye);
            moments.scene(s.frame, s.lists(), display.comfort);
            const bool hers = s.frame.flags & LIVE_FIRST_PERSON, own = hers || (moments.stays() && person.on());
            if (own && (!person.on() || (hers && moments.settling()))) person.begin(s.frame.body[3] + scripted.left, at_head), own_since = double(SDL_GetTicksNS()) / 1e9;
            if (!own && (person.on() || !scenes || SDL_GetTicksNS() - last_scene > 500'000'000)) person.end(), scripted = at_head;
            if (hers) person.scene(s.frame.body, s.frame.eye[1] - s.frame.body[1], s.frame.went);
            if (s.frame.heard > 0) { const double age = double(SDL_GetTicksNS()) / 1e9 - s.frame.heard; heard_age += age, heard_most = std::max(heard_most, age), heard_scenes++; }
            live = s.frame, scenes++, last_scene = SDL_GetTicksNS();
            if (live_level != live.level) { // (another level: what it holds is all told again, each object with its new parts)
                no_ladder(), vent_of = -1, vent_solid.clear(), live_level = live.level;
                std::string folder = live_level;
                for (char& c : folder) c = char(std::tolower(static_cast<unsigned char>(c)));
                while (folder.ends_with('/')) folder.pop_back();
                try { load(std::filesystem::path(o.player) / "share/data/data/env" / folder); }
                catch (const std::exception& error) { level.reset(), std::printf("%s: %s\n", folder.c_str(), error.what()); }
                if (level) for (const auto& [at, f] : films) level->film(at.first, at.second, f.width, f.height, f.rgba.data());
                temporal->restart();
            }
            const Uint64 began = SDL_GetTicksNS();
            if (!o.orders.empty()) recorder.hear(s.frame, s.lists());
            if (level) level->follow(s.frame, s.lists());
            worn.clear();
            if (level) for (const int place : level->helmets({game_eye[0], game_eye[1], game_eye[2]})) { // what is on her head: where it is before the game's eye
                gr::Mat4 view, at;
                const float* const rows = level->place_rows(place);
                for (int k = 0; k < 4; k++) for (int c = 0; c < 4; c++) view.at(k, c) = game_view[c * 4 + k], at.at(k, c) = k < 3 ? rows[k * 4 + c] : c == 3 ? 1.0f : 0.0f;
                const gr::Mat4 now = view * at;
                gr::Mat4& rests = sits.try_emplace(place, now).first->second;
                // (The game's own animations shake it and have it breathe, 2 mm. Taken as it is while she only stands or walks, and that slowly.)
                if (s.frame.flags & LIVE_FIRST_PERSON) for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) if (const float off = now.at(k, c) - rests.at(k, c); std::abs(off) > 0.02f) rests.at(k, c) = now.at(k, c); else rests.at(k, c) += off / 144;
                worn.emplace_back(place, rests);
            }
            if (worn.empty()) sits.clear();
            follow_ms += double(SDL_GetTicksNS() - began) / 1e6;
        }
        if (game) for (GameHost::Film& f : game->films()) {
            const std::pair at{int(f.is.source), int(f.is.index)};
            if (level) level->film(at.first, at.second, f.width, f.height, f.rgba.empty() ? nullptr : f.rgba.data());
            if (f.rgba.empty()) films.erase(at); else films.insert_or_assign(at, std::move(f));
        }
        if (person.on()) {
            // (only the feet follow a hand: what the game hears of where she looks is the head's)
            if (gt3r::xr::Pose hand; display.comfort.walk_by && session->aim(display.comfort.walk_by - 1, hand)) {
                const gr::Vec3 to = hand.matrix().transform_point({0, 0, -1}) - hand.pos;
                hand_left = hand_yaw(to.x, to.y, to.z, hand_left);
            } else hand_left = at_head.left;
            const FirstPerson::Head by{at_head.x, at_head.y, at_head.z, hand_left};
            const float ahead = person.heading(by), s = std::sin(ahead), c = std::cos(ahead);
            if (moments.stays()) walk[0] = walk[1] = 0;
            if (moments.falls()) {
                if (!person.is_led()) person.middle(at_head, fell_from);
                float to[3];
                Fall::eyes(moments.falling(), fell_from, to), person.led(to, at_head);
            } else if (!climb_on_ladder(at_head, dt)) person.gets_up();
            if (ladder.on()) walk[0] = walk[1] = turning = 0;
            float wish[2] = {(c * walk[0] + s * walk[1]) * live.pace, (-s * walk[0] + c * walk[1]) * live.pace};
            crawl_in_vent(at_head, dt, wish);
            Comfort low = display.comfort;
            if (crawl.in()) low.crouched = std::min(low.crouched, low.crawling); // (so that an arm reaches the floor)
            person.wish(wish[0], wish[1]);
            const bool carries = (live.flags & LIVE_FIRST_PERSON) && !(live.flags & LIVE_PAUSED) && !moments.stays() && !ladder.on() && (live.doing == 0x10 || live.doing == 0x2E); // (else the game drops a step: own_view.c)
            float middle[3], faces[2], from[3];
            person.eyes(at_head, from);
            const bool before = level && (live.flags & LIVE_FIRST_PERSON) && !moments.stays() && Moments::faces_screen(*level, {from[0], from[1], from[2]}, middle, faces);
            person.screen(before ? middle : nullptr, faces, at_head);
            if (person.frame(turning, low, at_head, dt, carries)) temporal->restart();
            uint32_t climbs = 0;
            float climb[3] = {};
            if (ladder.on()) climbs = ladder.low() ? 2 : 1, climb[0] = ladder.feet().x, climb[1] = ladder.feet().y, climb[2] = ladder.feet().z;
            if (enters > 0 && (enters += dt) > 0.7f) person.begin(0, at_head), enters = 0, std::printf("at the entrance\n"); // (the game has her there by then)
            if (puts > 0) {
                climbs = 1, puts -= dt, std::copy_n(put, 3, climb);
                if (std::hypot(put[0] - live.body[0], put[1] - live.body[1], put[2] - live.body[2]) < 0.03f || puts <= 0) std::printf("put: at %.2f %.2f %.2f\n", live.body[0], live.body[1], live.body[2]), puts = 0;
            }
            const auto& takes = moments.card_thing();
            const auto& picks = moments.picks();
            game->head({1, person.heading(at_head), look_up < 5 ? look_up : head_up, {person.went()[0], person.went()[1]}, double(SDL_GetTicksNS()) / 1e9, moments.clock(),
                        uint32_t(points[0].is) + uint32_t(points[1].is) * 2, {{points[0].from.x, points[0].from.y, points[0].from.z}, {points[1].from.x, points[1].from.y, points[1].from.z}}, {{points[0].along.x, points[0].along.y, points[0].along.z}, {points[1].along.x, points[1].along.y, points[1].along.z}}, use_hands.wants(), uint32_t(takes.is) + takes.in, {takes.at.x, takes.at.y, takes.at.z},
                        panel_open ? 0 : moments.screen().state(), {moments.screen().x(), moments.screen().y()}, screen_roll, moments.touched(), {moments.touched_at().x, moments.touched_at().y, moments.touched_at().z}, {picks[0], picks[1], picks[2], picks[3], picks[4], picks[5]}, {wish[0], wish[1]}, moments.ask(), wheel.nothing() && display.comfort.wheel, moments.flares(), climbs, {climb[0], climb[1], climb[2]}, rungs != nullptr,
                        moments.at_keypad(), {moments.keypad_at().x, moments.keypad_at().y, moments.keypad_at().z}, moments.keyed(), moments.key(), display.comfort.vents && !display.comfort.vent_stick ? crawl.on() ? 3u : 1u : crawl.on() ? 2u : 0u,
                        moments.at_bar(), {moments.bar_at().x, moments.bar_at().y, moments.bar_at().z}});
        } else if (no_ladder(), no_vent(dt); game) game->head({0, 0, 0, {person.went()[0], person.went()[1]}, double(SDL_GetTicksNS()) / 1e9, moments.clock(), 0, {}, {}, 0, 0, {}, 0, {}, 0, moments.touched(), {}, {}, {}, moments.ask(), 0, 0, 0, {}, 0, 0, {}, moments.keyed(), moments.key(), 0, 0, {}});
        if (game && moments.frame(dt, live.flags & LIVE_FIRST_PERSON, SDL_GetTicksNS() - last_scene > 500'000'000)) temporal->restart();
        if (const auto* at = moments.stands()) { // (seen from there as the game still brings her to it)
            person.begin(at->heading + scripted.left, at_head), own_since = double(SDL_GetTicksNS()) / 1e9;
            person.scene(at->body, 1.57f, person.went());
        }
        if (moments.came_back() && person.on()) person.stay();
        if (level) level->health = o.health >= 0 ? o.health : live.health >= 0 ? live.health : 1;
        if (static int told = -1; live.health >= 0 && WatchFace::steps(live.health) != told) told = WatchFace::steps(live.health), std::printf("her health: %.1f%%, %d of %d on her watch\n", double(live.health) * 100, told, WatchFace::kSteps);
        if (level) level->own_body = display.comfort.body && !moments.falls(), level->scene_hands = game && !moments.in_pod() && !moments.at_card() && !moments.keeps_hands() && !(moments.lies() && display.comfort.hands) && (!(live.flags & LIVE_FIRST_PERSON) || moments.stays());
        if (level) level->scene_body = level->scene_hands && !person.on() && !moments.stays() && !moments.falls() && !moments.lies();
        // A film or a wait: the game draws no world, and neither do we.
        const bool interface = game && game->interface_shown(), film = game && interface && !moments.skips() && SDL_GetTicksNS() - last_scene > 500'000'000, dark = film || moments.dark() || enters > 0;
        if (interface && screen >= 0) {
            const gt3r::xr::Pose at = session->head();
            const gr::Mat4 m = at.matrix();
            place.frame(std::atan2(m.at(0, 2), m.at(2, 2)), at.pos.x, at.pos.y, at.pos.z, dt, film != was_dark);
            was_dark = film;
            constexpr float kAhead = 2.4f, kWidth = 2.9f; // (62 degrees across: whole at a glance, and as sharp as its pixels allow)
            gt3r::xr::Pose pose;
            pose.pos = {place.x(kAhead), place.y(), place.z(kAhead)};
            pose.qw = std::cos(place.yaw() / 2), pose.qy = std::sin(place.yaw() / 2);
            if (wheel.shown() && !film) { // the game's own, its round part alone, where the hand asked for it: as soon as it is there without what lies round it
                if (wheel_there) {
                    const float wide = Wheel::kRing * kWheelPart.w / kWheelRing;
                    session->show_picture(screen, facing_pose(wheel.middle() + wheel.right() * ((kWheelPart.x + kWheelPart.w / 2.0f - kWheelX) * Wheel::kRing / kWheelRing), wheel.right(), wheel.top(), wheel.face()), wide, 1, kWheelPart);
                }
                if (live.wheel && wheel_there) {
                    if (display.comfort.wheel_ray) if (gt3r::xr::Pose aim; session->aim(wheel.hand(), aim)) session->show_pointer(aim.pos, wheel.end(), false, kBeam, {0.45f, 1.0f, 0.6f}, wheel.open() ? 0.6f : 0.0f);
                    if (wheel.open() && cross >= 0) session->show_picture(cross, facing_pose(wheel.end() + wheel.face() * 0.004f, wheel.right(), wheel.top(), wheel.face()), 0.022f, wheel.points() ? 1.0f : 0.7f);
                }
            } else if (film || moments.interface() > 0) session->show_picture(screen, pose, kWidth, film ? 1 : moments.interface(), {0, kStrip, 1920, 1080});
            if (!film && person.on() && !moments.stays() && !wheel.shown()) at_hand(*session, live.flags & LIVE_LEFT ? 0 : 1, screen, moments.interface());
        }
        if (game) { // how a flare is lit, beside the hand that has one, until one was
            if (moments.lit_flare() && !wanted.comfort.knows_flares) wanted.comfort.knows_flares = true, keep_display(), std::printf("a flare was lit: no more telling how\n");
            const int h = display.comfort.knows_flares || wheel.shown() || panel_open ? -1 : moments.unlit_flare();
            if (h >= 0) hint_hand = h;
            const auto beside = [&](int hand, const Words& w, float much) {
                gt3r::xr::Pose at;
                if (much <= 0 || w.is < 0 || !session->hand(hand, at)) return;
                const gt3r::xr::Pose head = session->head();
                const gr::Vec3 to = head.pos - at.pos;
                const float far = std::max(std::hypot(to.x, to.z), 0.05f);
                const gr::Vec3 right{to.z / far, 0, -to.x / far}, middle = at.pos + right * (hand ? -0.1f : 0.1f) + gr::Vec3{0, 0.03f, 0}, face = gr::normalize(head.pos - middle), level_across = gr::cross({0, 1, 0}, face);
                // (Level; but right under the eyes that says little, and it is as the head is turned.)
                gr::Vec3 own = head.matrix().transform_point({1, 0, 0}) - head.pos;
                own.y = 0;
                const gr::Vec3 across = gr::normalize(level_across + (own - face * gr::dot(own, face)) * std::clamp((0.6f - gr::length(level_across)) / 0.25f, 0.0f, 1.0f));
                session->show_picture(w.is, facing_pose(middle, across, gr::cross(face, across), face), w.wide, much * moments.light());
            };
            beside(hint_hand, hint_is[hint_hand], hint.frame(dt, h >= 0 ? hint_hand : -1));
            // And that what shines violet goes to the chest, until something was put away there.
            if (moments.stashed() && !wanted.comfort.knows_stash) wanted.comfort.knows_stash = true, keep_display(), std::printf("something was put away: no more telling how\n");
            const auto says = wheel.shown() || panel_open ? StashLesson::Says::Nothing : moments.lesson().says();
            if (moments.lesson_hand() >= 0) stash_hand = moments.lesson_hand();
            const int before = stash_hint.what();
            const float told = stash_hint.frame(dt, int(says) - 1);
            if (stash_hint.what() != before) std::printf("the chest, in words: %s\n", stash_hint.what() ? "let go" : "stash");
            beside(stash_hand, stash_is[std::max(stash_hint.what(), 0)], told);
        }
        if (trace) {
            float from[3] = {};
            if (person.on()) person.origin(from);
            std::fprintf(trace, "%.4f %d %.4f %.4f %.4f %.3f  %.4f %.4f %.4f  %.4f %.4f %.4f %.4f  %.4f %.4f %.4f\n", double(SDL_GetTicksNS()) / 1e9, int(live.flags) | int(person.on()) << 4, double(from[0]), double(from[1]), double(from[2]), double(person.facing()),
                         double(live.body[0]), double(live.body[1]), double(live.body[2]), double(live.eye[0]), double(live.eye[1]), double(live.eye[2]), double(live.body[3]), double(live.view[2]), double(live.view[6]), double(live.view[10]));
        }
        // The seat: its origin at `at`, facing the heading. A seated point's z runs backwards, the game's ahead.
        const float r = o.heading * 0.0174533f;
        auto to_world = [&](const gr::Vec3& v) { return gr::Vec3{std::cos(r) * v.x - std::sin(r) * v.z, v.y, -std::sin(r) * v.x - std::cos(r) * v.z}; };
        const gr::Mat4 head = session->head().matrix();
        const gr::Vec3 ahead = gr::normalize(to_world({-head.at(0, 2), 0, -head.at(2, 2)})), right{ahead.z, 0, -ahead.x};
        const float speed = 2.5f * dt;
        o.at = o.at + ahead * (-stick(SDL_GAMEPAD_AXIS_LEFTY) * speed) + right * (stick(SDL_GAMEPAD_AXIS_LEFTX) * speed);
        o.at.y -= stick(SDL_GAMEPAD_AXIS_RIGHTY) * speed;

        if (!game) take_orders(double(SDL_GetTicksNS()) / 1e9);
        SDL_GPUTexture* target = session->eyes_valid() ? session->eye_array() : nullptr;
        if (target) {
            Views views;
            views.count = 2;
            gr::Mat4 seated = gr::scale({1, 1, -1}) * gr::rotate_y(-r) * gr::translate(-o.at);
            if (person.on()) { // her own eyes, the horizon level
                float from[3];
                person.origin(from);
                const float axes[3][3] = {{person.across(1, 0), 0, person.along(1, 0)}, {0, 1, 0}, {person.across(0, 1), 0, person.along(0, 1)}};
                for (int k = 0; k < 3; k++) {
                    seated.at(k, 3) = 0;
                    for (int c = 0; c < 3; c++) seated.at(k, c) = axes[k][c], seated.at(k, 3) -= axes[k][c] * from[c];
                }
            } else if (game && scenes) { // the game's camera, all its turns too; the head moves from there
                for (int k = 0; k < 4; k++) for (int c = 0; c < 4; c++) seated.at(k, c) = (k == 2 ? -1.0f : 1.0f) * live.view[c * 4 + k];
                gr::Mat4 room;
                const float cl = std::cos(scripted.left), sl = std::sin(scripted.left);
                for (int k = 0; k < 4; k++) for (int c = 0; c < 4; c++) room.at(k, c) = k == c ? 1.0f : 0.0f;
                room.at(0, 0) = cl, room.at(0, 2) = sl, room.at(2, 0) = -sl, room.at(2, 2) = cl;
                room.at(0, 3) = scripted.x, room.at(1, 3) = scripted.y, room.at(2, 3) = scripted.z;
                seated = room * seated;
            }
            // A scene of the game's on a flat screen: its camera as it is, the same for both eyes, without the head's part in it; the screen stays where it came up.
            constexpr float kFlatAhead = 2.6f, kFlatWide = 3.2f, kFlatHigh = kFlatWide * 9 / 16, kFlatTan = 0.52f; // (metres; half the picture's height, as the game's 55 degrees have it)
            const bool on_screen = display.comfort.flat && game && scenes && !person.on() && !film && !dark;
            if (on_screen != flat) {
                flat = on_screen, temporal->restart(), std::printf(flat ? "a scene, on a flat screen\n" : "the flat screen has gone\n");
                const gt3r::xr::Pose at = session->head();
                const gr::Mat4 m = at.matrix();
                const float left = std::atan2(m.at(0, 2), m.at(2, 2));
                flat_at = {}, flat_at.pos = at.pos + gr::Vec3{-std::sin(left), 0, -std::cos(left)} * kFlatAhead, flat_at.qw = std::cos(left / 2), flat_at.qy = std::sin(left / 2);
            }
            if (flat) for (int k = 0; k < 4; k++) for (int c = 0; c < 4; c++) seated.at(k, c) = (k == 2 ? -1.0f : 1.0f) * live.view[c * 4 + k];
            const gr::Mat4 to_game = gr::inverse(seated);
            gr::Mat4 projection[2];
            for (int i = 0; i < 2; i++) {
                gt3r::xr::Eye eye = session->eye(i);
                if (o.still) eye.pose = {}, eye.pose.pos = {i ? 0.032f : -0.032f, 0, 0}, eye.pose.qw = 1;
                if (o.made_head) {
                    const float half = 0.002f * float(drawn);
                    eye.pose = {};
                    eye.pose.pos = {i ? 0.032f : -0.032f, 0, 0.002f * float(drawn)}, eye.pose.qy = std::sin(half), eye.pose.qw = std::cos(half);
                }
                if (flat) eye.pose = {}, eye.pose.qw = 1, eye.tan_up = kFlatTan, eye.tan_down = -kFlatTan, eye.tan_right = kFlatTan * 16 / 9, eye.tan_left = -eye.tan_right;
                projection[i] = eye.projection(0.05f, 2000);
                views.view_proj[i] = projection[i] * gr::inverse(nod == 0 || flat ? eye.pose.matrix() : head * gr::rotate_x(nod) * gr::inverse(head) * eye.pose.matrix()) * seated;
                const gr::Vec3 p = eye.pose.pos;
                views.eye[i] = {to_game.at(0, 0) * p.x + to_game.at(0, 1) * p.y + to_game.at(0, 2) * p.z + to_game.at(0, 3), to_game.at(1, 0) * p.x + to_game.at(1, 1) * p.y + to_game.at(1, 2) * p.z + to_game.at(1, 3),
                                to_game.at(2, 0) * p.x + to_game.at(2, 1) * p.y + to_game.at(2, 2) * p.z + to_game.at(2, 3)};
            }
            { // What the lenses show; a little more, as by the time it is shown the head has turned on.
                const bool anew = lens_changes != session->lens_changes();
                if (anew) for (int i = 0; i < 2; i++) lenses.eyes[i] = o.try_lenses > 0 ? Lenses::round(o.try_lenses) : Lenses::around(session->lens_area(i));
                if (anew && !lenses.known()) lenses = Lenses::measured(session->eye(0).tan_left, session->eye(0).tan_right, session->eye(0).tan_down, session->eye(0).tan_up);
                lens_changes = session->lens_changes();
                const Lenses use = display.lenses && !flat ? lenses : Lenses{};
                temporal->lenses = use.numbers(projection, kLensMargin, 0), temporal->wider = use.numbers(projection, kLensMargin + 0.03f, 0);
                if (level) level->hidden = use.numbers(projection, kLensMargin + 0.02f, 1);
                if (anew) std::printf("lenses: %s; %.1f%% of the view with nothing to spare, %.1f%% as it is drawn\n", lenses.known() ? "known" : "the headset does not say", double(Lenses::share(lenses.numbers(projection, 0, 0))) * 100, double(Lenses::share(lenses.numbers(projection, kLensMargin, 0))) * 100);
                if (anew) for (int i = 0; i < 2; i++) std::printf("eye %d sees %.4f %.4f %.4f %.4f (left, right, down, up)\n", i, double(session->eye(i).tan_left), double(session->eye(i).tan_right), double(session->eye(i).tan_down), double(session->eye(i).tan_up));
            }
            if (level) {
                Moments::Hand held[2];
                for (int h = 0; h < 2; h++) if (gt3r::xr::Pose at; session->hand(h, at)) {
                    const gr::Mat4 m = to_game * at.matrix();
                    const auto axis = [&](int c) { return gr::normalize(gr::Vec3{m.at(0, c), m.at(1, c), m.at(2, c)}); };
                    held[h] = {true, {{m.at(0, 3), m.at(1, 3), m.at(2, 3)}, axis(0), axis(1), axis(2)}, session->trigger(h), session->grip(h), {}, {}, screen_press[h]};
                    held[h].from = held[h].at.at, held[h].along = axis(1) * -1.0f;
                    if (gt3r::xr::Pose aim; session->aim(h, aim)) {
                        const gr::Mat4 a = to_game * aim.matrix();
                        held[h].from = {a.at(0, 3), a.at(1, 3), a.at(2, 3)}, held[h].along = gr::normalize(gr::Vec3{-a.at(0, 2), -a.at(1, 2), -a.at(2, 2)});
                    }
                }
                if (const int h = try_wheel.hand; try_wheel.at >= 0) { // (where that hand is, as if it were tracked; it closes on what it is given)
                    gt3r::xr::Pose at;
                    at.pos = try_wheel.from, at.qw = 1;
                    const gr::Mat4 m = to_game * at.matrix();
                    const auto axis = [&](int c) { return gr::normalize(gr::Vec3{m.at(0, c), m.at(1, c), m.at(2, c)}); };
                    held[h] = {true, {{m.at(0, 3), m.at(1, 3), m.at(2, 3)}, axis(0), axis(1), axis(2)}, 0, try_wheel.at > try_wheel.lasts - (try_wheel.grip ? 0.3f : 0.0f) ? 1.0f : 0.0f, {}, {}, false};
                    held[h].from = held[h].at.at, held[h].along = axis(2) * -1.0f;
                }
                if (wrist_for > 0) { // (so is a wrist whose watch is looked at)
                    wrist_for -= dt;
                    gt3r::xr::Pose at = session->head();
                    const gr::Mat4 m = to_game * at.matrix() * gr::translate({0.1f, -0.04f, -0.3f});
                    const auto axis = [&](int c, float way) { return gr::normalize(gr::Vec3{m.at(0, c), m.at(1, c), m.at(2, c)}) * way; };
                    const gr::Vec3 thumb = gr::normalize(axis(1, -1) + axis(2, 0.35f));
                    held[0] = {true, {{m.at(0, 3), m.at(1, 3), m.at(2, 3)}, gr::cross(axis(0, 1), thumb), axis(0, -1), thumb * -1.0f}, 0, 0, {}, {}, false};
                    held[0].from = held[0].at.at, held[0].along = axis(0, 1);
                }
                if (raised_for > 0) for (int h = 0; h < 2; h++) { // (so are both that are raised before the head)
                    raised_for -= h ? dt : 0;
                    gt3r::xr::Pose at = session->head();
                    const gr::Mat4 m = to_game * at.matrix() * gr::translate({h ? raised[0] : -raised[0], raised[1], -raised[2]});
                    const auto axis = [&](int c, float way) { return gr::normalize(gr::Vec3{m.at(0, c), m.at(1, c), m.at(2, c)}) * way; };
                    held[h] = {true, {{m.at(0, 3), m.at(1, 3), m.at(2, 3)}, gr::cross(axis(1, 1), axis(0, h ? 1.0f : -1.0f)), axis(1, -1), axis(0, h ? -1.0f : 1.0f)}, 0, 0, {}, {}, false};
                    held[h].from = held[h].at.at, held[h].along = axis(1, 1);
                }
                if (try_climb.at >= 0 && rungs) for (int h = 0; h < 2; h++) if (const auto& b = try_climb.is[h]; b.is) { // (so are both of who tries the ladder)
                    // (over the eyes a hand reaches up, by the chest away; the thumbs inwards)
                    const gr::Vec3 ahead = gr::normalize(b.along + gr::Vec3{0, std::clamp((b.at.y - ladder.eyes().y + 0.5f) * 2, 0.0f, 3.0f), 0}), thumb = gr::normalize(gr::cross(b.along, gr::Vec3{0, 1, 0})) * (h ? 1.0f : -1.0f);
                    held[h] = {true, {b.at, gr::cross(ahead, thumb), ahead * -1.0f, thumb * -1.0f}, 0, b.grip, b.from, ahead, false};
                }
                if (try_crawl.at >= 0) for (int h = 0; h < 2; h++) if (const auto& b = try_crawl.is[h]; b.is) { // (so are both of who crawls: palms down)
                    const gr::Vec3 ahead = gr::normalize(try_crawl.way + gr::Vec3{0, -0.2f, 0}), thumb = gr::normalize(gr::cross(gr::Vec3{0, 1, 0}, ahead)) * (h ? -1.0f : 1.0f);
                    held[h] = {true, {b.at, gr::cross(ahead, thumb), ahead * -1.0f, thumb * -1.0f}, 0, b.grip, b.at, ahead, false};
                }
                Comfort comfort = display.comfort;
                if (try_poke >= 0) { // (its first finger comes to the nearest button from 20 cm before it, and goes back)
                    const LevelRenderer::Button* b = nullptr;
                    const gr::Vec3 eye = (views.eye[0] + views.eye[1]) * 0.5f;
                    for (const auto& i : level->buttons()) if (level->place_shown(i.place) && (!b || gr::length(i.at - eye) < gr::length(b->at - eye))) b = &i;
                    if ((try_poke += dt) > 4 || !b || !level->hand_rig().ready()) try_poke = -1;
                    else {
                        HandPose as;
                        as.is = true, as.size = comfort.hand_size, as.ahead = b->out * -1.0f, as.thumb = std::abs(b->out.y) > 0.7f ? gr::normalize(gr::cross(gr::Vec3{b->at.x - eye.x, 0, b->at.z - eye.z}, gr::Vec3{0, 1, 0})) : gr::Vec3{0, 1, 0}, comfort.hand_lean = 0;
                        const float off = std::max(std::abs(try_poke - 2) * 0.13f + std::min(poke_to, -0.012f), poke_to);
                        held[1] = {true, {b->at + b->out * std::min(off, 0.2f) - level->hand_rig().tip(1, as, 1), gr::cross(as.ahead, as.thumb), as.ahead * -1.0f, as.thumb * -1.0f}};
                        held[1].from = held[1].at.at, held[1].along = as.ahead;
                    }
                }
                using Panes = std::vector<ScreenHands::Triangle>;
                const auto pane_part = [](const Panes& pane, const std::array<float, 2>& to) { return std::min_element(pane.begin(), pane.end(), [&](const auto& a, const auto& b) { // (a screen is round, a little: by the part that is nearest)
                    const auto off = [&](const auto& t) { return std::hypot((t.uv[0][0] + t.uv[1][0] + t.uv[2][0]) / 3 - to[0], (t.uv[0][1] + t.uv[1][1] + t.uv[2][1]) / 3 - to[1]); };
                    return off(a) < off(b);
                }); };
                const auto pane_point = [](const ScreenHands::Triangle& t, const std::array<float, 2>& to) { // (its two sides are the picture's own)
                    const float u1 = t.uv[1][0] - t.uv[0][0], v1 = t.uv[1][1] - t.uv[0][1], u2 = t.uv[2][0] - t.uv[0][0], v2 = t.uv[2][1] - t.uv[0][1], by = u1 * v2 - u2 * v1;
                    const float u = to[0] - t.uv[0][0], v = to[1] - t.uv[0][1];
                    return t.at[0] + (t.at[1] - t.at[0]) * ((u * v2 - u2 * v) / by) + (t.at[2] - t.at[0]) * ((u1 * v - u * v1) / by);
                };
                if (!try_type.empty()) { // (a number each second: from 6 cm before it to 1 cm behind it, and back)
                    constexpr float kEach = 1;
                    const size_t at = size_t((try_typed += dt) / kEach);
                    if (at >= try_type.size()) try_type.clear();
                    else if (const auto& pane = try_type[at] == 't' ? moments.terminal_pane() : moments.keypad_pane(); !pane.empty() && level->hand_rig().ready()) {
                        const auto to = try_type[at] == 't' ? try_touch : Keypad::place_of(try_type[at] - '0');
                        const auto& t = *pane_part(pane, to);
                        const gr::Vec3 is = pane_point(t, to), eye = (views.eye[0] + views.eye[1]) * 0.5f;
                        gr::Vec3 out = gr::normalize(gr::cross(t.at[1] - t.at[0], t.at[2] - t.at[0]));
                        if (gr::dot(out, eye - is) < 0) out = out * -1.0f;
                        HandPose as;
                        as.is = true, as.size = comfort.hand_size, as.ahead = out * -1.0f, as.thumb = {0, 1, 0}, comfort.hand_lean = 0;
                        const float off = std::abs(std::fmod(try_typed, kEach) / kEach - 0.5f) * 0.14f - 0.01f;
                        held[1] = {true, {is + out * off - level->hand_rig().tip(1, as, 1), gr::cross(as.ahead, as.thumb), as.ahead * -1.0f, as.thumb * -1.0f}};
                        held[1].from = held[1].at.at, held[1].along = as.ahead;
                    }
                }
                for (int h = 0; h < 2; h++) if (points_to[h].lasts > 0) {
                    points_to[h].lasts -= dt;
                    gr::Vec3 end = points_to[h].at;
                    if (const auto& pane = moments.terminal_pane(); points_to[h].on) {
                        if (pane.empty()) continue;
                        end = pane_point(*pane_part(pane, {end.x, end.y}), {end.x, end.y});
                    }
                    const gr::Vec3 from = to_game.transform_point(session->head().matrix().transform_point({h ? 0.18f : -0.18f, -0.25f, -0.35f})), along = gr::normalize(end - from), thumb = gr::normalize(gr::cross(gr::cross(along, gr::Vec3{0, 1, 0}), along));
                    held[h] = {true, {from, gr::cross(along, thumb), along * -1.0f, thumb * -1.0f}, 0, 0, from, along, screen_press[h]};
                }
                if (const auto& on = moments.screen(); !o.orders.empty()) { // (what the terminal hears, and what it is at)
                    const std::array<uint32_t, 5> now{uint32_t(on.hand() + 1), on.state(), live.terminal.state, live.terminal.folder, live.terminal.page};
                    if (now != told_screen) told_screen = now, std::printf("screen: hand %d, %u, at %.0f %.0f; the terminal is %u, at folder %u, page %u\n", on.hand(), now[1], double(on.x()), double(on.y()), now[2], now[3], now[4]);
                }
                if (const uint32_t now = person.on() ? live.flags & (LIVE_LEFT | LIVE_AT_LEFT | LIVE_AT_RIGHT | ~0u << LIVE_USES) : 0; now != pointed) // (which hand has the pointer, and what it is at)
                    pointed = now, std::printf("points: the %s hand, at %u; at anything: %s%s\n", now & LIVE_LEFT ? "left" : "right", now >> LIVE_USES, now & LIVE_AT_LEFT ? "left " : "", now & LIVE_AT_RIGHT ? "right" : "");
                for (int h = 0; h < 2; h++) points[h] = {held[h].is, held[h].from, held[h].along};
                const gr::Mat4 facing = to_game * session->head().matrix();
                const gr::Vec3 looks{-facing.at(0, 2), -facing.at(1, 2), -facing.at(2, 2)};
                const Moments::Buzz buzz = moments.hands(*level, dt, held, (views.eye[0] + views.eye[1]) * 0.5f, looks, person.on() && !moments.stays() && !(live.flags & LIVE_PAUSED) && !panel_open, (person.on() || moments.lies()) && !(live.flags & LIVE_PAUSED), comfort);
                if (buzz.hand >= 0) session->vibrate(buzz.hand, buzz.strength, 0, buzz.seconds);
                if (buzz.sound && game) game->sound(buzz.sound);
                while (const char* s = moments.sound()) if (game) game->sound(s);
                // What is on her head goes with it and does not move on it.
                const gr::Mat4 inside = to_game * session->head().matrix() * gr::scale({1, 1, -1}); // (the game's ahead is z)
                for (const auto& [place, within] : worn) {
                    const gr::Mat4 m = inside * within;
                    LevelRenderer::Elsewhere e;
                    e.place = place, e.worn = true;
                    for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) e.rows[k * 4 + c] = m.at(k, c);
                    level->elsewhere.push_back(e);
                }
                gt3r::xr::Pose hand;
                if (level->torch_held.is = display.torch && session->aim(1, hand)) {
                    const gr::Mat4 m = to_game * hand.matrix();
                    const auto axis = [&](int c, float way) { return gr::normalize(gr::Vec3{m.at(0, c) * way, m.at(1, c) * way, m.at(2, c) * way}); };
                    level->torch_held.at = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
                    level->torch_held.axes[0] = axis(0, 1), level->torch_held.axes[1] = axis(1, 1), level->torch_held.axes[2] = axis(2, -1);
                }
            }
            Look seen = o.look;
            if (level) { const gr::Vec3 use{live.use[0], live.use[1], live.use[2]}; bool lights = game && live.flags >> LIVE_USES && person.on() && !(live.flags & LIVE_PAUSED) && !moments.stays();
                for (const auto& s : level->card_slots()) lights = lights && !(gr::length(s.at - use) < 0.9f && use.y > s.at.y); // (what takes a card does not glow: its card does)
                lights = lights && !(live.flags & LIVE_SCREEN); // (nor a terminal, on or off: that has rays of its own, as green as it is)
                level->light_up(lights && live.dark ? &use : nullptr);
                // From her hand to what glows to be used: faint, and over all else, as the panel's beam is.
                for (int h = 0; h < 2; h++) {
                    gt3r::xr::Pose aim;
                    const bool aims = session->aim(h, aim), has = h == (live.flags & LIVE_LEFT ? 0 : 1);
                    ray[h].frame(dt, lights && aims && has && !panel_open && !wheel.shown() ? int(live.flags >> LIVE_USES) : -1, live.use);
                    if (aims && !panel_open) session->show_pointer(aim.pos, seated.transform_point({ray[h].at()[0], ray[h].at()[1], ray[h].at()[2]}), false, kBeam, {1.0f, 0.42f, 0.08f}, ray[h].alpha() * moments.light());
                    const ScreenHands& on = moments.screen();
                    if (const float much = panel_open || wheel.shown() ? 0 : on.ray(h) * moments.light(); aims && much > 0.02f) { // to a terminal's screen, with a cross where it ends; each hand its own
                        const gr::Vec3 end = on.ray_end(h), middle = seated.transform_point(end), x = seated.transform_point(end + on.across()) - middle, y = middle - seated.transform_point(end + on.down());
                        const gr::Vec3 a = gr::normalize(x), n = gr::normalize(gr::cross(a, y)), b = gr::cross(n, a);
                        session->show_pointer(aim.pos, middle, false, kBeam, {0.45f, 1.0f, 0.6f}, ScreenHands::kAlpha * much);
                        if (cross >= 0) session->show_picture(cross, facing_pose(middle + n * 0.004f, a, b, n), gr::length(x) * 48 / ScreenHands::kWide, much);
                    }
                }
            }
            // Not asked as she sees little or nothing: her eyes do not follow a blink.
            if (float mean; meter.read(mean)) eyes.look(mean);
            eyes.frame(dt);
            const float light = game ? moments.light() : 1, shown = Exposure::faded(light); // (a level without the game has nobody whose eyes are shut)
            seen.exposure = (o.exposure > 0 ? o.exposure : seen.graded ? eyes.now() : Exposure::kPlain) * (seen.graded ? shown : light);
            const bool measured = level && !dark && seen.graded && shown > 0.3f;
            if (level) level->labels = light;
            if (level) level->stash = game && !panel_open ? moments.lesson().drawn(light) : LevelRenderer::Stash{};
            seen.cue = seen.glow * light * (game ? moments.cue() : 1);
            seen.calls = game ? seen.glow * light * moments.calls(dt) : 0;
            seen.glow *= light * (game ? moments.glow(dt, live.flags & LIVE_SCREEN ? 0 : live.flags >> LIVE_USES) : Glow::course(float(SDL_GetTicksNS() % 1800000000) / 1e9f));
            const Uint64 began = SDL_GetTicksNS();
            auto pass_into = [&](SDL_GPUCommandBuffer* cmd, const Views& drawn_views, SDL_GPUTexture* into) {
                SDL_GPUColorTargetInfo c{};
                c.texture = samples ? samples : into;
                c.load_op = SDL_GPU_LOADOP_CLEAR;
                c.clear_color = {0, 0, 0, 0};
                c.store_op = samples ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
                c.resolve_texture = samples ? into : nullptr;
                SDL_GPUDepthStencilTargetInfo d{};
                d.texture = depth;
                d.load_op = SDL_GPU_LOADOP_CLEAR;
                d.store_op = SDL_GPU_STOREOP_DONT_CARE;
                d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
                d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                const SDL_Rect at = temporal->part();
                // (The pass is over all of the picture, though only a part is drawn: with an area the headset's GPU first loaded what is outside it, 0.7 ms.)
                if (session->foveated()) session->use_foveation(cmd);
                SDL_GPURenderPass* pass = SDL_BeginGPURenderPassWithViews(cmd, &c, 1, &d, 2);
                if (!pass) throw std::runtime_error(SDL_GetError());
                const SDL_GPUViewport view{float(at.x), float(at.y), float(at.w), float(at.h), 0, 1};
                SDL_SetGPUViewport(pass, &view);
                SDL_SetGPUScissor(pass, &at);
                const DrawStats stats = level && !dark ? level->draw(cmd, pass, drawn_views, seen) : DrawStats{};
                draws += stats.batches; triangles += stats.triangles; lean += stats.lean, changes += stats.changes; cull_ms += stats.cull_ms;
                SDL_EndGPURenderPass(pass);
            };
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            timer.time(cmd, Uint64(std::lround(facts.now * kSizeTag)));
            const Views drawn_views = temporal->jittered(views, o.temporal);
            Uint64 at_step[5] = {began};
            if (level) temporal->make_ready(*level, o.temporal);
            at_step[1] = SDL_GetTicksNS();
            if (level && !game) level->try_particles = o.try_particles > 0 ? o.try_particles + double(drawn) / 36 : 0;
            { // (how far the smoke goes from picture to picture, and how far the game's own clock went)
                const int64_t shown_at = session->display_time();
                const double since_last = double(shown_at - was_shown_at) / 1e9, passed = since_last > 0 && since_last < 0.25 ? since_last : double(dt);
                was_shown_at = shown_at;
                if (level) {
                    level->passed(passed);
                    const double at[2] = {level->smoke_clock(), level->game_clock()};
                    for (int k = 0; k < 2; k++) steps[k].put((at[k] - clock_was[k]) / passed), clock_was[k] = at[k];
                }
            }
            if (level && plays && plays->frame.number < uint32_t(o.live_at) && plays->next()) level->follow(plays->frame, plays->lists());
            if (level && !dark) level->prepare(cmd, views, seen);
            at_step[2] = SDL_GetTicksNS();
            const bool last = shot && (drawn + 1 == most || !shot_next.empty());
            pass_into(cmd, drawn_views, temporal->color());
            at_step[3] = SDL_GetTicksNS();
            if (measured) meter.look(cmd, temporal->color(), w, h, temporal->part(), drawn_views.view_proj[0], seen.exposure);
            if (level && !dark && o.movers) temporal->movers(cmd, *level, views);
            if (session->space_warp() && !flat) {
                // (What the depths mean: 0 is the projection's 2000 m, 1 its 0.05.)
                if (const auto warp = session->space_warp_targets(2000, 0.05f); warp.motion && warp.depth)
                    temporal->motion(cmd, views, warp.motion, warp.depth, warp.motion_format, warp.depth_format, warp.width, warp.height);
            }
            if (!display.taa) temporal->restart(); // (no history: each frame as it is)
            shot_taken = last && !shot_next.empty();
            at_step[4] = SDL_GetTicksNS();
            temporal->resolve(cmd, views, last ? shot : target, o.temporal, dark ? nullptr : level.get());
            moving_shares += double(temporal->moving_share());
            if (chart >= 0) { // 128 x 128 fields; one bit of each one's column (0 to 6) or row (7 to 13), as Gray counts them; from 14 on the same the other way round
                constexpr Uint32 kSide = 128;
                const SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, kSide, kSide, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
                if (!charted) charted = SDL_CreateGPUTexture(device, &ti);
                const SDL_GPUTransferBufferCreateInfo bi{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, kSide * kSide * 4, 0};
                SDL_GPUTransferBuffer* const up = SDL_CreateGPUTransferBuffer(device, &bi);
                auto* const px = static_cast<Uint32*>(SDL_MapGPUTransferBuffer(device, up, false));
                for (Uint32 k = 0; k < kSide * kSide; k++) { const Uint32 n = chart % 14 < 7 ? k % kSide : k / kSide; px[k] = (((n ^ n >> 1) >> (chart % 7) & 1) != 0) != (chart >= 14) ? 0xFFFFFFFFu : 0xFF000000u; }
                SDL_UnmapGPUTransferBuffer(device, up);
                SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
                const SDL_GPUTextureTransferInfo from{up, 0, 0, 0};
                const SDL_GPUTextureRegion to{charted, 0, 0, 0, 0, 0, kSide, kSide, 1};
                SDL_UploadToGPUTexture(copy, &from, &to, true);
                SDL_EndGPUCopyPass(copy), SDL_ReleaseGPUTransferBuffer(device, up);
                for (Uint32 eye = 0; eye < 2; eye++) {
                    SDL_GPUBlitInfo b{};
                    b.source.texture = charted, b.source.w = b.source.h = kSide;
                    b.destination.texture = target, b.destination.layer_or_depth_plane = eye, b.destination.w = Uint32(temporal->shown_width()), b.destination.h = Uint32(temporal->shown_height());
                    b.load_op = SDL_GPU_LOADOP_DONT_CARE, b.filter = SDL_GPU_FILTER_NEAREST;
                    SDL_BlitGPUTexture(cmd, &b);
                }
            }
            last_cpu_ms = double(SDL_GetTicksNS() - began) / 1e6;
            record_ms += last_cpu_ms;
            if (last_cpu_ms > 50) std::printf("a slow frame: %.0f ms to record: pipelines %.0f, what is drawn %.0f, the room %.0f, what moves %.0f, over it %.0f\n", last_cpu_ms, double(at_step[1] - at_step[0]) / 1e6, double(at_step[2] - at_step[1]) / 1e6,
                                               double(at_step[3] - at_step[2]) / 1e6, double(at_step[4] - at_step[3]) / 1e6, last_cpu_ms - double(at_step[4] - began) / 1e6);
            drawn++;
            SDL_SubmitGPUCommandBuffer(cmd);
            if (flat) session->submit_flat(flat_at, kFlatWide, kFlatHigh);
            else session->submit_stereo();
        }
        if (const auto load = session->gpu_load(); load.app_ms > 0) busy += load.busy, loads++;
        if (const Uint64 now = SDL_GetTicksNS(); drawn > said && now - since > 2'000'000'000) { // (each figure: since the last line)
            // The GPU: the time it was busy over the frames drawn (the compositor's work in it). The runtime's own time a
            // frame averages in the frames shown twice.
            const int n = drawn - said;
            std::printf("viewer: %.1f frames/s, GPU %.1f ms a drawn frame (busy %.0f%%), its own %.1f, eyes %.3f, clock %d MHz, recording %.2f ms (culling %.2f), %zu draws (%zu lean, %zu changes), %zuk triangles, smoke %.2f times over, %.0f%% of the view takes the shader for what moves; --at %.2f,%.2f,%.2f --heading %.0f\n", n * 1e9 / double(now - since), loads ? busy / loads * double(now - since) / 1e6 / n : -1.0, loads ? busy / loads * 100 : -1.0, timed ? gpu_ms / timed : -1.0, double(facts.now), gpu_clock(),
                        (record_ms - before.record) / n, (cull_ms - before.cull) / n, (draws - before.draws) / size_t(n), (lean - before.lean) / size_t(n), (changes - before.changes) / size_t(n), (triangles - before.triangles) / size_t(n) / 1000, level ? double(level->covered()) : 0.0, moving_shares / n * 100, double(o.at.x), double(o.at.y), double(o.at.z), double(o.heading));
            if (game) {
                const LiveStats now_live = level ? level->live_stats() : LiveStats{};
                if (heard_scenes) std::printf("input: %.1f ms from the headset to the game's frame in hand, %.1f at most\n", heard_age / heard_scenes * 1e3, heard_most * 1e3);
                heard_age = heard_most = 0, heard_scenes = 0;
                if (steps[0].n && steps[1].n)
                    std::printf("smoke: a step %.2f to %.2f of the time between two pictures, off by %.3f; the game's %.2f to %.2f, off by %.3f: of %d pictures %d without a step, %d with two\n", steps[0].least, steps[0].most, std::sqrt(steps[0].off / steps[0].n),
                                steps[1].least, steps[1].most, std::sqrt(steps[1].off / steps[1].n), steps[1].n, steps[1].none, steps[1].twice);
                steps[0] = steps[1] = {};
                if (const auto s = person.steadiness(); s.walked > 0 || s.led > 0.001f)
                    std::printf("walk: %.2f m meant; the eyes went %.3f m by themselves, %.3f of it as nothing was meant, %.4f at most in a frame\n", s.walked, s.led, s.idle, s.most);
                std::printf("game: %d scenes, the last %u of %s, %u objects (%zu followed, %zu of characters; %zu parts of other materials), %zu lights, eye %.2f %.2f %.2f, %s facing %.1f; following %.2f ms and lights %.2f a frame\n", scenes - before.scenes, live.number, live.level, live.objects,
                            now_live.followed, now_live.figures, now_live.swapped, now_live.lights, double(live.eye[0]), double(live.eye[1]), double(live.eye[2]), person.on() ? "own" : "scripted", double(person.facing() * 57.29578f), (follow_ms - before.follow) / n, now_live.light_ms);
            }
            char times[160];
            std::snprintf(times, sizeof times, "%.0f frames/s drawn, GPU %.1f ms (%.0f%% busy), %zu draws, %zuk triangles", n * 1e9 / double(now - since), loads ? busy / loads * double(now - since) / 1e6 / n : 0.0, loads ? busy / loads * 100 : 0.0, (draws - before.draws) / size_t(n), (triangles - before.triangles) / size_t(n) / 1000);
            facts.times = times;
            said = drawn, since = now, busy = 0, loads = 0, gpu_ms = 0, moving_shares = 0, timed = 0;
            before = {record_ms, cull_ms, draws, triangles, scenes, follow_ms, lean, changes};
        }
        SDL_SetRenderTarget(gpu->renderer2d(), session->canvas()); // (the panel in front: empty but for the debug panel)
        SDL_SetRenderDrawColor(gpu->renderer2d(), 0, 0, 0, 0);
        SDL_RenderClear(gpu->renderer2d());
        if (panel_open) {
            DebugPanel::Pointer p;
            gt3r::xr::Pose aim;
            const bool tracked = session->aim(1, aim);
            p.on = tracked && session->pointer(p.u, p.v, p.pressed);
            if (const int to = panel.jump(); to >= 0) jump_to(to, panel.with_intro());
            if (panel.flare()) moments.give_flare();
            if (panel.entrance()) to_entrance();
            facts.dev_room = game && in_dev_room();
            if (panel.draw(wanted, facts, p, session->canvas_width(), session->canvas_height(), dt)) keep_display();
            if (tracked) { // the beam, to the panel or 2 m out
                gr::Vec3 to = aim.matrix().transform_point({0, 0, -2});
                if (p.on) {
                    const float pw = settings.hud_width, ph = pw * float(session->canvas_height()) / float(session->canvas_width()), tilt = -std::atan2(settings.hud_drop, settings.hud_distance);
                    to = gr::Vec3{0, -settings.hud_drop, -settings.hud_distance} + gr::Vec3{1, 0, 0} * ((p.u - 0.5f) * pw) + gr::Vec3{0, std::cos(tilt), std::sin(tilt)} * ((0.5f - p.v) * ph);
                }
                session->show_pointer(aim.pos, to, p.on, kBeam);
            }
            if (shot && drawn == most) if (SDL_Surface* s = SDL_RenderReadPixels(gpu->renderer2d(), nullptr)) SDL_SaveBMP(s, (o.shot + ".panel.bmp").c_str()), SDL_DestroySurface(s);
        }
        SDL_SetRenderTarget(gpu->renderer2d(), nullptr);
        SDL_RenderPresent(gpu->renderer2d());
        gpu->frame_presented();
        session->end_frame();
        if (shot_taken) SDL_WaitForGPUIdle(device), pictures(std::exchange(shot_next, {})), shot_taken = false;
    }
    SDL_WaitForGPUIdle(device);
    std::printf("%d frames, %zu draws and %zu triangles a frame, recording %.2f ms (culling %.2f)\n", drawn, drawn ? draws / size_t(drawn) : 0, drawn ? triangles / size_t(drawn) : 0, drawn ? record_ms / drawn : 0, drawn ? cull_ms / drawn : 0);
    if (!o.shot.empty()) pictures(o.shot);
    release();
    for (SDL_Gamepad* p : pads) SDL_CloseGamepad(p);
    return 0;
}
#endif

gr::Vec3 eyes_at(const Spot& s) { return {s.floor[0], s.floor[1] + s.eyes, s.floor[2]}; }

// From spots a person can be at, looking about: what each kind of culling saves, and the pixels it changes.
void check_culling(gr::GpuContext& gpu, LevelRenderer& level, const Target& target, const Options& o) {
    struct Mode { const char* name; Culling culling; std::vector<std::pair<double, int>> list = {}; double draws = 0, triangles = 0, cull = 0, gpu = 0, changed = 0, worst = 0; int worst_spot = 0, spots = 0, most = 0; double lean = 0; };
    Mode modes[] = {{"none", {false, false, false, 1, 0.002f, 48, 0}}, {"forms", {false, false, false, 1, 0.002f, 48, 3}}, {"faces", {false, false, true}}, {"lods", {false, true, false}}, {"walls", {true, false, false}}, {"all", {true, true, true}}};
    Look look = o.look;
    look.ambient = std::max(look.ambient, 0.2f); // (nothing left too dark to compare)
    const std::vector<Spot> spots = load_spots(o.level);
    if (spots.empty()) throw std::runtime_error("nowhere to stand");
    std::vector<std::string> views_at;
    for (int i = 0; i < o.check; i++) {
        const gr::Vec3 at = eyes_at(spots[size_t(i) * 7919 % spots.size()]);
        const float heading = float(i * 137 % 360);
        char text[100];
        std::snprintf(text, sizeof text, "--at %.2f,%.2f,%.2f --heading %.0f", double(at.x), double(at.y), double(at.z), double(heading));
        views_at.push_back(text);
        const Views views = view_from(at, heading, 0, float(target.w) / float(target.h));
        std::vector<Uint8> first;
        for (Mode& m : modes) {
            level.culling = m.culling;
            DrawStats stats;
            Uint64 start = 0;
            for (int f = 0; f < 4; f++) {
                if (f == 1) start = SDL_GetTicksNS();
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu.device());
                stats = draw(cmd, level, target, views, look);
                SDL_SubmitGPUCommandBuffer(cmd);
                SDL_WaitForGPUIdle(gpu.device());
                m.cull += f ? stats.cull_ms / 3 : 0;
            }
            m.gpu += double(SDL_GetTicksNS() - start) / 3e6;
            m.lean += double(stats.lean); m.draws += double(stats.batches); m.triangles += double(stats.triangles);
            const std::vector<Uint8> px = read_picture(gpu, target);
            if (first.empty()) first = px;
            size_t changed = 0;
            for (size_t k = 0; k < px.size(); k++) if (k % 4 < 3) m.most = std::max(m.most, std::abs(px[k] - first[k]));
            for (size_t k = 0; k < px.size(); k += 4) changed += std::abs(px[k] - first[k]) > 12 || std::abs(px[k + 1] - first[k + 1]) > 12 || std::abs(px[k + 2] - first[k + 2]) > 12;
            const double share = 100.0 * double(changed) / double(px.size() / 4);
            m.changed += share; m.spots += changed > 0;
            if (share > 0.2) m.list.push_back({share, i});
            if (share > m.worst) m.worst = share, m.worst_spot = i;
        }
    }
    std::printf("%-6s %8s %10s %8s %8s %9s %7s  worst\n", "", "draws", "triangles", "cull ms", "frame ms", "changed %", "spots");
    for (const Mode& m : modes)
        std::printf("%-6s %8.0f %10.0f %8.2f %8.2f %9.3f %7d  %.2f%% %s\n", m.name, m.draws / o.check, m.triangles / o.check, m.cull / o.check, m.gpu / o.check, m.changed / o.check, m.spots, m.worst,
                    m.worst > 0 ? views_at[size_t(m.worst_spot)].c_str() : "");
    std::printf("forms: %.0f of the draws in a leaner form, the farthest any number of a pixel is off: %d of 255\n", modes[1].lean / o.check, modes[1].most);
    for (Mode& m : modes) {
        std::sort(m.list.rbegin(), m.list.rend());
        std::printf("%s: %zu spots over 0.2%%\n", m.name, m.list.size());
        for (size_t i = 0; i < std::min<size_t>(m.list.size(), 12); i++) std::printf("  %6.2f%% %s\n", m.list[i].first, views_at[size_t(m.list[i].second)].c_str());
    }
}

// --check-sizes DEGREES: a view that turns so far a frame, or stands still, its size going up and down as with the load, and settings changed on the way: how far each frame is from the picture
// that all of it settles to, as a compositor would stretch it (dB, more is nearer). What is wrong for a frame or two after a change shows as the worst.
void check_sizes(gr::GpuContext& gpu, LevelRenderer& level, const Target& target, Smoothing& temporal, const Options& o) {
    const int w = target.w, h = target.h;
    struct How { float part = 1; bool taa = true, upscale = true; };
    auto render = [&](const How& how, float turned) { // (degrees)
        const Views views = view_from(o.at, o.heading + turned, o.pitch, float(w) / float(h));
        const int pw = int(float(w) * how.part / 8 + 0.01f) * 8, ph = int(float(h) * how.part / 8 + 0.01f) * 8;
        const bool larger = how.taa && how.upscale;
        temporal.set_part(pw, ph, larger ? w : 0, larger ? h : 0);
        SmoothingOptions options = o.temporal;
        options.spread = how.taa ? -1.0f : 0.0f;
        const SDL_Rect at = temporal.part();
        Look look = o.look;
        look.exposure = o.exposure > 0 ? o.exposure : 3, look.bias = temporal.bias(options);
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu.device());
        draw(cmd, level, target, temporal.jittered(views, options), look, temporal.color(), &at);
        temporal.movers(cmd, level, views);
        if (!how.taa) temporal.restart();
        temporal.resolve(cmd, views, target.color, options, &level);
        SDL_SubmitGPUCommandBuffer(cmd);
        const std::vector<Uint8> px = read_picture(gpu, target);
        const int sw = temporal.shown_width(), sh = temporal.shown_height();
        std::vector<float> all(size_t(w) * size_t(h) * 3);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const float sx = std::clamp((float(x) + 0.5f) * float(sw) / float(w) - 0.5f, 0.0f, float(sw - 1)), sy = std::clamp((float(y) + 0.5f) * float(sh) / float(h) - 0.5f, 0.0f, float(sh - 1));
            const int x0 = int(sx), y0 = int(sy), x1 = std::min(x0 + 1, sw - 1), y1 = std::min(y0 + 1, sh - 1);
            for (int c = 0; c < 3; c++) {
                auto of = [&](int i, int j) { return float(px[(size_t(j) * size_t(w) + size_t(i)) * 4 + size_t(c)]); };
                const float fx = sx - float(x0), fy = sy - float(y0);
                all[(size_t(y) * size_t(w) + size_t(x)) * 3 + size_t(c)] = (of(x0, y0) * (1 - fx) + of(x1, y0) * fx) * (1 - fy) + (of(x0, y1) * (1 - fx) + of(x1, y1) * fx) * fy;
            }
        }
        return all;
    };
    // As it should be, at each of the turned views there are: 16 frames off the pixels' middles, added up.
    constexpr int kFrames = 40, kWarm = 8;
    auto turned = [&](int frame) { return o.check_turn * float(frame); };
    std::vector<std::vector<float>> truth;
    for (int f = 0; f < kFrames && (!f || o.check_turn != 0); f++) {
        std::vector<float> all;
        for (int k = 0; k < 16; k++) {
            temporal.restart();
            const auto one = render({}, turned(f));
            if (all.empty()) all.assign(one.size(), 0);
            for (size_t v = 0; v < one.size(); v++) all[v] += one[v] / 16;
        }
        truth.push_back(std::move(all));
    }
    const float parts[8] = {0.95f, 0.9f, 0.8f, 0.75f, 0.7f, 0.8f, 0.6f, 0.85f};
    struct Run { const char* name; How first, second; bool steps; };
    const Run runs[] = {{"enlarged, 0.75 kept", {0.75f}, {0.75f}, false}, {"enlarged, stepping", {}, {}, true}, {"as drawn, stepping", {1, true, false}, {1, true, false}, true},
                        {"TAA off and on", {0.75f}, {0.75f, false}, false}, {"enlarging off and on", {0.75f}, {0.75f, true, false}, false}};
    for (const Run& r : runs) {
        temporal.restart();
        double sum = 0, worst = 99;
        int at = 0;
        std::string each;
        for (int i = 0; i < kFrames; i++) {
            How how = i / 8 % 2 ? r.second : r.first;
            if (r.steps) how.part = parts[i / 8 % 8];
            const auto one = render(how, turned(i));
            if (i < kWarm) continue;
            const std::vector<float>& settled = truth[truth.size() > 1 ? size_t(i) : 0];
            double off = 0;
            for (size_t k = 0; k < one.size(); k++) off += double(one[k] - settled[k]) * double(one[k] - settled[k]);
            const double db = 10 * std::log10(255.0 * 255 / std::max(off / double(one.size()), 1e-6));
            sum += db;
            if (db < worst) {
                worst = db, at = i;
                if (!o.shot.empty()) {
                    std::ofstream out(o.shot + "_" + std::to_string(&r - runs) + ".ppm", std::ios::binary);
                    out << "P6\n" << w << " " << h << "\n255\n";
                    for (const float v : one) out.put(char(Uint8(std::clamp(v + 0.5f, 0.0f, 255.0f))));
                }
            }
            each += (i % 8 ? " " : " | ") + std::to_string(int(db + 0.5));
        }
        std::printf("%-26s mean %.1f, worst %.1f (%d after a change)%s\n", r.name, sum / (kFrames - kWarm), worst, at % 8, each.c_str());
    }
}

// How much the picture shimmers: from spots a person can be at, holding the head as still as one does, looking about, walking
// and turning, each frame against what it should be (many frames drawn off the pixels' middles, added up). Of 255:
// error: the mean difference. Shimmer: how much that difference changes from a frame to the next, each pixel followed to
// where its surface was, so that a steady blur is not counted; worst: its 99.9th percentile. Sharp: how much of the true
// picture's detail (its differences between neighbors) is there, percent; shimmer adds to it.
void check_shimmer(gr::GpuContext& gpu, LevelRenderer& level, const Target& target, Smoothing& temporal, const Options& o) {
    struct Mode { const char* name; SmoothingOptions options; bool on; bool part = false, upscale = false; };
    std::vector<Mode> modes;
    SmoothingOptions plain;
    plain.bias = 0;
    modes.push_back({"no temporal", plain, false});
    modes.push_back({"steady, soft", plain, false}); // the true picture blurred a little: what the meter itself finds
    modes.push_back({"as asked", o.temporal, true});
    if (o.part > 0) { // (--part: a share of a side)
        modes.push_back({"part, stretched", o.temporal, true, true, false});
        modes.push_back({"part, upscaled", o.temporal, true, true, true});
    }
    modes.push_back({"true picture", plain, false});
    const std::vector<Spot> spots = load_spots(o.level);
    if (spots.empty()) throw std::runtime_error("nowhere to stand");
    const char* const motions[4] = {"head held still", "looking about", "walking", "turning"};
    constexpr int kWarm = 20, kSeen = 4, kLooks = 32;
    struct Sum { double error = 0, shimmer = 0, worst = 0, sharp = 0, crawl = 0; };
    std::vector<std::array<Sum, 4>> sums(modes.size());
    const int w = target.w, h = target.h;
    const size_t pixels = size_t(w) * size_t(h);
    auto render = [&](const Views& views, const Mode& m) {
        Look look = o.look;
        look.ambient = std::max(look.ambient, 0.05f);
        const int pw = m.part ? int(float(w) * o.part / 8 + 0.01f) * 8 : w, ph = m.part ? int(float(h) * o.part / 8 + 0.01f) * 8 : h;
        temporal.set_part(pw, ph, m.upscale ? int(std::lround(float(w) * o.shown)) : 0, m.upscale ? int(std::lround(float(h) * o.shown)) : 0);
        const SDL_Rect at = temporal.part();
        look.bias = temporal.bias(m.options);
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu.device());
        draw(cmd, level, target, m.on ? temporal.jittered(views, m.options) : views, look, temporal.color(), &at);
        temporal.resolve(cmd, views, target.color, m.options);
        SDL_SubmitGPUCommandBuffer(cmd);
    };
    auto detail = [&](auto&& at) {
        double sum = 0;
        for (int y = 0; y + 1 < h; y++) for (int x = 0; x + 1 < w; x++) { const size_t i = size_t(y) * size_t(w) + size_t(x); sum += double(std::abs(at(i + 1) - at(i)) + std::abs(at(i + size_t(w)) - at(i))); }
        return sum;
    };
    for (int i = 0; i < o.check; i++)
        for (int motion = 0; motion < 4; motion++) {
            // (--at: the first spot)
            const bool chosen = i == 0 && gr::length(o.at) > 0;
            const gr::Vec3 start = chosen ? o.at : eyes_at(spots[size_t(i) * 7919 % spots.size()]);
            auto pose = [&](int frame) {
                const float f = float(frame), turn[4] = {0.04f * std::sin(f * 0.5f), f * 0.13f, 0.04f * std::sin(f * 0.5f), f * 1.0f}; // degrees; 5 a second, 36 a second
                const float heading = (chosen ? o.heading : float(i * 137 % 360)) + turn[motion], r = heading * 0.0174533f;
                gr::Vec3 at = start + gr::Vec3{std::cos(f * 0.31f), std::sin(f * 0.23f), std::sin(f * 0.37f)} * 0.0015f;
                if (motion == 2) at = at + gr::Vec3{std::sin(r), 0, std::cos(r)} * (f * 0.04f - 1.0f); // (1.4 m a second)
                return view_from(at, heading, motion == 1 ? f * 0.05f : 0, float(w) / float(h));
            };
            // Of each frame seen: green as it should be, and where each pixel was the frame before (below 0: not in it).
            std::vector<std::vector<float>> truth(kSeen, std::vector<float>(pixels)), was(kSeen, std::vector<float>(pixels * 2, -1));
            std::vector<float> depth[2];
            double true_detail = 0;
            Mode looks{"", plain, true}, still{"", plain, false};
            looks.options.spread = 1;
            for (int f = 0; f < kSeen; f++) {
                for (int k = 0; k < kLooks; k++) {
                    temporal.restart();
                    render(pose(kWarm + f), looks);
                    const std::vector<Uint8> px = read_picture(gpu, target);
                    for (size_t v = 0; v < pixels; v++) truth[size_t(f)][v] += float(px[v * 4 + 1]) / kLooks;
                }
                true_detail += detail([&](size_t v) { return truth[size_t(f)][v]; });
                temporal.restart();
                render(pose(kWarm + f), still);
                const std::vector<Uint8> raw = read_texture(gpu, temporal.color(), w, h, 8);
                std::swap(depth[0], depth[1]);
                depth[1].resize(pixels);
                for (size_t v = 0; v < pixels; v++) {
                    Uint16 half;
                    std::memcpy(&half, &raw[v * 8 + 6], 2);
                    depth[1][v] = half < 0x400 ? 0 : std::ldexp(float((half & 0x3ff) | 0x400), int(half >> 10 & 31) - 25);
                }
                if (!f) continue;
                const Views now = pose(kWarm + f), last = pose(kWarm + f - 1);
                const gr::Mat4 m = gr::Temporal::between(now.view_proj[0], last.view_proj[0], now.eye[0]);
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        const size_t v = size_t(y) * size_t(w) + size_t(x);
                        const float p[4] = {(float(x) + 0.5f) / float(w) * 2 - 1, 1 - (float(y) + 0.5f) / float(h) * 2, depth[1][v], 1};
                        float q[4] = {};
                        for (int a = 0; a < 4; a++) for (int c = 0; c < 4; c++) q[a] += m.at(a, c) * p[c];
                        const float px = (q[0] / q[3] * 0.5f + 0.5f) * float(w) - 0.5f, py = (0.5f - q[1] / q[3] * 0.5f) * float(h) - 0.5f;
                        if (!(q[3] > 0 && px >= 0 && py >= 0 && px < float(w - 1) && py < float(h - 1))) continue;
                        const float there = depth[0][size_t(std::lround(py)) * size_t(w) + size_t(std::lround(px))], z = q[2] / q[3];
                        if (std::abs(there - z) > 0.03f * z) continue; // (it was behind something)
                        was[size_t(f)][v * 2] = px, was[size_t(f)][v * 2 + 1] = py;
                    }
            }
            for (size_t m = 0; m < modes.size(); m++) {
                temporal.restart();
                std::vector<float> before, shown;
                double found_detail = 0;
                Sum& s = sums[m][size_t(motion)];
                for (int f = modes[m].on ? 0 : kWarm; f < kWarm + kSeen; f++) {
                    if (!modes[m].on) temporal.restart();
                    render(pose(f), modes[m]);
                    if (f < kWarm) continue;
                    std::vector<Uint8> px = read_picture(gpu, target);
                    const size_t n = size_t(f - kWarm);
                    if (temporal.shown_width() < w || temporal.shown_height() < h) { // as a compositor would: between the four pixels around
                        const std::vector<Uint8> small = px;
                        const int sw = temporal.shown_width(), sh = temporal.shown_height();
                        for (int y = 0; y < h; y++)
                            for (int x = 0; x < w; x++) {
                                const float sx = std::clamp((float(x) + 0.5f) * float(sw) / float(w) - 0.5f, 0.0f, float(sw) - 1.001f), sy = std::clamp((float(y) + 0.5f) * float(sh) / float(h) - 0.5f, 0.0f, float(sh) - 1.001f);
                                const size_t p = (size_t(sy) * size_t(w) + size_t(sx)) * 4 + 1, row = size_t(w) * 4;
                                const float fx = sx - std::floor(sx), fy = sy - std::floor(sy);
                                px[(size_t(y) * size_t(w) + size_t(x)) * 4 + 1] = Uint8((float(small[p]) * (1 - fx) + float(small[p + 4]) * fx) * (1 - fy) + (float(small[p + row]) * (1 - fx) + float(small[p + row + 4]) * fx) * fy + 0.5f);
                            }
                    }
                    if (modes[m].name == std::string("true picture"))
                        for (size_t v = 0; v < pixels; v++) px[v * 4 + 1] = Uint8(truth[n][v] + 0.5f);
                    if (m == 1)
                        for (int y = 1; y + 1 < h; y++)
                            for (int x = 1; x + 1 < w; x++) {
                                float sum = 0;
                                for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) sum += truth[n][size_t(y + b) * size_t(w) + size_t(x + a)] * float((2 - std::abs(a)) * (2 - std::abs(b))) / 16;
                                px[(size_t(y) * size_t(w) + size_t(x)) * 4 + 1] = Uint8(sum + 0.5f);
                            }
                    std::vector<float> off(pixels);
                    std::vector<Uint8> seen(o.shot.empty() ? 0 : pixels);
                    double error = 0, shimmer = 0, crawl = 0;
                    size_t counts[256] = {}, followed = 0;
                    for (size_t v = 0; v < pixels; v++) {
                        off[v] = float(px[v * 4 + 1]) - truth[n][v];
                        error += double(std::abs(off[v]));
                        const float x = was[n][v * 2], y = was[n][v * 2 + 1];
                        if (before.empty() || x < 0) continue;
                        const size_t at = size_t(y) * size_t(w) + size_t(x);
                        const float fx = x - std::floor(x), fy = y - std::floor(y);
                        const float old = (before[at] * (1 - fx) + before[at + 1] * fx) * (1 - fy) + (before[at + size_t(w)] * (1 - fx) + before[at + size_t(w) + 1] * fx) * fy;
                        const float change = std::abs(off[v] - old);
                        const float drawn = (shown[at] * (1 - fx) + shown[at + 1] * fx) * (1 - fy) + (shown[at + size_t(w)] * (1 - fx) + shown[at + size_t(w) + 1] * fx) * fy;
                        const float crept = std::max(std::abs(float(px[v * 4 + 1]) - drawn) - 1, 0.0f);
                        crawl += double(crept * crept);
                        shimmer += double(std::max(change - 1, 0.0f)); // (the pictures' own steps left out)
                        if (!seen.empty()) seen[v] = Uint8(std::min(change * 8, 255.0f));
                        counts[size_t(std::min(change, 255.0f))]++;
                        followed++;
                    }
                    found_detail += detail([&](size_t v) { return float(px[v * 4 + 1]); });
                    s.error += error / double(pixels) / kSeen;
                    if (followed) {
                        s.shimmer += shimmer / double(followed) / (kSeen - 1);
                        s.crawl += std::sqrt(crawl / double(followed)) / (kSeen - 1);
                        size_t strong = 0;
                        for (int c = 255; c >= 0; c--) if ((strong += counts[c]) > followed / 1000) { s.worst += double(c) / (kSeen - 1); break; }
                    }
                    if (!seen.empty() && n == 1) { // the picture, and eight times its shimmer
                        std::ofstream out(o.shot + "_" + std::to_string(i) + "_" + std::to_string(motion) + "_" + std::to_string(m) + ".pgm", std::ios::binary);
                        out << "P5\n" << w << " " << h * 2 << "\n255\n";
                        for (size_t v = 0; v < pixels; v++) out.put(char(px[v * 4 + 1]));
                        out.write(reinterpret_cast<const char*>(seen.data()), std::streamsize(pixels));
                    }
                    before = std::move(off);
                    shown.resize(pixels);
                    for (size_t v = 0; v < pixels; v++) shown[v] = float(px[v * 4 + 1]);
                }
                s.sharp += 100 * found_detail / true_detail;
            }
        }
    std::printf("%-16s", "error crawl shimmer");
    for (const char* m : motions) std::printf(" | %26s", m);
    std::printf("\n%-16s", "worst sharp");
    for (size_t m = 0; m < modes.size(); m++) {
        std::printf("\n%-16s", modes[m].name);
        for (const Sum& s : sums[m]) std::printf(" | %4.2f %5.2f %5.2f %4.1f %4.0f", s.error / o.check, s.crawl / o.check, s.shimmer / o.check, s.worst / o.check, s.sharp / o.check);
    }
    std::printf("\n");
}
} // namespace

// --missing: 2 if there is something that nobody has looked at yet.
int tell_missing(LevelRenderer& level, const Options& o) {
    level.count_missing = true;
    size_t frames = 0;
    if (!o.live.empty()) {
        for (Recording r(o.live); r.next(); frames++) {
            level.follow(r.frame, r.lists());
            if (frames % 30 == 0) level.missing_near({r.frame.eye[0], r.frame.eye[1], r.frame.eye[2]});
        }
    } else { // as if the game showed all that the level's files place
        const std::vector<LiveObject> objects = all_placed(o.level);
        LiveFrame f{};
        f.magic = LIVE_MAGIC, f.number = 1, f.objects = f.changed = uint32_t(objects.size());
        LiveLists lists{};
        lists.changed = objects.data();
        level.follow(f, lists), frames = 1;
    }
    size_t news = 0;
    for (const Missing& m : level.missing()) {
        news += m.state == Missing::New;
        std::printf("%s family %d, %zu things", m.state == Missing::New ? "NEW     " : m.state == Missing::ToDo ? "to do   " : "settled ", m.family, m.at.size());
        if (m.nearest < 1e8f) std::printf(", the nearest she came %.1f m", double(m.nearest));
        std::printf("%s%s%s\n", m.placeless ? "; made as the game goes, and no place left for them" : "", *m.what ? ": " : "", m.what);
        if (m.state == Missing::Settled) continue;
        std::vector<std::pair<int, std::string>> models;
        for (const auto& [name, count] : m.models) models.push_back({count, name});
        std::sort(models.rbegin(), models.rend());
        for (size_t i = 0; i < models.size() && i < 12; i++) std::printf("          %5d  %s\n", models[i].first, models[i].second.c_str());
        if (models.size() > 12) std::printf("                 and %zu more models\n", models.size() - 12);
        std::vector<std::pair<size_t, uint64_t>> features;
        for (const auto& [which, of] : m.features) features.push_back({of.size(), which});
        std::sort(features.rbegin(), features.rend());
        for (size_t i = 0; i < features.size() && i < 60; i++) {
            const gr::Vec3 at = m.features.at(features[i].second).begin()->second;
            std::printf("          features %llx, %zu things, one at %.1f %.1f %.1f\n", static_cast<unsigned long long>(features[i].second), features[i].first, double(at.x), double(at.y), double(at.z));
        }
    }
    std::printf("missing: %zu kinds, %zu of them new, in %zu frames of %s\n", level.missing().size(), news, frames, o.level.filename().string().c_str());
    return news ? 2 : 0;
}

int main(int argc, char** argv) try {
#ifdef SDL_PLATFORM_ANDROID
    // The Quest app: its options are args.txt's lines, its messages go to viewer.log, both in the app's files.
    const std::filesystem::path files = SDL_GetAndroidExternalStoragePath();
    if (!std::freopen((files / "viewer.log").c_str(), "w", stdout)) SDL_Log("viewer: no viewer.log");
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    dup2(fileno(stdout), fileno(stderr));
    std::filesystem::current_path(files);
    std::vector<std::string> lines{"viewer", "--xr"};
    for (const std::string& option : Display{}.options()) lines.push_back(option);
    std::ifstream bundled(std::filesystem::path(SDL_GetAndroidInternalStoragePath()) / "bundled.txt"); // (a game in the app itself: Bundle.java)
    for (std::string line; std::getline(bundled, line);) if (!line.empty()) lines.push_back(line);
    std::ifstream kept(kKept); // what the debug panel was left at (args.txt's own come after and win)
    for (std::string line; std::getline(kept, line);) if (!line.empty()) lines.push_back(line);
    std::ifstream args(files / "args.txt");
    for (std::string line; std::getline(args, line);) if (!line.empty()) lines.push_back(line);
    std::vector<char*> pointers;
    for (std::string& line : lines) pointers.push_back(line.data());
    argc = int(pointers.size());
    argv = pointers.data();
#endif
    Options o = read_options(argc, argv);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // (in a headset the window seldom has the keyboard, and SDL drops the pads' input without)
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
    if (o.xr) {
#if GT3R_XR
        const int status = run_headset(o);
        SDL_Quit();
        return status;
#else
        throw std::runtime_error("built without VR (GT3R_XR)");
#endif
    }
    SDL_Window* window = SDL_CreateWindow("standalone-isolation", o.width, o.height, SDL_WINDOW_RESIZABLE | (o.shot.empty() && !o.check ? 0 : SDL_WINDOW_HIDDEN));
    if (!window) throw std::runtime_error(SDL_GetError());
    g_field = o.field;
    gr::GpuOptions go;
    go.msaa = o.msaa;
    go.anisotropy = o.quality.anisotropy;
    {
        const std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(window, go);
        if (!gpu || gpu->gles()) throw std::runtime_error(std::string("no SDL_GPU device: ") + SDL_GetError());
        const Uint64 began = SDL_GetTicksNS();
        const bool blended = o.taa || o.check_shimmer;
        const SDL_GPUTextureFormat drawn_format = blended ? gr::Temporal::kColor : gr::GpuContext::kColorFormat;
        const auto level_held = std::make_unique<LevelRenderer>(*gpu, o.level, drawn_format, gpu->depth_format(), gpu->sample_count(), 1, false, !o.live.empty() || !o.people.empty() || !o.try_use.empty() || o.missing, o.shadows); // (large: not for a thread's stack)
        LevelRenderer& level = *level_held;
        level.set_labels(labels_of(o.level));
        std::printf("read in %.1f s: %s\n", double(SDL_GetTicksNS() - began) / 1e9, level.summary().c_str());
        if (!o.people.empty()) put_people(level, o.level, o.people, o.live_at);
        level.health = o.health >= 0 ? o.health : 1, level.watch_beat = o.health_beat, level.watch_frame = o.health_frame;
        level.culling = o.culling, level.shadows = o.shadows, level.thin = {o.quality.smoke, o.quality.puffs}, level.glow_reach = o.quality.glow, level.try_torch = o.torch, level.cards = o.comfort.cards, level.effects = o.effects;  level.bounce_parts = o.look.bounce > 0 ? o.bounce_parts : 0;
        if (o.missing) return tell_missing(level, o);
        Target target;
        std::unique_ptr<Smoothing> temporal;
        auto size_to = [&](int w, int h) {
            const bool srgb = blended && !o.shot.empty(); // (as the headset's eyes are, so that what is added to a picture is added alike)
            const SDL_GPUTextureFormat shown = srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : gr::GpuContext::kColorFormat;
            target.make(*gpu, w, h, drawn_format, shown);
            if (!blended) return;
            temporal = std::make_unique<Smoothing>(*gpu, shown, srgb, 1, w, h, o.quality.movement);
            temporal->everywhere = o.moves_everywhere;
            o.look.srgb_target = o.look.depth_in_alpha = true;
            o.look.bias = o.temporal.bias;
            if (o.part > 0 && !o.check_shimmer) temporal->set_part(int(float(w) * o.part / 8 + 0.01f) * 8, int(float(h) * o.part / 8 + 0.01f) * 8, o.upscale ? w : 0, o.upscale ? h : 0);
        };
        constexpr int kMotion = 420; // (as the headset's)
        SDL_GPUTexture *motion = nullptr, *motion_depth = nullptr;
        if (!o.shot_motion.empty() && blended) {
            SDL_GPUTextureCreateInfo ti{SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, Uint32(kMotion), Uint32(kMotion), 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
            motion = SDL_CreateGPUTexture(gpu->device(), &ti);
            ti.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
            motion_depth = SDL_CreateGPUTexture(gpu->device(), &ti);
            if (!motion || !motion_depth) throw std::runtime_error(SDL_GetError());
        }
        Exposure eyes; // (a picture is of eyes long used to what they see)
        Meter meter(*gpu);
        auto frame = [&](SDL_GPUCommandBuffer* cmd, const Views& views) {
            if (o.try_lenses > 0 && temporal) {
                const float aspect = float(o.width) / float(o.height);
                const gr::Mat4 through = gr::perspective(g_field > 0 ? g_field : 1.22f, aspect, 0.05f, 2000);
                Lenses l;
                l.eyes[0] = l.eyes[1] = Lenses::round(o.try_lenses);
                temporal->lenses = l.numbers({through, through}, 0, 0), temporal->wider = l.numbers({through, through}, 0.03f, 0), level.hidden = l.numbers({through, through}, 0.02f, 1);
            }
            if (float mean; meter.read(mean)) eyes.look(mean), eyes.settle();
            o.look.exposure = o.exposure > 0 ? o.exposure : o.look.graded ? eyes.now() : Exposure::kPlain;
            const SDL_Rect at = temporal ? temporal->part() : SDL_Rect{};
            if (temporal) o.look.bias = temporal->bias(o.temporal);
            const DrawStats stats = draw(cmd, level, target, temporal ? temporal->jittered(views, o.temporal) : views, o.look, temporal ? temporal->color() : nullptr, temporal ? &at : nullptr);
            if (temporal && o.look.graded) meter.look(cmd, temporal->color(), target.w, target.h, temporal->part(), views.view_proj[0], o.look.exposure);
            if (temporal && o.movers) temporal->movers(cmd, level, views);
            if (temporal && motion) temporal->motion(cmd, views, motion, motion_depth, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, kMotion, kMotion);
            if (temporal) temporal->resolve(cmd, views, target.color, o.temporal, &level);
            return stats;
        };
        if (o.check_sizes) {
            size_to(o.width, o.height);
            check_sizes(*gpu, level, target, *temporal, o);
        } else if (o.check_shimmer) {
            size_to(o.width, o.height);
            check_shimmer(*gpu, level, target, *temporal, o);
        } else if (o.check) {
            target.make(*gpu, o.width, o.height);
            check_culling(*gpu, level, target, o);
        } else if (!o.shot.empty()) {
            size_to(o.width, o.height);
            DrawStats stats;
            Views views = view_from(o.at, o.heading, o.pitch, float(o.width) / float(o.height));
            // Her hands before the eyes at a moment (frames, 0 the last) of --try-moves: "grip", a palm towards the eyes, its fingers closing and
            // opening; "wave", the card in the right hand taken past the left. Else as --try-hands has them.
            auto pose_hands = [&](float when) {
                float bent[2] = {}, card = 0, thumb_out = 0, backs = 0;
                std::sscanf(o.try_hands.c_str(), "%f,%f,%f,%f,%f", &bent[0], &bent[1], &card, &thumb_out, &backs); // (turned about, degrees; 1: raised, their backs to the eyes; 2: the left one's watch is looked at)
                const float h = o.heading * 0.0174533f, t = thumb_out * 0.0174533f;
                const gr::Vec3 ahead{std::sin(h), 0, std::cos(h)}, right{ahead.z, 0, -ahead.x}, up{0, 1, 0};
                const bool grip = o.try_moves.starts_with("grip"), over = o.try_moves.starts_with("over"), wave = over || o.try_moves.starts_with("wave");
                level.elsewhere.clear();
                for (int k = 0; k < 2; k++) {
                    HandPose& to = level.hands[k];
                    to = {true, o.at + ahead * 0.42f + right * (k ? 0.13f : -0.13f) - up * 0.1f, ahead, up * std::cos(t) + right * std::sin(t) * (k ? 1.0f : -1.0f), {}};
                    to.size = o.comfort.hand_size;
                    if (backs > 0) to.at = o.at + ahead * 0.3f + right * (k ? 0.08f : -0.08f) - up * 0.06f, to.ahead = up, to.thumb = right * (k ? -1.0f : 1.0f);
                    if (backs > 1 && k == 0) to.at = o.at + ahead * 0.33f + right * 0.1f - up * 0.02f, to.ahead = right, to.thumb = up * -std::cos(t + 0.34f) - ahead * std::sin(t + 0.34f); // (as one looks at a watch, turned up by those degrees)
                    else if (backs > 1) to.is = false;
                    const gr::Vec3 drifts = right * (0.0012f * std::sin(when * 0.7f)) + up * (0.0008f * std::sin(when * 1.1f)); // (no hand is ever still)
                    if (grip || (wave && k == 0)) to.ahead = up, to.thumb = right * (k ? 1.0f : -1.0f), to.at = o.at + ahead * 0.42f + right * (k ? 0.1f : -0.1f) - up * 0.05f + drifts;
                    if (wave && k == 1) to.at = o.at + ahead * 0.3f + right * ((over ? -0.1f : 0.1f) + 0.03f * when) - up * 0.12f, to.ahead = gr::normalize(ahead * 0.5f + up), to.thumb = gr::normalize(up * 0.5f - ahead);
                    for (int f = 0; f < 5; f++) to.bend(f, grip ? 0.5f + 0.5f * std::cos((when + 5) * 0.3f) : wave ? float(k) : bent[k]);
                }
                if (o.try_moves.starts_with("throw")) { // "throw,NAME,M/S,RADIANS/S,AWAY,DOWN": a loose thing goes by so far ahead and below the eyes, turning; as low as the floor it is half in it
                    char name[64] = "";
                    float speed = 3, spin = 8, away = 1, down = 0.05f;
                    std::sscanf(o.try_moves.c_str(), "throw,%63[^,],%f,%f,%f,%f", name, &speed, &spin, &away, &down);
                    for (HandPose& h2 : level.hands) h2.is = false;
                    for (const auto& l : level.loose()) if (l.name.find(name) != std::string::npos) {
                        const float a = 0.6f + spin * when / 36, c = std::cos(a), n = std::sin(a);
                        const gr::Vec3 to = o.at + ahead * away + right * (speed * when / 36) - up * down;
                        const auto turned = [&](const gr::Vec3& v) { const gr::Vec3 u{v.x, v.y * c - v.z * n, v.y * n + v.z * c}; return gr::Vec3{u.x * 0.8f - u.y * 0.6f, u.x * 0.6f + u.y * 0.8f, u.z}; };
                        const float* first = level.place_rows(l.places[0]);
                        const gr::Vec3 middle = gr::Vec3{first[3], first[7], first[11]} + l.middle;
                        for (const int place : l.places) {
                            LevelRenderer::Elsewhere e;
                            const float* q = level.place_rows(place);
                            for (int k = 0; k < 4; k++) {
                                const gr::Vec3 v{q[k], q[4 + k], q[8 + k]}, is = k < 3 ? turned(v) : turned(v - middle) + to;
                                e.rows[k] = is.x, e.rows[4 + k] = is.y, e.rows[8 + k] = is.z;
                            }
                            e.place = place, level.elsewhere.push_back(e);
                        }
                        break;
                    }
                    return;
                }
                if (o.try_moves.starts_with("table")) { // "table,AWAY,DOWN,M/S": the right hand goes to the left through whatever is there, up and down as well
                    float away = 0.6f, down = 0.4f, speed = 0.6f;
                    std::sscanf(o.try_moves.c_str(), "table,%f,%f,%f", &away, &down, &speed);
                    level.hands[0].is = false;
                    level.hands[1].at = o.at + ahead * away - right * (speed * when / 36) - up * (down + 0.03f * std::sin(when * 0.35f)), level.hands[1].ahead = ahead, level.hands[1].thumb = right * -1.0f;
                    return;
                }
                if (wave) card = 2;
                if (const bool still = o.try_moves.starts_with("look"); still || o.try_moves.starts_with("enter") || o.try_moves.starts_with("leave")) { // the card as it flies there from her chest, or back; "look": it waits, the head goes aside
                    const LevelRenderer::CardSlot* slot = nullptr;
                    for (const auto& s : level.card_slots()) if (!slot || gr::length(s.at - o.at) < gr::length(slot->at - o.at)) slot = &s;
                    if (!slot) return;
                    CardReader reader;
                    reader.slot({slot->at, slot->up, slot->left, slot->into}), reader.chest(o.at - ahead * 0.15f - up * 0.38f);
                    const CardReader::Hand none[2] = {};
                    const bool leaves = o.try_moves.starts_with("leave");
                    for (int i = 0; (leaves || still) && i < 60; i++) reader.frame(1 / 36.0f, true, none);
                    for (int i = 0; i < int(when) + (leaves ? 6 : 11); i++) reader.frame(1 / 36.0f, !leaves, none);
                    const Stand c = reader.card();
                    std::printf("card: %.1f shown %.2f at %.3f %.3f %.3f, %zu of it, slot %.2f %.2f %.2f\n", double(when), double(reader.shown()), double(c.at.x), double(c.at.y), double(c.at.z), slot->cards.size(), double(slot->at.x), double(slot->at.y), double(slot->at.z));
                    if (reader.shown() > 0) for (const int place : slot->cards) level.elsewhere.push_back({place, {c.x.x, c.y.x, c.z.x, c.at.x, c.x.y, c.y.y, c.z.y, c.at.y, c.x.z, c.y.z, c.z.z, c.at.z}, reader.shown()});
                    for (HandPose& h : level.hands) h.is = false;
                    return;
                }
                if (card > 0) for (const auto& slot : level.card_slots()) {
                    CardReader reader;
                    reader.slot({slot.at, slot.up, slot.left, slot.into});
                    const HandPose& r = level.hands[1];
                    const Stand hand{r.at, gr::cross(r.ahead, r.thumb), r.ahead * -1.0f, r.thumb * -1.0f};
                    const Stand c = card >= 2 ? reader.in_hand(hand, 1) : card > 1 ? reader.on_line(card - 1) : reader.place(); // (2: in the hand) // (1.05: on the slot's line, 5 cm in)
                    for (const int place : slot.cards) level.elsewhere.push_back({place, {c.x.x, c.y.x, c.z.x, c.at.x, c.x.y, c.y.y, c.z.y, c.at.y, c.x.z, c.y.z, c.z.z, c.at.z}, std::min(card, 1.0f)});
                    if (wave) break; // (one card of all there are)
                }
            };
            if (!o.try_hands.empty() || !o.try_moves.empty()) pose_hands(0);
            if (!o.live.empty()) {
                Recording r(o.live);
                double spent = 0, fire_began = 0;
                int read = 0;
                while (r.frame.number < uint32_t(o.live_at) && r.next()) {
                    const Uint64 t = SDL_GetTicksNS();
                    level.follow(r.frame, r.lists()), level.scene_hands = !(r.frame.flags & LIVE_FIRST_PERSON);
                    spent += double(SDL_GetTicksNS() - t) / 1e6, read++;
                    if (r.frame.held.lit) fire_began = r.frame.clock - double(FlareFire::kBurns - r.frame.held.left);
                    if (r.frame.number + uint32_t(o.live_run) <= uint32_t(o.live_at)) continue;
                    level.fires.clear(), level.own_flares = o.own_fire;
                    level.along.clear();
                    if (const int is = o.own_fire ? -1 : level.held_flare() >= 0 ? level.held_flare() : level.one_of(level.flares()); is >= 0) { // (else its own as a player's hand has it)
                        const auto& l = level.loose()[size_t(is)];
                        const float* const q = level.place_rows(l.places[0]);
                        level.along.push_back({gr::Vec3{q[3], q[7], q[11]} + l.middle, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, level.held_flare() >= 0});
                    }
                    if (o.own_fire) { // --own-fire: our flares' fire in place of the game's, where its flare is
                        const int held = level.held_flare(), lies = held < 0 ? level.one_of(level.flares()) : -1;
                        if (const int is = held >= 0 ? held : lies; is >= 0 && fire_began > 0) {
                            const auto& l = level.loose()[size_t(is)];
                            const float* const q = level.place_rows(l.places[0]);
                            LevelRenderer::Fire f{1, {}, float(r.frame.clock - fire_began), held >= 0};
                            std::copy_n(q, 12, f.rows), f.rows[3] += l.middle.x, f.rows[7] += l.middle.y, f.rows[11] += l.middle.z;
                            level.fires.push_back(f);
                            if (r.frame.number + 1 >= uint32_t(o.live_at)) std::printf("own fire: %.2f s, at %.3f %.3f %.3f, its y %.2f %.2f %.2f; the game: lit %u, left %.2f, begins %.2f\n", double(f.age), double(f.rows[3]), double(f.rows[7]), double(f.rows[11]), double(q[1]), double(q[5]), double(q[9]), r.frame.held.lit, double(r.frame.held.left), double(r.frame.held.begins));
                        }
                    }
                    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                    frame(cmd, o.at.x == 0 && o.at.y == 0 && o.at.z == 0 ? view_from(r.frame, float(o.width) / float(o.height)) : views);
                    SDL_SubmitGPUCommandBuffer(cmd);
                    SDL_WaitForGPUIdle(gpu->device());
                    std::printf("frame %u: %zu parts moved\n", r.frame.number, level.movers());
                }
                if (o.at.x == 0 && o.at.y == 0 && o.at.z == 0) views = view_from(r.frame, float(o.width) / float(o.height)); // (--at: from there instead)
                std::printf("live: frame %u of %s, %u objects, %zu are placements, %zu characters' parts; others by type:", r.frame.number, r.frame.level, r.frame.objects, level.live_stats().followed, level.live_stats().figures);
                for (size_t n : level.live_stats().strangers) std::printf(" %zu", n);
                std::printf("; following %.3f ms a frame\n", spent / std::max(read, 1));
            }
            if (!o.try_grips.empty()) {
                const float h = o.heading * 0.0174533f;
                const gr::Vec3 ahead{std::sin(h), 0, std::cos(h)}, right{ahead.z, 0, -ahead.x}, up{0, 1, 0};
                for (int side = 0; side < 2; side++) {
                    const HandRig::Hand& r = level.hand_rig().at_rest(side);
                    const auto far = [&](int f) { return double(gr::length(r.tips[f] - r.joints[f][0]) * 1000); };
                    std::printf("hand %d: across the knuckles %.0f mm, fingers from the knuckle: thumb %.0f, index %.0f, middle %.0f, ring %.0f, little %.0f; the middle knuckle %.0f mm ahead of the grip\n", side,
                                double(gr::length(r.joints[1][0] - r.joints[4][0]) * 1000), far(0), far(1), far(2), far(3), far(4), double(gr::dot(r.joints[2][0] - r.middle, r.ahead) * 1000));
                }
                std::set<std::string> seen;
                double all = 0;
                for (const auto& l : level.loose()) {
                    if (!seen.insert(l.name).second) continue;
                    const std::string name = l.name.substr(l.name.rfind('\\') + 1);
                    const float* r = level.place_rows(l.places[0]);
                    const Stand rest{{r[3], r[7], r[11]}, gr::normalize({r[0], r[4], r[8]}), gr::normalize({r[1], r[5], r[9]}), gr::normalize({r[2], r[6], r[10]})};
                    const auto solid = level.loose_solid(l);
                    const Uint64 began = SDL_GetTicksNS();
                    const auto grips = Grips::find(level.hand_rig(), 1, solid, l.half, gr::dot(gr::cross(rest.x, rest.y), rest.z) < 0, l.name, o.comfort.hand_size);
                    const double ms = double(SDL_GetTicksNS() - began) / 1e6;
                    all += ms;
                    std::printf("grips: %-34s %3.0f x %3.0f x %3.0f mm, %5zu triangles, %3.0f ms:", name.c_str(), double(l.half.x * 2000), double(l.half.y * 2000), double(l.half.z * 2000), solid.size(), ms);
                    for (const Grip& g : grips) std::printf(" %s %.2f", g.way, double(g.good));
                    std::printf("\n");
                    if (grips.empty()) continue;
                    for (int view = 0; view < 2; view++) {
                        HandPose& to = level.hands[1];
                        level.hands[0].is = false;
                        to = {true, o.at + ahead * 0.38f - up * 0.02f, view ? up : gr::normalize(ahead + up * 0.35f - right * 0.5f), view ? right : up, {}, grips[0].across, o.comfort.hand_size};
                        std::copy_n(&grips[0].bent[0][0], 15, &to.bent[0][0]);
                        const gr::Vec3 fore = gr::normalize(to.ahead), thumb = gr::normalize(to.thumb - fore * gr::dot(to.thumb, fore));
                        const Stand now = Stand{to.at, gr::cross(thumb, fore), fore * -1.0f, thumb * -1.0f} * grips[0].in;
                        const Stand by = now * Stand{rest.point(l.middle), rest.x, rest.y, rest.z}.inverse();
                        level.elsewhere.clear();
                        for (const int place : l.places) {
                            LevelRenderer::Elsewhere e;
                            const float* q = level.place_rows(place);
                            for (int c = 0; c < 4; c++) {
                                const gr::Vec3 v{q[c], q[4 + c], q[8 + c]}, is = c < 3 ? by.way(v) : by.point(v);
                                e.rows[c] = is.x, e.rows[4 + c] = is.y, e.rows[8 + c] = is.z;
                            }
                            e.place = place, level.elsewhere.push_back(e);
                        }
                        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                        frame(cmd, views);
                        SDL_SubmitGPUCommandBuffer(cmd);
                        SDL_WaitForGPUIdle(gpu->device());
                        write_picture(*gpu, target, o.try_grips + "/" + name + (view ? ".b.ppm" : ".a.ppm"));
                    }
                }
                std::printf("grips: %zu things, %.1f s\n", seen.size(), all / 1000);
            }
            if (gr::Vec3 u; std::sscanf(o.try_use.c_str(), "%f,%f,%f", &u.x, &u.y, &u.z) == 3) level.light_up(&u);
            if (float to = 0; std::sscanf(o.try_moves.c_str(), "poke,%f", &to) == 1) { // "poke,MILLIMETRES": the right hand's first finger comes to the nearest button from 20 cm before it, and stops so far from its front (below 0: in it)
                const LevelRenderer::Button* b = nullptr;
                for (const auto& i : level.buttons()) if (!b || gr::length(i.at - o.at) < gr::length(b->at - o.at)) b = &i;
                if (!b) throw std::runtime_error("no button");
                Moments moments;
                LiveFrame said{};
                LiveLists none{};
                said.flags = LIVE_FIRST_PERSON, said.button = 1;
                said.button_at[0] = b->at.x, said.button_at[1] = b->at.y + 0.12f, said.button_at[2] = b->at.z;
                Comfort comfort = o.comfort;
                comfort.hand_lean = 0;
                HandPose as;
                as.is = true, as.size = comfort.hand_size, as.ahead = b->out * -1.0f, as.thumb = {0, 1, 0};
                const gr::Vec3 tip = level.hand_rig().tip(1, as, 1);
                int clicks = 0;
                for (int i = 0; i < 80; i++) {
                    Moments::Hand hands[2];
                    const float off = std::max(0.2f - float(i) * 0.005f, to / 1000);
                    hands[1] = {true, {b->at + b->out * off - tip, gr::cross(as.ahead, as.thumb), as.ahead * -1.0f, as.thumb * -1.0f}};
                    hands[1].from = hands[1].at.at, hands[1].along = as.ahead;
                    moments.scene(said, none, comfort);
                    clicks += moments.hands(level, 1 / 36.0f, hands, o.at, b->out * -1.0f, true, true, comfort).strength > 0.5f;
                    if (i % 10 == 0) std::printf("poke: the finger at %.0f mm, stretched %.2f, the button %.1f mm in, glow %.2f\n", double(off * 1000), double(moments.button().points(1)), double(b->in * 1000), double(b->glow));
                }
                const gr::Vec3 seen = level.hand_rig().tip(1, level.hands[1], 1);
                std::printf("poke: %d clicks, %u told to the game; the button %.1f mm in, the finger as drawn %.1f mm from where its front was\n", clicks, moments.touched(), double(b->in * 1000), double(gr::dot(seen - b->at, b->out) * 1000));
            }
            if (int pulls = 0; !o.live.empty() && std::sscanf(o.try_moves.c_str(), "suit,%d", &pulls) == 1) { // "suit,FRAME": the recording goes on (--live-at: from there) as the game would, and a hand has pulled the nearest lever down by that frame of it
                Recording r(o.live);
                while (r.frame.number + 90 < uint32_t(pulls) && r.next()) level.follow(r.frame, r.lists());
                Moments moments;
                double clock = r.frame.clock, end = clock + 30;
                int state = -1, shots = 0;
                for (int i = 0; clock < end; i++) {
                    const float dt = 1 / 36.0f;
                    clock += double(dt * moments.clock());
                    bool more = true;
                    while (more && r.frame.clock < clock) if ((more = r.next())) { level.follow(r.frame, r.lists()); moments.scene(r.frame, r.lists(), o.comfort); }
                    if (!more) break;
                    const bool own = r.frame.flags & LIVE_FIRST_PERSON;
                    Moments::Hand hands[2];
                    if (const LevelRenderer::Pull* l = nullptr; r.frame.button) {
                        for (const auto& k : level.levers()) if (!l || std::hypot(k.hinge.x - r.frame.button_at[0], k.hinge.z - r.frame.button_at[2]) < std::hypot(l->hinge.x - r.frame.button_at[0], l->hinge.z - r.frame.button_at[2])) l = &k;
                        const float in = (float(r.frame.number) - float(pulls) + 60) / 60, a = 0.3f + std::clamp(in * 1.3f - 0.3f, 0.0f, 1.0f) * 2.54f;
                        const gr::Vec3 at = l->hinge + (l->up * std::cos(a) + l->out * std::sin(a)) * 0.146f, ahead = l->out * -1.0f, thumb = l->side;
                        hands[1] = {true, {at, gr::cross(ahead, thumb), ahead * -1.0f, thumb * -1.0f}};
                        hands[1].from = at, hands[1].along = ahead, hands[1].grip = in > 0.1f ? 1.0f : 0.0f;
                    }
                    const bool cut = moments.frame(dt, own);
                    moments.hands(level, dt, hands, {r.frame.eye[0], r.frame.eye[1], r.frame.eye[2]}, {0, 0, 1}, own && !moments.stays(), true, o.comfort);
                    const bool back = moments.came_back();
                    const int now = own | moments.stays() << 1 | (moments.light() > 0.99f) << 2 | (moments.light() < 0.01f) << 3 | (moments.pull().holder() == 1) << 4;
                    if (now != state || cut || back) state = now, shots++, std::printf("suit: %.2f s, frame %u, the game's clock %.2f, x%.0f, own %d, kept %d, light %.2f, shade %.2f, lever %.0f, eyes %.2f over her feet, button %u, load %u%s%s\n", double(i) / 36, r.frame.number, r.frame.clock, double(moments.clock()), own, moments.stays(),
                        double(moments.light()), double(r.frame.shade), double(moments.pull().angle() * 57.3f), double(r.frame.eye[1] - r.frame.body[1]), r.frame.button, r.frame.loads, cut ? ", cut" : "", back ? ", back" : "");
                }
            }
            if (float x = 0, y = 0, z = 0; std::sscanf(o.try_moves.c_str(), "stow,%f,%f,%f", &x, &y, &z) == 3) { // "stow,X,Y,Z[,drop|,held]": the right hand takes the pickup whose icon is there and lets go of it at the chest; or before her; or has it there still
                const bool drop = o.try_moves.ends_with("drop"), stays = o.try_moves.ends_with("held");
                Moments moments;
                LiveFrame said{};
                const LiveLists none{};
                const gr::Vec3 icon{x, y, z}, ahead = gr::normalize(gr::Vec3{x - o.at.x, 0, z - o.at.z});
                said.flags = LIVE_FIRST_PERSON, said.pickups[0] = {317, {x, y, z}};
                Comfort comfort = o.comfort;
                comfort.hand_lean = 0;
                const gr::Vec3 chest = o.at + ahead * 0.12f - gr::Vec3{0, 0.4f, 0}, before = o.at + ahead * 0.42f - gr::Vec3{0, 0.12f, 0};
                for (int i = 0; i < (stays || drop ? 130 : 170); i++) {
                    const auto ease = [&](int from, int frames) { const float e = std::clamp(float(i - from) / float(frames), 0.0f, 1.0f); return e * e * (3 - 2 * e); };
                    const gr::Vec3 up = icon + gr::Vec3{0, 0.06f, 0}, at = up + (before - up) * ease(60, 25) + (chest - before) * (stays || drop ? 0.0f : ease(95, 20));
                    Moments::Hand hands[2];
                    const gr::Vec3 fore = gr::normalize(ahead - gr::Vec3{0, 0.4f, 0}), thumb = gr::normalize(gr::cross(gr::Vec3{0, 1, 0}, ahead) * -1.0f);
                    hands[1] = {true, {at, gr::cross(fore, thumb), fore * -1.0f, thumb * -1.0f}};
                    hands[1].from = at, hands[1].along = fore, hands[1].grip = i > 40 && (stays || i < (drop ? 95 : 125)) ? 1.0f : 0.0f;
                    if (moments.touched()) said.pickups[0].number = 0; // (the game has heard)
                    moments.scene(said, none, comfort);
                    const float felt = moments.hands(level, 1 / 36.0f, hands, o.at, ahead, true, true, comfort).strength;
                    if (i % 15 == 0 || felt > 0) std::printf("stow: %d, picks %u, busy %d, %zu drawn elsewhere, told %u%s\n", i, moments.picks()[0], moments.busy(1), level.elsewhere.size(), moments.touched(), felt > 0 ? ", felt" : "");
                }
            }
            if (float to = 0, tilt = 0, door = -1; std::sscanf(o.try_moves.c_str(), "pull,%f,%f,%f", &to, &tilt, &door) >= 1) { // "pull,DEGREES,TILT[,DOOR]" (DOOR: she wears a suit; then the left hand opens the door the lever let go, so far; 0: it only waits): the right hand takes the nearest lever, its thumb so far from along the bar, and pulls it so far; below 0: it only comes near
                const LevelRenderer::Pull* l = nullptr;
                for (const auto& i : level.levers()) if (!l || gr::length(i.hinge - o.at) < gr::length(l->hinge - o.at)) l = &i;
                if (!l) throw std::runtime_error("no lever");
                std::printf("pull: %zu levers; the nearest of %zu parts at %.3f %.3f %.3f\n", level.levers().size(), l->places.size(), double(l->hinge.x), double(l->hinge.y), double(l->hinge.z));
                Moments moments;
                if (door >= 0) moments.try_suit();
                if (!o.live.empty()) { Recording r(o.live); while (r.next() && int(r.frame.number) < o.live_at) level.follow(r.frame, r.lists()); }
                LiveFrame said{};
                const LiveLists none{};
                said.flags = LIVE_FIRST_PERSON, said.button = 1;
                said.button_at[0] = l->hinge.x, said.button_at[1] = l->hinge.y - 1.6f, said.button_at[2] = l->hinge.z;
                Comfort comfort = o.comfort;
                comfort.hand_lean = 0;
                const Lever::Shape shape{l->hinge, l->side, l->up, l->out};
                const float t = tilt * 0.0174533f;
                const gr::Vec3 ahead = l->out * -1.0f, thumb = gr::normalize(l->side * (gr::dot(l->side, gr::cross(gr::Vec3{0, 1, 0}, ahead)) > 0 ? -std::cos(t) : std::cos(t)) + l->up * std::sin(t));
                int ticks = 0;
                for (int i = 0; i < 100; i++) {
                    Moments::Hand hands[2];
                    const float comes = std::max(0.3f - float(i) * 0.02f, 0.0f), a = shape.rest + std::clamp(float(i - 25) / 60, 0.0f, 1.0f) * std::max(to, 0.0f) * 0.0174533f;
                    const gr::Vec3 at = l->hinge + (l->up * std::cos(a) + l->out * std::sin(a)) * shape.reach + l->out * comes + l->side * std::clamp(gr::dot(moments.pull().bar() - l->hinge, l->side), -0.1f, 0.1f);
                    hands[1] = {true, {at, gr::cross(ahead, thumb), ahead * -1.0f, thumb * -1.0f}};
                    hands[1].from = at, hands[1].along = ahead, hands[1].grip = i > 18 && to >= 0 ? 1.0f : 0.0f;
                    moments.scene(said, none, comfort);
                    ticks += moments.hands(level, 1 / 36.0f, hands, o.at, ahead, true, true, comfort).strength > 0;
                    if (i % 11 == 0) std::printf("pull: hand at %.0f degrees, the lever at %.0f, held %d, blue %d, told %u, %d ticks\n", double(a / 0.0174533f), double(moments.pull().angle() / 0.0174533f), moments.pull().holder() == 1, moments.pull().glows(), moments.touched(), ticks);
                }
                for (int i = 0; door >= 0 && i < 130; i++) {
                    if (!moments.door().on()) throw std::runtime_error("the lever let no door go");
                    Moments::Hand hands[2];
                    static gr::Vec3 hinge, from;
                    if (i == 12) {
                        for (const auto& d : level.doors()) if (gr::length(d.hinge + d.latch - moments.door().edge()) < 0.2f) hinge = d.hinge;
                        from = moments.door().edge() - hinge;
                    }
                    const float turns = std::clamp(float(i - 30) / 80, 0.0f, 1.0f) * door * 0.0174533f, c = std::cos(turns), n = std::sin(turns);
                    const gr::Vec3 way = gr::cross({0, 1, 0}, from) * (gr::dot(gr::cross({0, 1, 0}, from), l->out) > 0 ? 1.0f : -1.0f), at = hinge + from * c + way * n + gr::Vec3{0, 0.42f, 0} + l->out * (i < 12 || door <= 0 ? 0.7f : 0.0f);
                    const gr::Vec3 up{0, 1, 0};
                    hands[0] = {true, {at, gr::cross(ahead, up), ahead * -1.0f, up * -1.0f}};
                    hands[0].from = at, hands[0].along = gr::Vec3{0, 1, 0}, hands[0].grip = i > 18 && door > 0 ? 1.0f : 0.0f;
                    moments.scene(said, none, comfort);
                    moments.hands(level, 1 / 36.0f, hands, o.at, ahead, true, true, comfort);
                    if (i % 13 == 0) std::printf("door: at %.0f degrees, held %d, cue %.2f, open %d, told %u\n", double(moments.door().angle() / 0.0174533f), moments.door().holder(), double(moments.cue()), moments.door().opened(), moments.touched());
                }
                o.look.cue = o.look.glow * moments.cue();
            }
            std::vector<uint8_t> rolls, rolled;
            std::pair<int, int> rolls_on;
            if (float x = 0, y = 0, from = 0; std::sscanf(o.try_screen.c_str(), "%f,%f,%f", &x, &y, &from) == 3) {
                const LevelRenderer::Screen* it = nullptr;
                for (const auto& s : level.screens()) if (!it || gr::length(level.screen_at(s) - o.at) < gr::length(level.screen_at(*it) - o.at)) it = &s;
                if (!it) throw std::runtime_error("no terminal");
                std::vector<uint8_t> film(960 * 720 * 4);
                for (int j = 0; j < 720; j++) for (int i = 0; i < 960; i++) { // a line every 60, bright ones every 240, a block in the left top corner
                    const bool line = i % 60 < 2 || j % 60 < 2, more = i % 240 < 4 || j % 240 < 4, corner = i < 60 && j < 60;
                    const uint8_t g = corner ? 255 : more ? 170 : line ? 70 : 12;
                    std::copy_n(std::array<uint8_t, 4>{corner ? g : uint8_t(0), g, uint8_t(corner ? 0 : g / 3), 255}.data(), 4, &film[size_t(j * 960 + i) * 4]);
                }
                for (int index = 0; index < 4096 && level.screen_film(*it).second < 0; index++) level.film(2, index, 960, 720, film.data()), level.screen_film(*it).second < 0 ? level.film(2, index, 0, 0, nullptr) : void();
                const std::pair<int, int> on = level.screen_film(*it);
                std::vector<LevelRenderer::ScreenTriangle> glass;
                level.screen_triangles(*it, glass);
                gr::Vec3 target, across, down, n;
                for (const auto& t : glass) { // where that is, by the picture's own numbers
                    const gr::Vec3 a = t.at[1] - t.at[0], b = t.at[2] - t.at[0];
                    const float ux = t.uv[1][0] - t.uv[0][0], uy = t.uv[1][1] - t.uv[0][1], vx = t.uv[2][0] - t.uv[0][0], vy = t.uv[2][1] - t.uv[0][1], d = ux * vy - uy * vx, px = x / 960 - t.uv[0][0], py = y / 720 - t.uv[0][1];
                    if (std::abs(d) < 1e-9f) continue;
                    const float u = (px * vy - py * vx) / d, v = (ux * py - uy * px) / d;
                    if (u < -0.001f || v < -0.001f || u + v > 1.001f) continue;
                    target = t.at[0] + a * u + b * v, across = gr::normalize((a * vy - b * uy) * (1 / d)), down = gr::normalize((b * ux - a * vx) * (1 / d)), n = gr::normalize(gr::cross(a, b));
                }
                if (gr::dot(n, o.at - target) < 0) n = n * -1.0f;
                std::printf("screen: film %d %d, %zu triangles, that place at %.3f %.3f %.3f\n", on.first, on.second, glass.size(), double(target.x), double(target.y), double(target.z));
                LiveFrame said{};
                said.flags = LIVE_FIRST_PERSON, said.terminal.state = 2, said.terminal.over = 1, said.terminal.page = 1;
                std::copy_n(std::array<float, 4>{288, 77, 875, 127}.data(), 4, said.terminal.box);
                said.terminal.at[0] = target.x + n.x * 0.2f, said.terminal.at[1] = target.y, said.terminal.at[2] = target.z + n.z * 0.2f;
                Moments moments;
                LiveLists none{};
                moments.scene(said, none, o.comfort);
                const gr::Vec3 way = gr::normalize(n * -1.0f + down * -0.25f), side = gr::normalize(gr::cross(way, across));
                HandPose as;
                as.ahead = way, as.thumb = gr::dot(side, down) > 0 ? side * -1.0f : side, as.size = o.comfort.hand_size;
                const gr::Vec3 reach = level.hand_rig().tip(1, as, 1);
                for (int k = 0; k <= 60; k++) {
                    Moments::Hand hand[2];
                    const float lean = o.comfort.hand_lean * 0.0174533f, c = std::cos(lean), s = std::sin(lean), off = from + 0.3f * std::max(1 - float(k) / 40, 0.0f);
                    const gr::Vec3 y2 = way * -1.0f, z2 = as.thumb * -1.0f; // (what Moments leans, leaned back)
                    hand[1].is = true, hand[1].at.y = y2 * c - z2 * s, hand[1].at.z = z2 * c + y2 * s, hand[1].at.x = gr::cross(hand[1].at.y, hand[1].at.z);
                    hand[1].at.at = target + n * off - reach, hand[1].from = hand[1].at.at, hand[1].along = gr::normalize(target - hand[1].from);
                    moments.hands(level, 1 / 72.0f, hand, o.at, n * -1.0f, true, true, o.comfort);
                }
                std::printf("screen: hand %d, state %u, at %.1f %.1f\n", moments.screen().hand(), moments.screen().state(), double(moments.screen().x()), double(moments.screen().y()));
                level.film(on.first, on.second, 960, 720, film.data());
                rolls = film, rolls_on = on;
                float middle[3], faces[2];
                if (Moments::faces_screen(level, o.at, middle, faces)) std::printf("screen: %.2f %.2f %.2f faces %.2f %.2f; the eyes are %.2f m before it\n", double(middle[0]), double(middle[1]), double(middle[2]), double(faces[0]), double(faces[1]), double((o.at.x - middle[0]) * faces[0] + (o.at.z - middle[2]) * faces[1]));
            }
            if (!o.try_thing.empty()) {
                const std::string name = o.try_thing.substr(0, o.try_thing.find(',')), after = o.try_thing.substr(std::min(o.try_thing.find(',') + 1, o.try_thing.size())), how = after.substr(0, after.find(','));
                const int side = after.find(",left") == std::string::npos;
                const LevelRenderer::Loose* it = nullptr;
                auto place = [&](const LevelRenderer::Loose& l) { const float* r = level.place_rows(l.places[0]); return gr::Vec3{r[3], r[7], r[11]}; };
                for (const auto& l : level.loose()) if (l.name.find(name) != std::string::npos && std::any_of(l.places.begin(), l.places.end(), [&](int p) { return level.place_shown(p); }) && (!it || gr::length(place(l) - o.at) < gr::length(place(*it) - o.at))) it = &l;
                if (!it) throw std::runtime_error("no such thing is shown");
                Moments moments;
                const float h = o.heading * 0.0174533f;
                const gr::Vec3 ahead{std::sin(h), 0, std::cos(h)}, up{0, 1, 0}, there = place(*it) + it->middle + up * (it->half.y + 0.02f), before = o.at + ahead * 0.42f - up * 0.12f;
                gr::Vec3 last;
                double most = 0, all = 0;
                int steps = 0;
                const float ends = how == "near" ? 0.5f : how == "held" || how == "far" ? 2 : how == "drop" ? 6 : 8;
                for (float t = 0; t < ends; t += 1 / 72.0f, steps++) {
                    Moments::Hand hand[2];
                    const float lifts = std::clamp((t - 0.6f) / 0.8f, 0.0f, 1.0f), throws = how == "throw" && t > 1.6f ? std::min(t - 1.6f, 0.2f) : 0;
                    if (t < 0.5f) SDL_Delay(14); // (how it is held is worked out meanwhile)
                    hand[side].is = true, hand[side].at = {there + (before - there) * lifts + (ahead * 4.0f + up * 1.5f) * throws, gr::cross(up, ahead), ahead * -1.0f, up * -1.0f};
                    if (how == "far") hand[side].at.at = before;
                    hand[side].from = hand[side].at.at, hand[side].along = how == "far" ? gr::normalize(there - before) : ahead, hand[side].grip = t < 0.5f || t > (how == "held" || how == "far" ? 9.0f : how == "drop" ? 1.6f : 1.75f) ? 0.0f : 1.0f;
                    const Uint64 began = SDL_GetTicksNS();
                    moments.hands(level, 1 / 72.0f, hand, o.at, ahead, true, true, o.comfort);
                    const double ms = double(SDL_GetTicksNS() - began) / 1e6;
                    most = std::max(most, ms), all += ms;
                    for (const auto& e : level.elsewhere) if (std::find(it->places.begin(), it->places.end(), e.place) != it->places.end()) last = {e.rows[3], e.rows[7], e.rows[11]};
                    if (steps % 36 == 0) std::printf("  %.1f s: at %.3f %.3f %.3f\n", double(t), double(last.x), double(last.y), double(last.z));
                }
                std::printf("%s, box %.3f %.3f %.3f, from %.2f %.2f %.2f to %.2f %.2f %.2f; %.3f ms a frame, the most %.3f\n", it->name.c_str(), double(it->half.x * 2), double(it->half.y * 2), double(it->half.z * 2), double(place(*it).x), double(place(*it).y),
                            double(place(*it).z), double(last.x), double(last.y), double(last.z), all / steps, most);
                if (how == "throw" || how == "drop") { // from where it was let go, down at where it lies
                    level.hands[0].is = level.hands[1].is = false;
                    const gr::Vec3 to = last - o.at, eye = last - gr::normalize(to) * std::min(gr::length(to), 0.7f);
                    views = view_from(eye, std::atan2(to.x, to.z) * 57.29578f, std::atan2(to.y, std::hypot(to.x, to.z)) * 57.29578f, float(o.width) / float(o.height));
                }
            }
            if (int first = -1; std::sscanf(o.try_moves.c_str(), "wear,%d", &first) == 1) { // "wear,N[,casts]": the helmet whose five pieces are the placements from N on is on the head that looks; "casts": and has its shadow, as one that lies about
                const gr::Mat4 m = gr::translate(o.at) * gr::rotate_y(o.heading * 0.0174533f) * gr::rotate_x(-o.pitch * 0.0174533f) * gr::scale({-1, 1, -1}) * gr::translate({0, -0.253f, -0.033f});
                for (int i = 0; i < 5; i++) {
                    LevelRenderer::Elsewhere e;
                    e.place = first + i, e.worn = !o.try_moves.ends_with("casts");
                    for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) e.rows[k * 4 + c] = m.at(k, c);
                    level.elsewhere.push_back(e);
                }
            }
            if (float hz = 72, fast = 0.6f; std::sscanf(o.try_moves.c_str(), "prod,%f,%f", &hz, &fast) >= 1) { // "prod,FRAMES A SECOND,M/S": a finger pushes the nearest button in, waits 0.1 s and goes back out; at moments of it (.NN: milliseconds from where it turns back) a picture as it moves, and one of the same held still
                const LevelRenderer::Button* b = nullptr;
                for (const auto& i : level.buttons()) if (!b || gr::length(i.at - o.at) < gr::length(b->at - o.at)) b = &i;
                if (!b) throw std::runtime_error("no button");
                const gr::Vec3 front = b->at, out = b->out;
                LiveFrame said{};
                LiveLists none{};
                said.flags = LIVE_FIRST_PERSON, said.button = 1;
                said.button_at[0] = front.x, said.button_at[1] = front.y + 0.12f, said.button_at[2] = front.z;
                Comfort comfort = o.comfort;
                comfort.hand_lean = 0;
                const gr::Vec3 up = std::abs(out.y) > 0.7f ? gr::normalize(gr::Vec3{b->at.x - o.at.x, 0, b->at.z - o.at.z}) : gr::Vec3{0, 1, 0};
                HandPose as;
                as.is = true, as.size = comfort.hand_size, as.ahead = out * -1.0f, as.thumb = up;
                const gr::Vec3 tip = level.hand_rig().tip(1, as, 1);
                const float in = 0.2f / fast, turns = in + 0.1f;
                const auto draws = [&] {
                    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                    stats = frame(cmd, views);
                    SDL_SubmitGPUCommandBuffer(cmd);
                    SDL_WaitForGPUIdle(gpu->device());
                };
                for (const int ms : {-150, 0, 28, 56, 83, 111, 167, 250, 333}) {
                    Moments moments;
                    for (auto& i : level.buttons()) i.in = i.glow = 0;
                    const int last = int(std::lround((turns + float(ms) / 1000) * hz));
                    for (int k = -30; k <= last; k++) {
                        const float t = float(k) / hz, off = t < in ? 0.2f - std::max(t, 0.0f) * fast : t < turns ? 0 : (t - turns) * fast;
                        Moments::Hand hands[2];
                        hands[1] = {true, {front + out * (off - 0.004f) - tip, gr::cross(as.ahead, as.thumb), as.ahead * -1.0f, as.thumb * -1.0f}};
                        hands[1].from = hands[1].at.at, hands[1].along = as.ahead;
                        moments.scene(said, none, comfort), moments.hands(level, 1 / hz, hands, o.at, out * -1.0f, true, true, comfort);
                        draws();
                    }
                    const std::string name = o.shot + "." + std::to_string(ms);
                    write_picture(*gpu, target, name + ".moves.ppm");
                    for (int k = 0; k < 48; k++) draws();
                    write_picture(*gpu, target, name + ".held.ppm");
                }
            }
            if (float x = 0, y = 0, z = 0, hz = 36, fast = 2.5f; std::sscanf(o.try_moves.c_str(), "toss,%f,%f,%f,%f,%f", &x, &y, &z, &hz, &fast) >= 3) { // "toss,X,Y,Z[,FRAMES A SECOND[,M/S]]": the right hand takes the pickup whose icon is there, lifts it and throws it to the left; pictures as "prod" has them, by the frame from the start
                const float h = o.heading * 0.0174533f;
                const gr::Vec3 icon{x, y, z}, ahead{std::sin(h), 0, std::cos(h)}, right{std::cos(h), 0, -std::sin(h)};
                Comfort comfort = o.comfort;
                comfort.hand_lean = 0;
                const LiveLists none{};
                const float glow = o.look.glow;
                const auto draws = [&] {
                    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                    stats = frame(cmd, views);
                    SDL_SubmitGPUCommandBuffer(cmd);
                    SDL_WaitForGPUIdle(gpu->device());
                };
                const int takes = int(1.2f * hz), lifts = takes + int(0.3f * hz), throws = lifts + int(0.6f * hz), lets = throws + int(0.15f * hz);
                const std::pair<const char*, int> moments_of[] = {{"lies", takes - 4}, {"taken1", takes + 2}, {"taken3", takes + 4}, {"lift", lifts + int(0.2f * hz)}, {"swing", lets - 1}, {"let1", lets + 1}, {"let2", lets + 2}, {"let4", lets + 4}, {"let7", lets + 7}, {"let12", lets + 12}, {"let40", lets + 40}};
                for (const auto& [as, last] : moments_of) {
                    Moments moments;
                    level.elsewhere.clear();
                    for (HandPose& h : level.hands) h.is = false;
                    LiveFrame said{};
                    said.flags = LIVE_FIRST_PERSON, said.pickups[0] = {317, {x, y, z}};
                    for (int i = 0; i <= last; i++) {
                        const float up = std::clamp(float(i - lifts) / (0.5f * hz), 0.0f, 1.0f), gone = std::max(float(i - throws) / hz, 0.0f);
                        const float over = std::max(1 - float(i) / (0.6f * hz), 0.0f), swung = std::min(gone * fast, 0.15f * fast + 0.1f);
                        const gr::Vec3 at = icon + gr::Vec3{0, 0.06f + 0.2f * over + 0.22f * up * up * (3 - 2 * up), 0} + right * (0.12f * over - swung);
                        const gr::Vec3 fore = gr::normalize(ahead - gr::Vec3{0, 0.4f, 0}), thumb = right * -1.0f;
                        Moments::Hand hands[2];
                        hands[1] = {true, {at, gr::cross(fore, thumb), fore * -1.0f, thumb * -1.0f}};
                        hands[1].from = at, hands[1].along = fore, hands[1].grip = i >= takes && i < lets ? 1.0f : 0.0f;
                        if (moments.touched()) said.pickups[0].number = 0; // (the game has heard)
                        moments.scene(said, none, comfort), moments.hands(level, 1 / hz, hands, o.at, ahead, true, true, comfort);
                        o.look.calls = glow * moments.calls(1 / hz), o.look.glow = glow * moments.glow(1 / hz, 0);
                        draws();
                    }
                    const std::string name = o.shot + "." + as;
                    write_picture(*gpu, target, name + ".moves.ppm");
                    for (int k = 0; k < 48; k++) draws();
                    write_picture(*gpu, target, name + ".held.ppm");
                    for (const auto& e : level.elsewhere) std::printf("toss: %s, place %d at %.2f %.2f %.2f, glows %d keeps %d calls %d tells %d, light %.2f %.2f\n", as, e.place, double(e.rows[3]), double(e.rows[7]), double(e.rows[11]), e.glows, e.keeps, e.calls, e.tells, double(o.look.glow), double(o.look.calls));
                }
                o.look.glow = glow;
            }
            const int frames = o.live_run ? -1 : std::max(o.frames, 1);
            const bool held = o.try_moves.ends_with(",held"); // (the same moment, held still: what the picture should be)
            Uint64 start = 0;
            for (int f = 0; f <= frames; f++) { // (the first, which also builds, left out of the time)
                if (o.try_scroll && !rolls.empty()) {
                    rolled = rolls;
                    std::rotate(rolled.begin(), rolled.begin() + ptrdiff_t((frames - f) * o.try_scroll % 720) * 960 * 4, rolled.end());
                    level.film(rolls_on.first, rolls_on.second, 960, 720, rolled.data());
                }
                if (o.try_button[0] > 0 || o.try_button[1] > 0) for (auto& b : level.buttons()) b.in = o.try_button[0] / 1000, b.glow = o.try_button[1];
                if (o.try_particles > 0) level.try_particles = o.try_particles + double(f) / 36, level.try_stop = o.try_stop;
                if (!o.try_moves.empty() && !held && !o.try_moves.starts_with("wear") && !o.try_moves.starts_with("poke") && !o.try_moves.starts_with("pull") && !o.try_moves.starts_with("stow")) pose_hands(float(f - frames));
                if (o.try_moves == "look") views = view_from(o.at + gr::Vec3{std::cos(o.heading * 0.0174533f), 0, -std::sin(o.heading * 0.0174533f)} * (0.015f * float(f - frames)), o.heading, o.pitch, float(o.width) / float(o.height));
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                stats = frame(cmd, views);
                SDL_SubmitGPUCommandBuffer(cmd);
                SDL_WaitForGPUIdle(gpu->device());
                if (f == 0) start = SDL_GetTicksNS();
            }
            if (temporal) std::printf("%.0f%% of the view takes the shader for what moves\n", double(temporal->moving_share()) * 100);
            std::printf("%zu draws, %zu instances, %.2fM triangles, %.2f ms a frame (CPU and GPU in turn)\n", stats.batches, stats.instances, double(stats.triangles) / 1e6,
                        double(SDL_GetTicksNS() - start) / 1e6 / frames);
            if (!o.live.empty()) std::printf("%zu lights lit, their grid %.3f ms\n", level.live_stats().lights, level.live_stats().light_ms);
            std::printf("%zu lamps with shadows; the last frame: %zu maps drawn, %zu things in them, gathered in %.3f ms\n", level.live_stats().shadowed, level.live_stats().maps, level.live_stats().casters, level.live_stats().shadow_ms);
            write_picture(*gpu, target, o.shot);
            if (motion) { // how far each texel went, sideways and up, a fiftieth of the picture and more: white
                const std::vector<Uint8> px = read_texture(*gpu, motion, kMotion, kMotion, 8);
                std::ofstream out(o.shot_motion, std::ios::binary);
                out << "P5\n" << kMotion << " " << kMotion << "\n255\n";
                for (size_t i = 0; i < size_t(kMotion) * size_t(kMotion); i++) {
                    float by[2];
                    for (size_t k = 0; k < 2; k++) {
                        Uint16 half;
                        std::memcpy(&half, &px[i * 8 + k * 2], 2);
                        by[k] = (half & 0x7fff) < 0x400 ? 0 : std::ldexp(float((half & 0x3ff) | 0x400), int(half >> 10 & 31) - 25);
                    }
                    out.put(char(std::min(std::hypot(by[0], by[1]) * 25 * 255, 255.0f)));
                }
            }
            for (SDL_GPUTexture* t : {motion, motion_depth}) if (t) SDL_ReleaseGPUTexture(gpu->device(), t);
        } else {
            SDL_SetWindowRelativeMouseMode(window, true);
            SDL_Gamepad* pad = nullptr;
            SDL_Texture* shown = nullptr;
            Uint64 last = SDL_GetTicksNS();
            for (bool open = true; open;) {
                SDL_Event e;
                while (SDL_PollEvent(&e)) {
                    if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)) open = false;
                    if (e.type == SDL_EVENT_MOUSE_MOTION) { o.heading += e.motion.xrel * 0.12f; o.pitch -= e.motion.yrel * 0.12f; }
                    if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
                    if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) SDL_CloseGamepad(pad), pad = nullptr;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_EQUALS) o.exposure = o.look.exposure * 1.25f;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_MINUS) o.exposure = o.look.exposure / 1.25f;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_L) o.look.albedo = !o.look.albedo;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_P) std::printf("--at %.2f,%.2f,%.2f --heading %.1f --pitch %.1f\n", double(o.at.x), double(o.at.y), double(o.at.z), double(o.heading), double(o.pitch));
                }
                const Uint64 now = SDL_GetTicksNS();
                const float dt = std::min(float(now - last) / 1e9f, 0.1f);
                last = now;
                auto stick = [&](SDL_GamepadAxis a) { const float v = pad ? float(SDL_GetGamepadAxis(pad, a)) / 32767 : 0; return std::abs(v) < 0.15f ? 0 : v; };
                const bool* keys = SDL_GetKeyboardState(nullptr);
                auto pair = [&](SDL_Scancode more, SDL_Scancode less) { return float(keys[more]) - float(keys[less]); };
                o.heading += stick(SDL_GAMEPAD_AXIS_RIGHTX) * 120 * dt;
                o.pitch = std::clamp(o.pitch - stick(SDL_GAMEPAD_AXIS_RIGHTY) * 90 * dt, -89.0f, 89.0f);
                const float h = o.heading * 0.0174533f, p = o.pitch * 0.0174533f, speed = (keys[SDL_SCANCODE_LSHIFT] ? 12.0f : 3.0f) * dt;
                const float ahead = pair(SDL_SCANCODE_W, SDL_SCANCODE_S) - stick(SDL_GAMEPAD_AXIS_LEFTY), across = pair(SDL_SCANCODE_D, SDL_SCANCODE_A) + stick(SDL_GAMEPAD_AXIS_LEFTX);
                o.at = o.at + gr::Vec3{std::sin(h) * std::cos(p), std::sin(p), std::cos(h) * std::cos(p)} * (ahead * speed) + gr::Vec3{std::cos(h), 0, -std::sin(h)} * (across * speed);
                o.at.y += pair(SDL_SCANCODE_SPACE, SDL_SCANCODE_LCTRL) * speed;
                int w = 0, hh = 0;
                SDL_GetWindowSizeInPixels(window, &w, &hh);
                if (w != target.w || hh != target.h) {
                    if (shown) SDL_DestroyTexture(shown);
                    SDL_WaitForGPUIdle(gpu->device());
                    size_to(std::max(w, 1), std::max(hh, 1));
                    shown = gr::wrap_texture(gpu->renderer2d(), target.color, target.w, target.h);
                }
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                frame(cmd, view_from(o.at, o.heading, o.pitch, float(target.w) / float(target.h)));
                SDL_SubmitGPUCommandBuffer(cmd);
                SDL_RenderTexture(gpu->renderer2d(), shown, nullptr, nullptr);
                SDL_RenderPresent(gpu->renderer2d());
                gpu->frame_presented();
            }
            if (shown) SDL_DestroyTexture(shown);
            if (pad) SDL_CloseGamepad(pad);
        }
        SDL_WaitForGPUIdle(gpu->device());
        target.release(gpu->device());
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
} catch (const std::exception& e) {
    SDL_Log("viewer: %s", e.what());
    return std::fprintf(stderr, "viewer: %s\n", e.what()), 1;
}
