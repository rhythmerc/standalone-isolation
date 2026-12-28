// The headset's debug panel worked with a made-up pointer: each press must change what it should and nothing else.
// panel_check [name]: also <name>-0.bmp to -3.bmp, its tabs.
#include "viewer/levels.h"
#include "viewer/debug_panel.h"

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
        facts.muthr = true;
        int changes = 0;
        auto frame = [&](float x, float y, bool pressed) { changes += panel.draw(d, facts, {true, pressed, x / 1280, y / 720}, 1280, 720, 1 / 36.0f); };
        auto click = [&](float x, float y) { for (int i = 0; i < 9; i++) frame(x, y, i >= 3 && i < 6); };
        auto expect = [&](const char* what, const std::function<void(Display&)>& change, const std::function<void()>& act) {
            Display want = d;
            change(want);
            act();
            const bool right = d == want;
            std::printf("%-34s %s\n", what, right ? "right" : "WRONG");
            wrong += !right;
            d = want;
        };
        frame(0, 700, false);
        for (int tab = 0; tab < 5 && argc > 1; tab++) {
            click(130 + 250 * float(tab), 76);
            frame(0, 700, false);
            SDL_RenderPresent(renderer);
            SDL_SaveBMP(surface, (std::string(argv[1]) + "-" + std::to_string(tab) + ".bmp").c_str());
        }
        click(130, 76);
        d = {};
        expect("MSAA 4x", [](Display& w) { w.msaa = 4; }, [&] { click(518, 128); });
        expect("MSAA off", [](Display& w) { w.msaa = 1; }, [&] { click(279, 128); });
        expect("upscale off", [](Display& w) { w.upscale = false; }, [&] { click(350, 173); });
        expect("TAA off", [](Display& w) { w.taa = false; }, [&] { click(279, 173); });
        expect("TAA's sharpness, disabled", [](Display&) {}, [&] { click(700, 218); });
        expect("TAA on", [](Display& w) { w.taa = true; }, [&] { click(279, 173); });
        expect("strength, disabled", [](Display&) {}, [&] { click(700, 443); });
        expect("dynamic off", [](Display& w) { w.dynamic = false; }, [&] { click(279, 353); });
        expect("its least, disabled", [](Display&) {}, [&] { click(700, 353); });
        expect("RCAS", [](Display& w) { w.sharpening = Sharpening::Rcas; }, [&] { click(406, 398); });
        expect("RCAS all the way", [](Display& w) { w.rcas = 1; }, [&] { click(815, 443); });
        expect("sharpening off", [](Display& w) { w.sharpening = Sharpening::Off; }, [&] { click(279, 398); });
        expect("QSR", [](Display& w) { w.sharpening = Sharpening::Qsr; }, [&] { click(548, 398); });
        expect("QSR fast", [](Display& w) { w.qsr_quality = false; }, [&] { click(279, 443); });
        expect("space warp off", [](Display& w) { w.space_warp = false; }, [&] { click(279, 488); });
        expect("refresh 90", [](Display& w) { w.refresh = 90; }, [&] { click(503, 533); });
        expect("foveation medium", [](Display& w) { w.foveation = 2; }, [&] { click(533, 578); });
        expect("resolution, held: not yet", [](Display&) {}, [&] { for (int i = 0; i < 12; i++) frame(650 - float(i) * 40, 308, i >= 3); });
        expect("resolution, let go: 50%", [](Display& w) { w.scale = 0.5f; }, [&] { for (int i = 0; i < 3; i++) frame(210, 308, false); });
        click(1090, 76), frame(0, 700, false);
        expect("a level: no setting", [](Display&) {}, [&] { click(400, 173); });
        if (panel.jump() != 1 || panel.jump() != -1 || !panel.with_intro()) std::printf("a level chosen WRONG\n"), wrong++;
        click(130, 76);
        const int before = changes;
        expect("the pointer passing over", [](Display&) {}, [&] { for (int i = 0; i < 60; i++) frame(float(i) * 20, float(i) * 11, false); });
        wrong += changes != before;
        expect("the light's tab", [](Display&) {}, [&] { click(388, 76); });
        expect("plain colours", [](Display& w) { w.graded = false; }, [&] { click(500, 128); });
        expect("reflections, the game's", [](Display& w) { w.reflections = 1; }, [&] { click(406, 173); });
        expect("bounce light off", [](Display& w) { w.bounce = false; }, [&] { click(279, 218); });
        expect("shadows off", [](Display& w) { w.shadows.lamps = false; }, [&] { click(279, 308); });
        expect("torch lit", [](Display& w) { w.torch = true; }, [&] { click(279, 353); });
        expect("the torch's map 2048", [](Display& w) { w.shadows.torch_side = 2048; }, [&] { click(548, 443); });
        expect("torch shadows off", [](Display& w) { w.shadows.torch = false; }, [&] { click(279, 398); });
        expect("their map, disabled", [](Display&) {}, [&] { click(279, 443); });
        expect("sharp edges", [](Display& w) { w.shadows.filter = 0; }, [&] { click(279, 488); });
        expect("quality, a PC's", [](Display& w) { w.quality = kPc; }, [&] { click(500, 533); });
        expect("moving's tab", [](Display&) {}, [&] { click(642, 76); });
        expect("walk towards the off hand", [](Display& w) { w.comfort.walk_by = 1; }, [&] { click(421, 128); });
        expect("the primary hand", [](Display& w) { w.comfort.walk_by = 2; }, [&] { click(622, 128); });
        expect("straight within 0", [](Display& w) { w.comfort.straight = 0; }, [&] { click(262, 173); });
        expect("turning by 30", [](Display& w) { w.comfort.step = 30; }, [&] { click(391, 263); });
        expect("turning smoothly", [](Display& w) { w.comfort.snap = false; }, [&] { click(421, 218); });
        expect("own body", [](Display& w) { w.comfort.body = true; }, [&] { click(279, 308); });
        expect("the chest not taught", [](Display& w) { w.comfort.knows_stash = true; }, [&] { click(709, 398); });
        expect("the wheel on the game's screen", [](Display& w) { w.comfort.wheel = false; }, [&] { click(279, 488); });
        expect("over a ladder's top by a shift", [](Display& w) { w.comfort.ladder_shift = true; }, [&] { click(709, 533); });
        expect("a ladder that stops no hand", [](Display& w) { w.comfort.ladder_solid = false; }, [&] { click(1007, 533); });
        expect("ladders by the button", [](Display& w) { w.comfort.ladders = false; }, [&] { click(279, 533); });
        expect("effects' tab", [](Display&) {}, [&] { click(896, 76); });
        expect("no water", [](Display& w) { w.effects.particles = false; }, [&] { click(279, 128); });
        expect("no shadows in smoke", [](Display& w) { w.effects.smoke_shadows = false; }, [&] { click(279, 173); });
        expect("no fog", [](Display& w) { w.effects.fog = false; }, [&] { click(279, 218); });
        expect("no light shafts", [](Display& w) { w.effects.shafts = false; }, [&] { click(279, 263); });
        expect("not mixed as light", [](Display& w) { w.mixed = false; }, [&] { click(279, 308); });
        expect("plain clothes", [](Display& w) { w.effects.clothes = false; }, [&] { click(279, 353); });
        expect("no probes", [](Display& w) { w.effects.probes = false; }, [&] { click(279, 398); });
        expect("the edges coarse or not", [](Display& w) { w.quality.coarse_edges = !w.quality.coarse_edges; }, [&] { click(279, 443); });
        expect("moving shadows by turns or not", [](Display& w) { w.quality.lamp_turns = !w.quality.lamp_turns; }, [&] { click(279, 488); });
        expect("smoke thinner", [](Display& w) { w.quality.smoke = kQuest.smoke, w.quality.puffs = kQuest.puffs, w.quality.least_smoke = kQuest.least_smoke; }, [&] { click(279, 533); });
        expect("round smoke", [](Display& w) { w.effects.round_smoke = true; }, [&] { click(279, 578); });
        expect("smoke of flares", [](Display& w) { w.effects.flare_smoke = true; }, [&] { click(279, 623); });
        expect("the depths at hand", [](Display& w) { w.depths = 3; }, [&] { click(352, 128); });
        expect("a flare's glow whole or not", [](Display& w) { w.quality.glow = w.quality.glow < 1 ? 1 : kQuest.glow; }, [&] { click(352, 218); });
        expect("fog laid on after the smoothing", [](Display& w) { w.fog_first = false; }, [&] { click(352, 308); });
        expect("all that no lens shows", [](Display& w) { w.lenses = false; }, [&] { click(352, 263); });
        expect("smoke as the game's frames come", [](Display& w) { w.effects.steady_smoke = false; }, [&] { click(352, 578); });
        expect("smoke that turns after you", [](Display& w) { w.effects.smoke_stays = false; }, [&] { click(352, 623); });
        expect("defaults", [](Display& w) { w = {}; }, [&] { click(80, 676); });
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    std::printf(wrong ? "%d wrong\n" : "all right\n", wrong);
    return wrong ? 1 : 0;
}
