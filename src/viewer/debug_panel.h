#pragma once

// The headset's debug panel (Dear ImGui on the engine's panel canvas, after open-ac's): what the picture is made with,
// changed while it runs. The right controller points at it, its trigger or A clicks.

#include "viewer/first_person.h"

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace iso {

enum class Sharpening { Off, Rcas, Qsr };

struct Display {
    int msaa = 1;
    bool taa = true;
    float fall = 12, blend = 0.1f; // TemporalOptions'
    float scale = 1.3f;              // of the size the headset recommends, a side; with dynamic, at most
    bool dynamic = true;             // smaller when the GPU is short of time (render/dynamic_resolution.h)
    bool upscale = true;             // what is shown stays that size then, TAA filling it from the smaller frames (else it is stretched)
    float least = 0.85f;             // never below this
    Sharpening sharpening = Sharpening::Off;
    float rcas = 0.5f;       // its strength, 0..1
    bool qsr_quality = true; // else its fast filter
    bool space_warp = true;
    int foveation = 3;
    int reflections = 2;             // none, as the game has them, as if on the room's walls (render/level_renderer.h)
    bool bounce = true;              // light that goes round (render/bounce_light.h)
    Comfort comfort;         // turning, in the running game
    std::vector<std::string> options() const; // the viewer's options that give this
    bool operator==(const Display&) const = default;
};

class DebugPanel {
public:
    explicit DebugPanel(SDL_Renderer* renderer);
    ~DebugPanel();
    DebugPanel(const DebugPanel&) = delete;
    DebugPanel& operator=(const DebugPanel&) = delete;

    struct Pointer { bool on = false, pressed = false; float u = 0, v = 0; }; // (from the panel's top left, 0..1)
    struct Facts { std::string times; int width = 0, height = 0; std::vector<int> msaa; bool qsr = false; float now = 1; }; // now: the scale drawn at; width, height: an eye's at scale 1
    // Draws into the renderer's target, w x h. True: `display` changed.
    bool draw(Display& display, const Facts& facts, const Pointer& pointer, int w, int h, float dt);

private:
    SDL_Renderer* renderer_;
    float scale_ = 0; // the resolution's slider while it is held (0: not)
};

} // namespace iso
