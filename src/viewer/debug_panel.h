#pragma once

// The headset's debug panel (Dear ImGui on the engine's panel canvas, after open-ac's): what the picture is made with,
// changed while it runs. The right controller points at it, its trigger or A clicks.

#include "viewer/quality.h"
#include "render/effects.h"
#include "render/shadow_maps.h"
#include "viewer/first_person.h"

#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace iso {

enum class Sharpening { Off, Rcas, Qsr };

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
    bool fog_first = true;           // fog and beams go into the frame before it is smoothed over time (TemporalOptions::fog_first)
    bool smoke_first = true;         // and smoke (TemporalOptions::smoke_first)
    float contact = 0, contact_reach = 0.12f; // TemporalOptions::contact
    int depths = 1;                  // and where they find what is behind them (TemporalOptions::depths)
    ShadowOptions shadows;           // the lamps' and the torch's
    bool torch = false;              // the player's torch lit in the right hand, until the game's own is there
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
    struct Facts { std::string times; int width = 0, height = 0; std::vector<int> msaa, rates; bool qsr = false, half_rate = true; float now = 1; std::vector<int> starts; bool dev_room = false; }; // now: the scale drawn at; width, height: an eye's at scale 1; starts: those of kLevelStarts there are
    // Draws into the renderer's target, w x h. True: `display` changed.
    bool draw(Display& display, const Facts& facts, const Pointer& pointer, int w, int h, float dt);

    // A level that was just chosen, of kLevelStarts, once; -1: none. And whether its opening scene is to be seen.
    int jump() { return std::exchange(jump_, -1); }
    bool flare() { return std::exchange(flare_, false); } // one more is wanted, and in her hand
    bool entrance() { return std::exchange(entrance_, false); } // of the dev room: she is to be there
    bool with_intro() const { return intro_; }

    // For its check: filled with where each thing of the page shown is ("Picture/MSAA/4x": left, top, right, bottom); and whether that page needs no scrolling and none of its words are cut.
    std::map<std::string, std::array<float, 4>>* places = nullptr;
    bool fits() const { return fits_; }

private:
    int jump_ = -1;
    bool flare_ = false, entrance_ = false;
    bool intro_ = true;
    SDL_Renderer* renderer_;
    int tab_ = 0;
    bool fits_ = true;
    float scale_ = 0; // the resolution's slider while it is held (0: not)
};

} // namespace iso
