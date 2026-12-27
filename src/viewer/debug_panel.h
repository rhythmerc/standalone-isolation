#pragma once

// The headset's debug panel (Dear ImGui on the engine's panel canvas, after open-ac's): what the picture is made with,
// changed while it runs. The right controller points at it, its trigger or A clicks.

#include "viewer/quality.h"
#include "render/effects.h"
#include "render/shadow_maps.h"
#include "viewer/first_person.h"

#include <SDL3/SDL.h>

#include <string>
#include <utility>
#include <vector>

namespace iso {

enum class Sharpening { Off, Rcas, Qsr };

// How the game's sound is heard (tools/recomp/runtime/quest_ears.h). Only the first is in the panel: the rest suits one player and not another, or saves time.
struct Sound {
    bool spatial = true; // each of its sounds from where it is, for two ears; else for two speakers
    int ears = 100;      // how large the ears are, in percent of the pitch of those measured: 80, large, to 126, small. How well up and down are heard hangs on it
    int walls = 100;     // how much the walls give back, in percent; 0: nothing, and none of the game's rays are cast for it
    int singly = 16;     // so many sounds at a time by themselves, at most; fewer cost less
    bool operator==(const Sound&) const = default;
};

struct Display {
    int msaa = 1;
    bool taa = true;
    float fall = 12, blend = 0.1f; // TemporalOptions'
    float scale = 1.2f;              // of the size the headset recommends, a side; with dynamic, at most (1.2 is enough to the eye; 1.3 cost 7% more)
    bool dynamic = true;             // smaller when the GPU is short of time (render/dynamic_resolution.h)
    bool upscale = true;             // what is shown stays that size then, TAA filling it from the smaller frames (else it is stretched)
    float least = 0.5f;              // never below this
    float room = 0.1f;               // and so much of the time for a frame left free (DynamicResolution::set_room)
    Sharpening sharpening = Sharpening::Off;
    float rcas = 0.5f;       // its strength, 0..1
    bool qsr_quality = true; // else its fast filter
    bool space_warp = true;
    int refresh = 72;                // Hz, of the display; with space warp half as many frames are drawn
    int foveation = 3;
    bool graded = true;              // the game's curve, colours and exposure, else plain ones (render/grade.h)
    int reflections = 2;             // none, as the game has them, as if on the room's walls (render/level_renderer.h)
    Quality quality = kHere;         // what a PC has better than the headset (viewer/quality.h)
    bool bounce = true;              // light that goes round (render/bounce_light.h)
    Effects effects;                 // what is drawn at all, to see what it costs (render/level_renderer.h)
    bool lenses = true;              // only what the lenses show is drawn (render/lenses.h)
    bool mixed = true;               // smoke and fog mixed as light (render/temporal.h)
    int forms = 0;                   // Culling::forms
    int sparks = 1;                  // TemporalOptions::sparks
    int depths = 1;                  // and where they find what is behind them (TemporalOptions::depths)
    ShadowOptions shadows;           // the lamps' and the torch's
    bool torch = false;              // the player's torch lit in the right hand, until the game's own is there
    Sound sound;             // the game's
    Comfort comfort;         // turning and walking, in the running game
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
    struct Facts { std::string times; int width = 0, height = 0; std::vector<int> msaa, rates; bool qsr = false, half_rate = true; float now = 1; std::vector<int> starts; }; // now: the scale drawn at; width, height: an eye's at scale 1; starts: those of kLevelStarts there are
    // Draws into the renderer's target, w x h. True: `display` changed.
    bool draw(Display& display, const Facts& facts, const Pointer& pointer, int w, int h, float dt);

    // A level that was just chosen, of kLevelStarts, once; -1: none. And whether its opening scene is to be seen.
    int jump() { return std::exchange(jump_, -1); }
    bool flare() { return std::exchange(flare_, false); } // one more is wanted, and in her hand
    bool with_intro() const { return intro_; }

private:
    int jump_ = -1;
    bool flare_ = false;
    bool intro_ = true;
    SDL_Renderer* renderer_;
    int tab_ = 0;     // the picture, the light, moving
    float scale_ = 0; // the resolution's slider while it is held (0: not)
};

} // namespace iso
