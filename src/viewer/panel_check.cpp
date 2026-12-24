// The headset's debug panel worked with a made-up pointer: each press must change what it should and nothing else.
#include "viewer/debug_panel.h"

#include <cstdio>
#include <functional>

using namespace iso;

int main() {
    SDL_Surface* surface = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!renderer) return std::printf("no renderer: %s\n", SDL_GetError()), 2;
    int wrong = 0;
    {
        DebugPanel panel(renderer);
        Display d;
        DebugPanel::Facts facts;
        facts.width = 1680, facts.height = 1760, facts.msaa = {1, 2, 4}, facts.qsr = true;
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
        expect("MSAA 4x", [](Display& w) { w.msaa = 4; }, [&] { click(518, 76); });
        expect("MSAA off", [](Display& w) { w.msaa = 1; }, [&] { click(279, 76); });
        expect("upscale off", [](Display& w) { w.upscale = false; }, [&] { click(350, 121); });
        expect("TAA off", [](Display& w) { w.taa = false; }, [&] { click(279, 121); });
        expect("TAA's sharpness, disabled", [](Display&) {}, [&] { click(700, 166); });
        expect("TAA on", [](Display& w) { w.taa = true; }, [&] { click(279, 121); });
        expect("strength, disabled", [](Display&) {}, [&] { click(700, 391); });
        expect("dynamic off", [](Display& w) { w.dynamic = false; }, [&] { click(279, 301); });
        expect("its least, disabled", [](Display&) {}, [&] { click(700, 301); });
        expect("RCAS", [](Display& w) { w.sharpening = Sharpening::Rcas; }, [&] { click(406, 346); });
        expect("RCAS all the way", [](Display& w) { w.rcas = 1; }, [&] { click(815, 391); });
        expect("sharpening off", [](Display& w) { w.sharpening = Sharpening::Off; }, [&] { click(279, 346); });
        expect("QSR", [](Display& w) { w.sharpening = Sharpening::Qsr; }, [&] { click(548, 346); });
        expect("QSR fast", [](Display& w) { w.qsr_quality = false; }, [&] { click(279, 391); });
        expect("space warp off", [](Display& w) { w.space_warp = false; }, [&] { click(279, 436); });
        expect("bounce light off", [](Display& w) { w.bounce = false; }, [&] { click(565, 436); });
        expect("foveation medium", [](Display& w) { w.foveation = 2; }, [&] { click(533, 481); });
        expect("reflections, the game's", [](Display& w) { w.reflections = 1; }, [&] { click(692, 625); });
        expect("resolution, held: not yet", [](Display&) {}, [&] { for (int i = 0; i < 12; i++) frame(650 - float(i) * 40, 256, i >= 3); });
        expect("resolution, let go: 50%", [](Display& w) { w.scale = 0.5f; }, [&] { for (int i = 0; i < 3; i++) frame(210, 256, false); });
        const int before = changes;
        expect("the pointer passing over", [](Display&) {}, [&] { for (int i = 0; i < 60; i++) frame(float(i) * 20, float(i) * 11, false); });
        wrong += changes != before;
        expect("defaults", [](Display& w) { w = {}; }, [&] { click(80, 676); });
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    std::printf(wrong ? "%d wrong\n" : "all right\n", wrong);
    return wrong ? 1 : 0;
}
