// The headset's debug panel worked with a made-up pointer: each press must change what it should and nothing else.
// panel_check [name]: also a picture of each page, <name>-<page>.bmp.
#include "viewer/levels.h"
#include "viewer/debug_panel.h"

#include <algorithm>
#include <cstdio>
#include <functional>

using namespace iso;

int main(int argc, char** argv) {
    SDL_Surface* surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!renderer) return std::printf("no renderer: %s\n", SDL_GetError()), 2;
    int wrong = 0;
    {
        DebugPanel panel(renderer);
        Display d;
        DebugPanel::Facts facts;
        facts.width = 1680, facts.height = 1760, facts.msaa = {1, 2, 4}, facts.qsr = true, facts.rates = {72, 80, 90, 120};
        for (int i = 0; i < int(std::size(kLevelStarts)); i++) facts.starts.push_back(i);
        int changes = 0;
        auto frame = [&](float x, float y, bool pressed) { changes += panel.draw(d, facts, {true, pressed, x / 1280, y / 720}, 1280, 720, 1 / 36.0f); };
        std::map<std::string, std::array<float, 4>> places;
        panel.places = &places;
        auto click = [&](float x, float y) { for (int i = 0; i < 9; i++) frame(x, y, i >= 3 && i < 6); };
        auto show = [&](const std::string& page) { const auto p = places.at(page); places.clear(), click((p[0] + p[2]) / 2, (p[1] + p[3]) / 2), frame(0, 719, false); };
        // By its name, on whichever page that is; `along`: so far from its left end to its right one (a box and a dot are at the left).
        std::string shown;
        auto press = [&](const std::string& name, float along = 0) {
            if (const std::string page = name.substr(0, name.find('/')); page != name && page != shown) show(shown = page);
            const auto at = places.find(name);
            if (at == places.end()) { std::printf("no \"%s\" WRONG\n", name.c_str()), wrong++; return; }
            const auto& p = at->second;
            click(std::clamp(p[0] + (p[2] - p[0]) * along, p[0] + 14, p[2] - 14), (p[1] + p[3]) / 2);
        };
        auto expect = [&](const char* what, const std::function<void(Display&)>& change, const std::function<void()>& act) {
            Display want = d;
            change(want);
            act();
            const bool right = d == want;
            std::printf("%-34s %s\n", what, right ? "right" : "WRONG");
            wrong += !right;
            d = want;
        };
        frame(0, 719, false);
        const char* const kAll[] = {"Picture", "Speed", "Light", "Surfaces", "Smoke, fog", "Walking", "Hands", "Carrying", "Places", "Levels"};
        for (const char* page : kAll) {
            show(shown = page);
            if (!panel.fits()) std::printf("%s: more than fits WRONG\n", page), wrong++;
            for (const auto& [name, p] : places) if (p[2] > 1280 || p[3] > 720) std::printf("%s: outside WRONG\n", name.c_str()), wrong++;
            if (argc > 1) SDL_RenderPresent(renderer), SDL_SaveBMP(surface, (std::string(argv[1]) + "-" + std::string(page).substr(0, 5) + ".bmp").c_str());
        }
        d = {};
        using D = Display;
        const auto one = [&](const char* name, const std::function<void(D&)>& change, float along = 0) { expect(name, change, [&] { press(name, along); }); };
        one("Picture/MSAA/4x", [](D& w) { w.msaa = 4; }), one("Picture/MSAA/Off", [](D& w) { w.msaa = 1; }), one("Picture/Upscale", [](D& w) { w.upscale = false; }), one("Picture/TAA", [](D& w) { w.taa = false; });
        one("Picture/  Sharpness", [](D&) {}, 0.8f); // (disabled)
        one("Picture/TAA", [](D& w) { w.taa = true; }), one("Picture/  New frame", [](D& w) { w.blend = 0.3f; }, 1), one("Picture/  Strength", [](D&) {}, 0.8f), one("Picture/Sharpening/RCAS", [](D& w) { w.sharpening = Sharpening::Rcas; });
        one("Picture/  Strength", [](D& w) { w.rcas = 1; }, 1), one("Picture/Sharpening/QSR", [](D& w) { w.sharpening = Sharpening::Qsr; }), one("Picture/  Its filter/Fast", [](D& w) { w.qsr_quality = false; });
        one("Picture/Sharpening/Off", [](D& w) { w.sharpening = Sharpening::Off; }), one("Picture/Colours/Plain", [](D& w) { w.graded = false; });
        one("Speed/Dynamic", [](D& w) { w.dynamic = false; }), one("Speed/  At least", [](D& w) { w.least = 1.3f; }, 1), one("Speed/Space warp", [](D& w) { w.space_warp = false; }), one("Speed/Refresh rate/90", [](D& w) { w.refresh = 90; });
        one("Speed/Foveation/Medium", [](D& w) { w.foveation = 2; });
        const auto size = places.at("Speed/Resolution");
        const float y = (size[1] + size[3]) / 2;
        expect("resolution, held: not yet", [](D&) {}, [&] { for (int i = 0; i < 12; i++) frame(size[2] - 40 - float(i) * 40, y, i >= 3); });
        expect("resolution, let go: 50%", [](D& w) { w.scale = 0.5f; }, [&] { for (int i = 0; i < 6; i++) frame(size[0] - 20, y, i < 3); });
        one("Speed/Lenses' part", [](D& w) { w.lenses = false; }), one("Speed/Shadow turns", [](D& w) { w.quality.lamp_turns = !w.quality.lamp_turns; }), one("Speed/Coarse edges", [](D& w) { w.quality.coarse_edges = !w.quality.coarse_edges; });
        one("Speed/Thinner smoke", [](D& w) { w.quality.smoke = kQuest.smoke, w.quality.puffs = kQuest.puffs, w.quality.least_smoke = kQuest.least_smoke; }), one("Speed/Short glow", [](D& w) { w.quality.glow = w.quality.glow < 1 ? 1 : kQuest.glow; });
        one("Speed/Depths at hand", [](D& w) { w.depths = 3; }), one("Speed/Quality/Headset's", [](D& w) { w.quality = kQuest; }), one("Speed/Quality/PC's", [](D& w) { w.quality = kPc; });
        one("Surfaces/Names", [](D& w) { w.effects.labels = false; }), one("Levels/4.1 Airport", [](D&) {});
        facts.dev_room = true, frame(0, 719, false), press("Levels/To the entrance");
        if (!panel.entrance() || panel.entrance()) std::printf("to the entrance WRONG\n"), wrong++;
        facts.dev_room = false, frame(0, 719, false);
        if (panel.jump() != 1 || panel.jump() != -1 || !panel.with_intro()) std::printf("a level chosen WRONG\n"), wrong++;
        const int before = changes;
        expect("the pointer passing over", [](D&) {}, [&] { for (int i = 0; i < 60; i++) frame(float(i) * 20, float(i) * 11, false); });
        wrong += changes != before;
        one("Light/Reflections/Game's", [](D& w) { w.reflections = 1; }), one("Light/Bounce light", [](D& w) { w.bounce = false; }), one("Light/Things lit", [](D& w) { w.effects.probes = false; }), one("Light/Shadows", [](D& w) { w.shadows.lamps = false; });
        one("Light/  Edges/Sharp", [](D& w) { w.shadows.filter = 0; }), one("Light/Contact shade", [](D& w) { w.contact = 1; }), one("Light/  How dark", [](D& w) { w.contact = 3; }, 1), one("Light/  How far", [](D& w) { w.contact_reach = 0.4f; }, 1), one("Light/Lit", [](D& w) { w.torch = true; }), one("Light/  Their map/2048", [](D& w) { w.shadows.torch_side = 2048; }), one("Light/Its shadows", [](D& w) { w.shadows.torch = false; });
        one("Light/  Their map/512", [](D&) {}), one("Surfaces/Clothes", [](D& w) { w.effects.clothes = false; }), one("Surfaces/Face shade", [](D& w) { w.effects.face_shade = false; }), one("Surfaces/Helmet shade", [](D& w) { w.effects.helmet = false; }), one("Surfaces/Lamp housings", [](D& w) { w.effects.housings = false; }), one("Surfaces/Planet", [](D& w) { w.effects.planets = false; }), one("Hands/Her watch", [](D& w) { w.effects.watch = false; });
        one("Smoke, fog/Water, smoke", [](D& w) { w.effects.particles = false; }), one("Smoke, fog/  In shadow", [](D& w) { w.effects.smoke_shadows = false; }), one("Smoke, fog/  Smoothed", [](D& w) { w.smoke_first = false; });
        one("Smoke, fog/  Steady", [](D& w) { w.effects.steady_smoke = false; }), one("Smoke, fog/  Stays", [](D& w) { w.effects.smoke_stays = false; }), one("Smoke, fog/  Round", [](D& w) { w.effects.round_smoke = true; });
        one("Smoke, fog/  Flares'", [](D& w) { w.effects.flare_smoke = true; }), one("Smoke, fog/Fog", [](D& w) { w.effects.fog = false; }), one("Smoke, fog/Light shafts", [](D& w) { w.effects.shafts = false; }), one("Smoke, fog/Lamps' beams", [](D& w) { w.effects.air = false; });
        one("Smoke, fog/Fog smoothed", [](D& w) { w.fog_first = false; }), one("Smoke, fog/Mixed as light", [](D& w) { w.mixed = false; }), one("Smoke, fog/  Water's size", [](D& w) { w.quality.particles = 0.25f; });
        one("Walking/Walk towards/Off hand", [](D& w) { w.comfort.walk_by = 1; }), one("Walking/Dead zone", [](D& w) { w.comfort.straight = 0; }), one("Walking/  Step/30", [](D& w) { w.comfort.step = 30; }), one("Walking/  Step/90", [](D& w) { w.comfort.step = 90; });
        one("Walking/Turning/Smooth", [](D& w) { w.comfort.snap = false; }), one("Walking/  Speed", [](D& w) { w.comfort.turn_speed = 300; }, 1), one("Walking/Standing", [](D& w) { w.comfort.standing = 1.75f; }, 1), one("Walking/Crouched", [](D& w) { w.comfort.crouched = 0.6f; });
        one("Hands/Her hands", [](D& w) { w.comfort.hands = false; }), one("Hands/Own body", [](D& w) { w.comfort.body = true; }), one("Hands/Loose things", [](D& w) { w.comfort.things = false; }), one("Hands/Cards", [](D& w) { w.comfort.cards = false; }), one("Hands/Creaks", [](D& w) { w.comfort.creaks = false; });
        one("Hands/Tipped", [](D& w) { w.comfort.hand_lean = 60; }, 1), one("Hands/Size", [](D& w) { w.comfort.hand_size = 1.5f; }, 1);
        one("Carrying/Pulse", [](D& w) { w.comfort.calls = false; }), one("Carrying/Teach the chest", [](D& w) { w.comfort.knows_stash = true; }), one("Carrying/In the hand", [](D& w) { w.comfort.flares = false; }), one("Carrying/Ours", [](D& w) { w.comfort.own_flares = false; });
        one("Carrying/Hint", [](D& w) { w.comfort.knows_flares = true; }), one("Carrying/One more", [](D&) {}, 0.5f);
        if (!panel.flare() || panel.flare()) std::printf("one more flare WRONG\n"), wrong++;
        one("Carrying/At the hand", [](D& w) { w.comfort.wheel = false; }), one("Carrying/Its ray", [](D& w) { w.comfort.wheel_ray = false; }), one("Carrying/Faces the hand", [](D& w) { w.comfort.wheel_to_hand = false; });
        one("Places/Scenes", [](D& w) { w.comfort.blink = false; }), one("Places/On a screen", [](D& w) { w.comfort.flat = true; }), one("Places/Hand over hand", [](D& w) { w.comfort.ladders = false; }), one("Places/Stop a hand", [](D& w) { w.comfort.ladder_solid = false; }), one("Places/Teleport/Shift", [](D& w) { w.comfort.ladder_shift = true; });
        one("Places/Pulled along", [](D& w) { w.comfort.vents = true; }), one("Places/Stick too", [](D& w) { w.comfort.vent_stick = true; }), one("Places/Show the floor", [](D& w) { w.comfort.knows_vents = true; }), one("Places/Eyes in one", [](D& w) { w.comfort.crawling = 0.87f; }, 1);
        one("Defaults", [](D& w) { w = {}; }, 0.5f);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    std::printf(wrong ? "%d wrong\n" : "all right\n", wrong);
    return wrong ? 1 : 0;
}
