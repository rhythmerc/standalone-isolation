#pragma once

namespace iso {

// What can be left out, to see what it costs (the debug panel's "Effects").
struct Effects {
    bool particles = true; // water, smoke
    bool smoke_shadows = true; // the lamps' in them
    bool round_smoke = false; // as soft balls, else as the game's cards, which turn towards the eyes
    bool smoke_stays = true; // a card of smoke keeps facing where the eyes were as it began; else a whole cloud turns after them
    bool labels = true;       // the names in the air, of a level that has them (labels.cpp)
    bool steady_smoke = true; // what moves by the game's clock goes evenly from picture to picture (steady_clock.h); else as the game's frames come
    bool flare_smoke = false; // what a flare gives off beside its fire
    enum FlarePart { FlareLight = 1, FlareGlow = 2, FlareFlame = 4, FlareSparks = 8 };
    int flare = 15; // of these a flare has
    bool fog = true, shafts = true;
    bool air = true;       // some lamps' light in the air
    bool clothes = true;   // their dirt, wear, folds and fuzz
    bool face_shade = true; // the dark about eyes and mouths
    bool helmet = true;    // lamps get into a helmet that is worn by its window, and dimmed; off: through its shell, too
    bool housings = true;  // small lamps' light on their own housings (warning lights)
    bool planets = true;   // the planet outside, its glow and its sun
    bool watch = true;     // her health on her watch (watch_face.h); off: its dials as the game has them
    bool probes = true;    // the light that goes round, on what is in no lightmap
    bool operator==(const Effects&) const = default;
};

} // namespace iso
